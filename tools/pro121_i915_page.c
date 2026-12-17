/* Ubuntu comparison only. One private PPGTT source VA, two distinct
 * objects, fixed destination and batch. No modeset or global GTT access. */
#include <drm/i915_drm.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#define CALL(x) do { if((x)<0){perror(#x);exit(1);} } while(0)
#define REQUIRE(x) do { if(!(x)){fprintf(stderr,"failed: %s\n",#x);exit(2);} } while(0)
static int card,fd;
static unsigned connector;
struct panel {unsigned encoder,crtc;struct drm_mode_modeinfo mode;uint64_t seq;};
static struct panel panel(void) {
    struct drm_mode_get_connector c={.connector_id=connector};
    CALL(ioctl(card,DRM_IOCTL_MODE_GETCONNECTOR,&c));
    REQUIRE(c.connection==1 && c.encoder_id && c.connector_type==DRM_MODE_CONNECTOR_eDP);
    struct drm_mode_get_encoder e={.encoder_id=c.encoder_id};
    CALL(ioctl(card,DRM_IOCTL_MODE_GETENCODER,&e));
    struct drm_mode_crtc m={.crtc_id=e.crtc_id};
    CALL(ioctl(card,DRM_IOCTL_MODE_GETCRTC,&m));
    REQUIRE(m.mode_valid && m.mode.hdisplay==2560 && m.mode.vdisplay==1600);
    struct drm_crtc_get_sequence s={.crtc_id=e.crtc_id};
    CALL(ioctl(card,DRM_IOCTL_CRTC_GET_SEQUENCE,&s));
    REQUIRE(s.active);
    return (struct panel){c.encoder_id,e.crtc_id,m.mode,s.sequence};
}
static int param(int key) {
    int v=0;
    struct drm_i915_getparam p={.param=key,.value=&v};
    CALL(ioctl(fd,DRM_IOCTL_I915_GETPARAM,&p));
    return v;
}
static void put(unsigned handle,void *data) {
    struct drm_i915_gem_pwrite w={.handle=handle,.size=4096,.data_ptr=(uintptr_t)data};
    CALL(ioctl(fd,DRM_IOCTL_I915_GEM_PWRITE,&w));
}
static void verify(unsigned handle,const void *data) {
    uint32_t buf[1024];
    struct drm_i915_gem_pread r={.handle=handle,.size=4096,.data_ptr=(uintptr_t)buf};
    CALL(ioctl(fd,DRM_IOCTL_I915_GEM_PREAD,&r));
    REQUIRE(!memcmp(buf,data,sizeof(buf)));
}
/* Measure this fresh render client alone, while the context is live. */
static unsigned long long copy_ns(void) {
    char path[64],line[256],unit[16];
    snprintf(path,sizeof(path),"/proc/self/fdinfo/%d",fd);
    FILE *info=fopen(path,"r");
    REQUIRE(info);
    unsigned matches=0;
    unsigned long long value=0;
    while(fgets(line,sizeof(line),info)) {
        if(sscanf(line,"drm-engine-copy: %llu %15s",&value,unit)==2) {
            REQUIRE(!strcmp(unit,"ns"));
            matches++;
        }
    }
    REQUIRE(!ferror(info) && matches==1);
    CALL(fclose(info));
    return value;
}
static struct panel open_panel(void) {
    FILE *f=fopen("/sys/class/drm/card1-eDP-1/connector_id","r");
    REQUIRE(f && fscanf(f,"%u",&connector)==1);
    fclose(f);
    CALL(card=open("/dev/dri/card1",O_RDONLY|O_CLOEXEC));
    return panel();
}
static unsigned long long run(int measure) {
    CALL(fd=open("/dev/dri/renderD128",O_RDWR|O_CLOEXEC));
    char name[16]={0};
    struct drm_version driver={.name=name,.name_len=15};
    CALL(ioctl(fd,DRM_IOCTL_VERSION,&driver));
    REQUIRE(!strcmp(name,"i915") && param(I915_PARAM_CHIPSET_ID)==0x162b &&
            param(I915_PARAM_HAS_ALIASING_PPGTT)>=2 && param(I915_PARAM_HAS_EXEC_SOFTPIN)==1);
    struct panel initial={0};
    if(!measure)initial=open_panel();
    unsigned long long before=measure?copy_ns():0;
    if(measure)REQUIRE(before==0);
    struct drm_i915_gem_context_create ctx={0};
    CALL(ioctl(fd,DRM_IOCTL_I915_GEM_CONTEXT_CREATE,&ctx));
    REQUIRE(ctx.ctx_id);
    unsigned h[4];
    enum { SRC=0x4000000,DST=0x5000000,BATCH=0x6000000 };
    /* Gen8 XY_SRC_COPY_BLT, linear 64 x 64 bytes, SRCCOPY. */
    uint32_t batch[1024]={(2u<<29)|(0x53u<<22)|8,(0xcc<<16)|64,0,
        (64<<16)|64,DST,0,0,64,SRC,0,0x0a<<23,0};
    uint32_t data[2][1024],blank[1024]={0};
    for(unsigned i=0;i<1024;i++) {
        data[0][i]=0x12345678u+0x9e3779b1u*i;
        data[1][i]=~data[0][i];
    }
    for(int i=0;i<4;i++) {
        struct drm_i915_gem_create obj={.size=4096};
        CALL(ioctl(fd,DRM_IOCTL_I915_GEM_CREATE,&obj));
        REQUIRE(obj.size==4096);
        h[i]=obj.handle;
    }
    put(h[0],data[0]);put(h[1],data[1]);put(h[3],batch);
    uint64_t last=initial.seq;
    unsigned copies=3;
    for(unsigned i=0;i<copies;i++) {
        put(h[2],blank);
        struct drm_i915_gem_exec_object2 objects[]={
            {.handle=h[i%2],.offset=SRC,.flags=EXEC_OBJECT_PINNED},
            {.handle=h[2],.offset=DST,.flags=EXEC_OBJECT_PINNED|EXEC_OBJECT_WRITE},
            {.handle=h[3],.offset=BATCH,.flags=EXEC_OBJECT_PINNED}};
        struct drm_i915_gem_execbuffer2 eb={.buffers_ptr=(uintptr_t)objects,.buffer_count=3,
            .batch_len=48,.flags=I915_EXEC_BLT|I915_EXEC_NO_RELOC,.rsvd1=ctx.ctx_id};
        CALL(ioctl(fd,DRM_IOCTL_I915_GEM_EXECBUFFER2,&eb));
        struct drm_i915_gem_wait wait={.bo_handle=h[2],.timeout_ns=1000000000};
        CALL(ioctl(fd,DRM_IOCTL_I915_GEM_WAIT,&wait));
        REQUIRE(objects[0].offset==SRC && objects[1].offset==DST && objects[2].offset==BATCH);
        verify(h[2],data[i%2]);verify(h[0],data[0]);verify(h[1],data[1]);verify(h[3],batch);
        if(measure) {
            /* Space alternating submissions within a fixed workload. */
            if(i+1<copies)CALL(usleep(2000));
            continue;
        }
        usleep(50000);
        struct panel p=panel();
        REQUIRE(p.encoder==initial.encoder && p.crtc==initial.crtc &&
                !memcmp(&p.mode,&initial.mode,sizeof(p.mode)) && p.seq>last);
        printf("i915 PPGTT source=%c verified=4096 eDP=2560x1600 frames=%llu\n",
               'A'+i%2,(unsigned long long)(p.seq-last));
        last=p.seq;
    }
    /* A read just after destroy can transiently lose the counter.
     * Sample before teardown, with a bounded wait and no resubmission. */
    unsigned long long after=0;
    if(measure) {
        for(unsigned poll=0;poll<20;poll++) {
            CALL(usleep(5000));
            after=copy_ns();
            if(after>before)break;
        }
    }
    struct drm_i915_gem_context_destroy destroy={.ctx_id=ctx.ctx_id};
    CALL(ioctl(fd,DRM_IOCTL_I915_GEM_CONTEXT_DESTROY,&destroy));
    CALL(close(fd));
    if(!measure)CALL(close(card));
    return after;
}
int main(int argc,char **argv) {
    int series=argc==2 && !strcmp(argv[1],"--measure-series");
    int measure=series || (argc==2 && !strcmp(argv[1],"--measure-copy"));
    REQUIRE(argc==1 || (measure && getuid()!=0 && geteuid()!=0));
    /* Always use a distinct render client for the fixed warm-up. */
    unsigned long long warm=series?run(1):0;
    unsigned long long readings[5]={0},after=0;
    /* Run every group even if the first client reports activity. */
    for(unsigned i=0;i<(series?5u:1u);i++) {
        readings[i]=run(measure);
        after+=readings[i];
    }
    if(measure) {
        if(!after) {
            fprintf(stderr,"Copies verified and closed, no measured copy time (warm-up %llu ns)\n",warm);
            return 2;
        }
        printf("{\"copies\":%u,\"bytes_each\":4096,\"verified\":true,\"closed\":true,"
               "\"before_ns\":0,\"after_ns\":%llu",series?15u:3u,after);
        if(series) {
            printf(",\"warmup_copies\":3,\"warmup_ns\":%llu,\"clients_ns\":[",warm);
            for(unsigned i=0;i<5;i++)printf("%s%llu",i?",":"",readings[i]);
            putchar(']');
        }
        puts("}");
    }
}
