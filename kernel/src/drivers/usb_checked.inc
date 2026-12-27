/* General UDisk 5.00 has no cache command. Keep the raw disk read-only.
 * Only the FAT12 mount receives this bounded view. Readback observes what
 * the controller returns, not durability after the loss of power. */
#include <srvros/heap.h>
#define CHECKED_SECTORS 2880u
#define CHECKED_BYTES (512u*CHECKED_SECTORS)

struct checked_volume {
    uint64_t claim,writes,checks;
    bool failed;
    unsigned count;
    /* One slot per physical sector. 1 = verified, 2 = changed since the
     * last journal checkpoint. Never allocate during a FAT transaction. */
    uint8_t state[CHECKED_SECTORS];
    uint8_t expected[CHECKED_SECTORS][512];
};

static struct checked_volume *checked_live(struct block_device *v) {
    struct checked_volume *c=v?v->private_data:NULL;
    if(!c || !c->claim || c->failed || !v->backing || v->backing->sync_view!=v ||
       !block_device_online(v))return NULL;
    return c;
}

static bool checked_failed(struct block_device *v,struct checked_volume *c) {
    c->failed=true;
    v->offline=true;
    block_forget(v);
    console_printf("usb-checked: %s verification failed, writes stopped\n",v->name);
    return false;
}

static bool checked_read(struct block_device *v,uint64_t at,void *data,uint64_t n) {
    struct checked_volume *c=checked_live(v);
    if(!c || !data || at>CHECKED_BYTES || n>CHECKED_BYTES-at)return false;
    return v->backing->read(v->backing,at,data,n) || checked_failed(v,c);
}

static bool checked_compare(struct block_device *v,struct checked_volume *c,unsigned sector) {
    uint8_t actual[512];
    if(!checked_read(v,(uint64_t)sector*512,actual,sizeof actual))return false;
    for(unsigned i=0;i<512;i++)
        if(actual[i]!=c->expected[sector][i])return checked_failed(v,c);
    return true;
}

static bool checked_write(struct block_device *v,uint64_t at,const void *data,uint64_t n) {
    struct checked_volume *c=checked_live(v);
    /* The cache submits full sectors. Never touch the boot sector or the
     * medium beyond the small filesystem, even for an invalid request. */
    if(!c || !data || !at || at%512 || at>=CHECKED_BYTES || n!=512)return false;
    unsigned sector=at/512;
    copy(c->expected[sector],data,512);
    if(!write_blocks(v->backing,at,data,512))return checked_failed(v,c);
    if(!checked_compare(v,c,sector))return false;
    if(!c->state[sector])c->count++;
    c->state[sector]=2;
    c->writes++;
    return true;
}

static bool checked_verify(struct block_device *v,bool all) {
    struct checked_volume *c=checked_live(v);
    if(!c)return false;
    for(unsigned i=1;i<CHECKED_SECTORS;i++) {
        if(c->state[i]<(all?1:2))continue;
        if(!checked_compare(v,c,i))return false;
        c->state[i]=1;
    }
    c->checks++;
    return true;
}

static bool checked_checkpoint(struct block_device *v) { return checked_verify(v,false); }
bool usb_storage_checked_verify(struct block_device *v) { return checked_verify(v,true); }

bool usb_storage_checked_open(struct block_device *d,struct block_device *v) {
    if(!d || !v || v->used || d->sync_view || d->backing || !usb_storage_is_device(d) ||
       !block_device_online(d) || d->write || d->flush ||
       d->block_size!=512 || d->block_count!=983040)return false;
    struct usb_storage *s=d->private_data;
    if(!s || s->block!=d || s->probe_only || s->failed || s->retiring || s->busy || !s->check_udisk_sync ||
       s->sync_method!=USB_SYNC_UNAVAILABLE)return false;
    /* The observed 1.44 MiB superfloppy repeats its size in both BPB
     * fields. Leave other layouts read-only even on this same firmware. */
    uint8_t boot[512]={0};
    static const uint8_t layout[]={0,2,1,1,0,2,224,0,64,11,240,9,0};
    if(!read_blocks(d,0,boot,sizeof boot) || le32(boot+32)!=CHECKED_SECTORS ||
       boot[510]!=0x55 || boot[511]!=0xaa)return false;
    for(unsigned i=0;i<sizeof layout;i++)if(boot[11+i]!=layout[i])return false;
    struct checked_volume *c=kmalloc(sizeof *c);
    if(!c)return false;
    c->writes=c->checks=c->count=0;c->failed=false;
    for(unsigned i=0;i<CHECKED_SECTORS;i++)c->state[i]=0;
    *v=(struct block_device){.used=true,.name=d->name,.block_count=CHECKED_SECTORS,
        .block_size=512,.read=checked_read,.write=checked_write,.flush=checked_checkpoint,
        .backing=d,.private_data=c};
    c->claim=block_claim_raw(d,v);
    if(!c->claim) { *v=(struct block_device){0};kfree(c);return false; }
    d->sync_view=v;
    block_forget(d);
    return true;
}

/* Called under the storage owner after the child mount has gone away.
 * Removal may already have taken the parent offline. Do no I/O here. */
bool usb_storage_checked_close(struct block_device *v) {
    if(!v || !v->backing || v->backing->sync_view!=v)return false;
    struct checked_volume *c=v->private_data;
    if(!c || !block_claim_release(c->claim))return false;
    block_forget(v);
    v->backing->sync_view=NULL;
    console_printf("usb-checked: sectors=%u writes=%u checkpoints=%u failed=%u\n",
        (uint64_t)c->count,c->writes,c->checks,(uint64_t)c->failed);
    *v=(struct block_device){0};
    kfree(c);
    return true;
}
