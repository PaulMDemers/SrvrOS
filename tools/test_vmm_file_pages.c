/* Actual VMM page tables, simulated physical memory and CPU0. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t root;
static uint64_t vmm_test_cr3(void) { return root; }
static void vmm_test_write_cr3(uint64_t v) { root=v; }
static uint64_t vmm_test_rflags(void) { return 0; }
static uint64_t vmm_test_irq_save(void) { return 0; }
static void vmm_test_irq_restore(uint64_t v) { assert(!v); }
static uint64_t vmm_test_efer(void) { return 1u<<11; }
static void vmm_test_cpuid(uint32_t leaf,uint32_t *a,uint32_t *b,uint32_t *c,uint32_t *d) {
    (void)leaf; *a=0x80000001u;*b=*c=0;*d=1u<<20;
}

#define SRVROS_VMM_HOST_TEST
#define SRVROS_VMM_FILE_PAGES_TEST
#include "../kernel/src/memory/vmm.c"

static unsigned available=4096,live;
static _Alignas(4096) uint64_t boot[512],first[512],second[512];

uint64_t pmm_ram_frames(void) { return 1024*1024; }
uint64_t pmm_free_frames(void) { return 4096; }
void *pmm_phys_to_virt(uint64_t p) { return (void *)(uintptr_t)p; }
uint64_t pmm_alloc_frames_above_tagged(uint64_t n,uint64_t min,enum pmm_frame_tag tag) {
    assert(n==1 && min && (tag==PMM_FRAME_PAGE_TABLE || tag==PMM_FRAME_USER));
    if(!available)return 0;
    available--;live++;
    void *p=aligned_alloc(PAGE_SIZE,PAGE_SIZE);
    assert(p);memset(p,0xa5,PAGE_SIZE);
    return (uintptr_t)p;
}
void pmm_free_frame(uint64_t p) {
    assert(live && p && !(p&4095));
    free((void *)(uintptr_t)p);live--;
}
void console_printf(const char *fmt,...) { (void)fmt;abort(); }

static void test_boot_image(void) {
    static _Alignas(PAGE_SIZE) uint8_t prefix[PAGE_SIZE];
    const uint64_t start=(uintptr_t)prefix,zero=(uintptr_t)boot_zero_page;
    const unsigned slot=pml4_index(BOOT_IMAGE_BASE);
    assert(!vmm_boot_image(prefix, PAGE_SIZE)); /* missing zero page */
    assert(map_page_in_space(root,zero,zero,0,false));
    unsigned before=live;
    assert(!vmm_boot_image(prefix,PAGE_SIZE) && !boot[slot] && live==before);
    assert(map_page_in_space(root,start,start,0,false));
    before=live;
    assert(!vmm_boot_image(prefix+512,PAGE_SIZE)); /* unaligned end */
    assert(!vmm_boot_image(prefix,BOOT_IMAGE_BYTES));
    boot[slot]=VMM_PAGE_PRESENT;
    assert(!vmm_boot_image(prefix,PAGE_SIZE) && boot[slot]==VMM_PAGE_PRESENT);
    boot[slot]=0;
    for(unsigned i=0;i<5;i++) {
        available=i;
        assert(!vmm_boot_image(prefix,PAGE_SIZE) && !boot[slot] && live==before);
    }
    available=4096;
    uint64_t addr=(uintptr_t)vmm_boot_image(prefix+512,PAGE_SIZE-512),physical,entry,leaf;
    assert(addr==BOOT_IMAGE_BASE+512 && !vmm_boot_image(prefix,PAGE_SIZE));
    assert(vmm_virt_to_phys_in_space(root,addr,&physical) && physical==start+512);
    assert(vmm_virt_to_phys_in_space(root,addr+PAGE_SIZE-513,&physical) && physical==start+PAGE_SIZE-1);
    assert(vmm_virt_to_phys_in_space(root,addr+PAGE_SIZE-512,&physical) && physical==zero);
    assert(vmm_virt_to_phys_in_space(root,addr+BOOT_IMAGE_BYTES-1,&physical) && physical==zero+511);
    assert(vmm_entry_for_address(root,addr,&entry,&leaf) && leaf==PAGE_SIZE);
    assert((entry & (VMM_PAGE_WRITABLE|VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE))==VMM_PAGE_NO_EXECUTE);
    assert(vmm_entry_for_address(root,addr+PAGE_SIZE,&entry,&leaf));
    assert((entry & (VMM_PAGE_WRITABLE|VMM_PAGE_USER|VMM_PAGE_NO_EXECUTE))==VMM_PAGE_NO_EXECUTE);
    assert(register_address_space((uintptr_t)first));
    assert(vmm_prepare_user_kernel_mappings((uintptr_t)first) && first[slot]==boot[slot]);
    unregister_address_space((uintptr_t)first);
    memset(first,0,sizeof(first));
    /* Discard the simulated page tables, never the borrowed leaves. */
    for(unsigned i=0;i<512;i++) if(boot[i]) {
        uint64_t *a=entry_table(boot[i]);
        for(unsigned j=0;j<512;j++) if(a[j]) {
            uint64_t *b=entry_table(a[j]);
            for(unsigned k=0;k<512;k++) if(b[k]) pmm_free_frame(b[k]&PAGE_MASK);
            pmm_free_frame(a[j]&PAGE_MASK);
        }
        pmm_free_frame(boot[i]&PAGE_MASK);
        boot[i]=0;
    }
    assert(!live);
    puts("boot image PASS: alias boundaries, read-only zero tail, allocation rollback and root sharing");
}

int main(void) {
    kernel_pml4=boot;root=kernel_cr3=(uintptr_t)boot;
    test_boot_image();
    assert(register_address_space((uintptr_t)first));
    uint64_t va=FILE_AREA_START,pa,other;
    unsigned top=pml4_index(va);
    first[top]=1;
    assert(!vmm_file_extend(0,NULL,0,PAGE_SIZE) && !live);
    first[top]=0;
    /* Fail creation independently at the root, directory, PT and data. */
    for(unsigned i=0;i<4;i++) {
        available=i-live; /* Reuse the shared root after its first allocation. */
        assert(!vmm_file_extend(0,NULL,0,PAGE_SIZE));
        assert(live==(i!=0));
    }
    available=4096;
    uint8_t *data=vmm_file_extend(0,NULL,0,PAGE_SIZE);
    assert((uintptr_t)data==va && live==4 && first[top]==boot[top]);
    assert(!(first[top]&VMM_PAGE_USER));
    /* Model a CPU walk under only the process root before thread creation. */
    root=(uintptr_t)first;
    first[top]|=1ull<<5;
    assert(vmm_prepare_user_kernel_mappings(root) && first[top]==boot[top]);
    first[top]^=VMM_PAGE_WRITABLE;
    assert(!vmm_prepare_user_kernel_mappings(root));
    first[top]^=VMM_PAGE_WRITABLE;
    root=kernel_cr3;
    assert(vmm_virt_to_phys_in_space((uintptr_t)first,va,&pa));
    uint8_t *bytes=pmm_phys_to_virt(pa);
    for(unsigned i=0;i<PAGE_SIZE;i++)assert(!bytes[i]);
    bytes[7]=91;
    assert(register_address_space((uintptr_t)second));
    assert(vmm_prepare_user_kernel_mappings((uintptr_t)second));
    assert(vmm_virt_to_phys_in_space((uintptr_t)second,va,&other) && other==pa);
    /* Exhaust RAM just after crossing a page-table boundary, then retry. */
    available=513;
    assert(!vmm_file_extend(0,data,PAGE_SIZE,514*PAGE_SIZE));
    assert(live==4 && bytes[7]==91);
    assert(!vmm_virt_to_phys_in_space((uintptr_t)first,va+PAGE_SIZE,&other));
    assert(!vmm_virt_to_phys_in_space((uintptr_t)second,va+512*PAGE_SIZE,&other));
    available=4096;
    assert(vmm_file_extend(0,data,PAGE_SIZE,514*PAGE_SIZE)==data);
    assert(vmm_virt_to_phys_in_space((uintptr_t)first,va,&other) && other==pa && bytes[7]==91);
    assert(vmm_virt_to_phys_in_space((uintptr_t)second,va+513*PAGE_SIZE,&other) && other!=pa);
    uint8_t *peer=vmm_file_extend(1,NULL,0,PAGE_SIZE);
    assert(peer && peer!=data);
    /* Sweep the entire 4 GiB mmap arena, retaining a neighbouring
     * translation in each table until the last alias goes away. */
    uint64_t space=(uintptr_t)first;
    struct address_space_record *record=find_address_space_record(space);
    for (uint64_t at=USER_MMAP_BASE;at<USER_MMAP_LIMIT;at+=0x200000) {
        assert(vmm_map_page_in_space(space,at,pa,VMM_PAGE_USER));
        assert(vmm_map_page_in_space(space,at+PAGE_SIZE,pa,VMM_PAGE_USER));
        assert(vmm_unmap_file_page(space,at,&other) && other==pa);
        assert(vmm_virt_to_phys_in_space(space,at+PAGE_SIZE,&other) && other==pa);
        assert(vmm_unmap_file_page(space,at+PAGE_SIZE,&other) && other==pa);
        /* One PDPT and at most one retained directory per GiB. */
        assert(record->table_count<=2+(at>>30));
    }
    while (record->table_count) pmm_free_frame(record->tables[--record->table_count]);
    first[0]=0;
    puts("vmm-file-pages PASS: 2048 leaf tables reclaimed during a 4 GiB scan");
    vmm_file_release(data,514*PAGE_SIZE);
    assert(!vmm_virt_to_phys_in_space((uintptr_t)first,va,&other));
    assert(vmm_virt_to_phys_in_space((uintptr_t)second,(uintptr_t)peer,&other));
    vmm_file_release(peer,PAGE_SIZE);
    assert(live==1 && !kernel_mapping_count); /* retained shared PDPT */
    pmm_free_frame(boot[top]&PAGE_MASK);
    puts("vmm-file-pages PASS: growth, allocation rollback, root sharing, stable frames and reclamation");
}
