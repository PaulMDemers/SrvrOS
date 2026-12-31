/* The real backend, bypassing the process token wrapper tested separately. */
static void check_range(const char *path,const char *alias,const uint8_t *data,unsigned size) {
    const struct fs_stream_ops *ops=fs_stream_for(path);
    assert(ops && ops->open_read);
    assert(!ops->create || ops->create("/vol/absent",0644,0,0)<0);
    int64_t handle=ops->open_read(path);
    assert(handle>0 && ops->busy(alias,false) && ops->busy("/vol",true));
    assert(ops->open_read(alias)<0 && !fs_unmount("/vol"));
    struct srv_file_stream_stat st;
    assert(!ops->stat(handle,&st) && st.size==size);
    assert(st.device>1 && st.device==vfs_node_device(vfs_lookup(path)));
    uint8_t buf[4500];
    assert(ops->pread(handle,buf,sizeof buf,4093)==sizeof buf);
    assert(!memcmp(buf,data+4093,sizeof buf));
    assert(ops->pread(handle,buf,sizeof buf,511)==sizeof buf);
    assert(!memcmp(buf,data+511,sizeof buf));
    assert(ops->pread(handle,buf,sizeof buf,size-17)==17);
    assert(!memcmp(buf,data+size-17,17));
    assert(!ops->pread(handle,buf,sizeof buf,size));
    assert(ops->pread(handle,buf,SRV_FILE_STREAM_CHUNK+1,0)<0);
    assert(!ops->sync(handle) && !ops->close(handle));
    assert(ops->pread(handle,buf,1,0)<0 && !ops->busy(path,false));
}
