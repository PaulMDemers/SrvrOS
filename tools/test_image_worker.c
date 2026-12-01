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
    assert(load(home,&q,&pixels,&r)==DESK_IMAGE_OK && r.wallpaper==DESK_WALLPAPER_CUSTOM_FIRST && r.file.inode);
    image_decode_free(pixels);
    q.operation=DESK_IMAGE_REMOVE_WALLPAPER;q.wallpaper=r.wallpaper;q.file=r.file;
    strcpy(q.path,home);
    q.wallpaper=1;assert(change_wallpaper(&q)==DESK_IMAGE_INVALID);
    q.wallpaper=r.wallpaper;q.file.size++;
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
int main(void) {
    const char *paths[]={"tools/fixtures/images/pattern.png","tools/fixtures/images/pattern.jpg","tools/fixtures/images/pattern.bmp","tools/fixtures/images/large.png"};
    struct desk_image_response response;
    for(unsigned i=0;i<4;i++) {
        uint32_t *p=NULL;assert(!load_fixture(paths[i],DESK_IMAGE_DECODE,&p,&response));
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
    puts("image-worker: PASS image decoding, thumbnail generation, checked custom copy removal and stale selection rejection");
}
