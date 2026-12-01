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
long srv_write(int fd,const void *data,size_t size) { assert(fd==2);(void)data;return size; }
static unsigned load_fixture(const char *path,enum desk_image_operation operation,uint32_t **pixels,
                             struct desk_image_response *response) {
    struct desk_image_request request={.operation=operation};
    assert(strlen(path)<sizeof(request.path));
    strcpy(request.path,path);
    *response=(struct desk_image_response){0};
    return load(DESK_RAM_HOME,&request,pixels,response);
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
    puts("image-worker: PASS mapped source reads, short reads/EINTR, all formats, large image, thumbnail, absent/directory/oversized input and ownership cleanup");
}
