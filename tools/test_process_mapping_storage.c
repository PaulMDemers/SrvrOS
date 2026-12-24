/* Actual map/cleanup/image-transfer code, segmented tracking; fake frames. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_PROCESS_HOST_TEST
#define SRVROS_PROCESS_SERVICE_HOST_TEST
#include "../kernel/src/process.c"
static struct process image,other;
static unsigned allocations,frees,frames,retired,checkpoints;
static bool fail_storage,fail_frame,fail_map,initializing;
static unsigned char page[4096];
void *kmalloc(size_t n) {
 assert(n==PROCESS_BASE_MAPPINGS*sizeof(struct process_mapping) ||
        n==sizeof(struct mapping_extension) || n==MAPPING_CHUNK_PAGES*sizeof(struct process_mapping));
 allocations++;
 if(fail_storage)return NULL;
 void *p=malloc(n);assert(p);memset(p,0xa5,n);initializing=true;return p;
}
void kfree(void *p){assert(p && !image.mapping_count && !image.mappings);frees++;free(p);}
void scheduler_io_checkpoint(void) {
 checkpoints++;
 if(initializing)assert(!image.mappings && !image.mapping_count);
}
void scheduler_wake_all(struct scheduler_wait_queue *q){(void)q;abort();}
uint64_t pmm_alloc_frames_above_tagged(uint64_t n,uint64_t min,enum pmm_frame_tag tag) {
 assert(n==1 && min==PROCESS_USER_PAGE_MIN_PHYSICAL && tag==PMM_FRAME_USER);
 assert(image.mappings);initializing=false;
 if(!image.mapping_count)for(unsigned i=0;i<PROCESS_BASE_MAPPINGS;i++)assert(!image.mappings[i].virtual_address && !image.mappings[i].physical_address && !image.mappings[i].flags);
 return fail_frame?0:4096ull*++frames;
}
void *pmm_phys_to_virt(uint64_t p){assert(p && !(p&4095));return page;}
void pmm_free_frame(uint64_t p){assert(p && !(p&4095));retired++;}
bool vmm_map_page_in_space(uint64_t root,uint64_t va,uint64_t pa,uint64_t flags) {
 assert(root==7 && va && pa && flags);return !fail_map;
}
bool vmm_unmap_page_in_space(uint64_t root,uint64_t va,uint64_t *out) {
 assert(root==7 && image.mapping_count);struct process_mapping *last=mapping_at(&image,image.mapping_count-1);
 assert(last->virtual_address==va);*out=last->physical_address;return true;
}
bool vmm_virt_to_phys_in_space(uint64_t root,uint64_t va,uint64_t *out) {
 assert(root==7);int64_t i=process_mapping_index(&image,va);
 if(i<0)return false;
 *out=mapping_at(&image,i)->physical_address;return true;
}
void console_printf(const char *s,...){(void)s;}
int main(void) {
 assert(PROCESS_BASE_MAPPINGS==65536 && PROCESS_MAX_PROCESSES==64);
 /* Keep the original 16 MiB budget for the first 512 regions and
  * sixteen workers per slot. Bound the extra metadata independently. */
 assert(PROCESS_MAX_USER_THREADS==32 && PROCESS_MAX_MMAP_REGIONS==2048);
 size_t added_bytes=PROCESS_MAX_PROCESSES*((PROCESS_MAX_USER_THREADS-16)*sizeof(struct process_user_thread)
                                  +(PROCESS_MAX_MMAP_REGIONS-512)*sizeof(struct process_mmap_region));
 assert(sizeof(processes)-added_bytes<16*1024*1024);
 assert(added_bytes<=9344*1024 && sizeof(processes)<25*1024*1024);
 /* Exercise V8-sized reservations through exhaustion and slot reuse. */
 const uint64_t extent=256*1024;
 for(unsigned i=0;i<PROCESS_MAX_MMAP_REGIONS;i++)
     assert(mmap_record_region(&image,USER_MMAP_BASE+i*extent,extent,true));
 assert(!mmap_record_region(&image,USER_MMAP_BASE+PROCESS_MAX_MMAP_REGIONS*extent,extent,true));
 const uint64_t last_base=USER_MMAP_BASE+(PROCESS_MAX_MMAP_REGIONS-1)*extent;
 assert(!mmap_range_free(&image,last_base,extent));
 mmap_forget_range(&image,last_base,extent);
 assert(mmap_range_free(&image,last_base,extent) && mmap_record_region(&image,last_base,extent,true));
 mmap_forget_range(&image,USER_MMAP_BASE,PROCESS_MAX_MMAP_REGIONS*extent);
 assert(mmap_range_free(&image,USER_MMAP_BASE,PROCESS_MAX_MMAP_REGIONS*extent));
 image.address_space=7;
 fail_storage=true;assert(!map_process_page(&image,0x1000,VMM_PAGE_USER));
 assert(!image.mappings && !image.mapping_count && !frames && !frees);
 fail_storage=false;fail_frame=true;
 assert(!map_process_page(&image,0x1000,VMM_PAGE_USER));
 assert(image.mappings && !image.mapping_count && checkpoints==24 && !frames);
 fail_frame=false;fail_map=true;
 assert(!map_process_page(&image,0x1000,VMM_PAGE_USER) && !image.mapping_count && retired==1);
 cleanup_process_mappings(&image);assert(!image.mappings && frees==1);
 frames=retired=0;fail_map=false;
 for(unsigned i=0;i<PROCESS_BASE_MAPPINGS;i++)assert(map_process_page(&image,0x10000000ull+i*4096,VMM_PAGE_USER));
 assert(image.mapping_count==65536 && frames==65536);
 fail_storage=true;
 assert(!map_process_page_mode(&image,0x20000000,VMM_PAGE_USER,false) && frames==65536 && !image.extra_mappings);
 fail_storage=false;
 for(unsigned i=0;i<MAPPING_CHUNK_PAGES;i++)
     assert(map_process_page_mode(&image,0x20000000ull+i*4096,VMM_PAGE_USER,false));
 fail_storage=true;
 assert(!map_process_page(&image,0x20400000,VMM_PAGE_USER) && image.extra_mappings->allocated==1);
 fail_storage=false;
 assert(map_process_page(&image,0x20400000,VMM_PAGE_USER));
 assert(process_mapping_index(&image,0x20400000)==65536+MAPPING_CHUNK_PAGES);
 assert(image.extra_mappings->allocated==2);
 struct mapping_extension *extra=image.extra_mappings;
 struct process_mapping *owned=image.mappings;struct process_mapping last=owned[65535];
 move_process_image(&other,&image);assert(other.mappings==owned && other.mapping_count==65536+MAPPING_CHUNK_PAGES+1 && !image.mappings && !image.mapping_count);
 assert(other.extra_mappings==extra && !image.extra_mappings);
 assert(mapping_at(&other,other.mapping_count-1)->virtual_address==0x20400000);
 assert(!memcmp(&other.mappings[65535],&last,sizeof(last)));
 move_process_image(&image,&other);
 mmap_rollback_pages(&image,65536);
 unsigned attempts=allocations;
 assert(map_process_page(&image,0x20000000,VMM_PAGE_USER) && allocations==attempts);
 cleanup_process_mappings(&image);
 assert(!image.mappings && !image.mapping_count && retired==65536+MAPPING_CHUNK_PAGES+2 && frees==5 && !image.extra_mappings);
 attempts=allocations;assert(!map_process_page_mode(&image,0x1000,VMM_PAGE_USER,false) && allocations==attempts && !image.mappings);
 assert(map_process_page(&image,0x1000,VMM_PAGE_USER));image.private_retiring=true;cleanup_process_mappings(&image);
 assert(frees==6);cleanup_process_mappings(&image);assert(frees==6);
 /* A failed shared PTE insertion and rollback of its predecessor must
  * neither clear the file data nor release the file's physical frames. */
 image.private_retiring=false;
 assert(map_process_page(&image,0x1000,VMM_PAGE_USER));
 unsigned before=retired;
 page[0]=42;
 assert(map_image_frame(&image,0x2000,VMM_PAGE_USER,true,0x9000));
 fail_map=true;
 assert(!map_image_frame(&image,0x3000,VMM_PAGE_USER,true,0xa000));
 mmap_rollback_pages(&image,1);
 assert(image.mapping_count==1 && retired==before && page[0]==42);
 cleanup_process_mappings(&image);
 assert(retired==before+1 && frees==7);
 puts("process-mapping-storage PASS: deferred full capacity, private zeroing, failure before page publication, growth beyond 65536 entries, atomic exec transfer, cleanup and reuse");
}

/* These private image tests must never release file-backed storage. */
bool fs_write_file_retryable(const char *p,const uint8_t *d,uint64_t n,bool *r) {(void)p;(void)d;(void)n;(void)r;assert(0);return false;}
void vfs_release_data(const struct vfs_node *node,const uint8_t *data) {(void)node;(void)data;assert(0);}

#include "test_process_file_pages.inc"
