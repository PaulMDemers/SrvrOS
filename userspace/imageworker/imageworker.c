#include "decode.h"
#include "daylight_blend.h"
#include <srvros/desktop_wallpaper.h>
#include <srvros/desk_paths.h>
#include <srvros/sys.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <stdio.h>
#include <sys/mman.h>

static int transfer(int fd,void *data,size_t size,int writing) {
    unsigned char *p=data;
    while(size) {
        size_t chunk=size>16384?16384:size;
        long n=writing?srv_write(fd,p,chunk):srv_read(fd,p,chunk);
        if(n==SRV_ERR_INTR) continue;
        if(n<=0 || (size_t)n>chunk) return -1;
        p+=n;size-=n;
    }
    return 0;
}
static int open_gallery(const char *home,int create) {
    int root=open(home,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(root<0) return -1;
    int folder=-1;
    if(!create || !mkdirat(root,DESK_WALLPAPER_FOLDER,0700) || errno==EEXIST)
        folder=openat(root,DESK_WALLPAPER_FOLDER,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    int error=errno;close(root);errno=error;
    return folder;
}
static int lock_gallery(int folder) {
    int lock=openat(folder,".import.lock",O_RDWR|O_CREAT|O_NOFOLLOW,0600);
    if(lock<0) return -1;
    struct flock exclusive={.l_type=F_WRLCK,.l_whence=SEEK_SET};
    int locked;
    do { locked=fcntl(lock,F_SETLKW,&exclusive); } while(locked<0 && errno==EINTR);
    if(locked) { close(lock);return -1; }
    return lock;
}
static unsigned import_wallpaper(const char *home,void *data,size_t size,uint32_t *wallpaper,struct stat *stored) {
    int folder=open_gallery(home,1);
    if(folder<0) return DESK_IMAGE_IO;
    int lock=lock_gallery(folder);
    unsigned result=DESK_IMAGE_IO;
    if(lock>=0) {
        result=DESK_IMAGE_GALLERY_FULL;
        for(unsigned id=DESK_WALLPAPER_CUSTOM_FIRST;desk_wallpaper_is_custom(id);id++) {
            char name[DESK_WALLPAPER_FILENAME];struct stat st;
            desk_wallpaper_filename(name,id);
            if(!fstatat(folder,name,&st,AT_SYMLINK_NOFOLLOW)) continue;
            result=DESK_IMAGE_IO;
            if(errno!=ENOENT) break;
            const char *pending=".pending";
            if(unlinkat(folder,pending,0) && errno!=ENOENT) break;
            int fd=openat(folder,pending,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
            if(fd<0) break;
            int failed=transfer(fd,data,size,1) || fsync(fd);
            if(close(fd)) failed=1;
            if(!failed && !renameat(folder,pending,folder,name) &&
               !fstatat(folder,name,stored,AT_SYMLINK_NOFOLLOW)) {
                *wallpaper=id;
                result=DESK_IMAGE_OK;
            } else unlinkat(folder,pending,0);
            break;
        }
        close(lock);
    }
    close(folder);
    return result;
}

static unsigned change_wallpaper(const struct desk_image_request *q) {
    if(!srv_profile_home_valid(q->path) || !desk_wallpaper_is_custom(q->wallpaper) || !q->file.device || !q->file.inode ||
       !q->file.size || q->file.size>SRV_IMAGE_MAX_FILE) return DESK_IMAGE_INVALID;
    int folder=open_gallery(q->path,0);
    if(folder<0) return errno==ENOENT?DESK_IMAGE_NOT_FOUND:DESK_IMAGE_IO;
    int lock=lock_gallery(folder);
    unsigned result=DESK_IMAGE_IO;
    if(lock>=0) {
        struct stat st;
        char name[DESK_WALLPAPER_FILENAME];desk_wallpaper_filename(name,q->wallpaper);
        if(fstatat(folder,name,&st,AT_SYMLINK_NOFOLLOW)) result=errno==ENOENT?DESK_IMAGE_NOT_FOUND:DESK_IMAGE_IO;
        else if(!S_ISREG(st.st_mode) || st.st_dev!=q->file.device || st.st_ino!=q->file.inode || (uint64_t)st.st_size!=q->file.size ||
                (uint64_t)st.st_mtime!=q->file.modified) result=DESK_IMAGE_WALLPAPER_CHANGED;
        else if(q->operation==DESK_IMAGE_CHECK_WALLPAPER) result=DESK_IMAGE_OK;
        else if(!unlinkat(folder,name,0)) result=DESK_IMAGE_OK;
        close(lock);
    }
    close(folder);
    return result;
}

static void thumbnail(uint32_t *pixels,uint32_t *width,uint32_t *height) {
    unsigned longest=*width>*height?*width:*height;
    if(longest<=160) return;
    unsigned w=(*width*160+longest-1)/longest,h=(*height*160+longest-1)/longest;
    /* Sampling only moves pixels toward the front of the decode buffer. */
    for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x++)
        pixels[y*w+x]=pixels[(y*(*height)/h)*(*width)+x*(*width)/w];
    *width=w;*height=h;
}

static unsigned load(const char *home,const struct desk_image_request *request,uint32_t **pixels,
                     struct desk_image_response *response) {
    const char *path=request->path;
    struct stat st;
    if(stat(path,&st)) return errno==ENOENT?DESK_IMAGE_NOT_FOUND:DESK_IMAGE_IO;
    if(!S_ISREG(st.st_mode) || st.st_size<=0) return DESK_IMAGE_FORMAT;
    if((uint64_t)st.st_size>SRV_IMAGE_MAX_FILE) return DESK_IMAGE_LIMIT;
    if((request->file.device || request->file.inode) &&
       (st.st_dev!=request->file.device || st.st_ino!=request->file.inode)) return DESK_IMAGE_IO;
    struct stat original=st;
    int fd=open(path,O_RDONLY);if(fd<0) return DESK_IMAGE_IO;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || (uint64_t)st.st_size>SRV_IMAGE_MAX_FILE) {
        close(fd);return DESK_IMAGE_LIMIT;
    }
    if(st.st_dev!=original.st_dev || st.st_ino!=original.st_ino) { close(fd);return DESK_IMAGE_IO; }
    size_t size=(size_t)st.st_size;unsigned char *data=mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(data==MAP_FAILED) { close(fd);return DESK_IMAGE_MEMORY; }
    struct stat after;
    int failed=transfer(fd,data,size,0) || fstat(fd,&after) || after.st_dev!=st.st_dev ||
        after.st_ino!=st.st_ino || after.st_size!=st.st_size || after.st_mtime!=st.st_mtime;
    if(close(fd) || stat(path,&after) || after.st_dev!=st.st_dev || after.st_ino!=st.st_ino)failed=1;
    unsigned result=failed?DESK_IMAGE_IO:image_decode(data,size,pixels,&response->width,&response->height);
    if(result) {
        char message[256];int n=snprintf(message,sizeof(message),"imageworker: status=%u bytes=%zu reason=%s\n",result,size,failed?"read":image_decode_reason());
        if(n>0) srv_write(2,message,(size_t)n<sizeof(message)?(size_t)n:sizeof(message)-1);
    }
    if(!result && request->operation==DESK_IMAGE_IMPORT_WALLPAPER)
        result=import_wallpaper(home,data,size,&response->wallpaper,&st);
    munmap(data,size);
    if(!result && request->operation!=DESK_IMAGE_DECODE) {
        response->file=(struct desk_wallpaper_file){st.st_ino,st.st_size,st.st_mtime,st.st_dev};
        thumbnail(*pixels,&response->width,&response->height);
    }
    return result;
}
struct daylight_cache {
    unsigned style;
    struct { unsigned frame;uint32_t *pixels; } entries[2];
};
static void daylight_purge(struct daylight_cache *cache,const struct desk_daylight_mix *mix) {
    for(unsigned i=0;i<2;i++) {
        if(mix && cache->style==mix->style && (cache->entries[i].frame==mix->first || cache->entries[i].frame==mix->second)) continue;
        image_decode_free(cache->entries[i].pixels);cache->entries[i].pixels=NULL;
    }
    cache->style=mix?mix->style:0;
}
static unsigned daylight_get(struct daylight_cache *cache,unsigned frame,uint32_t **pixels) {
    unsigned slot=2;
    for(unsigned i=0;i<2;i++) {
        if(cache->entries[i].pixels && cache->entries[i].frame==frame) {
            *pixels=cache->entries[i].pixels;return DESK_IMAGE_OK;
        }
        if(!cache->entries[i].pixels) slot=i;
    }
    struct desk_image_request request={.operation=DESK_IMAGE_DECODE};
    if(slot==2 || desk_daylight_path(request.path,sizeof(request.path),cache->style,frame)) return DESK_IMAGE_INVALID;
    struct desk_image_response decoded={0};
    uint32_t *frame_pixels=NULL;
    unsigned status=load(NULL,&request,&frame_pixels,&decoded);
    if(!status && (decoded.width!=DESK_DAYLIGHT_WIDTH || decoded.height!=DESK_DAYLIGHT_HEIGHT)) status=DESK_IMAGE_FORMAT;
    if(status) { image_decode_free(frame_pixels);return status; }
    cache->entries[slot].frame=frame;cache->entries[slot].pixels=frame_pixels;
    *pixels=frame_pixels;return DESK_IMAGE_OK;
}
static unsigned daylight_render(struct daylight_cache *cache,const struct desk_daylight_mix *mix,
    uint32_t **pixels,struct desk_image_response *response,int *mapped) {
    if(!desk_daylight_mix_valid(mix)) return DESK_IMAGE_INVALID;
    daylight_purge(cache,mix);
    uint32_t *first,*second;
    unsigned status=daylight_get(cache,mix->first,&first);
    if(status) return status;
    if(!mix->weight) *pixels=first;
    else {
        status=daylight_get(cache,mix->second,&second);
        if(status) return status;
        size_t count=(size_t)DESK_DAYLIGHT_WIDTH*DESK_DAYLIGHT_HEIGHT;
        uint32_t *out=mmap(NULL,count*sizeof(*out),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        if(out==MAP_FAILED) return DESK_IMAGE_MEMORY;
        daylight_blend(out,first,second,count,mix->weight);
        *pixels=out;*mapped=1;
    }
    response->width=DESK_DAYLIGHT_WIDTH;response->height=DESK_DAYLIGHT_HEIGHT;
    return DESK_IMAGE_OK;
}
int main(int argc,char **argv) {
    const char *home=argc==2?argv[1]:DESK_RAM_HOME;
    if(argc>2 || !srv_profile_home_valid(home)) return 1;
    srv_signal_config(SIGPIPE,SRV_SIGNAL_IGNORE);
    struct daylight_cache daylight={0};
    for(;;) {
        struct desk_image_request q;
        if(transfer(0,&q,sizeof(q),0)) break;
        struct desk_image_response r={.magic=DESK_IMAGE_MAGIC,.id=q.id,.checksum=DESK_IMAGE_HASH_INITIAL};
        uint32_t *pixels=NULL;int mapped=0;
        if(q.magic!=DESK_IMAGE_MAGIC || !q.id || q.operation>DESK_IMAGE_DAYLIGHT ||
           q.path[0]!='/' || !memchr(q.path,0,sizeof(q.path))) r.status=DESK_IMAGE_INVALID;
        else if(q.operation==DESK_IMAGE_DAYLIGHT) r.status=daylight_render(&daylight,&q.daylight,&pixels,&r,&mapped);
        else {
            daylight_purge(&daylight,NULL);
            if(q.operation==DESK_IMAGE_CHECK_WALLPAPER || q.operation==DESK_IMAGE_REMOVE_WALLPAPER) r.status=change_wallpaper(&q);
            else r.status=load(home,&q,&pixels,&r);
        }
        if(!r.status && pixels) { r.length=r.width*r.height*4;r.checksum=desk_image_hash(r.checksum,pixels,r.length); }
        else r.width=r.height=r.wallpaper=0;
        int failed=transfer(1,&r,sizeof(r),1) || (r.length && transfer(1,pixels,r.length,1));
        if(mapped) munmap(pixels,r.length);
        else if(q.operation!=DESK_IMAGE_DAYLIGHT) image_decode_free(pixels);
        if(failed) break;
    }
    daylight_purge(&daylight,NULL);
    return 0;
}
