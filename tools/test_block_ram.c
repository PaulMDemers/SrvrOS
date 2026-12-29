#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <srvros/block.h>
#include <srvros/pmm.h>
#include <srvros/heap.h>
static unsigned fail, allocations, frees, frame_frees;
static _Alignas(uint64_t) uint8_t frames[8 * PMM_FRAME_SIZE];
static unsigned used, limit = 8;
static struct block_device saved;
void *kmalloc(size_t size) { if(fail==1)return NULL;allocations++;return malloc(size); }
void kfree(void *p) { frees++;free(p); }
uint64_t pmm_alloc_frames(uint64_t count) {
    assert(count && count<=2);
    if(fail==2 || used+count>limit)return 0;
    unsigned start=used;
    used+=count;
    return (start+1)*PMM_FRAME_SIZE;
}
void *pmm_phys_to_virt(uint64_t addr) {
    assert(addr && !(addr%PMM_FRAME_SIZE) && addr<=used*PMM_FRAME_SIZE);
    return frames+addr-PMM_FRAME_SIZE;
}
void pmm_free_frame_range(uint64_t addr,uint64_t count) {
    assert(count<=used && addr==(used-count+1)*PMM_FRAME_SIZE);
    used-=count;
    frame_frees++;
}
struct block_device *block_register(const char *name,uint64_t size,uint64_t count,block_read_fn read,block_write_fn write,void *p) {
    if(fail==3)return NULL;
    saved=(struct block_device){.used=true,.name=name,.block_size=size,.block_count=count,.read=read,.write=write,.private_data=p};return &saved;
}
static void live_volume(void) {
    const uint64_t size=256ull*1024*1024;
    uint8_t *source=calloc(1,size);
    assert(source);
    uint8_t data[2*PMM_FRAME_SIZE+2], out[sizeof(data)];
    memset(data,0xa7,sizeof(data));
    const uint64_t boundary=size/2;
    source[boundary-2]=0x17;
    source[boundary+1]=0x31;
    source[size-1]=0x56;
    assert(!block_register_boot_ram("large",source,size+512));
    assert(!block_register_boot_ram("short",source,size-1));
    assert(!block_register_boot_ram("missing",NULL,size));
    fail=1;
    assert(!block_register_boot_ram("oom",source,size));
    fail=3;
    assert(!block_register_boot_ram("full",source,size));
    assert(!used && allocations==frees);
    fail=0;
    struct block_device *dev=block_register_boot_ram("live",source,size);
    assert(dev && dev->block_count==524288 && dev->block_size==512 && !used);
    assert(dev->read(dev,boundary-2,out,4) && !memcmp(out,source+boundary-2,4));
    assert(!dev->write(dev,size-1,data,2) && !dev->read(dev,UINT64_MAX,out,2));
    assert(!dev->write(dev,1,data,UINT64_MAX) && !dev->read(dev,0,NULL,1));
    assert(dev->write(dev,size-1,data,0) && !used);
    assert(dev->write(dev,boundary-1,data,1) && used==1);
    assert(dev->read(dev,boundary-2,out,4) && out[0]==0x17 && out[1]==0xa7 && out[2]==0 && out[3]==0x31);
    /* Fail the third new page after reserving two. The existing private
     * byte and both untouched source pages must survive the failed write. */
    limit=3;
    data[0]=0x55;
    assert(!dev->write(dev,boundary-1,data,sizeof(data)) && used==1);
    assert(dev->read(dev,boundary-1,out,sizeof(out)) && out[0]==0xa7);
    assert(!memcmp(out+1,source+boundary,sizeof(out)-1));
    limit=8;
    assert(dev->write(dev,boundary-1,data,sizeof(data)) && used==4);
    assert(dev->read(dev,boundary-1,out,sizeof(out)) && !memcmp(out,data,sizeof(data)));
    assert(dev->write(dev,boundary-1,data,sizeof(data)) && used==4);
    assert(!source[boundary-1] && source[boundary+1]==0x31);
    assert(dev->write(dev,size-1,data,1) && used==5 && dev->flush(dev));
    assert(dev->read(dev,size-1,out,1) && *out==0x55 && source[size-1]==0x56);
    kfree(dev->private_data);
    used=0; /* Simulate reboot, the only teardown of a registered RAM disk. */
    dev=block_register_boot_ram("partial",source,boundary+512);
    assert(dev && dev->write(dev,boundary+511,data,1) && used==1);
    assert(dev->read(dev,boundary+1,out,1) && *out==0x31);
    assert(!dev->read(dev,boundary+512,out,1));
    kfree(dev->private_data);
    free(source);
    puts("live-ram: PASS lazy pages, cross-128 MiB transfer, atomic reservation failure, reuse and last sector");
}
int main(void) {
    uint8_t source[4608], original[4608], data[1024];
    for(unsigned i=0;i<sizeof(source);i++)source[i]=i;
    memcpy(original,source,sizeof(source));
    assert(!block_register_ram_copy("bad",source,513));
    assert(!block_register_ram_copy("bad",source,128ull*1024*1024+512));
    assert(!block_register_ram_copy("bad",NULL,512));
    for(fail=1;fail<=3;fail++)assert(!block_register_ram_copy("fault",source,sizeof(source)));
    assert(allocations==2 && frees==2 && frame_frees==1);
    fail=0;struct block_device *dev=block_register_ram_copy("scratch",source,sizeof(source));assert(dev);
    assert(dev->block_size==512 && dev->block_count==9);
    assert(dev->read(dev,3584,data,1024) && !memcmp(data,source+3584,1024));
    memset(data,0x42,sizeof(data));assert(dev->write(dev,3584,data,1024));
    assert(!memcmp(source,original,sizeof(source)));
    memset(data,0,sizeof(data));assert(dev->read(dev,3584,data,1024));
    for(unsigned i=0;i<sizeof(data);i++)assert(data[i]==0x42);
    assert(!dev->write(dev,4608,data,1) && !dev->read(dev,4608,data,1));
    assert(!dev->write(dev,UINT64_MAX,data,2) && !dev->read(dev,1,data,UINT64_MAX));
    assert(dev->flush(dev));kfree(dev->private_data);
    used=0;
    live_volume();
    puts("ram-copy: PASS independent bytes, cross-page writes, exact bounds, overflow, allocation/registry cleanup");
}
