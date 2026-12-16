/* Feed only the synthetic record and expected PMK from test_air_bcm4360_key.py. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SRVROS_BCM_INPUT_HOST
#define RELEASE "0123456789abcdef"
#define CMD "test srvros.desktop-release=" RELEASE " end"
#define FILEPATH "/work/srvros-work/air-wifi-" RELEASE ".bin"

const unsigned char bcm_trial_wrap[32] = {[16]=1};
enum { VFS_NODE_FILE=1 };
static struct vfs_node { int type; uint64_t size; } file={VFS_NODE_FILE,72};
static uint8_t record[72],pmk[32],nonce[32];
static bool active=true,busy,locked,present=true,remove_ok=true,flush_ok=true,nonce_ok=true;
static unsigned deletes,flushes,nonces;
static bool workspace_active(void) { return active; }
static bool scheduler_io_begin(void) { assert(!locked); return locked=!busy; }
static void scheduler_io_end(void) { assert(locked); locked=false; }
static const struct vfs_node *vfs_lookup(const char *path) {
    assert(locked && !strcmp(path,FILEPATH));
    return present?&file:NULL;
}
static bool vfs_read_all(const struct vfs_node *node,const uint8_t **out,uint64_t *size) {
    assert(locked && node==&file);
    *out=record; *size=sizeof record; return true;
}
static void vfs_release_data(const struct vfs_node *node,const uint8_t *data) {
    assert(locked && node==&file && data==record);
}
static bool exfat_delete_file(const char *path) {
    assert(locked && present && !strcmp(path,FILEPATH));
    deletes++;
    if(remove_ok)present=false;
    return remove_ok;
}
static bool workspace_flush_committed(void) {
    assert(!locked && !present); flushes++; return flush_ok;
}
static bool wpa2_nonce_generate(uint8_t out[32]) {
    assert(!locked && flush_ok && flushes && !present);
    memset(out,++nonces,32); return nonce_ok;
}
static void bcm_forget(void *p,size_t n) { memset(p,0,n); }
#include "../kernel/src/air_bcm4360_input.inc"

static void reject(const char *cmd,enum bcm_input expected) {
    uint8_t zero[32]={0};
    memset(pmk,1,32); memset(nonce,1,32);
    assert(bcm_auto_input(cmd,pmk,nonce)==expected);
    assert(!locked && !memcmp(pmk,zero,32) && !memcmp(nonce,zero,32));
}

int main(void) {
    uint8_t want[32];
    assert(fread(record,1,sizeof record,stdin)==sizeof record);
    reject(CMD,BCM_BAD_INPUT); /* Valid wrap for a different release. */
    assert(fread(record,1,sizeof record,stdin)==sizeof record);
    assert(fread(want,1,sizeof want,stdin)==sizeof want && getchar()==EOF);
    reject(NULL,BCM_BAD_INPUT);
    reject("srvros.desktop-release=0",BCM_BAD_INPUT);
    reject(CMD " " CMD,BCM_BAD_INPUT);
    reject("srvros.desktop-release=" RELEASE "0",BCM_BAD_INPUT);
    active=false; reject(CMD,BCM_BAD_INPUT); active=true;
    busy=true; reject(CMD,BCM_BAD_INPUT); busy=false;
    file.size--; reject(CMD,BCM_BAD_INPUT); file.size++;
    record[0]^=1; reject(CMD,BCM_BAD_INPUT); record[0]^=1;
    assert(!deletes && !flushes && !nonces);
    remove_ok=false; reject(CMD,BCM_BAD_INPUT);
    assert(deletes==1 && present && !flushes && !nonces);
    remove_ok=true; flush_ok=false; reject(CMD,BCM_BAD_INPUT);
    assert(!present && flushes==1 && !nonces);
    present=true; flush_ok=true; nonce_ok=false; reject(CMD,BCM_BAD_INPUT);
    present=true; nonce_ok=true;
    assert(bcm_auto_input(CMD,pmk,nonce)==BCM_AUTOMATIC);
    assert(!locked && !present && deletes==4 && flushes==3 && nonces==2);
    assert(!memcmp(pmk,want,32) && nonce[0]==2);
    reject(CMD,BCM_MANUAL);
    assert(deletes==4 && flushes==3 && nonces==2);
    puts("PASS Air automatic input, release binding, removal, flush and nonce checks");
}
