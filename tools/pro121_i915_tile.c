/* Opt-in Ubuntu render node test. Only a fresh private GEM object is written.
 * No display master, import, scanout, register access or command submission. */
#include <drm/i915_drm.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include "../kernel/src/drivers/pro121_tile.h"
#define CHECK(call) do { if((call)<0){perror(#call);return 1;} } while(0)
enum { pixels=2560*1600, bytes=4160*4096 };
static uint32_t pattern(unsigned i){return 0x9e3779b1u*i+0x51a8b7c3u;}
int main(void) {
    int fd=open("/dev/dri/renderD128",O_RDWR|O_CLOEXEC);
    CHECK(fd);
    char name[16]={0};
    struct drm_version driver={.name=name,.name_len=sizeof(name)-1};
    CHECK(ioctl(fd,DRM_IOCTL_VERSION,&driver));
    if(strcmp(name,"i915"))return 2;
    int id=0;
    struct drm_i915_getparam param={.param=I915_PARAM_CHIPSET_ID,.value=&id};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GETPARAM,&param));
    if(id!=0x162b)return 2;

    struct drm_i915_gem_create obj={.size=bytes};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_CREATE,&obj));
    if(obj.size!=bytes)return 3;
    struct drm_i915_gem_set_tiling tile={.handle=obj.handle,.tiling_mode=I915_TILING_X,.stride=10240};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_SET_TILING,&tile));
    if(tile.tiling_mode!=I915_TILING_X || tile.stride!=10240 || tile.swizzle_mode!=I915_BIT_6_SWIZZLE_NONE)return 4;
    struct drm_i915_gem_mmap_offset view={.handle=obj.handle,.flags=I915_MMAP_OFFSET_WB};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_MMAP_OFFSET,&view));
    struct drm_i915_gem_set_domain domain={.handle=obj.handle,.read_domains=I915_GEM_DOMAIN_CPU,.write_domain=I915_GEM_DOMAIN_CPU};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_SET_DOMAIN,&domain));
    uint32_t *raw=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,view.offset);
    if(raw==MAP_FAILED){perror("WB");return 5;}
    memset(raw,0xa5,bytes);
    for(unsigned y=0;y<1600;y++)for(unsigned x=0;x<2560;x++) {
        unsigned word=pro121_tile_word(x,y);
        if(word>=pixels)return 6;
        raw[word]=pattern(2560*y+x);
    }
    for(unsigned i=pixels;i<bytes/4;i++)if(raw[i]!=0xa5a5a5a5)return 7;
    CHECK(munmap(raw,bytes));
    view.flags=I915_MMAP_OFFSET_GTT;
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_MMAP_OFFSET,&view));
    domain.read_domains=I915_GEM_DOMAIN_GTT;
    domain.write_domain=0;
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_SET_DOMAIN,&domain));
    const volatile uint32_t *linear=mmap(NULL,bytes,PROT_READ,MAP_SHARED,fd,view.offset);
    if(linear==MAP_FAILED){perror("GTT");return 8;}
    for(unsigned i=0;i<pixels;i++)if(linear[i]!=pattern(i)) {
        fprintf(stderr,"mismatch at pixel %u\n",i);return 9;
    }
    CHECK(munmap((void *)linear,bytes));
    struct drm_gem_close drop={.handle=obj.handle};
    CHECK(ioctl(fd,DRM_IOCTL_GEM_CLOSE,&drop));
    CHECK(close(fd));
    puts("i915 162b private GEM PASS X stride=10240 swizzle=none pixels=4096000 guard_bytes=655360 closed=1");
}
