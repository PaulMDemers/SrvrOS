/* Use the real exFAT, VFS, AES key wrap and profile owner. The input is
 * read only. Every mutation goes into a private anonymous temporary file. */
#define main exfat_driver_main
#include "exfat_host_driver.c"
#undef main
#include <srvros/wifi_service.h>
#include "../kernel/diagnostics/bcm4360_sta.h"

static struct block_device media;
static struct {
    unsigned count;
    struct wifi_observation row[SRV_WIFI_ROWS];
    unsigned ap[SRV_WIFI_ROWS];
} personal;
const uint8_t bcm_home_wrap[16]={4,1,9,8,6,3};
bool workspace_active(void){return true;}
bool workspace_flush_committed(void){return flush(&media);}
static bool bytes_equal(const uint8_t *a,const uint8_t *b,unsigned n){return !memcmp(a,b,n);}
static void erase_private(void *data,size_t bytes){memset(data,0,bytes);}
#include "../kernel/diagnostics/bcm4360_profiles.inc"

static void remount(void) {
    assert(!io_depth && exfat_unmount("/work"));
    memset(&profiles,0,sizeof profiles);
    memset(&personal,0,sizeof personal);
    assert(exfat_mount_block_device("/work",&media));
    profile_load();
    assert(!io_depth);
}
int main(int argc,char **argv){
    assert(argc==2);
    FILE *src=fopen(argv[1],"rb"),*copy=tmpfile();
    assert(src && copy);
    unsigned char block[65536];
    size_t size;
    while((size=fread(block,1,sizeof block,src)))assert(fwrite(block,1,size,copy)==size);
    assert(feof(src) && !fclose(src) && !fflush(copy));
    fd=fileno(copy);
    media=(struct block_device){.used=true,.name="profiles",.block_size=512,
        .block_count=(uint64_t)ftell(copy)/512,.read=block_read,.write=block_write,.flush=flush};
    assert(exfat_mount_block_device("/work",&media));
    assert(exfat_create_directory("/work/srvros-work"));
    struct saved_peer a={.size=3,.channel=6,.ssid={'A',0,'B'}},b=a;
    b.ssid[2]='C';
    memset(a.pmk,0x71,sizeof a.pmk);
    memset(b.pmk,0xa5,sizeof b.pmk);
    profile_load();
    assert(profiles.loaded && !profiles.present && profile_commit(&a,false));
    remount();
    assert(profiles.loaded && profiles.list.count==1 && !memcmp(&profiles.list.peer[0],&a,sizeof a));
    assert(profile_commit(&b,false));
    remount();
    profile_rows();
    assert(profiles.list.count==2 && profiles.offline==3 && profile_find(0)==&profiles.list.peer[0]);
    assert(profile_commit(profile_find(1),true));
    remount();
    assert(profiles.list.count==1 && !memcmp(&profiles.list.peer[0],&b,sizeof b));
    assert(profile_commit(&b,true));
    remount();
    assert(profiles.loaded && !profiles.list.count && !vfs_lookup(profile_temp));
    const uint8_t foreign_data[]={0x13,0x44};
    assert(exfat_write_file(profile_path,foreign_data,sizeof foreign_data));
    assert(!profile_commit(&a,false));
    remount();
    assert(!profiles.loaded && profiles.error && !profile_commit(&b,false));
    equal(profile_path,foreign_data,sizeof foreign_data);
    assert(!io_depth && exfat_unmount("/work") && !fclose(copy));
    puts("PASS Air saved networks on disposable exFAT, remount, replace, forget and foreign file refusal");
}
