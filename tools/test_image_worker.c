#define main image_worker_main
#include "../userspace/imageworker/imageworker.c"
#undef main
#include <assert.h>
static unsigned reads;
long srv_read(int fd,void *data,size_t size) {
    if(++reads%4==0) return SRV_ERR_INTR;
    if(size>71) size=71;
    return read(fd,data,size);
}
long srv_write(int fd,const void *data,size_t size) { return fd==2?(long)size:write(fd,data,size); }
static unsigned load_fixture(const char *path,enum desk_image_operation operation,uint32_t **pixels,
                             struct desk_image_response *response) {
    struct desk_image_request request={.operation=operation};
    assert(strlen(path)<sizeof(request.path));
    strcpy(request.path,path);
    *response=(struct desk_image_response){0};
    return load(DESK_RAM_HOME,&request,pixels,response);
}
static void remove_fixture(void) {
    char home[]="/tmp/srvros-gallery-XXXXXX";assert(mkdtemp(home));
    struct desk_image_request q={.operation=DESK_IMAGE_IMPORT_WALLPAPER};
    strcpy(q.path,"tools/fixtures/images/pattern.png");
    struct desk_image_response r={0};uint32_t *pixels=NULL;
    struct stat source;assert(!stat(q.path,&source));
    q.file.device=source.st_dev+1;q.file.inode=source.st_ino;
    assert(load(home,&q,&pixels,&r)==DESK_IMAGE_IO && !pixels);
    q.file.device=source.st_dev;
    assert(load(home,&q,&pixels,&r)==DESK_IMAGE_OK && r.wallpaper==DESK_WALLPAPER_CUSTOM_FIRST && r.file.inode);
    image_decode_free(pixels);
    q.operation=DESK_IMAGE_REMOVE_WALLPAPER;q.wallpaper=r.wallpaper;q.file=r.file;
    strcpy(q.path,home);
    q.wallpaper=1;assert(change_wallpaper(&q)==DESK_IMAGE_INVALID);
    q.wallpaper=r.wallpaper;q.file.device++;
    assert(change_wallpaper(&q)==DESK_IMAGE_WALLPAPER_CHANGED);
    q.file=r.file;q.file.size++;
    assert(change_wallpaper(&q)==DESK_IMAGE_WALLPAPER_CHANGED);
    q.file=r.file;q.operation=DESK_IMAGE_CHECK_WALLPAPER;
    assert(change_wallpaper(&q)==DESK_IMAGE_OK);
    q.operation=DESK_IMAGE_REMOVE_WALLPAPER;
    assert(change_wallpaper(&q)==DESK_IMAGE_OK);
    assert(change_wallpaper(&q)==DESK_IMAGE_NOT_FOUND);
    char folder[DESK_IMAGE_PATH],lock[DESK_IMAGE_PATH];
    snprintf(folder,sizeof(folder),"%s/%s",home,DESK_WALLPAPER_FOLDER);
    snprintf(lock,sizeof(lock),"%s/%s/.import.lock",home,DESK_WALLPAPER_FOLDER);
    assert(!unlink(lock) && !rmdir(folder) && !rmdir(home));
}
static void daylight_fixture(void) {
    const int64_t minute_us=60000000;
    struct desk_daylight_mix night=desk_daylight_at(2,minute_us,-15);
    struct desk_daylight_mix dawn=desk_daylight_at(2,375*minute_us,0);
    struct desk_daylight_mix dusk=desk_daylight_at(2,1095*minute_us,0);
    assert(night.style==2 && !night.first && !night.second && !night.weight);
    assert(dawn.first==1 && dawn.second==2 && dawn.weight==32);
    assert(dusk.first==6 && dusk.second==7 && dusk.weight==32);
    struct desk_daylight_mix early=desk_daylight_at(2,379*minute_us,0);
    assert(!memcmp(&early,&dawn,sizeof(dawn)) && !desk_daylight_at(2,-1,0).style);
    assert(!desk_daylight_at(4,0,0).style);
    uint32_t black=0xff000000,white=0xffffffff,middle;
    daylight_blend(&middle,&black,&white,1,DESK_DAYLIGHT_WEIGHT/2);
    assert(middle==0xffbcbcbc);
    daylight_blend(&middle,&white,&white,1,DESK_DAYLIGHT_WEIGHT/9);
    assert(middle==white);

    struct daylight_cache cache={.style=2};
    struct desk_image_response response;
    for(unsigned i=0;i<2;i++) {
        const char *name=i?"assets/wallpapers/daylight/2-2.png":"assets/wallpapers/daylight/2-1.png";
        cache.entries[i].frame=i+1;
        assert(load_fixture(name,DESK_IMAGE_DECODE,&cache.entries[i].pixels,&response)==DESK_IMAGE_OK);
        assert(response.width==DESK_DAYLIGHT_WIDTH && response.height==DESK_DAYLIGHT_HEIGHT);
    }
    uint32_t *blend=NULL;int mapped=0;
    assert(daylight_render(&cache,&dawn,&blend,&response,&mapped)==DESK_IMAGE_OK && mapped && blend);
    assert(response.width==DESK_DAYLIGHT_WIDTH && response.height==DESK_DAYLIGHT_HEIGHT);
    assert(blend[0]!=cache.entries[0].pixels[0] && blend[0]!=cache.entries[1].pixels[0]);
    assert(!munmap(blend,(size_t)response.width*response.height*sizeof(*blend)));
    daylight_purge(&cache,NULL);
    assert(!cache.entries[0].pixels && !cache.entries[1].pixels);
}
int main(void) {
    const char *paths[]={"tools/fixtures/images/pattern.png","tools/fixtures/images/pattern.jpg","tools/fixtures/images/pattern.bmp","tools/fixtures/images/large.png"};
    struct desk_image_response response;
    for(unsigned i=0;i<4;i++) {
        uint32_t *p=NULL;assert(!load_fixture(paths[i],DESK_IMAGE_DECODE,&p,&response));
        struct stat decoded;assert(!stat(paths[i],&decoded));
        assert(response.file.device==decoded.st_dev && response.file.inode==decoded.st_ino);
        assert(p && response.width==(i==3?1600u:19u) && response.height==(i==3?1000u:13u));image_decode_free(p);
    }
    uint32_t *p=NULL;
    assert(!load_fixture(paths[3],DESK_IMAGE_THUMBNAIL,&p,&response));
    assert(p && response.width==160 && response.height==100);image_decode_free(p);p=NULL;
    assert(load_fixture("tools/fixtures/images/absent",DESK_IMAGE_DECODE,&p,&response)==DESK_IMAGE_NOT_FOUND);
    assert(load_fixture("tools/fixtures/images",DESK_IMAGE_DECODE,&p,&response)==DESK_IMAGE_FORMAT);
    char path[]="/tmp/srvros-image-worker-XXXXXX";int fd=mkstemp(path);assert(fd>=0);assert(!ftruncate(fd,SRV_IMAGE_MAX_FILE+1u));close(fd);
    assert(load_fixture(path,DESK_IMAGE_DECODE,&p,&response)==DESK_IMAGE_LIMIT);unlink(path);
    assert(!p && !response.width && !response.height && reads>100);
    remove_fixture();
    daylight_fixture();
    puts("image-worker: PASS decode, thumbnails, removal, Daylight schedule, cached frames and linear-light blending");
}
