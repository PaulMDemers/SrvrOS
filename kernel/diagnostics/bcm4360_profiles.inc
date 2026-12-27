/* The controller owns this store. Only sealed bytes cross the workspace
 * boundary. No key or raw SSID goes through the desktop snapshot ABI. */
#include <srvros/wpa2_keywrap.h>
/* Keep every existing Air7,1 session-only build free of profile I/O
 * and wrapping keys, including the daily and diagnostic kernels. */
#if (defined(SRVROS_AIR62_WIFI) && !defined(SRVROS_AIR62_SAVED)) || (defined(SRVROS_AIR71_WIFI_HOME) && !defined(SRVROS_AIR71_SAVED))
static const bool session_only=true;
#else
static const bool session_only=false;
#endif
enum { PROFILE_SLOTS=8 };
struct saved_peer {
    uint8_t size,channel,ssid[32],pmk[32];
};
struct saved_list {
    uint8_t magic[7],count;
    struct saved_peer peer[PROFILE_SLOTS];
};
enum { PROFILE_BYTES=sizeof(struct saved_list)+8 };
_Static_assert(sizeof(struct saved_list)==536,"profile v1 layout");
static const uint8_t profile_magic[7]={'S','R','V','W','I','F',1};
static struct {
    struct saved_list list,next;
    struct saved_peer candidate;
    uint8_t sealed[PROFILE_BYTES],output[PROFILE_BYTES];
    unsigned group_replies,pairwise_requests,lease_losses;
    unsigned saved,offline,rescans,autojoin,losses,commits,forgets;
    bool loaded,present,error,remember,automatic,paused,lost,refreshing,parked;
    uint64_t retry_at;
    unsigned delay;
} profiles;

#ifdef SRVROS_BCM4360_MODEL
static const uint8_t bcm_home_wrap[16]={0x5a,0xaa,0x23};
static int profile_disk_read(uint8_t *out);
static bool profile_disk_write(void);
#else
#include <srvros/exfat.h>
#include <srvros/vfs.h>
#include <srvros/workspace.h>
#include <srvros/scheduler.h>
extern const uint8_t bcm_home_wrap[16];
#ifdef SRVROS_PRO112_WIFI
static const char profile_path[]="/work/srvros-work/pro112-networks-v1.bin";
static const char profile_temp[]="/work/srvros-work/pro112-networks-v1.tmp";
#elif defined(SRVROS_AIR62_SAVED)
static const char profile_path[]="/work/srvros-work/air62-networks-v1.bin";
static const char profile_temp[]="/work/srvros-work/air62-networks-v1.tmp";
#else
static const char profile_path[]="/work/srvros-work/air-networks-v1.bin";
static const char profile_temp[]="/work/srvros-work/air-networks-v1.tmp";
#endif

static int profile_read_locked(uint8_t *out) {
    const struct vfs_node *node=vfs_lookup(profile_path);
    if(!node)return 0;
    const uint8_t *data=NULL;
    uint64_t size=0;
    if(node->type!=VFS_NODE_FILE || node->size!=PROFILE_BYTES ||
       !vfs_read_all(node,&data,&size))return -1;
    if(size==PROFILE_BYTES)for(unsigned i=0;i<PROFILE_BYTES;i++)out[i]=data[i];
    vfs_release_data(node,data);
    return size==PROFILE_BYTES?1:-1;
}
static int profile_disk_read(uint8_t *out) {
    if(!workspace_active() || !scheduler_io_begin())return -1;
    int rc=profile_read_locked(out);
    scheduler_io_end();
    return rc;
}
static bool profile_disk_write(void) {
    /* Check the previous sealed contents under the same workspace lock.
     * A damaged, foreign or concurrently replaced store is never overwritten. */
    uint8_t prior[PROFILE_BYTES];
    if(!workspace_active() || !scheduler_io_begin())return false;
    bool ok=profile_read_locked(prior)==(int)profiles.present &&
        (!profiles.present || bytes_equal(prior,profiles.sealed,PROFILE_BYTES)) &&
        !vfs_lookup(profile_temp);
    if(ok && exfat_write_file_mode(profile_temp,profiles.output,PROFILE_BYTES,0600)) {
        bool published=false;
        ok=profiles.present?exfat_replace_file(profile_temp,profile_path,&published):
            exfat_rename(profile_temp,profile_path);
        if(!ok && !published)exfat_delete_file(profile_temp);
        if(ok)ok=profile_read_locked(prior)==1 && bytes_equal(prior,profiles.output,PROFILE_BYTES);
    } else ok=false;
    erase_private(prior,sizeof prior);
    scheduler_io_end();
    return ok && workspace_flush_committed();
}
#endif

static bool profile_equal(const struct saved_peer *p,const uint8_t *ssid,unsigned size) {
    return size && size==p->size && bytes_equal(p->ssid,ssid,size);
}
static bool profile_valid(const struct saved_list *list) {
    if(!bytes_equal(list->magic,profile_magic,sizeof profile_magic) || list->count>PROFILE_SLOTS)return false;
    for(unsigned i=0;i<list->count;i++) {
        const struct saved_peer *p=&list->peer[i];
        if(!p->size || p->size>32 || !sta_primary_spec(p->channel))return false;
        for(unsigned j=0;j<i;j++)if(profile_equal(&list->peer[j],p->ssid,p->size))return false;
    }
    return true;
}
static void profile_load(void) {
    if(session_only)return;
    profiles.loaded=false;
    erase_private(&profiles.list,sizeof profiles.list);
    erase_private(profiles.sealed,sizeof profiles.sealed);
    int exists=profile_disk_read(profiles.sealed);
    profiles.present=exists==1;
    if(!exists) {
        for(unsigned i=0;i<sizeof profile_magic;i++)profiles.list.magic[i]=profile_magic[i];
        profiles.loaded=true;
    } else if(exists==1 && wpa2_key_unwrap(bcm_home_wrap,profiles.sealed,PROFILE_BYTES,
                  (uint8_t *)&profiles.list,sizeof profiles.list)==sizeof profiles.list &&
              profile_valid(&profiles.list))profiles.loaded=true;
    else {
        erase_private(&profiles.list,sizeof profiles.list);
        profiles.error=true;
    }
}
static const struct saved_peer *profile_find(unsigned index) {
    if(index>=personal.count)return NULL;
    const struct wifi_observation *row=&personal.row[index];
    for(unsigned i=0;i<profiles.list.count;i++)
        if(profile_equal(&profiles.list.peer[i],row->ssid,row->size))return &profiles.list.peer[i];
    return NULL;
}
static bool profile_commit(const struct saved_peer *target,bool forget) {
    if(session_only)return false;
    struct saved_list *next=&profiles.next;
    if(!profiles.loaded || !target || !target->size || target->size>32)return false;
    erase_private(next,sizeof *next);
    for(unsigned i=0;i<sizeof profile_magic;i++)next->magic[i]=profile_magic[i];
    if(!forget)next->peer[next->count++]=*target;
    for(unsigned i=0;i<profiles.list.count;i++) {
        const struct saved_peer *p=&profiles.list.peer[i];
        if(profile_equal(p,target->ssid,target->size))continue;
        if(next->count==PROFILE_SLOTS)goto failed;
        next->peer[next->count++]=*p;
    }
    if((forget && next->count>=profiles.list.count) || !profile_valid(next) ||
       wpa2_key_wrap(bcm_home_wrap,(const uint8_t *)next,sizeof *next,
                     profiles.output,PROFILE_BYTES)!=PROFILE_BYTES || !profile_disk_write())goto failed;
    profiles.list=*next;
    for(unsigned i=0;i<PROFILE_BYTES;i++)profiles.sealed[i]=profiles.output[i];
    profiles.present=true;
    profiles.error=false;
    if(forget)profiles.forgets++;else profiles.commits++;
    erase_private(next,sizeof *next);
    erase_private(profiles.output,sizeof profiles.output);
    return true;
failed:
    profiles.error=true;
    erase_private(next,sizeof *next);
    erase_private(profiles.output,sizeof profiles.output);
    return false;
}

/* Reserve space for every saved entry, even when it is out of range.
 * Never substitute the escaped label for the original SSID bytes. */
static void profile_rows(void) {
    profiles.saved=profiles.offline=0;
    for(unsigned n=0;n<profiles.list.count;n++) {
        const struct saved_peer *p=&profiles.list.peer[n];
        unsigned i=0;
        while(i<personal.count && !profile_equal(p,personal.row[i].ssid,personal.row[i].size))i++;
        if(i==personal.count) {
            if(i<SRV_WIFI_ROWS)personal.count++;
            else {
                /* A visible saved peer may be later in preference order. */
                while(i && profile_find(i-1))i--;
                if(!i)continue;
                --i;
            }
            personal.row[i]=(struct wifi_observation){.size=p->size,.channel=p->channel,
                .observations=1,.privacy=true,.rsn=true};
            for(unsigned j=0;j<p->size;j++)personal.row[i].ssid[j]=p->ssid[j];
            erase_private(&personal.ap[i],sizeof personal.ap[i]);
            profiles.offline|=1u<<i;
        }
        profiles.saved|=1u<<i;
#if defined(SRVROS_AIR71_SAVED) || defined(SRVROS_AIR62_SAVED) || defined(SRVROS_PRO112_WIFI)
        /* Discovery keeps separate rows for channel 161 and the other
         * band. The saved network identity covers both advertisements. */
        for(unsigned j=i+1;j<personal.count;j++)
            if(profile_equal(p,personal.row[j].ssid,personal.row[j].size))profiles.saved|=1u<<j;
#endif
    }
}
