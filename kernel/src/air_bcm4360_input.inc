/* Only the isolated Air WPA2 owner can consume this local trial input.
 * No password or plaintext key is stored on the workspace. */
#include <srvros/wpa2_keywrap.h>
extern const unsigned char bcm_trial_wrap[32];
enum bcm_input { BCM_BAD_INPUT, BCM_MANUAL, BCM_AUTOMATIC };

static bool bcm_release_id(const char *cmd, char id[17]) {
    const char prefix[]="srvros.desktop-release=";
    bool found=false;
    while(cmd && *cmd) {
        if(*cmd==' ') { cmd++;continue; }
        unsigned i=0;
        while(prefix[i] && cmd[i]==prefix[i])i++;
        if(!prefix[i]) {
            if(found)return false;
            cmd+=i;
            for(i=0;i<16;i++) {
                char c=*cmd++;
                if(!((c>='0' && c<='9') || (c>='a' && c<='f')))return false;
                id[i]=c;
            }
            if(*cmd && *cmd!=' ')return false;
            found=true;
            id[16]=0;
        }
        while(*cmd && *cmd!=' ')cmd++;
    }
    return found;
}

static enum bcm_input bcm_consume_locked(const char *path,const char id[17],uint8_t key[32]) {
    const struct vfs_node *node=vfs_lookup(path);
    if(!node)return BCM_MANUAL;
    const uint8_t *data=NULL;
    uint64_t size=0;
    if(node->type!=VFS_NODE_FILE || node->size!=72 || !vfs_read_all(node,&data,&size))return BCM_BAD_INPUT;
    uint8_t plain[64]={0};
    bool ok=size==72 && wpa2_key_unwrap(bcm_trial_wrap+16,data,size,plain,sizeof plain)==sizeof plain;
    vfs_release_data(node,data);
    for(unsigned i=0;i<16;i++)if(plain[16+i]!=(uint8_t)id[i])ok=false;
    /* Never delete a foreign or malformed file. No radio activity until
     * this exact authenticated input has been removed and flushed. */
    if(ok)ok=exfat_delete_file(path) && !vfs_lookup(path);
    if(ok)for(unsigned i=0;i<32;i++)key[i]=plain[32+i];
    bcm_forget(plain,sizeof plain);
    return ok?BCM_AUTOMATIC:BCM_BAD_INPUT;
}

static enum bcm_input bcm_auto_input(const char *cmd,uint8_t pmk[32],uint8_t nonce[32]) {
    bcm_forget(pmk,32);bcm_forget(nonce,32);
    static const char prefix[]="/work/srvros-work/air-wifi-";
    static const char suffix[]=".bin";
    char id[17],path[sizeof prefix-1+16+sizeof suffix];
    if(!workspace_active() || !bcm_release_id(cmd,id))return BCM_BAD_INPUT;
    unsigned n=0;
    for(unsigned i=0;prefix[i];i++)path[n++]=prefix[i];
    for(unsigned i=0;i<16;i++)path[n++]=id[i];
    for(unsigned i=0;i<sizeof suffix;i++)path[n++]=suffix[i];
    enum bcm_input result=BCM_BAD_INPUT;
#ifndef SRVROS_BCM_INPUT_HOST
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
#endif
    if(scheduler_io_begin()) {
        result=bcm_consume_locked(path,id,pmk);
        scheduler_io_end();
    }
#ifndef SRVROS_BCM_INPUT_HOST
    if(flags&512)__asm__ volatile("sti":::"memory");
#endif
    if(result==BCM_AUTOMATIC && (!workspace_flush_committed() || !wpa2_nonce_generate(nonce))) {
        bcm_forget(pmk,32);bcm_forget(nonce,32);
        return BCM_BAD_INPUT;
    }
    return result;
}
