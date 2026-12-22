#include <srvros/intel_bdw_private_frame.h>
#include <srvros/scanout_transfer.h>
#include <srvros/intel_bdw_bcs_port.h>
#include <srvros/scanout_memory.h>
#include <srvros/intel_bdw_scanout_mapping.h>
#include <srvros/intel_ggtt_invalidate.h>
#include <srvros/vmm.h>
#include <srvros/intel_bdw_ggtt.h>
#include <srvros/intel_bdw_stolen_scanout.h>
#include <srvros/intel_bdw_existing_flip.h>
#include <srvros/intel_bdw_present.h>
#include <srvros/intel_bdw_present_backend.h>
#include <srvros/pmm.h>
#include <srvros/console.h>
#include <limine.h>
#include <srvros/x86_cache.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct scanout_transfer transfer,copy;
static struct scanout_transfer_pool pool;
static struct scanout_space_pool spaces;
static struct display_access_token exclusion;
static struct scanout_transfer_token token;
static struct scanout_transfer_manifest manifest;
static struct scanout_memory a,b;
static struct scanout_memory_pool memories;
static struct scanout_publish_pool publications;
static struct scanout_memory_token at,bt;
static uint64_t input[SCANOUT_TRANSFER_PAGES];
enum { GPU_SCANOUT_FIRST = SCANOUT_SPACE_PAGES + 64, GPU_SCANOUT_PAGES = 1484,
       GPU_DESKTOP_PAGES = 3072 };
static _Alignas(4096) uint64_t table[GPU_SCANOUT_FIRST + GPU_DESKTOP_PAGES];
static const char *page_failure = "";
static const char *release_failure;
static struct vmm_reserved_guard cpu_guard;
/* Expected register page and aperture are independent of the driver planner. */
static uint64_t expected_register(void) {
    return manifest.mmio+(manifest.first==12291 ? 0x818000 : 0x811000);
}
static uintptr_t expected_alias(void) {
    return (uintptr_t)&table[manifest.first==12291 ? 12288 : 8704];
}
bool vmm_reserved_guard_io_page_held(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page) {
    return g==&cpu_guard && root==4096 && page==manifest.aperture+(uint64_t)manifest.first*4096 &&
           strcmp(page_failure,"aperture");
}
bool vmm_reserved_guard_register_window_held(const struct vmm_reserved_guard *g,uint64_t root,
                                             uint64_t aperture,uint64_t backing,uint64_t reg) {
    return backing==0x8b818000 && reg==expected_register() &&
           strcmp(page_failure,"owned-mmio-wrong-backing") && vmm_reserved_guard_io_page_held(g,root,aperture);
}
static const void *borrower;
bool vmm_reserved_guard_pin_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,const void *child) {
    if (!child || borrower || !vmm_reserved_guard_io_page_held(g,root,page)) return false;
    borrower=child;
    return true;
}
bool vmm_reserved_guard_io_page_pinned(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,const void *child) {
    return child && borrower==child && vmm_reserved_guard_io_page_held(g,root,page);
}
bool vmm_reserved_guard_io_range_pinned(const struct vmm_reserved_guard *g,uint64_t root,
                                        uint64_t first,unsigned pages,const void *child) {
    static const uint64_t excluded[]={0x8b811000,0xb2200000,0xc0002000,0xc0012000,0xc001c000,0xc001a000,
                                      0xc0022000,0xc0014000,0xc006e000,0xc0065000};
    if(manifest.first!=12291 || !vmm_reserved_guard_io_page_pinned(g,root,0xb3003000,child))return false;
    if(first==0xc0071000)return pages==2 && strcmp(page_failure,"reader-hold-lost");
    if(pages!=1)return false;
    if(!strcmp(page_failure,"owned-mmio-port-loss") && first==0xc006e000)return false;
    if(!strcmp(page_failure,"inherited-backing-loss") && first==0x8b811000)return false;
    for(unsigned i=0;i<sizeof(excluded)/sizeof(excluded[0]);i++)if(first==excluded[i])return true;
    return false;
}
bool vmm_reserved_guard_pin_register(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,
 uint64_t reg,uint64_t alias,const void *child) {
    return reg==expected_register() && alias==expected_alias() &&
           strcmp(page_failure,"register-alias") && vmm_reserved_guard_pin_io_page(g,root,page,child);
}
bool vmm_reserved_guard_register_pinned(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,
 uint64_t reg,uint64_t alias,const void *child) {
    return reg==expected_register() && alias==expected_alias() &&
           strcmp(page_failure,"register-alias") && vmm_reserved_guard_io_page_pinned(g,root,page,child);
}
bool vmm_reserved_guard_unpin_io_page(const struct vmm_reserved_guard *g,uint64_t root,uint64_t page,const void *child) {
    if (!vmm_reserved_guard_io_page_pinned(g,root,page,child)) return false;
    borrower=NULL;
    return true;
}
extern const struct vmm_reserved_guard window_guard;
bool test_window_alias(uint64_t,uint64_t,uint64_t,const void *);
extern const struct vmm_reserved_guard boot_page_test_guard;
bool boot_page_test_writer_held(uint64_t root, uint64_t physical, uint64_t alias, const void *owner);
bool boot_page_test_aperture_held(uint64_t root, uint64_t physical, uint64_t alias);
bool vmm_reserved_guard_readonly_alias_held(const struct vmm_reserved_guard *g, uint64_t root,
                                            uint64_t page, uint64_t alias)
{
    if (g==&window_guard) return test_window_alias(root,page,alias,NULL);
    return g == &boot_page_test_guard && boot_page_test_aperture_held(root,page,alias);
}

bool vmm_reserved_guard_writer_held(const struct vmm_reserved_guard *g, uint64_t root,
                                    uint64_t page, uint64_t alias, const void *owner)
{
    if (g==&window_guard) return test_window_alias(root,page,alias,owner);
    if (g == &boot_page_test_guard) return boot_page_test_writer_held(root,page,alias,owner);
    const struct scanout_publication *p = &a.publication;
    unsigned written = p->state == PUB_RESTORING ? p->writes - p->pages : p->writes;
    assert(written && written <= p->pages);
    unsigned first = (p->range.first + written - 1) & ~511u;
    return g == &cpu_guard && root == 4096 && owner == &a &&
           page == manifest.mmio + 0x800000u + first * 8u && alias == (uintptr_t)&table[first];
}
static unsigned store_alias_walks;
static uint64_t cached_translation;
static struct {
    uint64_t time,source_epoch,physical;
    unsigned calls[3],releases,allocations,reads,writes,flushes,write_fail,first,pages,memory_pages;
    const struct scanout_publication *checked_publication;
    unsigned retirement_checks[2];
    uint32_t live_scanout_slot;
    bool mutate,reenter,poison,pending,fail,stuck,regress,clock_fail,step_deadline,post_open_clock,other_pin;
    bool late_restore_change;
} model;
static uint32_t active_plane_slot, inherited_plane_slot;
static uint64_t inherited_plane_entry;
static bool panel_preserved(void)
{
    return active_plane_slot == inherited_plane_slot && table[active_plane_slot] == inherited_plane_entry;
}
static struct scanout_transfer_io provider(void);
static uint64_t now(void *ctx) {
    assert(ctx==&model);
    if(model.clock_fail)return 0;
    if(model.regress)return 1;
    if(model.post_open_clock && transfer.space.state==SPACE_ACTIVE)return 0;
    if(model.step_deadline)model.time+=SCANOUT_TRANSFER_DEADLINE_US;
    if(model.late_restore_change && a.publication.state==PUB_RESTORING) {
        model.late_restore_change=false;
        a.publication.before[0]^=1ull<<36;
    }
    return model.stuck?model.time:++model.time;
}
static bool revalidate(void *ctx,const struct scanout_transfer_manifest *m,enum scanout_transfer_phase phase) {
    assert(ctx==&model && !display_access_allowed());model.calls[phase]++;
    assert(m!=&manifest && m->original==transfer.original && m->source_epoch==1);
    assert(m->first==model.first && m->pages==model.pages && m->assurances==HANDOFF_ALL && !m->obligations);
    assert(!display_access_release(&exclusion,true));
    if(model.poison)assert(!display_access_release(&exclusion,false));
    if(model.reenter) {
        assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));
        assert(!scanout_transfer_check(&transfer,&token));
        assert(!scanout_transfer_close(&transfer,&token));
        uint64_t out;assert(!scanout_transfer_original(&transfer,&token,8704,&out));
    }
    if(model.mutate && phase==TRANSFER_ADMIT) {
        manifest.first=1;manifest.pages=1;manifest.assurances=0;input[2711]^=1;exclusion.epoch++;
    }
    if(model.fail || model.source_epoch!=m->source_epoch || (inherited_plane_entry && !panel_preserved()))return false;
    if(phase!=TRANSFER_LIVE)for(unsigned i=0;i<m->pages;i++)
        if(table[m->first+i]!=m->original[i])return false;
    return true;
}
static struct scanout_transfer_io provider(void) {return (struct scanout_transfer_io){&model,revalidate,now};}
static void setup(void) {
    model.time=100;model.source_epoch=1;model.physical=0x1000000;model.first=8704;model.pages=2712;model.memory_pages=1356;
    for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
        table[i] = 0x200000001ull + (uint64_t)i * 4096;
    for(unsigned i=0;i<SCANOUT_TRANSFER_PAGES;i++)input[i]=table[8704+i];
    manifest=(struct scanout_transfer_manifest){.mmio=0xc0000000,.aperture=0xb0000000,
        .aperture_bytes=0x10000000,.fence_end=0x2200000,.source_epoch=1,
        .first=8704,.pages=2712,.assurances=HANDOFF_ALL,.original=input};
    assert(display_access_acquire(7,&exclusion));
}
static void opened(void) {
    assert(scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));
    assert(transfer.state==TRANSFER_ACTIVE && transfer.pinned && model.calls[TRANSFER_ADMIT]==1);
    assert(transfer.manifest.original==transfer.original && !display_access_release(&transfer.exclusion,true));
}
/* Separate pool and object, as used by an independent kernel client. */
static struct scanout_transfer contender;
static struct scanout_transfer_pool contender_pool;
static struct scanout_handoff small;
static struct scanout_space_pool small_pool;
static unsigned small_checks;
static bool check_small(void *ctx,const struct scanout_handoff_snapshot *s) {
    assert(ctx==&small && s->original[0]==table[s->first]);
    ++small_checks;
    return true;
}
static uint32_t open_small(unsigned first) {
    struct scanout_handoff_snapshot s={.mmio=manifest.mmio,.aperture=manifest.aperture,
        .aperture_bytes=manifest.aperture_bytes,.fence_end=manifest.fence_end,.first=first,
        .pages=1,.assurances=HANDOFF_ALL,.original={table[first]}};
    return scanout_handoff_open(&small,&small_pool,&exclusion,&s,(struct scanout_handoff_io){&small,check_small});
}
static void expect_small_conflict(void) {
    unsigned before=small_checks;
    assert(open_small(manifest.first+manifest.pages-1)==HANDOFF_SPACE && small_checks==before);
}

static void expect_conflict(struct scanout_transfer_manifest request)
{
    struct scanout_transfer_token untouched={0};
    uint64_t epoch=contender_pool.epoch;
    assert(!scanout_transfer_reserve(&contender,&contender_pool,&exclusion,&request,&untouched));
    assert(!scanout_transfer_open(&contender,&contender_pool,&spaces,&exclusion,&request,provider(),&untouched));
    assert(!untouched.object && contender_pool.epoch==epoch);
}

static struct scanout_interval firmware;
static bool reserve_then_activate(bool imported)
{
    struct scanout_transfer_manifest observed=manifest;
    observed.assurances=0;observed.obligations=255;
    if(imported) {
        struct scanout_space_range span={8704,3072};
        assert(scanout_interval_import_firmware(&firmware,manifest.mmio,manifest.aperture,
                                                manifest.aperture_bytes,manifest.fence_end,span));
        struct scanout_interval copy=firmware,child={0};
        assert(!scanout_interval_borrow(&child,&copy,manifest.mmio,manifest.aperture,manifest.aperture_bytes,
                                        manifest.fence_end,span));
        assert(!scanout_interval_borrow(&child,&firmware,manifest.mmio,manifest.aperture,manifest.aperture_bytes,
                                        manifest.fence_end,(struct scanout_space_range){11775,2}));
        scanout_interval_release(&firmware);
        expect_conflict(manifest);
        assert(scanout_transfer_reserve_imported(&transfer,&pool,&exclusion,&observed,&firmware,&token));
        assert(!scanout_interval_borrow(&child,&firmware,manifest.mmio,manifest.aperture,manifest.aperture_bytes,
                                        manifest.fence_end,(struct scanout_space_range){8704,1}));
    } else assert(scanout_transfer_reserve(&transfer,&pool,&exclusion,&observed,&token));
    assert(transfer.state==TRANSFER_RESERVED && transfer.pinned && !transfer.arena_epoch);
    expect_conflict(manifest);
    expect_small_conflict();
    assert(!scanout_transfer_activate(&transfer,&token,&spaces,&observed,provider()));
    assert(!model.calls[TRANSFER_ADMIT] && !transfer.space.object && !display_access_release(&exclusion,true));
    return scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider());
}

static void reservation_cases(const char *mode)
{
    assert(!open_small(manifest.first+manifest.pages-1));
    expect_conflict(manifest);
    assert(scanout_handoff_close(&small,(struct scanout_handoff_io){&small,check_small}));
    assert(scanout_transfer_reserve(&transfer,&pool,&exclusion,&manifest,&token));
    assert(scanout_transfer_reservation_matches(&transfer,&token,&manifest));
    if(!strcmp(mode,"reservation-removed")) {
        scanout_interval_release(&transfer.interval);
        assert(!scanout_transfer_reservation_matches(&transfer,&token,&manifest));
        assert(!scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider()));
        assert(transfer.pinned && transfer.state==TRANSFER_FAULT && !display_access_release(&exclusion,true));
        return;
    }
    struct scanout_transfer_manifest other=manifest;
    other.pages=1;other.first+=manifest.pages-1;
    expect_conflict(other);
    other.mmio+=4096;expect_conflict(other);
    other.aperture+=4096;expect_conflict(other);
    other=manifest;other.aperture+=4096;expect_conflict(other);
    struct scanout_transfer_token stale=token;
    ++stale.epoch;
    uint64_t raw;
    assert(!scanout_transfer_original(&transfer,&token,manifest.first,&raw));
    assert(!scanout_transfer_check(&transfer,&token) && !scanout_transfer_close(&transfer,&stale));
    assert(!scanout_transfer_reservation_matches(&transfer,&stale,&manifest));
    assert(!scanout_transfer_activate(&transfer,&stale,&spaces,&manifest,provider()));
    assert(!scanout_transfer_activate(&transfer,&token,(struct scanout_space_pool *)(void *)&pool,
                                      &manifest,provider()));
    other=manifest;++other.source_epoch;
    assert(!scanout_transfer_activate(&transfer,&token,&spaces,&other,provider()));
    other=manifest;other.first+=other.pages;
    struct scanout_transfer_token adjacent;
    assert(scanout_transfer_reserve(&contender,&contender_pool,&exclusion,&other,&adjacent));
    assert(scanout_transfer_close(&contender,&adjacent));
    if(!strcmp(mode,"reservation-promote-clock") || !strcmp(mode,"reservation-promote-provider")) {
        model.clock_fail=!strcmp(mode,"reservation-promote-clock");
        model.fail=!model.clock_fail;
        assert(!scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider()));
        assert(transfer.state==TRANSFER_FAULT && transfer.pinned && !model.writes);
        expect_conflict(manifest);
        expect_small_conflict();
        assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&exclusion,true));
        return;
    }
    if(!strcmp(mode,"reservation-stale-original")) {
        input[manifest.pages-1]^=1;
        assert(!scanout_transfer_reservation_matches(&transfer,&token,&manifest));
        assert(!scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider()));
        assert(transfer.state==TRANSFER_RESERVED && transfer.pinned && !model.calls[TRANSFER_ADMIT]);
        expect_conflict(manifest);
        assert(scanout_transfer_close(&transfer,&token));
    } else {
        assert(scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider()));
        expect_conflict(manifest);
        expect_small_conflict();
        model.fail=!strcmp(mode,"reservation-fault");
        if(model.fail) {
            assert(!scanout_transfer_close(&transfer,&token));
            expect_conflict(manifest);
            expect_small_conflict();
            assert(transfer.state==TRANSFER_FAULT && !display_access_release(&exclusion,true));
            return;
        }
        assert(scanout_transfer_close(&transfer,&token));
    }
    assert(scanout_transfer_reserve(&contender,&contender_pool,&exclusion,&manifest,&adjacent));
    assert(scanout_transfer_close(&contender,&adjacent) && display_access_release(&exclusion,true));
}
static void boot_framebuffer_case(void)
{
    uint64_t mmio=manifest.mmio, base=manifest.aperture, bytes=manifest.aperture_bytes;
    uint64_t fence=manifest.fence_end;
    struct scanout_transfer_manifest short_fence=manifest;
    short_fence.fence_end-=4096;
    short_fence.first--;
    short_fence.pages=1;
    /* Pre-existing inconsistent owners prevent registration, without eviction. */
    struct scanout_transfer_token old;
    assert(scanout_transfer_reserve(&contender,&contender_pool,&exclusion,&short_fence,&old));
    assert(!scanout_interval_protect_boot_framebuffer(mmio,base,bytes,fence));
    assert(scanout_transfer_close(&contender,&old));
    assert(scanout_interval_protect_boot_framebuffer(mmio,base,bytes,fence));
    assert(!scanout_interval_protect_boot_framebuffer(mmio,base,bytes,fence-4096));
    assert(!scanout_interval_protect_boot_framebuffer(mmio,base+4096,bytes,fence));

    for(unsigned cycle=0;cycle<2;cycle++) {
        assert(scanout_interval_protect_boot_framebuffer(mmio,base,bytes,fence));
        expect_conflict(short_fence);
        manifest.fence_end=short_fence.fence_end;
        unsigned before=small_checks;
        assert(open_small(short_fence.first)==HANDOFF_SPACE && before==small_checks);
        manifest.fence_end=fence;
        assert(scanout_transfer_reserve(&transfer,&pool,&exclusion,&manifest,&token));
        assert(scanout_transfer_close(&transfer,&token));
        assert(!open_small(manifest.first));
        assert(scanout_handoff_close(&small,(struct scanout_handoff_io){&small,check_small}));
    }
    struct scanout_interval independent;
    assert(scanout_interval_claim(&independent,0xd0000000,0x80000000,bytes,4096,
                                  (struct scanout_space_range){1,1}));
    scanout_interval_release(&independent);
    assert(display_access_release(&exclusion,true));
}
static uint64_t allocate(void *ctx,uint32_t pages) {
    assert(ctx==&model && pages==model.memory_pages);model.allocations++;
    uint64_t p=model.physical;model.physical+=(uint64_t)pages*4096;return p;
}
static bool aperture_held(void *ctx)
{
    assert(ctx == &model);
    return display_access_held(&exclusion) && (!inherited_plane_entry || panel_preserved());
}
static bool read_aperture_entry(void *ctx, uint32_t index, uint64_t *pte)
{
    assert(ctx == &model && index < SCANOUT_SPACE_PAGES);
    *pte = table[index];
    return true;
}

struct ggtt_survey_fixture {
    unsigned reads;
    bool tail_alias;
};

static bool ggtt_survey_held(void *ctx)
{
    const struct ggtt_survey_fixture *fixture = ctx;
    return fixture->reads <= 1048576;
}

static bool ggtt_survey_entry(void *ctx, uint32_t index, uint64_t *pte)
{
    struct ggtt_survey_fixture *fixture = ctx;
    assert(index == fixture->reads++);
    *pte = fixture->tail_alias && index == 1048575 ? 0x1001001 : 0x8c001001;
    return true;
}

static int ggtt_table_survey(const char *mode)
{
    struct ggtt_survey_fixture fixture = {0};
    assert(!intel_bdw_ggtt_table_clear(0x800000 - 8, 0x1000000, 2, &fixture,
                                      ggtt_survey_held, ggtt_survey_entry));
    assert(!fixture.reads);
    assert(intel_bdw_ggtt_table_clear(0x800000, 0x1000000, 2, &fixture,
                                     ggtt_survey_held, ggtt_survey_entry));
    assert(fixture.reads == 1048576);
    fixture = (struct ggtt_survey_fixture){.tail_alias = true};
    assert(!intel_bdw_ggtt_table_clear(0x800000, 0x1000000, 2, &fixture,
                                      ggtt_survey_held, ggtt_survey_entry));
    assert(fixture.reads == 1048576);
    printf("PASS %s\n", mode);
    return 0;
}
static bool backing(void *ctx,uint64_t pa,uint32_t pages) {
    assert(ctx==&model);
    return pages==model.memory_pages && !(pa&4095) && pa>=0x1000000 && pa<model.physical &&
        (manifest.first < manifest.aperture_bytes / 4096 ||
         intel_bdw_ggtt_aperture_clear(manifest.aperture_bytes, pa, pages, ctx,
                                      aperture_held, read_aperture_entry));
}
static bool release(void *ctx,uint64_t pa,uint32_t pages) {
    assert(backing(ctx,pa,pages));model.releases++;return true;
}
static bool encode(void *ctx,uint64_t pa,uint64_t *out) {
    assert(ctx==&model);*out=pa|1;return true;
}
static bool guard(void *ctx) {assert(ctx==&model);return scanout_transfer_check(&transfer,&token);}
static bool read_entry(void *ctx,uint32_t index,uint64_t *out) {
    assert(ctx==&model && index>=model.first && index<model.first+model.pages);model.reads++;*out=table[index];return true;
}
/* The native QWord store runs against a page-aligned register image. Only
 * the machine-specific kernel-root and cache checks are substituted here. */
bool intel_cache_probe_uc_page(uint64_t physical) {
    return physical == manifest.mmio+0x811000 && strcmp(page_failure,"cache");
}
bool intel_cache_probe_owned_pte_uc(uint64_t physical) {
    return physical==0xc0818000 && manifest.first==12291;
}
bool vmm_diagnostic_kernel_alias(uint64_t root,uint64_t va,uint64_t pa,uint32_t pages,unsigned bits,
                                 struct vmm_alias_observation *out,struct vmm_range_observation *unused) {
    assert(!unused && pages==1 && bits==39);
    if(root!=4096 || va!=expected_alias() || pa!=expected_register())return false;
    *out=(struct vmm_alias_observation){.pages=1,.leaves=1,.pat_index=2,.writable=1,.no_execute=1,.leaf_sizes=1};
    ++store_alias_walks;
    if(!strcmp(page_failure,"alias"))out->user=1;
    if(!strcmp(page_failure,"late-alias") && store_alias_walks==2)out->no_execute=0;
    if(!strcmp(page_failure,"foreign") && store_alias_walks==1)table[manifest.first]^=1ull<<36;
    if(!strcmp(page_failure,"deadline") ||
       (!strcmp(page_failure,"late-deadline") && store_alias_walks==2))
        model.time+=SCANOUT_PUBLISH_DEADLINE_US+1;
    return true;
}
static unsigned traffic_reads,block_requests,block_releases,l3_reads,request_reads;
static uint32_t last_traffic_register;
static bool block_revoked,block_active,retire_reentered;
static bool baseline_l3_sampled, rollback_media_sampled, acquisition_eco_sampled;
static uint64_t held_block(const struct scanout_transfer *t,const struct scanout_publication *p) {
    assert(t==&transfer && p==&a.publication);
    if (!block_active || block_revoked || !strcmp(page_failure,"no-block") ||
        (!strcmp(page_failure,"lost-block") && traffic_reads>=6)) return 0;
    return !strcmp(page_failure,"new-block") ? 2 : 1;
}
static enum intel_gt_write request_block(const struct scanout_transfer *t,const struct scanout_publication *p,uint64_t *epoch) {
    assert(!intel_bdw_bcs_port_claim(&model) && !intel_bdw_bcs_port_release(&model));
    assert(t==&transfer && p==&a.publication && borrower && !block_active && !block_requests);
    assert(table[manifest.first]==input[0] && p->state==PUB_WRITING);
    if (!strcmp(page_failure,"frozen-request")) model.stuck=true;
    ++block_requests;
    block_active=true;
    *epoch=1;
    return !strcmp(page_failure,"uncertain-request") ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}
static enum intel_gt_write release_block(const struct scanout_transfer *t,const struct scanout_publication *p,uint64_t epoch) {
    assert(!intel_bdw_bcs_port_claim(&model) && !intel_bdw_bcs_port_release(&model));
    assert(t==&transfer && p==&a.publication && borrower && block_active && !block_releases);
    assert(epoch==1 && p->state==PUB_RELEASING && p->busy && a.busy && !model.releases);
    assert(p->space->leases[p->range.slot].use==SPACE_EXPOSED);
    assert(table[manifest.first]==input[0] && cached_translation==input[0]);
    if (!strcmp(page_failure,"reenter")) {
        assert(!scanout_memory_close(&a,&at));
        assert(!scanout_publish_restore(&a.publication,&a.publication_token));
        assert(!scanout_transfer_close(&transfer,&token));
        retire_reentered=true;
    }
    if (!strcmp(page_failure,"owned-mmio-reopen-pte")) table[manifest.first]=a.entries[0];
    if (!strcmp(page_failure,"owned-mmio-reopen-owner")) ++model.source_epoch;
    if (!strcmp(page_failure,"frozen-release")) model.stuck=true;
    ++block_releases;
    block_active=!strcmp(page_failure,"still-held");
    return !strcmp(page_failure,"uncertain-release") ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}
/* Keep the System Agent request distinct from PTE readback and the
 * publisher's reader check. Each store must do read -> request -> read. */
static unsigned ggtt_phase, ggtt_posts;
static enum intel_gt_write invalidate_ggtt(const struct scanout_transfer *t,
        const struct scanout_publication *p, uint64_t epoch, uint32_t offset, uint32_t value) {
    assert(t==&transfer && p==&a.publication && offset==0x101008 && value==1);
    assert(epoch==1 && block_active && borrower && ggtt_phase==1);
    assert(table[manifest.first]==(p->state==PUB_RESTORING?p->before[0]:p->after[0]));
    assert(cached_translation!=table[manifest.first]);
    ggtt_phase=2;
    if (!strcmp(page_failure,"sa-no-write")) return GT_WRITE_NONE;
    if (!strcmp(page_failure,"sa-uncertain")) return GT_WRITE_UNCERTAIN;
    if (!strcmp(page_failure,"sa-lost-hold")) block_revoked=true;
    if (!strcmp(page_failure,"sa-expired")) model.time+=SCANOUT_PUBLISH_DEADLINE_US+1;
    return GT_WRITE_DONE;
}

static uint32_t selector = 0x43001122u;
static enum intel_gt_write select_l3(const struct scanout_transfer *t,uint32_t from,uint32_t to) {
    assert(t==&transfer && borrower && selector==from && ((from^to)&~(15u<<24))==0);
    if (!strcmp(page_failure,"l3-steering")) return GT_WRITE_NONE;
    selector=to;
    if (!strcmp(page_failure,"l3-unposted")) selector=from;
    return GT_WRITE_DONE;
}
static bool traffic_word(const struct scanout_transfer *t,uint32_t offset,uint32_t *word) {
    assert(t==&transfer);
    ++traffic_reads;
    uint32_t previous = last_traffic_register;
    last_traffic_register = offset;
    if (block_releases && !strcmp(page_failure,"read-failed")) return false;
    if (offset==0x8038 && !strcmp(page_failure,"unfilled-l3")) return true;
    switch(offset) {
    case INTEL_GGTT_INVALIDATE_REGISTER:
        assert(block_active && borrower);
        if (ggtt_phase==0) {
            assert(cached_translation==table[manifest.first]);
            ggtt_phase=1;
            *word=!strcmp(page_failure,"sa-preflight");
        } else {
            assert(ggtt_phase==2 && cached_translation!=table[manifest.first]);
            if (!strcmp(page_failure,"sa-read-error")) return false;
            *word=!strcmp(page_failure,"sa-bad-post");
            if (!*word) {
                ggtt_phase=0;
                ++ggtt_posts;
                if (strcmp(page_failure,"invalidate")) cached_translation=table[manifest.first];
            }
        }
        break;
    case 0x8108:
        if (!strcmp(page_failure,"owned-mmio-unreadable-reset") && ggtt_phase==1) return false;
        *word = 0;
        if ((!strcmp(page_failure,"owned-mmio-admission-reset") && !block_active) ||
            (!strcmp(page_failure,"owned-mmio-acquire-reset") && block_active && l3_reads==1) ||
            (!strcmp(page_failure,"owned-mmio-store-reset") && ggtt_phase==1) ||
            (!strcmp(page_failure,"owned-mmio-rollback-reset") && a.publication.state==PUB_RESTORING && ggtt_phase==1) ||
            (!strcmp(page_failure,"owned-mmio-reopen-reset") && block_releases))
            *word = 1u<<10;
        break;
    case 0x8014:
        *word = block_active ? 0 : 0x10;
        if (!strcmp(page_failure,"pre-store-widi") && ggtt_phase==1) *word=0x10;
        if (!strcmp(page_failure,"sa-store-widi") && ggtt_phase==1 &&
            table[manifest.first]!=cached_translation) *word=0x10;
        if (block_active && !strcmp(page_failure,"sa-post-widi") &&
            ggtt_posts==a.publication.writes) *word=0x10;
        if (block_active && !strcmp(page_failure,"widi-open")) *word = 0x10;
        if (block_active && (!strcmp(page_failure,"widi-idle") ||
            (!strcmp(page_failure,"widi-early-ack") && l3_reads==1))) *word = 1;
        if (block_active && !strcmp(page_failure,"widi-reopened") && l3_reads==2) *word = 0x10;
        if (block_releases && !strcmp(page_failure,"widi-stuck")) *word = 0;
        break;
    case 0xfdc: *word=selector; break;
    case 0x138064:
        *word=!strcmp(page_failure,"l3-off") || (!strcmp(page_failure,"l3-power-lost") &&
            ((selector>>24)&15)==5) ? 1u : 3u;
        break;
    case 0xb11c: {
        unsigned slice=(selector>>26)&3u, bank=(selector>>24)&3u;
        char narrow[32], missing[32];
        snprintf(narrow,sizeof(narrow),"l3-narrow-%u-%u",slice,bank);
        snprintf(missing,sizeof(missing),"l3-missing-%u-%u",slice,bank);
        if (!strcmp(page_failure,missing)) return true;
        *word = !strcmp(page_failure,narrow) || (block_active && slice==1 && bank==3 &&
            !strcmp(page_failure,"changed-policy")) ? 16u : 1u;
        break;
    }
    case 0x9120: *word=(!strcmp(page_failure,"slice-mask")?1u:3u)<<25; break;
    case 0x42014:
        *word=(!strcmp(page_failure,"wireless-fuse-lost")) ? 0 : 0x20100042;
        break;
    case 0x70080: *word=!strcmp(page_failure,"owned-mmio-cursor"); break;
    case 0x70280: *word=!strcmp(page_failure,"owned-mmio-sprite")?1u<<31:0; break;
    case 0x70180:
        *word=!strcmp(page_failure,"plane-off")?0:1u<<31; break;
    case 0x7019c: case 0x701ac:
        *word=0x00100000;
        if (!strcmp(page_failure,"sa-post-plane") && ggtt_posts==a.publication.writes) *word+=4096;
        if (block_active && !strcmp(page_failure,"plane-moved")) *word+=4096;
        if (offset==0x7019c && !strcmp(page_failure,"queued-flip")) *word+=4096;
        if (block_releases && !strcmp(page_failure,"display-changed")) *word+=4096;
        break;
    case 0x12870: case 0x12878: case 0x1c870: case 0x1c878:
        *word=!strcmp(page_failure,"media-busy") ? 0x10000 : 0; break;
    case 0x8000: case 0x8004: case 0x8008: case 0x800c: case 0x8010: {
        /* The last engine closes on the third packet, while L3 is low. */
        *word=(!block_active || !strcmp(page_failure,"engine-go") ||
               (offset==0x8010 && l3_reads<=2)) ? 0x10 : 0x20;
        char early_ack[32];
        snprintf(early_ack,sizeof(early_ack),"engine-early-ack-%u",(offset-0x8000)/4);
        if (block_active && l3_reads==1 && !strcmp(page_failure,early_ack)) *word=0x21;
        if (!strcmp(page_failure,"sa-post-engine") && ggtt_posts==a.publication.writes) *word=0x10;
        if (block_releases && offset==0x8010 && !strcmp(page_failure,"engine-stuck")) *word=0x20;
        break;
    }
    case 0x8040: *word=strcmp(page_failure,"gam-busy")!=0; break;
    case 0x8038:
        if(!block_active){
            *word=(block_releases && !strcmp(page_failure,"unsettled-l3")) ? 2u : !strcmp(page_failure,"stale-l3");
            break;
        }
        ++l3_reads;
        if (!strcmp(page_failure,"l3-unblock")) *word=2;
        else if (!strcmp(page_failure,"owned-mmio-l3-before-engines")) *word=l3_reads==2;
        else *word=l3_reads==4 && strcmp(page_failure,"missing-l3");
        if (!strcmp(page_failure,"owned-mmio-l3-stale-closed")) *word=1;
        if (!strcmp(page_failure,"owned-mmio-l3-widi-edge") && l3_reads==2) *word=1;
        if (!strcmp(page_failure,"sa-post-l3") && ggtt_posts==a.publication.writes) *word=2;
        break;
    case 0x40d0: *word=(!block_active && !strcmp(page_failure,"air-post-reset")) ? 0x7fff :
        ((!block_active || !strcmp(page_failure,"gam-request")) ? 0x5f : 0);
        if (block_active && !strcmp(page_failure,"engine-reset-reason")) *word |= 1u << 11;
        break;
    case 0x8028: *word=(!block_active || !strcmp(page_failure,"gam-response")) ? 0x5f : 0; break;
    default: assert(0); return false;
    }
    /* Exercise a pulse before WiDi closes and a valid pulse that follows
     * a fully closed, low sample after WiDi closes. */
    if (block_active && (!strcmp(page_failure,"owned-mmio-l3-before-widi") ||
                         !strcmp(page_failure,"owned-mmio-l3-before-widi-response") ||
                         !strcmp(page_failure,"owned-mmio-l3-across-widi") ||
                         !strcmp(page_failure,"owned-mmio-l3-after-widi"))) {
        if (!l3_reads && (offset==0x8028 || (offset==0x40d0 &&
            strcmp(page_failure,"owned-mmio-l3-before-widi-response")))) *word |= 1u<<6;
        if (request_reads==1 && offset==0x8014) *word=0x10;
        if (offset==0x8038 && l3_reads==1) *word=strcmp(page_failure,"owned-mmio-l3-after-widi")!=0;
        if (offset==0x8038 && l3_reads==2 && !strcmp(page_failure,"owned-mmio-l3-across-widi")) *word=1;
    }
    if (block_active && !strcmp(page_failure,"owned-mmio-l3-widi-edge") &&
        l3_reads==2 && previous==0x8038 && offset==0x8014) *word=0x10;
    if (block_active && !strcmp(page_failure,"owned-mmio-acquire-reopen")) {
        if (acquisition_eco_sampled && offset==0x40d0) *word|=1u<<6;
        acquisition_eco_sampled = offset==0x8040 && l3_reads==2;
    }
    if (!strcmp(page_failure,"owned-mmio-admission-drift") && !block_active) {
        if (offset==0x8038) baseline_l3_sampled=true;
        if (offset==0x40d0 && baseline_l3_sampled) *word=0;
    }
    if (!strcmp(page_failure,"rollback-early-open")) {
        if (offset==0x12870) rollback_media_sampled=true;
        if (offset==0x40d0 && !rollback_media_sampled) *word=0x5f;
    }
    /* Air7,2 with independently queued i915 work and five parked engines. */
    if (!strcmp(page_failure,"owned-mmio-parked-queues")) {
        if (offset==0x40d0) *word=0xff;
        if (offset==0x8028) *word=0x7f;
        if (offset==0x8000) *word=0xc00010;
        if (offset>=0x8004 && offset<=0x8010) *word=0x10;
        if (offset==0x8014) *word=0x1f;
        if (offset==0x8038) *word=0;
    }
    if (block_active && offset==0x40d0) ++request_reads;
    if (block_active && request_reads==1) {
        if (!strcmp(page_failure,"owned-mmio-premature-widi-response")) {
            if(offset==0x40d0)*word|=1u<<6;
            if(offset==0x8014)*word=0x10;
        }
        if (!strcmp(page_failure,"l3-before-request")) {
            if (offset==0x40d0 || offset==0x8028) *word=0x5f;
            if (offset>=0x8000 && offset<=0x8014) *word=0x10;
            if (offset==0x8038) *word=1;
        }
        static const struct { const char *mode; uint32_t bit, message; } early[]={
            {"rcs-before-request",0,0x8000}, {"vcs0-before-request",1,0x8004},
            {"vcs1-before-request",2,0x8008}, {"bcs-before-request",4,0x800c},
            {"vecs-before-request",3,0x8010}, {"widi-before-request",6,0x8014}
        };
        for (unsigned i=0;i<sizeof(early)/sizeof(early[0]);++i) {
            if (strcmp(page_failure,early[i].mode)) continue;
            if (offset==0x40d0 || offset==0x8028) *word |= 1u<<early[i].bit;
            if (offset==early[i].message) *word=offset==0x8014 ? 0 : 0x20;
        }
    }
    return true;
}
static const struct intel_bdw_scanout_traffic traffic_io={
    .held_epoch=held_block,.read=traffic_word,.select_l3=select_l3,
    .request=request_block,.release=release_block,.invalidate_ggtt=invalidate_ggtt
};
static bool write_test_page(void *ctx,uint32_t index,uint64_t value) {
    assert(ctx==&model);
    store_alias_walks=0;
    traffic_reads=0;
    bool ok=intel_bdw_scanout_store_test_page(&a,&at,&transfer,&token,traffic_io,&cpu_guard,4096,
                                             (uintptr_t)&table[manifest.first],index,value);
    if(ok)++model.writes;
    return ok;
}
static bool write_entry(void *ctx,uint32_t index,uint64_t value) {
    assert(ctx==&model && index>=model.first && index<model.first+model.pages);table[index]=value;
    return ++model.writes!=model.write_fail;
}
static bool flush(void *ctx) {assert(ctx==&model);model.flushes++;return true;}
static bool flush_test_page(void *ctx) {
    assert(ctx==&model);
    const struct scanout_publication *p=&a.publication;
    bool restore=p->state==PUB_RESTORING;
    uint64_t expected=restore?p->before[0]:p->after[0];
    assert(table[manifest.first]==expected && ggtt_phase==0 && ggtt_posts==(restore?2u:1u));
    ++model.flushes;
    return cached_translation==expected;
}
static bool readers(void *ctx,const struct scanout_publication *publication) {
    assert(ctx==&model && (publication==&a.publication || publication==&b.publication));
    model.checked_publication=publication;
    ++model.retirement_checks[publication==&b.publication];
    if(publication==&a.publication && publication->state==PUB_RESTORING) {
        if(a.publication.release_hold)assert(!a.publication.release_hold(&a.publication));
        if(release_failure)page_failure=release_failure;
        if(!strcmp(page_failure,"owned-mmio-retire-pte"))table[manifest.first]=a.entries[0];
        if(!strcmp(page_failure,"retirement-block"))block_revoked=true;
        if(!strcmp(page_failure,"gpu-only-alias-after-restore"))
            table[SCANOUT_SPACE_PAGES-1] = a.physical | 1;
    }
    return !model.pending && publication->range.first!=model.live_scanout_slot;
}
static struct scanout_memory_binding binding(void) {
    return (struct scanout_memory_binding){&model,encode,{&model,guard,read_entry,write_entry,flush,readers,now}};
}

static void driver_transfer(const char *mode) {
    static struct scanout_interval owner;
    struct scanout_interval seed={0}, earlier={0};
    struct scanout_space_range owned={12288,4}, imported={8704,2048};
    const uint32_t page=owned.first+1;
    model.first=manifest.first=page;
    model.pages=manifest.pages=model.memory_pages=1;
    input[0]=table[page]=0x200200001ull;
    inherited_plane_slot=active_plane_slot=8192;
    inherited_plane_entry=table[active_plane_slot];
    assert(scanout_interval_protect_boot_framebuffer(manifest.mmio,manifest.aperture,
                                                     manifest.aperture_bytes,manifest.fence_end));
    assert(scanout_interval_import_firmware(&firmware,manifest.mmio,manifest.aperture,
                                            manifest.aperture_bytes,manifest.fence_end,imported));
    assert(scanout_interval_claim_driver(&owner,&model,manifest.mmio,manifest.aperture,
                                         manifest.aperture_bytes,manifest.fence_end,owned));
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
    assert(scanout_interval_borrow_driver(&earlier,&owner,&model,(struct scanout_space_range){owned.first,1}));
    assert(!scanout_interval_seal_driver(&earlier,&owner,&model));
    assert(!scanout_interval_confirm_driver_seed(&earlier,&owner,&model));
    assert(!scanout_interval_borrow_driver(&seed,&owner,&model,owned));
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
    scanout_interval_release(&earlier);
    assert(scanout_interval_borrow_driver(&seed,&owner,&model,owned));
    assert(!scanout_interval_confirm_driver_seed(&seed,&owner,&model));
    assert(scanout_interval_seal_driver(&seed,&owner,&model));
    ++owner.pages.pages;
    ++seed.pages.pages;
    assert(!scanout_interval_confirm_driver_seed(&seed,&owner,&model));
    owner.pages = seed.pages = owned;
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
    if (!strcmp(mode,"driver-transfer-unverified")) {
        scanout_interval_release(&seed);
        scanout_interval_release(&owner);
        assert(scanout_interval_held(&owner,manifest.mmio,manifest.aperture,
                                     manifest.aperture_bytes,manifest.fence_end,owned));
        assert(!scanout_interval_borrow_driver(&earlier,&owner,&model,(struct scanout_space_range){page,1}));
        assert(!scanout_interval_confirm_driver_seed(&seed,&owner,&model));
        assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
        assert(!pool.epoch && !token.object && !model.writes && panel_preserved());
        assert(display_access_release(&exclusion,true));
        return;
    }
    struct scanout_interval copied_seed=seed;
    assert(!scanout_interval_confirm_driver_seed(&copied_seed,&owner,&model));
    assert(scanout_interval_confirm_driver_seed(&seed,&owner,&model));
    assert(!scanout_interval_confirm_driver_seed(&seed,&owner,&model));
    scanout_interval_release(&seed);
    ++owner.pages.pages;
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
    owner.pages = owned;

    struct scanout_interval cloned=owner;
    struct scanout_transfer_manifest other=manifest;
    other.mmio+=4096;
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&other,&owner,&model,&token));
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&spaces,&token));
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&cloned,&model,&token));
    other=manifest;
    other.first=owned.first+owned.pages;
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&other,&owner,&model,&token));
    assert(!pool.epoch && !token.object && !model.writes);
    expect_conflict(manifest);

    struct scanout_transfer_manifest observed=manifest;
    observed.assurances=0;
    assert(scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&observed,&owner,&model,&token));
    assert(transfer.interval.lender==&owner && !transfer.space.object && !display_access_release(&exclusion,true));
    assert(!scanout_transfer_activate(&transfer,&token,&spaces,&observed,provider()) && !model.calls[TRANSFER_ADMIT]);
    assert(!scanout_transfer_reserve_driver(&contender,&contender_pool,&exclusion,&manifest,&owner,&model,&token));
    scanout_interval_release(&owner);
    assert(scanout_interval_held(&owner,manifest.mmio,manifest.aperture,
                                 manifest.aperture_bytes,manifest.fence_end,owned));

    model.fail=!strcmp(mode,"driver-transfer-provider-refused");
    bool admitted=scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider());
    assert(admitted!=model.fail);
    if(!admitted) {
        assert(transfer.state==TRANSFER_FAULT && transfer.pinned && !model.writes && table[page]==input[0]);
        assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&exclusion,true));
        assert(panel_preserved());
        return;
    }

    struct scanout_memory_layout layout;
    assert(scanout_memory_layout(1,1,64,false,&layout));
    assert(scanout_memory_create(&a,&memories,7,&layout,0x100000000ull,
        (struct scanout_memory_io){&model,allocate,backing,release},&at));
    assert(scanout_memory_prepare(&a,&at,&transfer.space,&publications,1,binding()));
    assert(a.range.first==page && scanout_memory_apply(&a,&at) && table[page]==(a.physical|1));
    assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&exclusion,true));
    bool lost_scope = !strcmp(mode,"driver-transfer-seed-scope-lost");
    bool replaced_loan = !strcmp(mode,"driver-transfer-loan-replaced");
    if (lost_scope || replaced_loan) {
        if (lost_scope) ++owner.pages.pages;
        else {
            scanout_interval_release(&transfer.interval);
            assert(scanout_interval_borrow_driver(&transfer.interval,&owner,&model,
                                                   (struct scanout_space_range){page,1}));
        }
        assert(!scanout_transfer_check(&transfer,&token) && transfer.pinned);
        assert(!scanout_memory_close(&a,&at));
        assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&exclusion,true));
        assert(!model.releases && model.writes==1 && table[page]==(a.physical|1) && panel_preserved());
        return;
    }
    model.pending=true;
    assert(!scanout_memory_close(&a,&at) && !model.releases && table[page]==(a.physical|1));
    assert(!scanout_transfer_close(&transfer,&token) && panel_preserved());
    model.pending=false;
    assert(scanout_memory_close(&a,&at) && model.releases==1 && model.writes==2 && model.flushes==2);
    assert(scanout_transfer_close(&transfer,&token) && panel_preserved() && table[page]==input[0]);
    scanout_interval_release(&owner);
    assert(scanout_interval_held(&owner,manifest.mmio,manifest.aperture,
                                 manifest.aperture_bytes,manifest.fence_end,owned));
    assert(scanout_interval_held(&firmware,manifest.mmio,manifest.aperture,
                                 manifest.aperture_bytes,manifest.fence_end,imported));
    assert(display_access_release(&exclusion,true));
}

static bool prepare_memory(struct scanout_memory *m,struct scanout_memory_token *out,uint32_t tail_pages) {
    struct scanout_memory_layout layout;
    assert(model.memory_pages==1?scanout_memory_layout(1,1,64,false,&layout):
        scanout_memory_layout(1440,900,6144,model.memory_pages!=1478,&layout));
    assert(scanout_memory_create_with_tail(m,&memories,7,&layout,tail_pages,0x100000000ull,
        (struct scanout_memory_io){&model,allocate,backing,release},out));
    if(model.memory_pages==1 && manifest.pages==1) {
        struct scanout_publish_io io=binding().publication;
        io.write=write_test_page;
        io.flush=flush_test_page;
        cached_translation=table[8704];
        return intel_bdw_scanout_prepare_test_page(m,out,&transfer,&token,&publications,io);
    }
    if(tail_pages) {
        struct scanout_publish_io io=binding().publication;
        return intel_bdw_scanout_prepare(m,out,&transfer,&token,&publications,io);
    }
    return scanout_memory_prepare(m,out,&transfer.space,&publications,tail_pages?64:1,binding());
}
/* Model visible pixels through X tiles with no address swizzle in this
 * fixture. CRC-32 distinguishes its images; the hardware tap has its own
 * polynomial. The expected checksum never consults a page-table entry. */
static uint32_t image[1484][1024], crc_table[256];
static uint32_t staging[900][1472];
static uint64_t front_entries[1484], scanout_entries[1484];
static bool lose_install_invalidation;
static unsigned mapped_updates;

static bool update_pixels(void *ctx, uint64_t physical, uint64_t bytes)
{
    struct scanout_reader reader = {0};
    assert(ctx == &model && a.busy && a.publication.busy);
    assert(physical == a.physical && bytes == sizeof(image));
    assert(!scanout_publish_pin_reader(&a.publication, &a.publication_token, &reader));
    assert(!scanout_memory_close(&a, &at));
    ++mapped_updates;
    return intel_bdw_scanout_copy_xrgb8888(&a.layout, image, bytes, staging,
                                          sizeof(staging), sizeof(staging[0]));
}

static bool flush_scanout(void *ctx)
{
    if (!flush(ctx)) return false;
    if (!lose_install_invalidation || a.publication.state == PUB_RESTORING) {
        for (unsigned i = 0; i < a.publication.pages; ++i)
            scanout_entries[i] = table[a.publication.range.first + i];
    }
    return true;
}

static bool write_gpu_scanout(void *ctx, uint32_t index, uint64_t value)
{
    assert(ctx == &model);
    uintptr_t alias = (uintptr_t)&table[index & ~511u];
    if (index == a.publication.range.first) {
        uint64_t before = table[index];
        assert(!intel_bdw_scanout_store_gpu_entry(&a,&at,&transfer,&token,&cpu_guard,4096,alias+4096,index,value));
        assert(!intel_bdw_scanout_store_gpu_entry(&a,&at,&transfer,&token,&cpu_guard,4096,alias,index,value^4096));
        assert(table[index] == before);
    }
    if (!intel_bdw_scanout_store_gpu_entry(&a,&at,&transfer,&token,&cpu_guard,4096,alias,index,value)) return false;
    ++model.writes;
    return true;
}

static uint32_t image_crc(const uint64_t *entries)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned y=0; y<900; ++y) {
        for (unsigned x=0; x<1440; ++x) {
            unsigned tile = (y/8)*12 + x/128;
            unsigned word = (y%8)*128 + x%128;
            uint32_t pixel = staging[y][x];
            if (entries) {
                uint64_t pte = entries[tile];
                assert((pte & 4095) == 1);
                if (pte >= a.physical && (pte - a.physical) / 4096 < a.layout.pages) {
                    pixel = image[(pte - a.physical) / 4096][word];
                } else {
                    /* Firmware backing has its own pixels. The virtual
                     * address alone says nothing about which image is live. */
                    pixel = ((uint32_t)(pte >> 12) << 10) ^ word ^ 0x5a35a000u;
                }
            }
            for (unsigned byte=0; byte<4; ++byte) {
                crc = crc_table[(crc ^ pixel) & 255] ^ (crc >> 8);
                pixel >>= 8;
            }
        }
    }
    return ~crc;
}
static uint32_t scan_crc(uint32_t base)
{
    for (unsigned i = 0; i < a.publication.pages; ++i)
        assert(table[i] == front_entries[i]);
    if (!base) return image_crc(front_entries);
    assert(base == a.publication.range.first * 4096u);
    /* A close racing active scanout seals the mapping. Even hardware reporting
     * idle cannot restore it until this registered reader actually returns. */
    struct scanout_reader late={0};
    uint32_t writes=a.publication.writes;
    assert(a.publication.readers);
    assert(!scanout_memory_close(&a,&at));
    assert(a.closing && a.publication.closing && !model.releases &&
           a.publication.writes==writes && a.publication.state==PUB_PUBLISHED);
    assert(!scanout_publish_pin_reader(&a.publication,&a.publication_token,&late));
    return image_crc(scanout_entries);
}
static bool display_mapping_held(void)
{
    return a.state==MEM_GPU && a.publication.state==PUB_PUBLISHED &&
           transfer.state==TRANSFER_ACTIVE && guard(&model);
}
bool test_flip_on_published_surface(struct scanout_memory *,const struct scanout_memory_token *,bool,bool,bool (*)(void),
                                    uint32_t (*)(uint32_t),uint32_t,uint64_t);

bool test_flip_on_existing_surface(struct bdw_flip_trial *, const void *,
    uint32_t, uint32_t, bool, bool, bool (*)(void), uint32_t (*)(uint32_t), bool (*)(const struct bdw_flip_trial_io *));

static struct bdw_existing_flip existing;
static uint32_t existing_pixels[BDW_EXISTING_BYTES / 4], existing_backup[BDW_EXISTING_BYTES / 4];
static const char *existing_mode;
static unsigned existing_maps, existing_unmaps, existing_drains, existing_pte_reads;
static bool existing_cpu;
static uint32_t existing_display_crc;

static bool existing_is(const char *mode)
{
    return !strcmp(existing_mode, mode);
}

static bool existing_pte(void *ctx, uint32_t index, uint64_t *value)
{
    assert(ctx && index >= BDW_EXISTING_SLOT && index - BDW_EXISTING_SLOT < BDW_EXISTING_PAGES);
    ++existing_pte_reads;
    *value = table[index];
    return true;
}

static volatile uint32_t *existing_map(void *ctx, uint64_t bar, uint64_t physical, uint32_t bytes)
{
    assert(ctx && bar == 0xb3040000 && physical == 0x8f041000 && bytes == sizeof(existing_pixels));
    assert(!existing_cpu && transfer.pinned && !display_access_allowed());
    ++existing_maps;
    if (existing_is("cpu-refused")) return NULL;
    assert(existing_drains == (existing.painted ? 2u : 1u));
    existing_cpu = true;
    return existing_pixels;
}

static bool existing_unmap(void *ctx, volatile uint32_t *address, uint32_t bytes)
{
    assert(ctx && address == existing_pixels && bytes == sizeof(existing_pixels) && existing_cpu);
    ++existing_unmaps;
    existing_cpu = false;
    return true;
}

static uint32_t existing_crc(bool solid)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned y = 0; y < 900; ++y)
        for (unsigned x = 0; x < 1440; ++x) {
            unsigned tile = (y / 8) * 12 + x / 128;
            unsigned word = (y % 8) * 128 + x % 128;
            uint32_t pixel = solid ? 0x00306090 : existing_pixels[tile * 1024 + word];
            for (unsigned byte = 0; byte < 4; ++byte) {
                crc = crc_table[(crc ^ pixel) & 255] ^ (crc >> 8);
                pixel >>= 8;
            }
        }
    return ~crc;
}

static bool existing_visible(void *ctx, bool restoring)
{
    assert(ctx && existing_cpu && (existing_maps == (restoring ? 2u : 1u)));
    if (!restoring && existing_is("lost-owner")) model.fail = true;
    if (restoring && existing_is("restore-invisible")) return false;
    if (restoring || !existing_is("stale-image")) existing_display_crc = existing_crc(false);
    return true;
}

static bool existing_held(void)
{
    assert(!existing_cpu && transfer.pinned);
    struct scanout_space_token competitor = {0};
    assert(!scanout_space_reserve(&transfer.space, transfer.owner, transfer.arena_epoch, 1, 1, &competitor));
    return scanout_transfer_check(&transfer, &token);
}

static uint32_t existing_scan(uint32_t base)
{
    assert(!base || base == 0x03040000);
    assert(!existing_cpu);
    return base ? existing_display_crc : 0x12344321u;
}

static bool existing_retired(void *ctx)
{
    assert(ctx && !existing_cpu && (existing.flip.original_restored || !existing.flip.forward.p.attempts));
    ++existing_drains;
    if (existing_drains == 1) {
        if (existing_is("prior-retirement-drift")) table[manifest.first + manifest.pages - 1] ^= 4096;
        return !existing_is("prior-reader-pending");
    }
    return !existing_is("reader-pending");
}

static bool run_existing(const struct bdw_flip_trial_io *flip)
{
    const struct bdw_existing_flip_io io = {flip->plane.ctx, existing_pte, existing_map,
        existing_unmap, existing_visible, existing_retired};
    uint32_t expected = existing_is("forward-refused") ? 0x12344321u : existing_crc(true);
    return intel_bdw_existing_flip_run(&existing, &transfer, &token, &io, flip, expected,
                                       existing_backup, sizeof(existing_backup));
}

static void init_existing_pixels(void)
{
    for (unsigned i = 0; i < 256; ++i) {
        uint32_t crc = i;
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        crc_table[i] = crc;
    }
    for (unsigned i = 0; i < sizeof(existing_pixels) / 4; ++i) existing_pixels[i] = i ^ 0xabcdefu;
    existing_display_crc = existing_crc(false);
}

static struct bdw_fenced_flip fenced;

static bool fenced_panel_held(void)
{
    return !existing_cpu && display_access_pinned(&exclusion) && !model.fail;
}

static uint64_t fenced_generation(void *ctx, const struct display_access_token *display)
{
    assert(ctx && display->owner == exclusion.owner && display->epoch == exclusion.epoch);
    assert(display_access_pinned(display) && !display_access_release(display, true));
    assert(scanout_boot_gate_held(&fenced, fenced.boot_gate));
    assert(!scanout_boot_gate_enter(ctx, manifest.mmio, manifest.aperture,
                                    manifest.aperture_bytes, manifest.fence_end));
    if (existing_is("no-grant")) return 0;
    if (existing_is("owner-after-map") && existing_cpu) return 8;
    if (existing_is("owner-after-visible") && model.fail) return 8;
    return 7;
}

static bool fenced_register(void *ctx, uint32_t reg, uint32_t *value)
{
    assert(ctx && reg >= 0x100000 && reg < 0x100100 && !(reg & 3));
    *value = reg == 0x100000 ? 1 : reg == 0x100004 ? 0x021ff02fu : 0;
    if (existing_is("fence-drift") && existing_cpu && reg == 0x1000f8) *value = 1;
    return true;
}

static bool fenced_pte(void *ctx, uint32_t index, uint64_t *value)
{
    assert(ctx && (index < BDW_EDP_BACKING_PAGES ||
        (index >= BDW_EDP_FENCED_SLOT && index - BDW_EDP_FENCED_SLOT < BDW_EDP_BACKING_PAGES)));
    ++existing_pte_reads;
    *value = table[index];
    return true;
}

static volatile uint32_t *fenced_map(void *ctx, uint64_t bar, uint64_t physical, uint32_t bytes)
{
    assert(ctx && bar == 0xb1080000 && physical == 0x8d081000 && bytes == 1356 * 4096);
    assert(fenced_panel_held() && existing_drains == existing_maps + 1);
    assert(intel_bdw_fenced_flip_drained(&fenced));
    ++existing_maps;
    existing_cpu = true;
    if (existing_is("map-tail-drift")) table[BDW_EDP_FENCED_SLOT + BDW_EDP_BACKING_PAGES - 1] ^= 4096;
    return existing_pixels;
}

static bool fenced_unmap(void *ctx, volatile uint32_t *address, uint32_t bytes)
{
    assert(ctx && address == existing_pixels && bytes == BDW_FENCED_IMAGE_BYTES && existing_cpu);
    ++existing_unmaps;
    existing_cpu = false;
    return true;
}

static bool fenced_visible(void *ctx, bool restoring)
{
    if (existing_is("owner-after-visible")) model.fail = true;
    for (unsigned i = BDW_FENCED_IMAGE_BYTES / 4; i < BDW_FENCED_BYTES / 4; ++i)
        assert(existing_pixels[i] == (i ^ 0xabcdefu));
    if (existing_is("bad-padding")) existing_pixels[BDW_FENCED_IMAGE_BYTES / 4 - 1] ^= 1;
    return existing_visible(ctx, restoring);
}

static bool fenced_retired(void *ctx)
{
    assert(ctx && fenced_panel_held() && (!fenced.flip.forward.p.attempts || fenced.flip.original_restored));
    if (++existing_drains == 1) return !existing_is("prior-reader-pending");
    return !existing_is("reader-pending");
}

static uint32_t fenced_scan(uint32_t base)
{
    assert(fenced_panel_held() && (!base || base == BDW_EDP_FENCED_BASE));
    return base ? existing_display_crc : 0x12344321u;
}

static bool refuse_plane(void *ctx, const struct bdw_flip_source *source, struct bdw_flip_proof *proof)
{
    assert(ctx && source && proof && source->consumer == &fenced.flip.forward);
    return false;
}

void test_fenced_drain_provider(struct bdw_fenced_flip_io *, struct bdw_fenced_flip *,
                                struct display_access_token, const char *);

static bool run_fenced(const struct bdw_flip_trial_io *flip)
{
    struct bdw_fenced_flip_io io = {
        .pixels={flip->plane.ctx, fenced_pte, fenced_map, fenced_unmap, fenced_visible, fenced_retired},
        .read_register=fenced_register, .generation=fenced_generation
    };
    test_fenced_drain_provider(&io,&fenced,exclusion,existing_mode);
    struct bdw_fenced_flip_io missing = io;
    missing.traffic.peer_writes_retired = NULL;
    assert(!intel_bdw_fenced_flip_run(&fenced,&exclusion,&missing,flip,existing_crc(true),
                                      existing_backup,BDW_FENCED_IMAGE_BYTES));
    assert(!fenced.stage && !fenced.drain.object);
    struct bdw_flip_trial_io ops = *flip;
    if (existing_is("pre-arm-loss")) ops.plane.ownership = refuse_plane;
    uint32_t expected = existing_crc(true);
    assert(!intel_bdw_fenced_flip_run(&fenced, &exclusion, &io, &ops, expected,
                                      existing_backup, BDW_FENCED_IMAGE_BYTES - 4096));
    assert(!scanout_boot_gate_enter(&ops, manifest.mmio, manifest.aperture,
                                    manifest.aperture_bytes, manifest.fence_end + 4096));
    uint64_t old = scanout_boot_gate_enter(&ops, manifest.mmio, manifest.aperture,
                                           manifest.aperture_bytes, manifest.fence_end);
    assert(old && !scanout_boot_gate_leave(&fenced, old) && scanout_boot_gate_leave(&ops, old));
    uint64_t gate = scanout_boot_gate_enter(&ops, manifest.mmio, manifest.aperture,
                                            manifest.aperture_bytes, manifest.fence_end);
    assert(gate > old && !scanout_boot_gate_leave(&ops, old));
    assert(!intel_bdw_fenced_flip_run(&fenced, &exclusion, &io, &ops, expected,
                                       existing_backup, BDW_FENCED_IMAGE_BYTES));
    assert(!fenced.stage && !existing_maps && scanout_boot_gate_leave(&ops, gate));
    bool ok = intel_bdw_fenced_flip_run(&fenced, &exclusion, &io, &ops, expected,
                                        existing_backup, BDW_FENCED_IMAGE_BYTES);
    assert(!intel_bdw_fenced_flip_run(&fenced, &exclusion, &io, &ops, expected,
                                       existing_backup, BDW_FENCED_IMAGE_BYTES));
    return ok;
}

static void fenced_flip(const char *mode)
{
    existing_mode = mode;
    assert(scanout_interval_protect_boot_framebuffer(manifest.mmio, manifest.aperture,
        manifest.aperture_bytes, manifest.fence_end));
    for (unsigned i = 0; i < BDW_EDP_BACKING_PAGES; ++i) {
        table[i] = 0x8c001001ull + 4096ull * i;
        table[BDW_EDP_FENCED_SLOT + i] = 0x8d081001ull + 4096ull * i;
    }
    if (existing_is("front-tail")) table[BDW_EDP_BACKING_PAGES - 1] ^= 4096;
    init_existing_pixels();
    bool ok = test_flip_on_existing_surface(&fenced.flip, existing_is("wrong-mapping") ?
        (const void *)&existing : &fenced, BDW_EDP_FENCED_SLOT, BDW_EDP_BACKING_PAGES,
        existing_is("uncertain-return"), false, fenced_panel_held, fenced_scan, run_fenced);
    assert(ok == existing_is("roundtrip"));
    assert(!model.writes && !model.flushes);
    bool refused = existing_is("no-grant") || existing_is("prior-reader-pending") || existing_is("surface-air");
    if (!strncmp(mode,"surface-",8)) {
        assert(!existing_maps && !existing_pte_reads && !existing_drains && !fenced.painted);
        assert(fenced.drain.state == (refused ? BDW_DRAIN_REFUSED : BDW_DRAIN_RETAINED));
    }
    if (existing_is("late-root-loss")) assert(existing_cpu && !fenced.painted && !existing_unmaps);
    bool unarmed = existing_is("wrong-mapping") || existing_is("foreign-plane-root");
    if (existing_is("peer-before-arm")) assert(fenced.painted && !fenced.flip.forward.p.attempts);
    if (existing_is("peer-before-return")) assert(fenced.flip.candidate_matched && !fenced.flip.back.p.attempts);
    bool clean = ok || existing_is("stale-image") || unarmed;
    assert(fenced.retained == !(refused || clean));
    assert(scanout_boot_gate_held(&fenced, fenced.boot_gate) == fenced.retained);
    if (refused || existing_is("front-tail")) assert(!existing_maps && !fenced.painted);
    if (existing_is("no-grant")) assert(!existing_pte_reads && !existing_drains);
    if (clean) {
        assert(fenced.drain.state == BDW_DRAIN_RETURNED && !intel_bdw_fenced_flip_drained(&fenced));
        assert(fenced.restored && fenced.stage == BDW_EXISTING_DONE && !existing_cpu);
        assert(existing_drains == 2 && existing_maps == 2 && existing_unmaps == 2);
        assert(fenced.flip.original_restored == !unarmed);
        assert(fenced.flip.candidate_matched == ok);
    }
    if (existing_is("owner-after-map") || existing_is("map-tail-drift") || existing_is("fence-drift"))
        assert(existing_cpu && !fenced.painted && !existing_unmaps);
    if (!fenced.painted || clean)
        for (unsigned i = 0; i < BDW_FENCED_IMAGE_BYTES / 4; ++i) assert(existing_pixels[i] == (i ^ 0xabcdefu));
    if (existing_is("owner-after-visible") || existing_is("bad-padding"))
        assert(fenced.painted && !existing_unmaps && !fenced.flip.forward.p.attempts);
    if (existing_is("pre-arm-loss"))
        assert(fenced.flip.forward.retained && !fenced.flip.forward.p.attempts &&
               existing_maps == 1 && existing_drains == 1 && !fenced.restored);
    if (existing_is("reader-pending")) assert(existing_maps == 1 && fenced.flip.original_restored);
    if (existing_is("uncertain-return")) assert(existing_maps == 1 && fenced.flip.back.retained);
    if (existing_is("restore-invisible")) assert(existing_maps == 2 && existing_unmaps == 1);
    assert(display_access_release(&exclusion, true) == !fenced.retained);
}

static void existing_flip(const char *mode)
{
    existing_mode = mode;
    manifest.first = model.first = BDW_EXISTING_SLOT;
    manifest.pages = model.pages = BDW_EXISTING_PAGES;
    for (unsigned i = 0; i < manifest.pages; ++i)
        input[i] = table[manifest.first + i] = (0x8f041000ull + 4096ull * i) | 1u;
    assert(scanout_interval_protect_boot_framebuffer(manifest.mmio, manifest.aperture,
         manifest.aperture_bytes, manifest.fence_end));
    bool no_grant = existing_is("no-grant");
    if (no_grant) {
        manifest.assurances = 0;
        assert(scanout_transfer_reserve(&transfer, &pool, &exclusion, &manifest, &token));
    } else {
        opened();
    }
    if (existing_is("changed-tail")) table[manifest.first + manifest.pages - 1] ^= 4096;
    init_existing_pixels();
    bool pass = test_flip_on_existing_surface(&existing.flip, &existing.range, BDW_EXISTING_SLOT,
        BDW_EXISTING_PAGES, existing_is("uncertain-return"), existing_is("wrong-mode"), existing_held, existing_scan, run_existing);
    assert(pass == existing_is("roundtrip"));
    assert(!model.writes && !model.flushes);

    if (no_grant || existing_is("cpu-refused") || existing_is("wrong-mode") || existing_is("prior-reader-pending")) {
        assert(existing_maps == (existing_is("cpu-refused") ? 1u : 0u) && !existing.painted && !existing.retained);
        assert(existing_drains == (existing_is("cpu-refused") || existing_is("prior-reader-pending")));
    } else if (pass || existing_is("stale-image") || existing_is("forward-refused")) {
        assert(existing.stage == BDW_EXISTING_DONE && existing.restored);
        assert(existing.flip.original_restored == !existing_is("forward-refused"));
        assert(existing_maps == 2 && existing_unmaps == 2 && existing_drains == 2 && !existing.retained);
        assert(existing_pte_reads == 5 * BDW_EXISTING_PAGES);
        for (unsigned i = 0; i < sizeof(existing_pixels) / 4; ++i) assert(existing_pixels[i] == (i ^ 0xabcdefu));
    } else {
        assert(existing.retained && !existing.restored && !scanout_transfer_close(&transfer, &token));
        assert(!display_access_allowed());
        if (existing_is("changed-tail")) assert(existing_pte_reads == BDW_EXISTING_PAGES && !existing_maps);
        if (existing_is("prior-retirement-drift")) assert(!existing_maps && existing_drains == 1 && !existing.painted);
        if (existing_is("uncertain-return")) assert(existing_maps == 1 && existing_drains == 1 && existing.flip.back.retained);
        if (existing_is("reader-pending")) assert(existing_maps == 1 && existing_drains == 2 && existing.flip.original_restored);
        if (existing_is("lost-owner"))
            assert(existing_maps == 1 && !existing_unmaps && existing_drains == 1 && !existing.flip.forward.p.attempts);
        if (existing_is("restore-invisible")) assert(existing_maps == 2 && existing_unmaps == 1 && existing_cpu);
        return;
    }
    assert(scanout_transfer_close(&transfer, &token) && display_access_release(&exclusion, true));
}

static void mapped_flip(bool corrupt, bool uncertain, bool stale_translation, bool reader_pending)
{
    struct scanout_memory_layout layout;
    assert(scanout_memory_layout(1440,900,6144,true,&layout));
    assert(scanout_memory_create_with_tail(&a,&memories,7,&layout,128,0x100000000ull,
           (struct scanout_memory_io){&model,allocate,backing,release},&at));
    struct scanout_memory_cpu cpu;
    assert(scanout_memory_cpu_begin(&a,&at,&cpu) && cpu.bytes==sizeof(image));
    for (unsigned y = 0; y < 900; ++y)
        for (unsigned x = 0; x < 1472; ++x)
            staging[y][x] = x < 1440 ? (0x00120000u ^ (y * 1087) ^ (x * 37)) : UINT32_MAX;

    struct scanout_memory_layout wrong_layout = layout;
    --wrong_layout.rows;
    memset(image, 0xff, sizeof(image));
    assert(!intel_bdw_scanout_copy_xrgb8888(&wrong_layout, image, cpu.bytes, staging,
                                          sizeof(staging), sizeof(staging[0])));
    assert(!intel_bdw_scanout_copy_xrgb8888(&layout, image, cpu.bytes - 1, staging,
                                          sizeof(staging), sizeof(staging[0])));
    assert(!intel_bdw_scanout_copy_xrgb8888(&layout, image, cpu.bytes, staging,
                                          sizeof(staging) - (1472 - 1440) * 4 - 1,
                                          sizeof(staging[0])));
    assert(!intel_bdw_scanout_copy_xrgb8888(&layout, image, cpu.bytes, staging,
                                          sizeof(staging), 1440 * 4 - 1));
    assert(!intel_bdw_scanout_copy_xrgb8888(&layout, image, cpu.bytes, image[0],
                                          sizeof(image), sizeof(staging[0])));
    assert(image[0][0] == UINT32_MAX && image[1483][1023] == UINT32_MAX);
    assert(intel_bdw_scanout_copy_xrgb8888(&layout, image, cpu.bytes, staging,
                                         sizeof(staging) - (1472 - 1440) * 4,
                                         sizeof(staging[0])));
    for (unsigned y = 0; y < 904; ++y)
        for (unsigned x = y < 900 ? 1440 : 0; x < 1536; ++x)
            assert(!image[(y / 8) * 12 + x / 128][(y % 8) * 128 + x % 128]);
    for (unsigned page = 1356; page < 1484; ++page)
        for (unsigned word = 0; word < 1024; ++word)
            assert(!image[page][word]);
    assert(scanout_memory_cpu_end(&a,&cpu));

    struct scanout_publish_io wrong=binding().publication;
    wrong.ctx=&table;
    unsigned checks=model.calls[TRANSFER_LIVE];
    assert(!intel_bdw_scanout_prepare(&a,&at,&transfer,&token,&publications,wrong));
    struct scanout_transfer_token stale=token;
    ++stale.epoch;
    assert(!intel_bdw_scanout_prepare(&a,&at,&transfer,&stale,&publications,binding().publication));
    assert(!a.range.object && !model.reads && !model.writes && checks==model.calls[TRANSFER_LIVE]);
    for (unsigned i=0;i<256;++i) {
        uint32_t crc=i;
        for (unsigned bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1)?0xedb88320u:0);
        crc_table[i]=crc;
    }
    lose_install_invalidation = stale_translation;
    struct scanout_publish_io scanout_io = binding().publication;
    scanout_io.flush = flush_scanout;
    if (model.first >= SCANOUT_SPACE_PAGES) scanout_io.write = write_gpu_scanout;
    assert(intel_bdw_scanout_prepare(&a,&at,&transfer,&token,&publications,scanout_io));
    uint32_t first = a.range.first;
    for (unsigned i = 0; i < a.range.pages; ++i) {
        front_entries[i] = table[i];
        scanout_entries[i] = table[first + i];
    }
    assert(scanout_memory_apply(&a,&at));
    uint32_t writes = a.publication.writes, flushes = a.publication.flushes;
    model.pending = true;
    assert(!scanout_memory_update_mapped(&a,&at,update_pixels,&model) && !mapped_updates);
    model.pending = false;
    struct scanout_reader queued = {0};
    assert(scanout_publish_pin_reader(&a.publication,&a.publication_token,&queued));
    assert(!scanout_memory_update_mapped(&a,&at,update_pixels,&model) && !mapped_updates);
    assert(scanout_publish_unpin_reader(&a.publication,&queued));
    for (unsigned frame = 0; frame < 2; ++frame) {
        staging[0][0] ^= 1u << frame;
        assert(scanout_memory_update_mapped(&a,&at,update_pixels,&model));
        assert(image[0][0] == staging[0][0] && mapped_updates == frame + 1);
    }
    assert(a.publication.writes == writes && a.publication.flushes == flushes);
    if (corrupt) image[0][0] ^= 1;
    struct scanout_reader other={0};
    assert(scanout_publish_pin_reader(&a.publication,&a.publication_token,&other));
    uint64_t ggtt_address_bytes = (uint64_t)transfer.interval.address_pages * 4096;
    assert(test_flip_on_published_surface(&a,&at,uncertain,reader_pending,display_mapping_held,scan_crc,image_crc(NULL),
                                          ggtt_address_bytes) ==
           (!corrupt && !uncertain && !stale_translation && !reader_pending));
    struct scanout_reader copy=other;
    assert(!scanout_publish_unpin_reader(&a.publication,&copy));
    assert(!scanout_memory_close(&a,&at) && !model.releases && model.writes==1484);
    assert(scanout_publish_unpin_reader(&a.publication,&other));
    assert(!scanout_publish_unpin_reader(&a.publication,&other));
    if(uncertain || reader_pending) {
        assert(!scanout_memory_close(&a,&at) && a.publication.readers && !model.releases && model.writes==1484);
        assert(!scanout_transfer_close(&transfer,&token) && transfer.pinned && !display_access_allowed());
        return;
    }
    assert(!a.publication.readers);
    model.pending=true;
    assert(!scanout_memory_close(&a,&at) && !model.releases && model.writes==1484);
    expect_conflict(manifest);
    if (model.first < SCANOUT_SPACE_PAGES) expect_small_conflict();
    model.pending=false;
    assert(scanout_memory_close(&a,&at) && model.releases==1 && model.writes==2968);
    expect_conflict(manifest);
    if (model.first < SCANOUT_SPACE_PAGES) expect_small_conflict();
    for (unsigned i = 0; i < manifest.pages; ++i)
        assert(table[model.first + i] == input[i]);
    for (unsigned i = 0; i < 1484; ++i)
        assert(scanout_entries[i] == table[first + i] && table[i] == front_entries[i]);
}
static void close_clean(void) {
    assert(scanout_transfer_close(&transfer,&token));
    assert(transfer.state==TRANSFER_CLOSED && !transfer.pinned && model.calls[TRANSFER_RETIRE]==1);
    assert(!scanout_transfer_close(&transfer,&token));
    if(model.other_pin) {
        assert(!display_access_release(&transfer.exclusion,true));
        assert(display_access_unpin(&transfer.exclusion));
    }
    assert(display_access_release(&transfer.exclusion,true));assert(display_access_allowed());
}

static struct {
    struct intel_bdw_present session;
    const struct intel_bdw_present *bound;
    uint64_t time;
    uint64_t last_sequence;
    uint32_t frame, queued, live;
    unsigned arms, copies, old_read_checks;
    bool retired, uncertain, desktop, revert_on_retirement;
    bool lose_lease, quarantine_on_check, lose_lease_at_clock, quarantine_on_clock;
} runtime;
static uint32_t runtime_second[1484][1024];

static bool runtime_held(void *ctx,const struct intel_bdw_present *session) {
    assert(ctx==&runtime && (runtime.desktop || session==&runtime.session) && session->busy);
    runtime.bound=session;
    assert(!intel_bdw_present_close((struct intel_bdw_present *)session));
    bool held=transfer.pinned && guard(&model);
    if (runtime.quarantine_on_check) {
        assert(held && scanout_space_quarantine(a.space,&a.range));
        runtime.quarantine_on_check=false;
    }
    return held;
}
static uint64_t runtime_now(void *ctx) {
    assert(ctx==&runtime);
    if (runtime.quarantine_on_clock) {
        assert(scanout_space_quarantine(b.space,&b.range));
        runtime.quarantine_on_clock=false;
    }
    return ++runtime.time;
}
static const void *runtime_mapping(unsigned target) {
    return target==0 ? (const void *)&exclusion :
        target==1 ? (const void *)&a.publication.range : (const void *)&b.publication.range;
}
static bool runtime_proof(void *ctx,const struct bdw_flip_source *source,struct bdw_flip_proof *out) {
    const struct intel_bdw_present *session=runtime.bound;
    assert(source==&session->source && source->consumer==&session->flip && runtime_held(ctx,session));
    *out=(struct bdw_flip_proof){source,&model,ctx,&transfer,runtime_mapping(session->lifetime.front),
        runtime_mapping(session->lifetime.target),4096,1,session->pending.serial,runtime.time,
        BDW_FLIP_REQUIRED,session->flip.p.state};
    return true;
}
static bool runtime_read(void *ctx,uint32_t reg,uint32_t *word) {
    assert(ctx==&runtime);
    switch (reg) {
    case 0x70180: *word=0xd8000400; break;
    case 0x70188: *word=6144; break;
    case 0x6001c: *word=(1439u<<16)|899; break;
    case 0x701a4: *word=0; break;
    case 0x7019c: *word=runtime.queued; break;
    case 0x701ac: *word=runtime.live; break;
    case 0x70040: *word=runtime.frame; break;
    default: return false;
    }
    return true;
}
static enum intel_gt_write runtime_write(void *ctx,uint32_t reg,uint32_t word) {
    assert(ctx==&runtime && reg==0x7019c);
    const uint32_t expected[]={a.range.first*4096u,b.range.first*4096u,
        runtime.desktop?0:a.range.first*4096u,runtime.desktop?a.range.first*4096u:0,0};
    assert(runtime.arms<5 && expected[runtime.arms]==word);
    uint64_t sequence=runtime.bound->pending.serial;
    assert(sequence>runtime.last_sequence);
    runtime.last_sequence=sequence;
    runtime.queued=word;
    ++runtime.arms;
    return runtime.uncertain && runtime.arms==2 ? GT_WRITE_UNCERTAIN : GT_WRITE_DONE;
}
static bool runtime_retirement(void *ctx,const struct intel_bdw_primary_flip *flip) {
    assert(ctx==&runtime && flip==&runtime.bound->flip && flip->p.state==BDW_FLIP_LATCHED);
    assert(runtime.live==flip->binding.to_gpu);
    if (runtime.live) {
        bool first=runtime.live==a.range.first*4096u;
        const struct scanout_memory *memory=first?&a:&b;
        assert(table[runtime.live/4096]==(memory->physical|1));
        assert((first?image[0][0]:runtime_second[0][0])==runtime.copies);
    }
    ++runtime.old_read_checks;
    if (runtime.revert_on_retirement) runtime.live=(uint32_t)flip->binding.from_gpu;
    if (runtime.retired && runtime.lose_lease) runtime.quarantine_on_check=true;
    if (runtime.retired && runtime.lose_lease_at_clock) runtime.quarantine_on_clock=true;
    return runtime.retired;
}
static bool runtime_copy(void *ctx,uint64_t physical,uint64_t bytes) {
    assert(ctx==&runtime && bytes==sizeof(image) && runtime.session.busy);
    unsigned target=runtime.session.lifetime.copy;
    struct scanout_memory *memory=target==1?&a:&b;
    assert(memory->publication.busy && !memory->publication.readers && memory->physical==physical);
    staging[0][0]=++runtime.copies;
    return intel_bdw_scanout_copy_xrgb8888(&memory->layout,target==1?image:runtime_second,bytes,
        staging,sizeof(staging),sizeof(staging[0]));
}
static void open_gpu_only_range(uint32_t pages)
{
    static struct scanout_interval owner;
    struct scanout_interval seed = {0};
    const struct scanout_space_range range = {GPU_SCANOUT_FIRST, pages};
    manifest.first = model.first = range.first;
    manifest.pages = model.pages = range.pages;
    for (unsigned i = 0; i < range.pages; ++i) input[i] = table[range.first + i];

    assert(scanout_interval_protect_boot_framebuffer(manifest.mmio, manifest.aperture,
                                                     manifest.aperture_bytes, manifest.fence_end));
    assert(scanout_interval_claim_driver_gpu_only(&owner, &model, manifest.mmio, manifest.aperture,
        manifest.aperture_bytes, manifest.fence_end, 0x800000, range));
    assert(!scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
    assert(scanout_interval_borrow_driver(&seed,&owner,&model,(struct scanout_space_range){range.first,1}));
    assert(!scanout_interval_seal_driver(&seed,&owner,&model));
    assert(!scanout_interval_confirm_driver_seed(&seed,&owner,&model));
    scanout_interval_release(&seed);
    assert(scanout_interval_borrow_driver(&seed,&owner,&model,range));
    assert(scanout_interval_seal_driver(&seed,&owner,&model));
    assert(!scanout_interval_driver_gpu_loan_held(&seed,&model,seed.serial));
    assert(scanout_interval_confirm_driver_seed(&seed,&owner,&model));
    scanout_interval_release(&seed);
    expect_conflict(manifest);
    assert(scanout_transfer_reserve_driver(&transfer,&pool,&exclusion,&manifest,&owner,&model,&token));
    assert(scanout_transfer_activate(&transfer,&token,&spaces,&manifest,provider()));
}

static struct intel_bdw_present_config runtime_buffers(bool gpu_only) {
    model.pages=manifest.pages=3072;
    model.memory_pages=1484;
    if (gpu_only) {
        inherited_plane_entry=table[inherited_plane_slot];
        memcpy(front_entries,table,sizeof(front_entries));
        open_gpu_only_range(GPU_DESKTOP_PAGES);
    } else opened();
    assert(prepare_memory(&a,&at,128) && prepare_memory(&b,&bt,128));
    assert(scanout_memory_apply(&a,&at) && scanout_memory_apply(&b,&bt));
    return (struct intel_bdw_present_config){
        .route={.owner=&model,.provider=&runtime,.lifetime=&transfer,.root=4096,.epoch=1,
            .from_mapping=&exclusion,.mapped_bytes=sizeof(image),
            .ggtt_address_bytes=(uint64_t)transfer.interval.address_pages*4096,
            .vendor=0x8086,.device=0x1626,.source_size=(1439u<<16)|899,.control=0xd8000400,.stride=6144},
        .profile={{0x80000000,a.physical,b.physical},6144u*900,1440,900,6144,SCANOUT_ASSURED_ALL,SCANOUT_HARDWARE},
        .buffers={at,bt},
    };
}
static struct intel_bdw_present_io runtime_io(void) {
    return (struct intel_bdw_present_io){
        {&runtime,runtime_proof,runtime_read,runtime_write,runtime_now},runtime_held,runtime_retirement,
    };
}
static void runtime_flip(const char *mode) {
    struct intel_bdw_present *session=&runtime.session;
    struct scanout_pool pool={0};
    struct intel_bdw_present_config config=runtime_buffers(false);
    struct intel_bdw_present_io io=runtime_io();
    config.route.from_gpu=a.range.first*4096u;
    assert(!intel_bdw_present_open(session,&pool,7,&config,io));
    config.route.from_gpu=0;
    assert(intel_bdw_present_open(session,&pool,7,&config,io));
    assert(!intel_bdw_present_open(session,&pool,7,&config,io));
    runtime.uncertain=!strcmp(mode,"runtime-flip-uncertain");
    bool timeout=!strcmp(mode,"runtime-flip-reader-timeout");
    bool retirement_polls=!strcmp(mode,"runtime-flip-retirement-polls");
    for (unsigned step=0;step<4;step++) {
        if (step<3) assert(intel_bdw_present_copy(session,runtime_copy,&runtime));
        else assert(intel_bdw_present_close(session));
        if (runtime.uncertain && step==1) {
            assert(!intel_bdw_present_submit(session) && session->lifetime.state==SCANOUT_FAULT);
            assert(a.publication.readers && b.publication.readers && runtime.arms==2);
            return;
        }
        assert(intel_bdw_present_submit(session));
        assert(intel_bdw_present_poll(session)==BDW_FLIP_WAIT);
        assert(!intel_bdw_present_copy(session,runtime_copy,&runtime));
        runtime.frame++;
        runtime.live=runtime.queued;
        runtime.retired=false;
        assert(intel_bdw_present_poll(session)==BDW_FLIP_WAIT);
        if (step==1) assert(a.publication.readers && b.publication.readers);
        if ((timeout || retirement_polls) && step==1) {
            if (timeout) runtime.time=session->lifetime.deadline_us;
            else for (unsigned i=1;i<BDW_FLIP_POLLS-1;i++)
                assert(intel_bdw_present_poll(session)==BDW_FLIP_WAIT);
            assert(intel_bdw_present_poll(session)==BDW_FLIP_FAILED && session->lifetime.state==SCANOUT_FAULT);
            assert(a.publication.readers && b.publication.readers);
            return;
        }
        runtime.retired=true;
        if (step==1) {
            runtime.revert_on_retirement=!strcmp(mode,"runtime-flip-retirement-revert");
            bool requeued=!strcmp(mode,"runtime-flip-requeued");
            bool reverted=!strcmp(mode,"runtime-flip-reverted");
            if (requeued) runtime.queued=a.range.first*4096u;
            if (reverted) runtime.live=a.range.first*4096u;
            if (requeued || reverted || runtime.revert_on_retirement) {
                assert(intel_bdw_present_poll(session)==BDW_FLIP_FAILED);
                assert(session->lifetime.state==SCANOUT_FAULT && session->flip.retained);
                assert(a.publication.readers && b.publication.readers && runtime.arms==2);
                assert(!model.releases && !display_access_allowed());
                return;
            }
            runtime.lose_lease=!strcmp(mode,"runtime-flip-lease-lost");
            runtime.lose_lease_at_clock=!strcmp(mode,"runtime-flip-lease-lost-at-clock");
        }
        if (runtime.lose_lease || runtime.lose_lease_at_clock) {
            assert(intel_bdw_present_poll(session)==BDW_FLIP_FAILED && session->lifetime.state==SCANOUT_FAULT);
            assert(!runtime.quarantine_on_check && !runtime.quarantine_on_clock && a.space->state==SPACE_FAULT);
            assert(a.publication.readers && b.publication.readers && !model.releases && !display_access_allowed());
            return;
        }
        assert(intel_bdw_present_poll(session)==BDW_FLIP_DONE);
        if (step==1) assert(!a.publication.readers && b.publication.readers);
    }
    assert(session->lifetime.state==SCANOUT_RETIRED && !a.publication.readers && !b.publication.readers);
    assert(!runtime.live && !runtime.queued && runtime.copies==3 && runtime.old_read_checks==8);
    assert(model.writes==2*1484 && model.flushes==2);
    assert(scanout_memory_close(&a,&at) && scanout_memory_close(&b,&bt));
    assert(model.writes==4*1484 && model.releases==2);
    close_clean();
}

static bool desktop_irqs=true, desktop_service;
static uint64_t desktop_root=23;
static unsigned desktop_checks, desktop_frees;
static uint32_t inherited_pixel=0x345678;

uint64_t service_window_test_irq_save(void) {
    bool enabled=desktop_irqs;
    desktop_irqs=false;
    return enabled?512:0;
}
void service_window_test_irq_restore(uint64_t flags) { desktop_irqs=!!(flags&512); }
bool scheduler_io_begin(void) { assert(!desktop_service); return desktop_service=true; }
void scheduler_io_end(void) { assert(desktop_service); desktop_service=false; }
void scheduler_io_checkpoint(void) {
    assert(desktop_service && desktop_root==23 && !display_present_can_write(91));
    ++desktop_checks;
}
uint64_t vmm_current_address_space(void) { return desktop_root; }
uint64_t vmm_kernel_address_space(void) { return 11; }
void vmm_switch_address_space(uint64_t base) { assert(!desktop_irqs); desktop_root=base; }
#include "test_root_scope.inc"
bool vmm_virt_to_phys(uint64_t address,uint64_t *physical) {
    assert(address==(uintptr_t)&inherited_pixel);
    *physical=0xb0000000;
    return true;
}
uint64_t pmm_alloc_frames_tagged(uint64_t frames,enum pmm_frame_tag tag) {
    assert(tag==PMM_FRAME_GENERAL);
    return (uintptr_t)calloc(frames,4096);
}
void pmm_free_frame_range(uint64_t physical,uint64_t frames) {
    assert(frames);
    ++desktop_frees;
    free((void *)(uintptr_t)physical);
}
void *pmm_phys_to_virt(uint64_t physical) { return (void *)(uintptr_t)physical; }
void console_set_graphics_framebuffer(struct limine_framebuffer *framebuffer) {
    (void)framebuffer;
    assert(false);
}

static unsigned alias_checks;
static bool wrong_alias, lose_alias, fail_finish;
static bool desktop_acquire(void *ctx,uint64_t physical,uint64_t bytes,struct intel_bdw_cpu_alias *alias) {
    assert(ctx==&runtime && desktop_root==11 && desktop_service && !desktop_irqs);
    struct scanout_memory *memory=physical==a.physical?&a:&b;
    assert(memory->physical==physical && bytes==sizeof(image) && !memory->publication.readers);
    assert(model.checked_publication==&memory->publication);
    alias_checks=0;
    *alias=(struct intel_bdw_cpu_alias){memory==&a?image:runtime_second,physical,bytes};
    if (wrong_alias) alias->physical=b.physical;
    return true;
}
static bool desktop_held(void *ctx,const struct intel_bdw_cpu_alias *alias) {
    assert(ctx==&runtime && desktop_root==11 && !desktop_irqs && desktop_service);
    assert(alias->address==(alias->physical==a.physical?image:runtime_second));
    ++alias_checks;
    return !lose_alias || alias_checks<2;
}
static bool desktop_finish(void *ctx,const struct intel_bdw_cpu_alias *alias) {
    assert(ctx==&runtime && alias_checks==1+(GPU_SCANOUT_PAGES+15)/16);
    assert(*(const uint32_t *)alias->address==++runtime.copies);
    return !fail_finish;
}
static bool desktop_wait(void *ctx) {
    assert(ctx==&runtime && desktop_root==11 && desktop_service && !desktop_irqs);
    runtime.frame++;
    runtime.live=runtime.queued;
    model.live_scanout_slot=runtime.live/4096;
    runtime.retired=true;
    runtime.time+=16667;
    return true;
}
static void desktop_flip(const char *mode) {
    runtime.desktop=true;
    runtime.uncertain=!strcmp(mode,"desktop-flip-retained");
    bool gpu_only=!strcmp(mode,"desktop-flip-gpu-only");
    struct intel_bdw_present_provider provider={runtime_buffers(gpu_only),runtime_io(),0xb0000000,
        desktop_acquire,desktop_held,desktop_finish,desktop_wait};
    struct limine_framebuffer framebuffer={.address=&inherited_pixel,.width=1440,.height=900,.pitch=6144,
        .bpp=32,.memory_model=LIMINE_FRAMEBUFFER_RGB,.red_mask_size=8,.red_mask_shift=16,
        .green_mask_size=8,.green_mask_shift=8,.blue_mask_size=8};
    struct intel_bdw_present_provider wrong=provider;
    wrong.config.buffers[1]=wrong.config.buffers[0];
    assert(!intel_bdw_present_attach(&framebuffer,&exclusion,&wrong) && !display_present_available());
    struct scanout_reader other={0};
    assert(scanout_publish_pin_reader(&b.publication,&b.publication_token,&other));
    assert(!intel_bdw_present_attach(&framebuffer,&exclusion,&provider) && !display_present_available());
    assert(scanout_publish_unpin_reader(&b.publication,&other));
    if (gpu_only) {
        assert(a.range.first*4096ull>=manifest.aperture_bytes && b.range.first*4096ull>=manifest.aperture_bytes);
        assert(provider.config.route.ggtt_address_bytes==0x100000000ull);
        wrong=provider;
        wrong.config.route.ggtt_address_bytes=manifest.aperture_bytes;
        assert(!intel_bdw_present_attach(&framebuffer,&exclusion,&wrong) && !display_present_available());
    }
    assert(intel_bdw_present_attach(&framebuffer,&exclusion,&provider));
    assert(display_present_available() && !display_mode_switch_available() && display_mode_count()==1);
    assert(display_present_begin(91) && display_present_active() && !runtime.arms && !runtime.live);
    assert(!display_present_frame(92) && !intel_bdw_present_detach(&exclusion));
    struct limine_framebuffer *stage=display_present_owned_staging(91);
    assert(stage && stage->address!=framebuffer.address);
    *(uint32_t *)stage->address=1;
    wrong_alias=!strcmp(mode,"desktop-flip-wrong-alias");
    lose_alias=!strcmp(mode,"desktop-flip-alias-lost");
    fail_finish=!strcmp(mode,"desktop-flip-no-visibility");
    if (wrong_alias || lose_alias || fail_finish) {
        image[16][0]=0x123456;
        assert(!display_present_frame(91) && !display_present_available());
        assert(!runtime.arms && !runtime.live && !model.releases && !desktop_frees);
        assert(a.state==MEM_FAULT && !display_access_allowed());
        if (wrong_alias) assert(!alias_checks && !runtime.copies);
        if (lose_alias) assert(alias_checks==2 && image[0][0]==1 && image[16][0]==0x123456);
        if (fail_finish) assert(runtime.copies==1);
        return;
    }
    assert(display_present_frame(91) && runtime.live==a.range.first*4096u);
    *(uint32_t *)stage->address=2;
    if (runtime.uncertain) {
        assert(!display_present_frame(91) && !display_present_available());
        assert(a.publication.readers && b.publication.readers && !desktop_frees);
        assert(!display_present_end(91) && !intel_bdw_present_detach(&exclusion));
        assert(inherited_pixel==0x345678 && !display_access_allowed());
        return;
    }
    assert(display_present_frame(91) && runtime.live==b.range.first*4096u);
    display_present_release(91);
    assert(!runtime.live && !display_present_active() && desktop_frees==1);
    assert(display_present_begin(92));
    stage=display_present_owned_staging(92);
    assert(stage);
    *(uint32_t *)stage->address=3;
    assert(display_present_frame(92) && runtime.live==a.range.first*4096u);
    assert(display_present_end(92) && !runtime.live && !runtime.queued && runtime.arms==5 && desktop_frees==2);
    assert(model.retirement_checks[0]==4 && model.retirement_checks[1]==2);
    assert(inherited_pixel==0x345678 && !display_access_allowed() && desktop_checks>5);
    assert(intel_bdw_present_detach(&exclusion) && !display_present_available() && !display_access_allowed());
    assert(model.writes==2*GPU_SCANOUT_PAGES && !model.releases);
    assert(scanout_memory_close(&a,&at) && scanout_memory_close(&b,&bt));
    assert(model.writes==4*GPU_SCANOUT_PAGES && model.releases==2);
    assert(model.retirement_checks[0]==6 && model.retirement_checks[1]==4);
    for (unsigned i=0;i<manifest.pages;i++) assert(table[manifest.first+i]==input[i]);
    if (gpu_only) assert(panel_preserved() && !memcmp(front_entries,table,sizeof(front_entries)));
    close_clean();
}

static void gpu_only_flip(void)
{
    const struct scanout_space_range range = {GPU_SCANOUT_FIRST, GPU_SCANOUT_PAGES};
    uint32_t address_pages = range.first + range.pages;
    model.memory_pages = range.pages;
    open_gpu_only_range(range.pages);
    struct intel_bdw_ggtt_page plan;
    assert(!intel_bdw_ggtt_plan_entry(&manifest,range.first,model.physical,&plan));
    assert(!intel_bdw_ggtt_plan_gpu_entry(&manifest,address_pages-1,range.first,model.physical,&plan));
    mapped_flip(false,false,false,false);
    close_clean();
}

static void gpu_only_alias(const char *mode)
{
    model.memory_pages = GPU_SCANOUT_PAGES;
    open_gpu_only_range(GPU_SCANOUT_PAGES);
    const uint32_t last = SCANOUT_SPACE_PAGES - 1;
    const uint64_t original = table[manifest.first];
    assert(prepare_memory(&a, &at, 128));
    if (!strcmp(mode, "gpu-only-alias-before-store")) {
        /* Last aperture entry aliases the final fetch-tail page. */
        table[last] = (a.physical + (GPU_SCANOUT_PAGES-1) * 4096ull) | 7 | (1ull << 60);
        assert(!scanout_memory_apply(&a, &at) && !model.writes);
    } else {
        assert(scanout_memory_apply(&a, &at));
        page_failure = mode;
        assert(!scanout_memory_close(&a, &at) && model.writes == 2 * GPU_SCANOUT_PAGES);
    }
    assert(a.state == MEM_FAULT && !model.releases && table[manifest.first] == original);
    assert(display_access_held(&exclusion));
}
/* An independent address outside the boot fence and both imported images.
 * Only an explicit transfer from the model device owner can change it. */
static struct bdw_stolen_layout owned_display;
static bool exchange_owned_entry(void *ctx, uint32_t index, uint64_t replacement)
{
    const struct scanout_publication *p = &a.publication;
    assert(ctx == &model && index == model.first && p->pages == 1 && panel_preserved());
    bool restoring = p->state == PUB_RESTORING;
    assert(restoring || p->state == PUB_WRITING);
    assert(replacement == (restoring ? input[0] : (a.physical | 1)));
    uint64_t expected = restoring ? (a.physical | 1) : input[0];
    assert(cached_translation == expected);
    assert(!intel_bdw_scanout_owned_page_store_matches(&a, &at, &transfer, &token, &firmware,
                                                        &owned_display, 8704, expected, replacement));
    assert(!intel_bdw_scanout_owned_page_store_matches(&a, &at, &transfer, &token, &firmware,
                                                        &owned_display, index, replacement, expected));
    if (!intel_bdw_scanout_owned_page_store_matches(&a, &at, &transfer, &token, &firmware,
                                                     &owned_display, index, expected, replacement)) return false;
    ++model.writes;
    return intel_bdw_ggtt_exchange(&table[index], expected, replacement) == GT_WRITE_DONE;
}

static bool write_owned_mmio(void *ctx,uint32_t index,uint64_t value)
{
    assert(ctx==&model && index==12291);
    uintptr_t alias=expected_alias();
    if (!strcmp(page_failure,"owned-mmio-wrong-page")) alias-=4096;
    bool ok=intel_bdw_scanout_store_owned_page(&a,&at,&transfer,&token,&firmware,&owned_display,
                                                traffic_io,&cpu_guard,4096,alias,index,value);
    if(ok)++model.writes;
    return ok;
}

static bool invalidate_owned_entry(void *ctx)
{
    assert(ctx == &model);
    ++model.flushes;
    if (!strcmp(page_failure, "owned-invalidation") && model.flushes == 2) return false;
    cached_translation = table[model.first];
    return true;
}

static void owned_page_case(const char *mode)
{
    page_failure = mode;
    inherited_plane_slot = active_plane_slot = 4096;
    inherited_plane_entry = table[active_plane_slot];
    const uint32_t target = 12291;
    struct scanout_space_range imported = {8704, 3072};
    const struct bdw_stolen_facts facts = {0x16048086,0x16268086,0x011b106b,0x2c1,
        0x8c000001,0x8b800001,0x90000001,0x8ff00007,0x10000000,0x800000,0,0x2200000,1440,900,6144};
    owned_display.classified = true;
    assert(intel_bdw_stolen_scanout_plan(&facts, &owned_display.plan));
    bool short_import = !strcmp(mode, "owned-short-import");
    if (short_import) --imported.pages;
    assert(scanout_interval_protect_boot_framebuffer(manifest.mmio, manifest.aperture,
                                                      manifest.aperture_bytes, manifest.fence_end));
    assert(scanout_interval_import_firmware(&firmware, manifest.mmio, manifest.aperture,
                                            manifest.aperture_bytes, manifest.fence_end, imported));
    model.first = manifest.first = target;
    model.memory_pages = model.pages = manifest.pages = 1;
    if (!strcmp(mode, "owned-vacant")) table[target] = 0;
    cached_translation = input[0] = table[target];
    if (!strcmp(mode, "owned-no-grant")) {
        manifest.assurances = 0;
        manifest.obligations = 255;
        assert(scanout_transfer_reserve(&transfer, &pool, &exclusion, &manifest, &token));
        assert(!scanout_transfer_activate(&transfer, &token, &spaces, &manifest, provider()));
        assert(transfer.state == TRANSFER_RESERVED && !model.writes && !transfer.space.object);
        assert(table[target] == input[0] && panel_preserved());
        assert(scanout_transfer_close(&transfer, &token) && display_access_release(&exclusion, true));
        return;
    }
    opened();
    expect_conflict(manifest);
    assert(open_small(8704) == HANDOFF_SPACE && open_small(imported.first + imported.pages - 1) == HANDOFF_SPACE);
    const uint64_t inherited = table[8704], left = table[target-1], right = table[target+1];
    struct scanout_memory_layout layout;
    assert(scanout_memory_layout(1, 1, 64, false, &layout));
    assert(scanout_memory_create_with_tail(&a, &memories, 7, &layout, 0, 0x100000000ull,
           (struct scanout_memory_io){&model, allocate, backing, release}, &at));

    struct scanout_publish_io io = binding().publication;
    bool mmio = !strncmp(mode,"owned-mmio-",11);
    io.write = mmio ? write_owned_mmio : exchange_owned_entry;
    io.flush = mmio ? flush_test_page : invalidate_owned_entry;
    struct scanout_interval copy_of_import = firmware;
    assert(!intel_bdw_scanout_prepare_owned_page(&a, &at, &transfer, &token,
                                                  &copy_of_import, &owned_display, &publications, io));
    assert(!intel_bdw_scanout_prepare_test_page(&a, &at, &transfer, &token, &publications, io));
    assert(!a.range.object && !model.writes);
    bool prepared = intel_bdw_scanout_prepare_owned_page(&a, &at, &transfer, &token, &firmware,
                                                         &owned_display, &publications, io);
    if (short_import) {
        assert(!prepared && !a.range.object && !model.writes && table[target] == input[0]);
        assert(scanout_memory_close(&a, &at));
        close_clean();
        return;
    }
    assert(prepared);
    assert(a.range.first == target && a.range.pages == 1);
    if (mmio) {
        if (!strcmp(mode,"owned-mmio-bcs-busy")) {
            assert(intel_bdw_bcs_port_claim(&model));
            assert(!scanout_memory_apply(&a,&at) && !model.writes && !ggtt_posts && !block_requests);
            assert(!borrower && intel_bdw_bcs_port_release(&model));
        } else if (!strcmp(mode,"owned-mmio-acquire-reset") || !strcmp(mode,"owned-mmio-store-reset") ||
                   !strcmp(mode,"owned-mmio-unreadable-reset") || !strcmp(mode,"owned-mmio-l3-before-widi") || !strcmp(mode,"owned-mmio-l3-across-widi") ||
                   !strcmp(mode,"owned-mmio-l3-before-widi-response") || !strcmp(mode,"owned-mmio-acquire-reopen") ||
                   !strcmp(mode,"owned-mmio-l3-stale-closed") || !strcmp(mode,"owned-mmio-l3-widi-edge") ||
                   !strcmp(mode,"owned-mmio-l3-before-engines")) {
            assert(!scanout_memory_apply(&a,&at));
            assert(block_requests==1 && !model.writes && !ggtt_posts && table[target]==input[0]);
            assert(borrower && !block_releases && !model.releases);
            if (!strcmp(mode,"owned-mmio-l3-before-engines"))
                assert(l3_reads>=4 && block_active && display_access_held(&transfer.exclusion));
        } else if (!strcmp(mode,"owned-mmio-admission-reset") || !strcmp(mode,"owned-mmio-admission-drift") || !strcmp(mode,"owned-mmio-parked-queues")) {
            assert(!scanout_memory_apply(&a,&at) && !model.writes && !ggtt_posts && table[target]==input[0]);
            assert(block_requests==(unsigned)(!strcmp(mode,"owned-mmio-parked-queues")));
        } else if (!strcmp(mode,"owned-mmio-wrong-backing") || !strcmp(mode,"owned-mmio-wrong-page") || !strcmp(mode,"owned-mmio-port-loss") || !strcmp(mode,"owned-mmio-no-l3") ||
            !strcmp(mode,"owned-mmio-premature-widi-response") || !strcmp(mode,"owned-mmio-cursor") || !strcmp(mode,"owned-mmio-sprite")) {
            if (!strcmp(mode,"owned-mmio-no-l3")) page_failure="missing-l3";
            assert(!scanout_memory_apply(&a,&at) && !model.writes && !ggtt_posts && table[target]==input[0]);
            assert(block_requests==((!strcmp(mode,"owned-mmio-no-l3") || !strcmp(mode,"owned-mmio-premature-widi-response")) ? 1u : 0u) && !model.releases);
        } else {
            assert(scanout_memory_apply(&a,&at) && model.writes==1 && ggtt_posts==1 && block_active);
            model.pending=true;
            assert(!scanout_memory_close(&a,&at) && block_active && !model.releases && !block_releases);
            model.pending=false;
            if (!strcmp(mode,"owned-mmio-rollback-reset") || !strcmp(mode,"owned-mmio-rollback-early-open") || !strcmp(mode,"owned-mmio-widi-loss") || !strcmp(mode,"owned-mmio-rollback-backing") || !strcmp(mode,"owned-mmio-reader-loss") || !strcmp(mode,"owned-mmio-rollback-fuse")) {
                if (!strcmp(mode,"owned-mmio-rollback-early-open")) page_failure="rollback-early-open";
                if (!strcmp(mode,"owned-mmio-rollback-fuse")) page_failure="wireless-fuse-lost";
                if (!strcmp(mode,"owned-mmio-widi-loss")) page_failure="widi-open";
                if (!strcmp(mode,"owned-mmio-reader-loss")) page_failure="reader-hold-lost";
                if (!strcmp(mode,"owned-mmio-rollback-backing")) page_failure="inherited-backing-loss";
                assert(!scanout_memory_close(&a,&at) && !model.releases && !block_releases && ggtt_posts==1);
                assert(block_active && table[target]==(a.physical|1) && !scanout_transfer_close(&transfer,&token));
            } else if (!strcmp(mode,"owned-mmio-reopen-reset") || !strcmp(mode,"owned-mmio-retire-pte") || !strcmp(mode,"owned-mmio-reopen-pte") ||
                       !strcmp(mode,"owned-mmio-release-timeout") || !strcmp(mode,"owned-mmio-reopen-owner")) {
                if (!strcmp(mode,"owned-mmio-release-timeout")) release_failure="frozen-release";
                assert(!scanout_memory_close(&a,&at) && ggtt_posts==2 && !model.releases);
                assert(a.state==MEM_FAULT && a.publication.state==PUB_FAULT);
                assert(a.space->leases[a.range.slot].use==SPACE_QUARANTINED && borrower);
                assert(!intel_bdw_bcs_port_claim(&model));
                assert(block_releases==(unsigned)(strcmp(mode,"owned-mmio-retire-pte")!=0));
                assert(!scanout_transfer_close(&transfer,&token) && !scanout_memory_close(&a,&at));
            } else {
                assert(scanout_memory_close(&a,&at) && ggtt_posts==2 && table[target]==input[0]);
                assert(model.releases==1 && !transfer.device_publication);
                assert(block_requests==1 && block_releases==1 && !block_active && !borrower);
                assert(intel_bdw_bcs_port_claim(&model) && intel_bdw_bcs_port_release(&model));
                close_clean();
            }
        }
        assert(panel_preserved());
    } else if (!strcmp(mode, "owned-before-loss")) {
        ++model.source_epoch;
        assert(!scanout_memory_apply(&a, &at) && !model.writes);
        assert(table[target] == input[0] && transfer.state == TRANSFER_FAULT);
    } else {
        assert(scanout_memory_apply(&a, &at) && cached_translation == (a.physical | 1));
        model.pending = true;
        assert(!scanout_memory_close(&a, &at) && model.writes == 1 && !model.releases);
        model.pending = false;
        if (!strcmp(mode, "owned-rollback-loss") || !strcmp(mode, "owned-plane-moved")) {
            if (!strcmp(mode, "owned-plane-moved")) ++active_plane_slot;
            else ++model.source_epoch;
            assert(!scanout_memory_close(&a, &at) && model.writes == 1);
            assert(!model.releases && cached_translation == (a.physical | 1));
            assert(!scanout_transfer_close(&transfer, &token));
        } else if (!strcmp(mode, "owned-invalidation")) {
            assert(!scanout_memory_close(&a, &at) && model.writes == 2);
            assert(table[target] == input[0] && cached_translation == (a.physical | 1));
            assert(!model.releases && !scanout_transfer_close(&transfer, &token));
        } else {
            assert(scanout_memory_close(&a, &at) && model.releases == 1);
            assert(model.writes == 2 && model.flushes == 2);
            assert(table[target] == input[0] && cached_translation == input[0]);
            close_clean();
        }
    }
    assert(scanout_interval_held(&firmware, manifest.mmio, manifest.aperture,
                                 manifest.aperture_bytes, manifest.fence_end, imported));
    assert(table[8704] == inherited && table[target-1] == left && table[target+1] == right);
}
int test_bdw_boot_page(const char *mode);
int test_bdw_boot_range(const char *mode);
int test_bdw_boot_alias_bind(const char *mode);
int test_bdw_boot_seed(const char *mode);
int test_bdw_boot_drain(const char *mode);

static _Alignas(4096) uint32_t private_image[BDW_PRIVATE_PAGES][1024];
static struct bdw_private_result private_report;
static const char *private_case;

static unsigned private_pages;
static bool private_held(void *ctx)
{
    assert(ctx == &private_report);
    if (!strcmp(private_case, "lost")) return private_report.copied < 16;
    if (!strcmp(private_case, "late")) return private_report.verified < private_pages;
    return strcmp(private_case, "refused") != 0;
}

static bool private_flush(void *ctx, void *address, uint32_t bytes)
{
    assert(ctx == &private_report && private_report.copied == private_pages);
    assert(address == private_image[private_report.flushed]);
    assert(bytes && bytes <= 65536 && !(bytes % 4096));
    if (private_report.flushed == 0) {
        if (!strcmp(private_case,"pixel")) private_image[0][8] ^= 1;
        if (!strcmp(private_case,"padding")) private_image[private_pages==1184?10:11][86] ^= 1;
        if (!strcmp(private_case,"tail")) private_image[private_pages-1][1023] ^= 1;
    }
    return strcmp(private_case, "flush") != 0;
}

static int private_test(const char *mode)
{
    private_case = mode + strlen("private-frame-");
    bool small = !strncmp(private_case,"air71-",6);
    if (small) private_case+=6;
    private_pages=small ? BDW_AIR71_PRIVATE_PAGES : BDW_PRIVATE_PAGES;
    const size_t image_bytes=private_pages*4096u;
    bool (*draw)(struct bdw_private_result *,uint32_t *,void *,uint64_t,void *,bool (*)(void *),
                 bool (*)(void *,void *,uint32_t))=small ? intel_bdw_air71_private_frame : intel_bdw_private_frame;
    bool (*verify)(struct bdw_private_result *,const void *,uint64_t,void *,bool (*)(void *))=
        small ? intel_bdw_air71_private_verify : intel_bdw_private_verify;
    memset(private_image, 0xa5, sizeof private_image);
    uint32_t *src = &staging[0][0];
    assert(sizeof(staging) >= BDW_PRIVATE_PIXELS * 4);
    assert(!draw(&private_report, src, private_image, image_bytes-4096,
                                    &private_report, private_held, private_flush));
    assert(!draw(&private_report, &private_image[0][0], private_image, image_bytes,
                                    &private_report, private_held, private_flush));
    bool ok = draw(&private_report, src, private_image, image_bytes,
                                       &private_report, private_held, private_flush);
    assert(ok == !strcmp(private_case,"good"));
    if (ok) {
        assert(private_report.digest == (small ? UINT64_C(0x838140d40161c1a5) : UINT64_C(0xf71421456a483ba5)));
        assert(private_report.verified == private_pages);
        struct bdw_private_result check = {0};
        assert(verify(&check, private_image, image_bytes, &private_report, private_held));
        assert(check.digest == private_report.digest && check.verified == private_pages);
        assert(!verify(&check, private_image, image_bytes, &private_report, private_held));
        const unsigned locations[][2] = {{0,8},{small?10u:11u,86},{private_pages-1,1023}};
        for (unsigned i = 0; i < 3; ++i) {
            unsigned page = locations[i][0], word = locations[i][1];
            private_image[page][word] ^= 1;
            check = (struct bdw_private_result){0};
            assert(!verify(&check, private_image, image_bytes, &private_report, private_held));
            assert(check.verified == page && !check.digest);
            private_image[page][word] ^= 1;
        }
        check = (struct bdw_private_result){0};
        private_case = "refused";
        assert(!verify(&check, private_image, image_bytes, &private_report, private_held));
        private_case = "good";
        assert(!draw(&private_report, src, private_image, image_bytes,
                                        &private_report, private_held, private_flush));
    } else assert(!private_report.digest);
    if (!strcmp(private_case,"lost"))
        assert(private_report.copied == 16 && private_image[16][0] == 0xa5a5a5a5);
    if (!strcmp(private_case,"refused")) assert(!private_report.copied && private_image[0][0] == 0xa5a5a5a5);
    if (!strcmp(private_case,"flush")) assert(!private_report.flushed && !private_report.verified);
    if (!strcmp(private_case,"tail")) assert(private_report.verified == private_pages-1);
    if (!strcmp(private_case,"late")) assert(private_report.verified == private_pages);
    if (small) assert(private_image[private_pages][0]==0xa5a5a5a5);
    printf("PASS %s\n",mode);
    return 0;
}

int test_bdw_managed_vm(const char *mode);
int main(int argc,char **argv) {
    assert(argc==2);const char *mode=argv[1];
    if (!strncmp(mode,"managed-vm-",11)) return test_bdw_managed_vm(mode);
    if (!strncmp(mode,"private-frame-",14)) return private_test(mode);
    if(!strncmp(mode,"boot-page-",10))return test_bdw_boot_page(mode);
    if(!strncmp(mode,"boot-range-",11))return test_bdw_boot_range(mode);
    if(!strncmp(mode,"boot-alias-bind-",16))return test_bdw_boot_alias_bind(mode);
    if(!strncmp(mode,"boot-seed-",10))return test_bdw_boot_seed(mode);
    if(!strncmp(mode,"boot-drain-",11))return test_bdw_boot_drain(mode);
    if(!strcmp(mode,"ggtt-table-survey"))return ggtt_table_survey(mode);
    setup();
    if (!strncmp(mode,"desktop-flip-",13)) {
        desktop_flip(mode);
        printf("PASS %s\n",mode);
        return 0;
    }
    if (!strncmp(mode,"runtime-flip-",13)) {
        runtime_flip(mode);
        printf("PASS %s\n",mode);
        return 0;
    }
    if (!strncmp(mode, "fenced-flip-", 12)) {
        fenced_flip(mode + 12);
        printf("PASS %s\n", mode);
        return 0;
    }
    if (!strncmp(mode, "existing-flip-", 14)) {
        existing_flip(mode + 14);
        printf("PASS %s\n", mode);
        return 0;
    }
    if (!strcmp(mode, "tiled-flip-gpu-only")) {
        gpu_only_flip();
        puts("PASS tiled-flip-gpu-only");
        return 0;
    }
    if (!strncmp(mode, "gpu-only-alias-", 15)) {
        gpu_only_alias(mode);
        printf("PASS %s\n", mode);
        return 0;
    }
    if(!strncmp(mode,"driver-transfer-",16)) {
        driver_transfer(mode);printf("PASS %s\n",mode);return 0;
    }
    if(!strncmp(mode,"owned-",6)) {
        owned_page_case(mode);printf("PASS %s\n", mode);return 0;
    }
    if(!strcmp(mode,"boot-framebuffer")) {
        boot_framebuffer_case();puts("PASS inherited frame survives child return");return 0;
    }
    if(!strncmp(mode,"reservation-",12)) {
        reservation_cases(mode);puts("PASS competing reservations, promotion and original-owner return");return 0;
    }
    bool linear_tail=!strcmp(mode,"linear-tail");
    bool tiled_tail=!strcmp(mode,"tiled-tail") || !strcmp(mode,"tiled-tail-partial") ||
                    !strcmp(mode,"tiled-tail-no-owner") || !strcmp(mode,"tiled-tail-invalid-original") || !strcmp(mode,"tiled-tail-high-ram");
    bool uncertain_flip=!strcmp(mode,"tiled-flip-retained");
    bool stale_flip = !strcmp(mode, "tiled-flip-stale-translation");
    bool reader_pending = !strcmp(mode, "tiled-flip-reader-pending");
    bool flip=uncertain_flip || stale_flip || reader_pending || !strcmp(mode,"tiled-flip") || !strcmp(mode,"tiled-flip-wrong-pixels");
    tiled_tail |= flip;
    bool full_tail=linear_tail || tiled_tail;
    bool tail_changed=!strcmp(mode,"linear-tail-original-change");
    bool imported=!strcmp(mode,"firmware-page-air");
    bool captured_page=imported || !strcmp(mode,"one-page-air");
    bool unblock=!strncmp(mode,"unblock-",8);
    bool single_page=captured_page || unblock || !strcmp(mode,"one-page");
    if(captured_page)input[0]=table[8704]=0x8e201001ull;
    bool before_changed=!strcmp(mode,"one-page-before-change");
    bool apply_changed=!strcmp(mode,"one-page-apply-change");
    bool restore_changed=!strcmp(mode,"one-page-restore-snapshot");
    bool late_restore_changed=!strcmp(mode,"one-page-restore-clock");
    if(full_tail || tail_changed) {
        model.memory_pages=tiled_tail?1484:1478;
        model.pages=manifest.pages=1536+model.memory_pages;
        if(!strcmp(mode,"tiled-tail-invalid-original"))
            input[1483]=table[model.first+1483]=UINT64_MAX;
    }
    if(!strcmp(mode,"other-pin")){assert(display_access_pin(&exclusion));model.other_pin=true;}
    bool store_failure=!strncmp(mode,"pte-store-",10);
    bool missing_fence=!strcmp(mode,"one-page-no-boot-fence");
    if(store_failure || single_page || missing_fence || before_changed || apply_changed || restore_changed || late_restore_changed) {
        model.memory_pages=model.pages=manifest.pages=1;
        if(!missing_fence)assert(scanout_interval_protect_boot_framebuffer(manifest.mmio,manifest.aperture,
                                                                          manifest.aperture_bytes,manifest.fence_end));
    }
    if(!strcmp(mode,"capacity") || !strcmp(mode,"last-aperture-page")) {
        model.pages=manifest.pages=SCANOUT_TRANSFER_PAGES;
        if(!strcmp(mode,"last-aperture-page"))model.first=manifest.first=SCANOUT_SPACE_PAGES-SCANOUT_TRANSFER_PAGES;
        for(unsigned i=0;i<model.pages;i++)input[i]=table[model.first+i];
    }
    if(!strcmp(mode,"missing")) {
        struct scanout_transfer_token untouched={.epoch=55},saved=untouched;
        for(unsigned bit=1;bit<=HANDOFF_CACHE;bit<<=1) {
            manifest.assurances=HANDOFF_ALL^bit;
            assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&untouched));
        }
        manifest.assurances=HANDOFF_ALL;
        for(unsigned bit=1;bit<=128;bit<<=1) {
            manifest.obligations=bit;assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&untouched));
        }
        assert(!memcmp(&untouched,&saved,sizeof saved) && !pool.epoch && !model.calls[0]);
        assert(display_access_release(&exclusion,true));puts("PASS missing hardware grants refuse before provider");return 0;
    }
    if(!strcmp(mode,"invalid")) {
        struct scanout_transfer_manifest saved=manifest;
        const unsigned firsts[]={0,8703,65536,UINT32_MAX};
        for(unsigned i=0;i<4;i++){manifest.first=firsts[i];assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));}
        manifest=saved;manifest.pages=SCANOUT_TRANSFER_PAGES+1;assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));
        manifest=saved;manifest.assurances|=32;assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));
        manifest=saved;manifest.original=transfer.original;assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));
        manifest=saved;manifest.original=(const uint64_t *)(UINTPTR_MAX-7);assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));
        manifest=saved;assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),(void *)&transfer));
        assert(!scanout_transfer_open(&transfer,(void *)input,&spaces,&exclusion,&manifest,provider(),&token));
        assert(!scanout_transfer_open(&transfer,&pool,(void *)input,&exclusion,&manifest,provider(),&token));
        assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),(void *)input));
        assert(!scanout_transfer_open(&transfer,&pool,(void *)&pool,&exclusion,&manifest,provider(),&token));
        assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),(void *)&spaces));
        pool.epoch=UINT64_MAX;assert(!scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token));pool.epoch=0;
        assert(!pool.epoch && !model.calls[0] && display_access_release(&exclusion,true));puts("PASS bounds and aliases");return 0;
    }
    if(!strcmp(mode,"failed-open"))model.fail=true;
    if(!strcmp(mode,"clock-open"))model.clock_fail=true;
    if(!strcmp(mode,"stuck-open"))model.stuck=true;
    if(!strcmp(mode,"deadline-open"))model.step_deadline=true;
    if(!strcmp(mode,"post-open-clock"))model.post_open_clock=true;
    if(!strcmp(mode,"source-open"))model.source_epoch=2;
    if(!strcmp(mode,"changed-first"))table[8704]^=1;
    if(!strcmp(mode,"changed-last"))table[11415]^=1;
    if(!strcmp(mode,"pool-exhausted"))spaces.epoch=UINT64_MAX;
    if(!strcmp(mode,"poison-open"))model.poison=true;
    if(!strcmp(mode,"input-mutation"))model.mutate=true;
    if(!strcmp(mode,"reentry"))model.reenter=true;
    bool ok=(flip || single_page || store_failure) ? reserve_then_activate(imported) : scanout_transfer_open(&transfer,&pool,&spaces,&exclusion,&manifest,provider(),&token);
    if(!strcmp(mode,"poison-open")) {
        assert(!ok && transfer.state==TRANSFER_FAULT && transfer.pinned && transfer.error==TRANSFER_EXCLUSION);
        assert(!display_access_allowed() && !display_access_release(&transfer.exclusion,true));puts("PASS poisoned open stays pinned");return 0;
    }
    bool admission_failure=!strcmp(mode,"failed-open") || !strcmp(mode,"clock-open") || !strcmp(mode,"stuck-open") ||
        !strcmp(mode,"deadline-open") || !strcmp(mode,"post-open-clock") || !strcmp(mode,"source-open") ||
        !strcmp(mode,"changed-first") || !strcmp(mode,"changed-last") || !strcmp(mode,"pool-exhausted");
    if(admission_failure) {
        /* Require refusal, not merely a plausible unwind IF it happened.
         * A provider or deadline bypass must not fall into the happy path. */
        assert(!ok);
        assert(transfer.state==TRANSFER_CLOSED && !transfer.pinned && !token.object);
        assert(display_access_release(&exclusion,true));puts("PASS read-only admission unwind");return 0;
    }
    assert(ok && transfer.state==TRANSFER_ACTIVE && transfer.pinned && model.calls[TRANSFER_ADMIT]==1);
    if(missing_fence) {
        assert(!prepare_memory(&a,&at,0) && a.state==MEM_RAM && !a.range.object && !model.reads);
        /* Even if the generic publisher dispatches the native callback, that
         * callback needs the independent registration before it touches a PTE. */
        struct scanout_memory_binding generic=binding();
        generic.publication.write=write_test_page;
        assert(scanout_memory_prepare(&a,&at,&transfer.space,&publications,1,generic));
        assert(!scanout_memory_apply(&a,&at) && !store_alias_walks && !model.writes && !model.releases);
        assert(table[8704]==input[0] && a.state==MEM_FAULT);
        puts("PASS missing boot fence prevents native access");return 0;
    }
    uint64_t value=0;assert(scanout_transfer_original(&transfer,&token,model.first+model.pages-1,&value) && value==table[model.first+model.pages-1]);
    assert(!scanout_transfer_original(&transfer,&token,model.first+model.pages,&value));
    assert(!scanout_transfer_original(&transfer,&token,model.first-1,&value));
    assert(!scanout_transfer_original(&transfer,&token,8704,&transfer.original[0]));
    copy=transfer;struct scanout_transfer_token rebound=token;rebound.object=&copy;
    copy.manifest.original=copy.original;copy.space.object=&copy.space;
    unsigned before_copy=model.calls[TRANSFER_LIVE]+model.calls[TRANSFER_RETIRE];
    assert(!scanout_transfer_check(&copy,&rebound) && !scanout_transfer_close(&copy,&rebound));
    assert(model.calls[TRANSFER_LIVE]+model.calls[TRANSFER_RETIRE]==before_copy);
    assert(!scanout_transfer_original(&copy,&rebound,8704,&value));
    assert(!scanout_transfer_open(&copy,&pool,&spaces,&exclusion,&manifest,provider(),&rebound));
    assert(!display_access_release(&transfer.exclusion,true));
    if(store_failure) {
        assert(prepare_memory(&a,&at,0));
        assert(!intel_bdw_scanout_store_test_page(&a,&at,&transfer,&token,traffic_io,&cpu_guard,4096,(uintptr_t)&table[8704],8704,a.entries[0]));
        bool restoring=!strncmp(mode+10,"restore-",8);
        if(restoring)assert(scanout_memory_apply(&a,&at));
        page_failure=mode+10+(restoring?8:0);
        if (!strcmp(page_failure,"guard-epoch")) ++cpu_guard.epoch;
        uint64_t previous=table[8704];
        assert(restoring ? !scanout_memory_close(&a,&at) : !scanout_memory_apply(&a,&at));
        bool retired_fault=!strcmp(page_failure,"retirement-block");
        bool written=!strcmp(page_failure,"invalidate") || retired_fault;
        bool store_uncertain=!strncmp(page_failure,"sa-",3) && strcmp(page_failure,"sa-preflight");
        if(written || store_uncertain)assert(table[8704]==(restoring?input[0]:a.entries[0]));
        else assert(table[8704]==(previous^(!strcmp(page_failure,"foreign")?(1ull<<36):0)));
        bool posted=!strncmp(page_failure,"sa-post-",8);
        assert(cached_translation==(posted?table[8704]:retired_fault?input[0]:previous));
        assert(a.state==MEM_FAULT && !model.releases && model.writes==(unsigned)restoring+written);
        assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&exclusion,true));
        assert(!scanout_memory_close(&a,&at));
        if (restoring || written || store_uncertain) assert(borrower);
        if (store_uncertain) assert(!block_releases && block_requests==1 && ggtt_posts==(unsigned)restoring+posted);
        if (!strcmp(page_failure,"sa-store-widi")) assert(ggtt_phase==1);
        if (!strcmp(page_failure,"air-post-reset") || !strcmp(page_failure,"stale-l3"))
            assert(!block_requests);
        if (!strcmp(page_failure,"missing-l3") || !strcmp(page_failure,"uncertain-request") ||
            !strcmp(page_failure,"changed-policy") || !strcmp(page_failure,"widi-reopened"))
            assert(block_requests==1 && !block_releases && borrower);
        puts("PASS hardware access refusal retains page");return 0;
    }
    if(before_changed || apply_changed || tail_changed) {
        uint32_t changed=tail_changed?model.first+model.pages-1:model.first;
        if(apply_changed || tail_changed)assert(prepare_memory(&a,&at,tail_changed?128:0));
        table[changed]^=1ull<<36;
        uint64_t foreign=table[changed];
        if(before_changed)assert(!prepare_memory(&a,&at,0));
        if(apply_changed)assert(!scanout_memory_apply(&a,&at));
        if(tail_changed) {
            assert(!prepare_memory(&b,&bt,128));
            assert(b.publication.error==PUB_CHANGED && b.publication.reads==1478);
            assert(!scanout_memory_apply(&a,&at) && scanout_memory_close(&b,&bt));
        } else assert(a.publication.error==PUB_CHANGED);
        assert(transfer.space.state==SPACE_FAULT && !model.writes && !model.flushes);
        assert(scanout_memory_close(&a,&at));
        assert(!scanout_transfer_close(&transfer,&token) && transfer.pinned && transfer.state==TRANSFER_FAULT);
        assert(!model.calls[TRANSFER_RETIRE] && table[changed]==foreign);
        assert(!display_access_release(&transfer.exclusion,true));
        puts("PASS foreign PTE faults the range before exposure");return 0;
    }
    if(restore_changed || late_restore_changed) {
        assert(prepare_memory(&a,&at,0) && scanout_memory_apply(&a,&at));
        if(restore_changed)a.publication.before[0]^=1ull<<36;
        else model.late_restore_change=true;
        assert(!scanout_memory_close(&a,&at) && a.publication.error==PUB_CHANGED);
        assert(!model.late_restore_change);
        assert(model.writes==1 && model.flushes==1 && !model.releases && table[model.first]==(a.physical|1));
        assert(!scanout_transfer_close(&transfer,&token) && transfer.pinned && a.state==MEM_FAULT);
        assert(!display_access_release(&transfer.exclusion,true));
        puts("PASS changed restoration snapshot retains exposed backing");return 0;
    }
    if(!strcmp(mode,"source-live") || !strcmp(mode,"clock-live") || !strcmp(mode,"poison-live") || !strcmp(mode,"regress-live")) {
        struct scanout_space_token range;assert(scanout_space_reserve(&transfer.space,7,transfer.arena_epoch,1,1,&range));
        if(!strcmp(mode,"source-live"))model.source_epoch++;
        if(!strcmp(mode,"clock-live"))model.clock_fail=true;
        if(!strcmp(mode,"poison-live"))model.poison=true;
        if(!strcmp(mode,"regress-live"))model.regress=true;
        assert(!scanout_transfer_check(&transfer,&token) && transfer.state==TRANSFER_FAULT && transfer.pinned);
        assert(!scanout_space_reserve(&transfer.space,7,transfer.arena_epoch,1,1,&range));
        assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&transfer.exclusion,true));
        puts("PASS lost live owner is terminal and stops admission");return 0;
    }
    if(!strcmp(mode,"failed-close") || !strcmp(mode,"clock-close") || !strcmp(mode,"changed-close")) {
        if(!strcmp(mode,"failed-close"))model.fail=true;
        if(!strcmp(mode,"clock-close"))model.clock_fail=true;
        if(!strcmp(mode,"changed-close"))table[11415]^=1;
        assert(!scanout_transfer_close(&transfer,&token) && transfer.state==TRANSFER_FAULT && transfer.pinned);
        model.fail=false;model.clock_fail=false;
        assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&transfer.exclusion,true));
        puts("PASS failed retirement keeps exclusion");return 0;
    }
    if(flip) {
        mapped_flip(!strcmp(mode,"tiled-flip-wrong-pixels"), uncertain_flip, stale_flip, reader_pending);
        if (!uncertain_flip && !reader_pending) close_clean();
        printf("PASS %s\n",mode);return 0;
    }
    if(single_page) {
        assert(prepare_memory(&a,&at,0));assert(a.range.first==8704 && a.range.pages==1);
        uint64_t left=table[8703],right=table[8705];
        assert(scanout_memory_apply(&a,&at));assert(table[8704]==(a.physical|1));
        assert(selector==0x43001122u);
        assert(borrower && !model.releases);
        assert(cached_translation==table[8704]);
        assert(table[8703]==left && table[8705]==right);
        assert(!scanout_transfer_close(&transfer,&token) && !model.calls[TRANSFER_RETIRE]);
        assert(block_requests==1 && l3_reads>=2);
        release_failure=unblock?mode+8:"reenter";
        if (unblock) {
            assert(!scanout_memory_close(&a,&at) && !model.releases);
            assert(!scanout_memory_close(&a,&at) && a.space->leases[a.range.slot].use==SPACE_QUARANTINED);
            assert(block_releases==(unsigned)(strncmp(page_failure,"l3-",3)!=0 && strcmp(page_failure,"engine-reset-reason")!=0 &&
                                               strcmp(page_failure,"widi-open")!=0));
            assert(borrower && transfer.device_publication==&a.publication && transfer.pinned);
            assert(!scanout_transfer_close(&transfer,&token) && !display_access_release(&exclusion,true));
            assert(cached_translation==input[0] && table[8704]==input[0]);
            assert(table[8703]==left && table[8705]==right && model.writes==2 && model.flushes==2);
            puts("PASS failed unblock retains the original publication and exclusion");return 0;
        }
        assert(scanout_memory_close(&a,&at) && !borrower && model.releases==1);
        assert(retire_reentered && block_releases==1 && !transfer.device_publication);
        assert(!scanout_memory_close(&a,&at));
        assert(cached_translation==input[0]);
        assert(table[8703]==left && table[8705]==right);
        assert(model.writes==2 && model.flushes==2);
    }
    if(!strcmp(mode,"tiled-tail-high-ram")) {
        struct scanout_memory_layout layout;
        model.physical=0x100000000ull-(1484-1)*4096ull;
        assert(scanout_memory_layout(1440,900,6144,true,&layout));
        assert(scanout_memory_create_with_tail(&a,&memories,7,&layout,128,UINT64_MAX,
               (struct scanout_memory_io){&model,allocate,backing,release},&at));
        assert(!intel_bdw_scanout_prepare(&a,&at,&transfer,&token,&publications,binding().publication));
        assert(!a.range.object && !model.writes && !model.reads);
        assert(scanout_memory_close(&a,&at));
        close_clean();puts("PASS last physical page above 4 GiB rejected before reservation");return 0;
    }
    if(!strcmp(mode,"tiled-tail-invalid-original") || !strcmp(mode,"tiled-tail-no-owner")) {
        if(!strcmp(mode,"tiled-tail-no-owner"))++model.source_epoch;
        assert(!prepare_memory(&a,&at,128));
        assert(!model.writes && !model.reads && !model.flushes && !a.publication.exposed);
        assert(scanout_memory_close(&a,&at) && model.releases==1);
        if(model.source_epoch==1)close_clean();
        else assert(transfer.state==TRANSFER_FAULT && transfer.pinned && !a.range.object);
        puts("PASS unavailable scanout mapping refuses before publication");return 0;
    }
    if(full_tail || !strcmp(mode,"full-buffers") || !strcmp(mode,"partial-write") || !strcmp(mode,"pending-readers") ||
       !strcmp(mode,"partial-restore") || !strcmp(mode,"lost-mapped-owner")) {
        uint32_t tail=full_tail?128:0;
        assert(prepare_memory(&a,&at,tail) && prepare_memory(&b,&bt,tail));
        assert(a.range.first==8704 && b.range.first==(full_tail?10240:10060));
        if(!strcmp(mode,"partial-write"))model.write_fail=1356;
        if(!strcmp(mode,"tiled-tail-partial"))model.write_fail=model.memory_pages;
        bool published=scanout_memory_apply(&a,&at);
        if(!strcmp(mode,"partial-write") || !strcmp(mode,"tiled-tail-partial")) {
            assert(!published && a.state==MEM_FAULT && a.publication.exposed);
            assert(!scanout_transfer_close(&transfer,&token) && transfer.pinned);
            assert(!scanout_memory_close(&a,&at) && !model.releases);
            assert(!display_access_release(&transfer.exclusion,true));puts("PASS uncertain mapping retains RAM/range/exclusion");return 0;
        }
        assert(published && scanout_memory_apply(&b,&bt));
        if(full_tail) {
            assert(a.range.pages==model.memory_pages && b.range.pages==model.memory_pages);
            assert(b.physical==a.physical+model.memory_pages*4096ull);
            assert(a.layout.tiled==tiled_tail && a.layout.rows==(tiled_tail?904u:900u));
            for(unsigned i=0;i<model.memory_pages;i++) {
                assert(table[a.range.first+i]==(a.physical+(uint64_t)i*4096+1));
                assert(table[b.range.first+i]==(b.physical+(uint64_t)i*4096+1));
            }
            for(uint32_t i=a.range.first+a.range.pages;i<b.range.first;i++)
                assert(table[i]==input[i-model.first]);
        }
        if(!strcmp(mode,"partial-restore") || !strcmp(mode,"lost-mapped-owner")) {
            if(!strcmp(mode,"partial-restore"))model.write_fail=model.writes+1356;
            else model.source_epoch++;
            assert(!scanout_memory_close(&a,&at) && a.state==MEM_FAULT && !model.releases);
            assert(!scanout_transfer_close(&transfer,&token) && transfer.state==TRANSFER_FAULT && transfer.pinned);
            assert(!display_access_release(&transfer.exclusion,true));puts("PASS mapped-owner/restore failure retains buffers and exclusion");return 0;
        }
        unsigned calls=model.calls[TRANSFER_RETIRE];
        assert(!scanout_transfer_close(&transfer,&token) && transfer.state==TRANSFER_CLOSING);
        assert(model.calls[TRANSFER_RETIRE]==calls);
        assert(scanout_transfer_original(&transfer,&token,model.first+model.pages-1,&value));
        struct scanout_space_token third;assert(!scanout_space_reserve(&transfer.space,7,transfer.arena_epoch,1,1,&third));
        if(full_tail || !strcmp(mode,"pending-readers")) {
            model.pending=true;unsigned writes=model.writes;
            assert(!scanout_memory_close(&a,&at) && model.writes==writes && !model.releases);
            assert(!scanout_transfer_close(&transfer,&token) && model.calls[TRANSFER_RETIRE]==calls);
            model.pending=false;
        }
        assert(scanout_memory_close(&a,&at) && model.releases==1);
        assert(!scanout_transfer_close(&transfer,&token) && model.calls[TRANSFER_RETIRE]==calls);
        assert(scanout_memory_close(&b,&bt) && model.releases==2 && model.flushes==4);
        for(unsigned i=0;i<model.pages;i++)assert(table[model.first+i]==transfer.original[i]);
    }
    struct scanout_transfer_token stale=token;
    close_clean();
    if(imported) {
        assert(scanout_interval_held(&firmware,manifest.mmio,manifest.aperture,manifest.aperture_bytes,
                                     manifest.fence_end,(struct scanout_space_range){8704,3072}));
        assert(!scanout_interval_claim(&transfer.interval,manifest.mmio,manifest.aperture,manifest.aperture_bytes,
                                       manifest.fence_end,(struct scanout_space_range){8704,1}));
    }
    if(!strcmp(mode,"reuse")) {
        model.calls[TRANSFER_ADMIT]=model.calls[TRANSFER_RETIRE]=0;
        assert(display_access_acquire(7,&exclusion));opened();
        assert(!scanout_transfer_check(&transfer,&stale) && !scanout_transfer_close(&transfer,&stale));
        assert(!scanout_transfer_original(&transfer,&stale,8704,&value));close_clean();
    }
    puts("PASS full-vector transfer lifetime");return 0;
}
