#pragma once
#include "bcm4360_sta.h"
#include "pro112_r11.h"

/* Passive identity predicates, never authority to touch hardware. The board
 * predicate consumes display_profile_is_pro112_board() or its host fixture.
 * BDFs use bus << 8 | device << 3 | function, segment zero only. */
struct pro112_inventory {
    uint32_t board_match, segment, port_bdf, endpoint_bdf, ports, endpoints;
    uint32_t port_id, port_class, buses, memory, port_command, port_cap, port_device, port_link;
    uint32_t regs_bytes, ram_bytes, chip_id, erom, d11_rev, gen2_rev, gen2_index;
    uint32_t aer[7];
};

/* 02:00.0 after the existing single Command fence. Never acknowledge an
 * inherited status bit. Every listed offset must have been sampled. */
struct pro112_field { unsigned offset; uint32_t expected; };
static const struct pro112_field pro112_endpoint[]={
    {0,0x43a014e4},{4,0x08100402},{8,0x02800003},{12,0x40},
    {0x10,0xa0600004},{0x14,0},{0x18,0xa0400004},{0x1c,0},
    {0x2c,0x0134106b},{0x34,0x48},{0x3c,0x100},{0x48,0xfe035801},
    {0x4c,0x4108},{0x58,0x806805},{0x68,0x44ac09},
    {0x70,0x18101000},{0x74,0},{0x78,0},{0x80,0x18001000},{0x84,0},
    {0xac,0x20010},{0xb4,0x00123c10},{0xbc,0x10110143}
};

static inline bool pro112_inventory_matches(const struct pro112_inventory *p,
        const uint32_t *cfg,size_t count,uint32_t initial_port_device) {
    static const uint32_t aer[]={0x13c10001,0x8000,0,0x62030,0x2000,0x2000,0xaf};
    if(!p || !cfg || count!=64 || p->board_match!=1 || p->segment ||
       p->port_bdf!=0xe2 || p->endpoint_bdf!=0x200 || p->ports!=1 || p->endpoints!=1 ||
       p->port_id!=0x8c148086 || p->port_class!=0x060400d5 || p->buses!=0x20200 ||
       p->memory!=0xa060a040 || p->port_command!=0x100007 || p->port_cap!=0x1428010 ||
       (initial_port_device!=0x10000e && initial_port_device!=0x11000e) ||
       p->port_device!=initial_port_device || p->port_link!=0x70110043 ||
       p->regs_bytes!=32768 || p->ram_bytes!=2097152 || p->chip_id!=0x15034360 ||
       p->erom!=0x1810a000 || p->d11_rev!=42 || p->gen2_rev!=1 || p->gen2_index!=3)
        return false;
    for(size_t i=0;i<sizeof aer/sizeof *aer;i++)
        if(p->aer[i]!=aer[i])return false;
    for(size_t i=0;i<sizeof pro112_endpoint/sizeof *pro112_endpoint;i++)
        if(cfg[pro112_endpoint[i].offset/4]!=pro112_endpoint[i].expected)return false;
    return true;
}

/* r11_validate checks both complete images including 106b:0112 rev 2420,
 * CRC and equality. A PCI match cannot substitute for that validation. */
static inline bool pro112_shadow_matches(const struct r11_result *r) {
    return r && r->verdict==R11_VALID && r->guards==4 && r->passes==2 && r->loads==468;
}

/* No measured Pro STA identity yet. Record what a completed GET_REVINFO
 * resembles without turning the first observation into an allowlist. */
enum pro112_rev_source { PRO112_UNKNOWN, PRO112_PCI_ID, PRO112_SHADOW_ID };
static inline enum pro112_rev_source pro112_classify_revision(const struct sta_revision *r) {
    if(!r || r->vendor!=0x14e4 || r->device!=0x43a0 || r->bus!=1 ||
       r->chip!=0x4360 || r->chiprev!=3 || r->core!=42 || r->board_vendor!=0x106b)
        return PRO112_UNKNOWN;
    if(r->board==0x134)return PRO112_PCI_ID;
    if(r->board==0x112)return PRO112_SHADOW_ID;
    return PRO112_UNKNOWN;
}
