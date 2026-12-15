static unsigned wake_mapped,wake_fault,wake_stores;
bool display_profile_is_air61_board(void) {return true;}
bool timer_reference_ready(void) {return true;}
unsigned intel_boot_policy(void) {return INTEL_BOOT_BLOCKED;}
unsigned intel_boot_claimed_client(void) {return 0;}
void console_write(const char *s) {fputs(s,stdout);}
static bool hsw_wake_cache(struct x86_cache_snapshot *s) {
 *s=(struct x86_cache_snapshot){0};
 return wake_fault!=2;
}
bool x86_cache_equal(const struct x86_cache_snapshot *a,const struct x86_cache_snapshot *b) {
 return !memcmp(a,b,sizeof(*a));
}
static unsigned wake_index(uint64_t va) {
 assert(va>=HSW_WAKE_VA && va<HSW_WAKE_VA+7*4096 && !(va&4095));
 return (va-HSW_WAKE_VA)/4096;
}
static bool wake_translate(uint64_t va,uint64_t *pa) {
 unsigned i=wake_index(va);
 *pa=gpu_base+hsw_wake_pages[i];
 return wake_mapped&(1u<<i);
}
static bool wake_map(uint64_t va,uint64_t pa,uint64_t flags) {
 unsigned i=wake_index(va);
 assert(!(wake_mapped&(1u<<i)) && pa==gpu_base+hsw_wake_pages[i]);
 assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(i?0:VMM_PAGE_WRITABLE)));
 if(wake_fault==3 && i==2)return false;
 wake_mapped|=1u<<i;
 return true;
}
static bool wake_unmap(uint64_t va,uint64_t *pa) {
 assert(wake_translate(va,pa));
 if(wake_fault==5)return false;
 wake_mapped&=~(1u<<wake_index(va));
 return true;
}
bool vmm_kernel_mmio_page_matches(uint64_t root,uint64_t va,uint64_t pa,unsigned bits,bool writable) {
 assert(root==0x1000 && bits==39);
 if(va==GFX_VA)return !writable && pa==gpu_base+0x138000;
 uint64_t actual;
 return wake_translate(va,&actual) && actual==pa && writable==(va==HSW_WAKE_VA) && wake_fault!=4;
}
static void hsw_request_bit(bool on) {
 assert(wake_mapped==127 && wake_stores==(on?0u:1u));
 wake_stores++;
}
static uint32_t hsw_wake_read(unsigned off) {
 assert(wake_mapped==127);
 if(off==HSW_REQ || off==HSW_ACK)return wake_stores==1;
 assert(wake_stores==1);
 return wake_fault==6 && off==0x203c;
}
