static unsigned wake_mapped,wake_fault,wake_stores;
bool display_profile_is_air61_board(void) {return true;}
bool timer_reference_ready(void) {return true;}
unsigned intel_boot_policy(void) {return INTEL_BOOT_BLOCKED;}
unsigned intel_boot_claimed_client(void) {return 0;}
void console_write(const char *s) {fputs(s,stdout);}
static bool hsw_wake_cache(struct x86_cache_snapshot *s) {
 *s=(struct x86_cache_snapshot){0};
#ifdef SRVROS_AIR61_PARK_ONCE
 return true;
#else
 return wake_fault!=2;
#endif
}
bool x86_cache_equal(const struct x86_cache_snapshot *a,const struct x86_cache_snapshot *b) {
 return !memcmp(a,b,sizeof(*a));
}
static unsigned wake_index(uint64_t va) {
 assert(va>=HSW_WAKE_VA && va<HSW_WAKE_VA+HSW_WAKE_MAPS*4096 && !(va&4095));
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
 assert(flags==(VMM_PAGE_NO_EXECUTE|VMM_PAGE_CACHE_DISABLE|(hsw_writable(i)?VMM_PAGE_WRITABLE:0)));
#ifndef SRVROS_AIR61_PARK_ONCE
 if(wake_fault==3 && i==2)return false;
#endif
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
 return wake_translate(va,&actual) && actual==pa && writable==hsw_writable(wake_index(va)) && wake_fault!=4;
}
static void hsw_request_bit(bool on) {
 assert(wake_mapped==(1u<<HSW_WAKE_MAPS)-1 && wake_stores==(on?0u:1u));
 wake_stores++;
}
#ifdef SRVROS_AIR61_PARK_ONCE
static unsigned mock_disables,mode_reads,active_reads;
static void hsw_disable_bcs(void) {
 assert(wake_stores==1 && wake_mapped==(1u<<HSW_WAKE_MAPS)-1 && !mock_disables && park_attempts==1);
 mock_disables++;
}
#endif
static uint32_t hsw_wake_read(unsigned off) {
 assert(wake_mapped==(1u<<HSW_WAKE_MAPS)-1);
#ifdef SRVROS_AIR61_PARK_ONCE
 if(off==HSW_ACK && wake_fault==9 && mock_disables)return 0;
 if(off==0x120000)return wake_fault==7;
 if(off==0x120008)return wake_fault==6?20:32;
 if(off==0x2209c)return wake_fault==3 || (wake_fault==8 && ++mode_reads==3)?0:0x200;
 if(off==0x22074 && wake_fault==10 && ++active_reads==4)return 0x658;
 if(off==0x22074 || off==0x22034)return 0x868;
 if(off==0x22030)return wake_fault==2?0:0x868;
 if(off==0x22038)return 0x1ef0000;
 if(off==0x2203c)return mock_disables && wake_fault!=5?0xf000:0xf001;
#endif
 if(off==HSW_REQ || off==HSW_ACK)return wake_stores==1;
 assert(wake_stores==1);
#ifdef SRVROS_AIR61_PARK_ONCE
 return 0;
#else
 return wake_fault==6 && off==0x203c;
#endif
}
#ifdef SRVROS_AIR61_REHEARSE
static uint32_t rh_mock[RH_PAGES];
static unsigned rh_fault,rh_calls;
static uint32_t rh_read(unsigned i) {
 assert(i<RH_PAGES && wake_stores==1 && wake_mapped==2047 && mock_disables==1);
 if((rh_fault==1 && !rh_calls && i==5) ||
    (rh_fault==2 && rh_calls==1025) || (rh_fault==4 && rh_calls==RH_PAGES+1) ||
    (rh_fault==6 && rh_flushes==1 && i==10))return UINT32_MAX;
 return rh_mock[i];
}
static void rh_store(unsigned i,uint32_t word) {
 assert(i<RH_PAGES && wake_stores==1 && wake_mapped==2047 && mock_disables==1);
 assert(rh_pin_ok() && park_verified==2);
 if(rh_calls<RH_PAGES)assert(i==rh_calls && word==0x10000001+4096*i && !rh_flushes);
 else assert(i==2*RH_PAGES-1-rh_calls && word==0x8da00001 && rh_flushes==1);
 rh_calls++;
 rh_mock[i]=word;
}
static bool rh_invalidate(void) {
 assert(rh_calls==RH_PAGES*(rh_flushes+1) && rh_flushes<2);
 for(unsigned i=0;i<RH_PAGES;i++)assert(rh_mock[i]==(rh_flushes?0x8da00001:0x10000001+4096*i));
 return rh_fault!=(rh_flushes?5u:3u);
}
#endif
