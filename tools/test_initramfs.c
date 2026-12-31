#include <assert.h>
#include <string.h>
#include <stdint.h>
#include <srvros/initramfs.h>
#include <stdio.h>
#include "../kernel/src/boot_image.h"
void console_write(const char *s) {(void)s;}
void console_printf(const char *s, ...) {(void)s;}
static unsigned calls;
static const uint8_t *map_prefix(const uint8_t *data,uint64_t stored) {
    assert(data[0]==42 && stored==512);
    ++calls;
    return data;
}
static void checksum(unsigned char *a) {
    memset(a+148,' ',8);
    unsigned sum=0;
    for(unsigned i=0;i<512;i++)sum+=a[i];
    snprintf((char *)a+148,7,"%06o",sum);
}
static void sparse(void) {
    unsigned char a[2048]={0};
    memcpy(a,"./srvros.exfat",14);
    a[156]='S';
    memcpy(a+257,"ustar  ",7);
    memcpy(a+124,"00000001000",11);
    memcpy(a+386,"00000000000",11);
    memcpy(a+398,a+124,12);
    memcpy(a+410,"02000000000",11);
    memcpy(a+422,"00000000000",11);
    memcpy(a+483,a+410,12);
    a[512]=42;
    memcpy(a+1024,"./init",6);
    checksum(a);
    initramfs_init_mapped(a,sizeof(a),map_prefix);
    const struct initramfs_file *file=initramfs_find("/srvros.exfat");
    assert(calls==1 && file && file->size==BOOT_IMAGE_BYTES && file->data==a+512);
    assert(initramfs_find("/init") && initramfs_file_count()==2);
    initramfs_init_mapped(a,1023,map_prefix);
    assert(!initramfs_file_count());
    unsigned fields[]={0,124,148,257,386,398,410,422,434,482,483};
    for(unsigned i=0;i<sizeof(fields)/sizeof(fields[0]);i++) {
        unsigned at=fields[i];
        a[at]^=1;
        if(at!=148)checksum(a);
        initramfs_init_mapped(a,sizeof(a),map_prefix);
        assert(!initramfs_file_count() && calls==1);
        a[at]^=1;
        checksum(a);
    }
}

int main(void) {
    sparse();
    unsigned char a[1024] = {0};
    memcpy(a, "./", 2); memset(a+2, 'x', 98); memset(a+100, '7', 8);
    memcpy(a+124, "00000000001", 11);
    initramfs_init(a, 512); assert(initramfs_file_count()==0);
    initramfs_init(a, sizeof(a)); assert(initramfs_file_count()==1);
    const struct initramfs_file *f=initramfs_file_at(0);
    assert(f->size==1 && strlen(f->path)==99);
    return 0;
}
