/* Ubuntu reference only. No GEM aperture mappings, raw disk or display writes.
 * An anonymous direct-I/O file supplies a full-page challenge. Only the GPU
 * copies it into the output, which storage reads before CPU comparison. */
static uint32_t io_user_page(int fd, void *ptr)
{
    struct drm_i915_gem_userptr page = {.user_ptr=(uintptr_t)ptr, .user_size=PRIVATE_PAGE_BYTES};
    call(fd, DRM_IOCTL_I915_GEM_USERPTR, &page, "register private RAM");
    return page.handle;
}

static void private_io(int fd, int card, uint32_t crtc, uint32_t ctx, uint64_t seed)
{
    enum { P=PRIVATE_PAGE_BYTES, SRC=0x4000000, DST=SRC+P, MARK=DST+P, CMD=MARK+P };
    int file=open("build/tests",O_TMPFILE|O_DIRECT|O_RDWR|O_CLOEXEC,0600);
    if (file<0) { perror("anonymous direct-I/O file"); exit(EXIT_FAILURE); }
    struct stat st;
    require(!fstat(file,&st) && S_ISREG(st.st_mode) && !st.st_nlink,"Expected anonymous regular file");
    unsigned char *pages=mmap(NULL,5*P,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
    require(pages!=MAP_FAILED,"Private RAM unavailable");
    unsigned char *out=pages+2*P, *challenge=pages+3*P, *check=pages+4*P;
    memset(pages,0,5*P);
    uint32_t sources[]={io_user_page(fd,pages),io_user_page(fd,pages+P)};
    uint32_t output=io_user_page(fd,out);
    unsigned char previous[P]={0};
    uint64_t before=frame(card,crtc);
    for (unsigned round=0;round<3;++round) {
        unsigned char *input=pages+(round%2)*P;
        uint64_t nonce=seed^round;
        require(getrandom(challenge,P,0)==P && memcmp(challenge,input,P) &&
                memcmp(challenge,pages+P-(round%2)*P,P),"Missing fresh challenge");
        for (unsigned i=0;i<P;++i) {
            input[i]=challenge[i]^0xff;
            out[i]=challenge[i]^0x55;
            check[i]=challenge[i]^0xaa;
        }
        require(pwrite(file,challenge,P,0)==P && !fdatasync(file) &&
                pread(file,input,P,0)==P,"Direct input failed");
        uint32_t batch[P/4*5+BCS_FLUSH_DWORDS+2]={0};
        unsigned n=0;
        for (unsigned off=0;off<P;off+=4) {
            batch[n++]=(0x2eu<<23)|3u; /* MI_COPY_MEM_MEM, private PPGTT */
            batch[n++]=DST+off; batch[n++]=0;
            batch[n++]=SRC+off; batch[n++]=0;
        }
        require(intel_bdw_ppgtt_barrier(BDW_BARRIER_RCS,MARK+RESULT_MARKER_OFFSET,nonce,batch+n),
                "Cannot encode render flush");
        batch[n+BCS_FLUSH_DWORDS]=MI_BATCH_BUFFER_END;
        struct drm_i915_gem_create cmd={.size=sizeof(batch)};
        call(fd,DRM_IOCTL_I915_GEM_CREATE,&cmd,"private copy batch");
        struct drm_i915_gem_pwrite upload={.handle=cmd.handle,.size=sizeof(batch),.data_ptr=(uintptr_t)batch};
        call(fd,DRM_IOCTL_I915_GEM_PWRITE,&upload,"upload private copy batch");
        uint32_t marker=create_page(fd);
        const uint64_t *view=map_result(fd,marker);
        struct drm_i915_gem_exec_object2 obj[]={
            {.handle=sources[round%2],.offset=SRC,.flags=EXEC_OBJECT_PINNED},
            {.handle=output,.offset=DST,.flags=EXEC_OBJECT_PINNED|EXEC_OBJECT_WRITE},
            {.handle=marker,.offset=MARK,.flags=EXEC_OBJECT_PINNED|EXEC_OBJECT_WRITE},
            {.handle=cmd.handle,.offset=CMD,.flags=EXEC_OBJECT_PINNED},
        };
        struct drm_i915_gem_execbuffer2 exec={.buffers_ptr=(uintptr_t)obj,.buffer_count=4,
            .batch_len=sizeof(batch),.flags=I915_EXEC_RENDER|I915_EXEC_FENCE_OUT,.rsvd1=ctx};
        call(fd,DRM_IOCTL_I915_GEM_EXECBUFFER2_WR,&exec,"submit private copy and flush");
        struct pollfd fence={.fd=(int)(exec.rsvd2>>32),.events=POLLIN};
        require(poll(&fence,1,3000)==1 && fence_status(fence.fd)==1 &&
                __atomic_load_n(view+RESULT_MARKER_OFFSET/8,__ATOMIC_ACQUIRE)==nonce &&
                obj[0].offset==SRC && obj[1].offset==DST && obj[2].offset==MARK && obj[3].offset==CMD,
                "Render completion or mapping mismatch");
        close(fence.fd);
        require(pwrite(file,out,P,P)==P && !fdatasync(file) && pread(file,check,P,P)==P &&
                !memcmp(challenge,check,P) && !memcmp(challenge,input,P) && !memcmp(challenge,out,P),
                "Private storage/GPU round trip mismatch");
        require(!memcmp(previous,pages+P-(round%2)*P,P),"Inactive private page changed");
        memcpy(previous,challenge,P);
        require(active_edp(card)==crtc,"eDP changed during copy");
        printf("private-io ctx=%u page=%c nonce=%llx bytes=%u fence=1 verified=1\n",
               ctx,'A'+round%2,(unsigned long long)nonce,P);
    }
    close(file);
    uint64_t limit=monotonic_us()+100000, after=frame(card,crtc);
    while (after==before && monotonic_us()<limit) after=frame(card,crtc);
    require(after>before && active_edp(card)==crtc,"eDP sequence stalled");
    printf("private-io PASS dev=%u:%u crtc=%u frames=%llu..%llu bar_completion=0 global_l3=0\n",
           major(st.st_dev),minor(st.st_dev),crtc,(unsigned long long)before,(unsigned long long)after);
}
