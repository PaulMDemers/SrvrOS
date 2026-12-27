/* Developer USB only. Called after workspace unmount, under the storage
 * owner. No device name, arbitrary image path or destination offset is
 * accepted from the monitor. Never write the recovery ESP or workspace. */
#include <srvros/developer_slots.h>
#define DEV_BASIC {0xa2,0xa0,0xd0,0xeb,0xe5,0xb9,0x33,0x44,0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7}

static bool developer_layout(struct block_device *d,struct block_device *work) {
    struct block_gpt_expected expected[5]={
        {{0},0,0},
        {DEV_BASIC,DEV_START(1),DEV_START(2)-1},
        {DEV_BASIC,DEV_START(2),DEV_CONTROL-1},
        {DEV_TYPE,DEV_CONTROL,DEV_WORK-1},
        {DEV_BASIC,DEV_WORK,d->block_count-2049}
    };
    expected[0]=install_esp;
    return work->backing==d && work->backing_offset==DEV_WORK*512u &&
        work->block_size==512 && work->block_count==d->block_count-DEV_WORK-2048 &&
        read_blocks(d,0,install_primary,sizeof install_primary) &&
        read_blocks(d,block_device_size(d)-sizeof install_backup,install_backup,sizeof install_backup) &&
        block_gpt_verify_pair512(install_primary,install_backup,d->block_count,expected,5);
}

static bool developer_copy(struct block_device *d,unsigned slot) {
    const struct fs_stream_ops *ops=fs_stream_for(install_path);
    int64_t file=ops && ops->open_read && ops->stat && ops->pread && ops->close ?
        ops->open_read(install_path) : -1;
    if (file<=0) {
        console_write("developer: build /build/sdk/system/srvros.img first\n");
        return false;
    }
    struct srv_file_stream_stat st;
    bool ok=!ops->stat(file,&st) && st.size==INSTALL_BYTES &&
        ops->pread(file,install_primary,sizeof install_primary,0)==sizeof install_primary &&
        ops->pread(file,install_backup,sizeof install_backup,st.size-sizeof install_backup)==sizeof install_backup &&
        block_gpt_verify_pair512(install_primary,install_backup,INSTALL_SECTORS,&install_esp,1);
    uint32_t start=DEV_START(slot);
    for (unsigned pass=0;ok && pass<2;pass++) {
        console_printf("developer: %s inactive slot=%u\n",pass?"verifying":"writing",(uint64_t)slot);
        for (unsigned off=0;off<DEV_LENGTH*512u;off+=sizeof install_source) {
            uint64_t dest=start*512u+off;
            unsigned n=sizeof install_source;
            if (!block_device_online(d) || ops->pread(file,install_source,n,DEV_START(0)*512u+off)!=n) {
                ok=false;break;
            }
            /* Only the hidden-sector field in the two FAT boot sectors changes. */
            if (!off) for (unsigned copy=0;copy<2;copy++) {
                uint8_t *b=install_source+copy*6*512;
                if (b[510]!=0x55 || b[511]!=0xaa || b[14]!=32 || b[15] || b[16]!=2 ||
                    b[28] || b[29]!=8 || b[30] || b[31] || b[50]!=6 || b[51]) ok=false;
                for (unsigned i=0;i<4;i++) b[28+i]=(uint8_t)(start>>(8*i));
            }
            if (!ok || (!pass && !write_blocks(d,dest,install_source,n)) ||
                (pass && !read_blocks(d,dest,install_read,n))) {ok=false;break;}
            if (pass) for (unsigned i=0;i<n;i++)
                if (install_read[i]!=install_source[i]) {ok=false;break;}
            if (!ok) break;
        }
        if (ok && !pass) ok=flush(d);
    }
    return ops->close(file)==0 && ok;
}

static bool developer_publish(struct block_device *d,uint32_t serial,unsigned running,bool commit) {
    struct dev_record state[2],check;
    uint64_t off=DEV_CONTROL*512u;
    if (!read_blocks(d,off,state,sizeof state) || !dev_valid(state,serial) ||
        !dev_valid(state+1,serial) || state->generation==UINT32_MAX ||
        state[1].generation>state->generation) return false;
    if (commit) {
        if (!running || running!=state->trial || !dev_consumed(state,state+1)) return false;
        state->confirmed=running;
        state->trial=0;
    } else {
        if (running!=state->confirmed || (state->trial && !dev_consumed(state,state+1))) return false;
        state->trial=running==1 ? 2 : 1;
        if (!developer_copy(d,state->trial)) return false;
    }
    state->generation++;
    state->crc=dev_crc(state);
    /* The receipt stays on the previous generation. A torn publication
     * fails the checksum and leaves the immutable recovery path available. */
    return write_blocks(d,off,state,512) && flush(d) && read_blocks(d,off,&check,512) &&
        dev_consumed(state,&check);
}

bool usb_storage_deploy(struct block_device *work,uint32_t serial,unsigned running,bool commit) {
    struct block_device *d=block_parent(work);
    if (!work || !d || running>2 || d->read!=read_blocks || d->write || d->backing ||
        d->block_size!=512 || d->block_count<=DEV_WORK+2048u || d->block_count>UINT32_MAX ||
        !d->private_data || !((struct usb_storage *)d->private_data)->removable ||
        !block_device_online(work)) return false;
    uint64_t claim=block_claim_raw(d,NULL);
    if (!claim) return false;
    bool ok=developer_layout(d,work) && developer_publish(d,serial,running,commit);
    block_forget(d);
    return block_claim_release(claim) && ok;
}
