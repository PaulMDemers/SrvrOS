/* Private, single-use FAT12 view for the three-file diagnostic only.
 * Never grant the parent disk a write or flush callback. When this UDisk
 * rejects SYNCHRONIZE CACHE, a checkpoint means observed contents only,
 * not power-loss durability. No retry on error or readback mismatch. */
#define CHECKED_SECTORS 2880u
#define CHECKED_BYTES (512u*CHECKED_SECTORS)
static struct {
    struct block_device view;
    uint64_t claim;
    bool failed,active;
    unsigned count,writes,checks;
    uint16_t slots[CHECKED_SECTORS];
    uint8_t expected[64][512];
} checked;

static bool checked_live(struct block_device *v) {
    return v==&checked.view && checked.active && !checked.failed && checked.claim &&
        block_device_online(v);
}

static bool checked_read(struct block_device *v,uint64_t at,void *data,uint64_t n) {
    if(!checked_live(v) || at>CHECKED_BYTES || n>CHECKED_BYTES-at)return false;
    if(v->backing->read(v->backing,at,data,n))return true;
    checked.failed=true;
    return false;
}

static bool checked_compare(struct block_device *v,unsigned sector) {
    uint8_t actual[512];
    unsigned slot=checked.slots[sector];
    if(!slot || !checked_read(v,(uint64_t)sector*512,actual,sizeof actual))return false;
    for(unsigned i=0;i<512;i++)if(actual[i]!=checked.expected[slot-1][i]) {
        checked.failed=true;
        return false;
    }
    return true;
}

static bool checked_write(struct block_device *v,uint64_t at,const void *data,uint64_t n) {
    if(!checked_live(v) || !data || !at || at%512 || at>=CHECKED_BYTES || n!=512)return false;
    unsigned sector=at/512;
    if(!checked.slots[sector]) {
        if(checked.count==sizeof checked.expected/sizeof checked.expected[0]) {
            checked.failed=true;
            return false;
        }
        checked.slots[sector]=++checked.count;
    }
    copy(checked.expected[checked.slots[sector]-1],data,512);
    if(!write_blocks(v->backing,at,data,512) || !checked_compare(v,sector)) {
        checked.failed=true;
        return false;
    }
    checked.writes++;
    return true;
}

static bool checked_checkpoint(struct block_device *v) {
    if(!checked_live(v))return false;
    struct block_device *d=v->backing;
    if(d->flush && !d->flush(d)) {checked.failed=true;return false;}
    for(unsigned i=1;i<CHECKED_SECTORS;i++)
        if(checked.slots[i] && !checked_compare(v,i))return false;
    checked.checks++;
    return true;
}

bool usb_trial_no_sync(struct block_device *d) {
    if(!d || !usb_storage_is_device(d) || !block_device_online(d) || block_parent(d)!=d ||
       d->write || d->flush || d->block_size!=512 || d->block_count!=983040)return false;
    struct usb_storage *s=d->private_data;
    return s && s->block==d && !s->failed && !s->retiring && s->check_udisk_sync &&
        s->sync_method==USB_SYNC_UNAVAILABLE;
}

/* Called only after all three serials, geometries and file names match.
 * The physical lease delegates the first 1440 KiB to one FAT mount. */
struct block_device *usb_trial_open(struct block_device *d) {
    if(checked.view.used || !d || !block_device_online(d) || block_parent(d)!=d ||
       !usb_storage_is_device(d) || d->block_size!=512 || d->block_count!=983040 ||
       (!usb_trial_no_sync(d) && !(d->write==write_blocks && d->flush==flush)))return NULL;
    checked.view=(struct block_device){.used=true,.name="trial12",.block_count=CHECKED_SECTORS,
        .block_size=512,.read=checked_read,.write=checked_write,.flush=checked_checkpoint,.backing=d};
    checked.claim=block_claim_raw(d,&checked.view);
    if(!checked.claim)return NULL;
    checked.active=true;
    block_forget(d);
    return &checked.view;
}

bool usb_trial_close(struct block_device *v) {
    if(v!=&checked.view || !checked.active)return false;
    checked.active=false;
    block_forget(v);
    if(!block_claim_release(checked.claim))return false;
    checked.claim=0;
    console_printf("usb-checked: sectors=%u writes=%u checkpoints=%u failed=%u\n",
        (uint64_t)checked.count,(uint64_t)checked.writes,(uint64_t)checked.checks,(uint64_t)checked.failed);
    return !checked.failed && checked.writes && checked.checks;
}
