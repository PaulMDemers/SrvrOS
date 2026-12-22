/* Ubuntu only. CPU writes to a fresh offscreen i915 object. No GPU jobs,
 * display ioctls, register access, imported objects or aperture mapping. */
#include <drm/i915_drm.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define CHECK(op) do { if ((op) < 0) { perror(#op); exit(1); } } while (0)
enum { W=2560, H=1600, N=W*H, RUNS=64, STEP=65536 };
static uint32_t source[N], scratch[STEP/4];
static volatile uint32_t *dest;
static unsigned char noise[2][16*1024*1024];
static atomic_uint progress, stop;

static void *pressure(void *arg) {
    (void)arg;
    for (unsigned i=0; !atomic_load(&stop); ++i) {
        unsigned offset = i*STEP % sizeof noise[0];
        memcpy(noise[1]+offset, noise[0]+offset, STEP);
        __asm__ volatile("" ::: "memory");
        atomic_fetch_add(&progress,1);
    }
    return NULL;
}

static uint64_t now(void) {
    struct timespec t;
    CHECK(clock_gettime(CLOCK_MONOTONIC_RAW,&t));
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

/* Same 64 KiB staging limit and volatile RGB stores as the direct blit. */
static void rect(int x,int y,int w,int h) {
    int chunk=STEP/4/w;
    for (int i=0; i<h; i+=chunk) {
        int rows=h-i<chunk?h-i:chunk;
        for (int j=0; j<rows; ++j)
            memcpy(scratch+j*w, source+(y+i+j)*W+x, w*4);
        for (int j=0; j<rows; ++j)
            for (int k=0; k<w; ++k)
                dest[(y+i+j)*W+x+k]=scratch[j*w+k];
    }
}

static void burst(int kind) {
    if (kind==2) {
        for (int y=0; y<H; y+=104) rect(0,y,W,H-y<104?H-y:104);
    } else {
        for (int y=320; y<1088; y+=96) {
            if (kind==0) {
                rect(256,y,1024,96);
                rect(288,y,1024,96);
            } else rect(256,y,1056,96);
        }
    }
    __asm__ volatile("mfence" ::: "memory");
}

int main(void) {
    int fd=open("/dev/dri/renderD128",O_RDWR|O_CLOEXEC);
    CHECK(fd);
    char name[16]={0};
    struct drm_version driver={.name=name,.name_len=sizeof name-1};
    CHECK(ioctl(fd,DRM_IOCTL_VERSION,&driver));
    if (strcmp(name,"i915")) return 2;
    int id=0;
    struct drm_i915_getparam param={.param=I915_PARAM_CHIPSET_ID,.value=&id};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GETPARAM,&param));
    if (id!=0x162b) return 2;
    struct drm_i915_gem_create obj={.size=N*4};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_CREATE,&obj));
    struct drm_i915_gem_mmap_offset view={.handle=obj.handle,.flags=I915_MMAP_OFFSET_WC};
    CHECK(ioctl(fd,DRM_IOCTL_I915_GEM_MMAP_OFFSET,&view));
    dest=mmap(NULL,N*4,PROT_READ|PROT_WRITE,MAP_SHARED,fd,view.offset);
    if (dest==MAP_FAILED) { perror("WC"); return 3; }
    memset(noise,0x5a,sizeof noise);
    for (int i=0; i<N; ++i) source[i]=i*2654435761u+1;
    uint64_t times[2][RUNS][3];
    unsigned counts[2][RUNS][3];
    for (int loaded=0; loaded<2; ++loaded) {
        pthread_t worker;
        if (loaded) {
            if (pthread_create(&worker,NULL,pressure,NULL)) return 4;
            while (atomic_load(&progress)<256) sched_yield();
        }
        for (int i=-1; i<RUNS; ++i) {
            for (int j=0; j<3; ++j) {
                int kind=(i+1+j)%3;
                if (i<0) memset((void *)dest,0,N*4);
                unsigned before=atomic_load(&progress);
                uint64_t start=now();
                burst(kind);
                uint64_t elapsed=now()-start;
                if (i<0) {
                    for (int p=0; p<N; ++p) {
                        int inside=p/W>=320 && p/W<1088 && p%W>=256 && p%W<1312;
                        if (dest[p] != (inside || kind==2 ? source[p] : 0)) return 5;
                    }
                } else {
                    times[loaded][i][kind]=elapsed;
                    counts[loaded][i][kind]=atomic_load(&progress)-before;
                }
            }
        }
        if (loaded) {
            atomic_store(&stop,1);
            if (pthread_join(worker,NULL)) return 6;
        }
    }
    CHECK(munmap((void *)dest,N*4));
    struct drm_gem_close close_obj={.handle=obj.handle};
    CHECK(ioctl(fd,DRM_IOCTL_GEM_CLOSE,&close_obj));
    CHECK(close(fd));
    for (int l=0; l<2; ++l)
        for (int i=0; i<RUNS; ++i)
            for (int k=0; k<3; ++k)
                printf("%d %d %d %llu %u\n",l,i,k,(unsigned long long)times[l][i][k],counts[l][i][k]);
}
