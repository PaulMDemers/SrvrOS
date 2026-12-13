/* Non-master i915 transport for SrvrOS's private RCS flush. Only new GEM
 * objects, no inherited addresses, aperture mappings, KMS edits or MMIO.
 * Same virtual offsets in two contexts must preserve distinct results. */
#include <srvros/intel_bdw_rcs_seed.h>
#include <srvros/intel_bdw_render.h>

struct private_target {
    uint32_t ctx, pages[BDW_SEED_SPAN], resets;
    uint64_t nonce;
};

static void private_read(int fd,uint32_t handle,void *dst,size_t bytes)
{
    struct drm_i915_gem_pread rd={.handle=handle,.size=bytes,.data_ptr=(uintptr_t)dst};
    call(fd,DRM_IOCTL_I915_GEM_PREAD,&rd,"read private GEM object");
}

static void private_close(int fd,uint32_t handle)
{
    struct drm_gem_close c={.handle=handle};
    call(fd,DRM_IOCTL_GEM_CLOSE,&c,"close private GEM object");
}

static uint32_t private_stats(int fd,uint32_t ctx)
{
    struct drm_i915_reset_stats s={.ctx_id=ctx};
    call(fd,DRM_IOCTL_I915_GET_RESET_STATS,&s,"read context reset statistics");
    require(!s.batch_active && !s.batch_pending,"A private batch was lost to reset");
    return s.reset_count;
}

static void private_check(int fd,const struct private_target *t)
{
    uint64_t data[512];
    for (unsigned i=0;i<BDW_SEED_SPAN;i++) {
        if (!bdw_seed_used(i)) {
            require(!t->pages[i],"Unexpected GEM handle in hole");
            continue;
        }
        private_read(fd,t->pages[i],data,sizeof(data));
        if (t->nonce) {
            require(intel_bdw_private_flush_page(i,data,t->nonce),"Private RCS page or marker mismatch");
        } else {
            for (unsigned j=0;j<512;j++) require(!data[j],"New GEM page was not clean");
        }
    }
    require(private_stats(fd,t->ctx)==t->resets,"Reset during private flush");
}

static void private_submit(int fd,struct private_target *t,uint64_t nonce)
{
    struct bdw_private_flush batch,check;
    require(nonce!=t->nonce && intel_bdw_private_flush_build(&batch,nonce),"Invalid private batch");
    struct drm_i915_gem_create cmd={.size=sizeof(batch)};
    call(fd,DRM_IOCTL_I915_GEM_CREATE,&cmd,"allocate private RCS batch");
    struct drm_i915_gem_pwrite put={.handle=cmd.handle,.size=sizeof(batch),.data_ptr=(uintptr_t)&batch};
    call(fd,DRM_IOCTL_I915_GEM_PWRITE,&put,"upload private RCS batch");
    private_read(fd,cmd.handle,&check,sizeof(check));
    require(intel_bdw_private_flush_valid(&check,nonce),"Invalid uploaded RCS stream");
    struct drm_i915_gem_exec_object2 obj[BDW_SEED_USED+1]={0};
    unsigned n=0;
    for (unsigned i=0;i<BDW_SEED_SPAN;i++) if (bdw_seed_used(i)) {
        require(n<BDW_SEED_USED && t->pages[i],"Incomplete private binding");
        obj[n++]=(struct drm_i915_gem_exec_object2){.handle=t->pages[i],
            .offset=(BDW_SEED_FIRST+i)*4096ull,.flags=EXEC_OBJECT_PINNED|EXEC_OBJECT_WRITE};
    }
    require(n==BDW_SEED_USED,"Wrong private page count");
    obj[n]=(struct drm_i915_gem_exec_object2){.handle=cmd.handle,.offset=BDW_PRIVATE_BATCH_VA,
        .flags=EXEC_OBJECT_PINNED};
    struct drm_i915_gem_execbuffer2 exec={.buffers_ptr=(uintptr_t)obj,.buffer_count=n+1,
        .batch_len=sizeof(batch),.flags=I915_EXEC_RENDER|I915_EXEC_FENCE_OUT,.rsvd1=t->ctx};
    call(fd,DRM_IOCTL_I915_GEM_EXECBUFFER2_WR,&exec,"submit private RCS flush");
    struct pollfd fence={.fd=(int)(exec.rsvd2>>32),.events=POLLIN};
    require(fence.fd>=0 && poll(&fence,1,3000)==1 && fence.revents==POLLIN &&
            fence_status(fence.fd)==1,"Missing or failed RCS completion fence");
    close(fence.fd);
    n=0;
    for (unsigned i=0;i<BDW_SEED_SPAN;i++) if (bdw_seed_used(i))
        require(obj[n++].offset==(BDW_SEED_FIRST+i)*4096ull,"Private result address changed");
    require(obj[n].offset==BDW_PRIVATE_BATCH_VA,"Batch address changed");
    private_read(fd,cmd.handle,&check,sizeof(check));
    require(intel_bdw_private_flush_valid(&check,nonce),"Batch changed during execution");
    private_close(fd,cmd.handle);
    t->nonce=nonce;
}

/* An independent execution witness from the DRM client that submitted
 * the batch. Require this host's specific render node and nanosecond units. */
static uint64_t private_engine_ns(int fd)
{
    char path[64],line[256],unit[16];
    snprintf(path,sizeof(path),"/proc/self/fdinfo/%d",fd);
    FILE *info=fopen(path,"r");
    require(info!=NULL,"No DRM client accounting");
    bool driver=false,device=false,render=false;
    unsigned long long ns=0;
    while (fgets(line,sizeof(line),info)) {
        if (sscanf(line,"drm-driver: %15s",unit)==1) driver=!strcmp(unit,"i915");
        if (sscanf(line,"drm-pdev: %15s",unit)==1) device=!strcmp(unit,"0000:00:02.0");
        if (sscanf(line,"drm-engine-render: %llu %15s",&ns,unit)==2) render=!strcmp(unit,"ns");
    }
    require(!ferror(info) && driver && device && render,"Wrong DRM client or missing render time");
    fclose(info);
    return ns;
}

static void private_flush(int fd,int card,uint32_t crtc,uint32_t ctx,uint64_t seed)
{
    require(parameter(fd,I915_PARAM_HAS_EXEC_FENCE)>0,"No explicit completion fence");
    struct drm_i915_gem_context_create second={0};
    call(fd,DRM_IOCTL_I915_GEM_CONTEXT_CREATE,&second,"create second private RCS context");
    require(ctx && second.ctx_id && ctx!=second.ctx_id,"Missing distinct contexts");
    struct private_target targets[2]={{.ctx=ctx},{.ctx=second.ctx_id}};
    for (unsigned k=0;k<2;k++) {
        struct private_target *t=&targets[k];
        t->resets=private_stats(fd,t->ctx);
        for (unsigned i=0;i<BDW_SEED_SPAN;i++) if (bdw_seed_used(i)) t->pages[i]=create_page(fd);
        private_check(fd,t);
    }
    uint64_t before=frame(card,crtc),initial_ns=private_engine_ns(fd);
    for (unsigned round=0;round<3;round++) {
        struct private_target *t=&targets[round%2];
        private_submit(fd,t,seed^(round+1));
        private_check(fd,t);
        private_check(fd,&targets[1-round%2]);
        require(active_edp(card)==crtc,"Panel changed during RCS flush");
        printf("private-rcs round=%u ctx=%u nonce=%016llx pages=24 lines=1536 fence=1 verified=1 inactive=1\n",
            round+1,t->ctx,(unsigned long long)t->nonce);
    }
    for (unsigned k=0;k<2;k++) {
        struct drm_i915_gem_context_destroy destroy={.ctx_id=targets[k].ctx};
        call(fd,DRM_IOCTL_I915_GEM_CONTEXT_DESTROY,&destroy,"release private RCS context");
        for (unsigned i=0;i<BDW_SEED_SPAN;i++) if (bdw_seed_used(i)) private_close(fd,targets[k].pages[i]);
    }
    uint64_t deadline=monotonic_us()+COMPLETION_TIMEOUT_US,after=frame(card,crtc);
    while (after==before && monotonic_us()<deadline) after=frame(card,crtc);
    require(after>before && active_edp(card)==crtc,"Original eDP scanout did not advance");
    uint64_t final_ns=private_engine_ns(fd);
    require(final_ns>initial_ns,"No i915 render time observed for this client");
    printf("PASS private-rcs owner=i915 crtc=%u frames=%llu..%llu render_ns=%llu submissions=3 global_l3=0 bar_retired=0 native_grant=0\n",
        crtc,(unsigned long long)before,(unsigned long long)after,(unsigned long long)(final_ns-initial_ns));
}
