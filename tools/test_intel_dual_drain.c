#define _POSIX_C_SOURCE 200809L
#include <stdbool.h>
#include <stdint.h>
static bool intel_display_test_dual_read(uint32_t,uint32_t *);
static bool intel_display_test_dual_write(uint32_t,uint32_t);
#define INTEL_VTD_FIXTURE_MAIN single_fixture_main
#include "test_intel_vtd_native.c"

static unsigned peer_reads, peer_writes, peer_polls;
static void assert_peer_context(void)
{
    assert(wake_irq && requester_command==3 && source_engines_native.result.state==ISE_HELD);
    assert(scanout_boot_gate_held(&dual,dual.gate) && !vd_writes && !vtd_native.mapped);
    assert(dual.mapped && pa[INTEL_CAPTURE_PAGES+16]==INTEL_DMA_AIR_PEER_UNIT);
}

static bool intel_display_test_dual_read(uint32_t off,uint32_t *out)
{
    assert_peer_context();
    ++peer_reads;
    if (jf("dual-read",peer_reads)) return false;
    switch(off) {
    case 0:*out=0x10;break;
    case 8:*out=0x20660462;break;
    case 12:*out=0xd2008c;break;
    case 16:*out=0xf010da;break;
    case 20:case 36:case 52:case 0x64:case 0xbc:*out=0;break;
    case 28:*out=0x41000000;break;
    case 32:*out=0x8afa8000;break;
    case 44:*out=0x08000000;break;
    case 0xb8:*out=0x8afa7007;break;
    case 0x10c:
        *out=0x02000000;
        if(peer_writes) {
            ++peer_polls;
            *out=(strstr(engine_mode,"dual-timeout") || peer_polls<3) ? 0x92030000 : 0x12030000;
            if(strstr(engine_mode,"dual-granularity"))*out=0x14030000;
        }
        break;
    default:assert(false);return false;
    }
    if(peer_writes && off==0xb8 && strstr(engine_mode,"dual-irta"))*out^=4096;
    if(peer_writes && off==32 && strstr(engine_mode,"dual-root"))*out^=4096;
    if(peer_writes && off==28 && strstr(engine_mode,"dual-status"))*out^=0x80000000u;
    if(peer_writes && off==52 && strstr(engine_mode,"dual-fault"))*out=1;
    return true;
}

static bool intel_display_test_dual_write(uint32_t off,uint32_t value)
{
    assert_peer_context();
    assert(off==0x10c && value==0x90030000 && !peer_writes && dual.checks==2);
    ++peer_writes;
    if (strstr(engine_mode,"dual-restart")) engines_control[4]=0;
    return !strstr(engine_mode,"dual-uncertain");
}

static int dual_case(int argc,char **argv)
{
    assert(argc==2);
    int result=vtd_case(argc,argv);
    bool ok=!strcmp(argv[1],"--wake-engine-report") || !strcmp(argv[1],"--wake-engine-entry-off-report");
    assert(dual.gate && scanout_boot_gate_held(&dual,dual.gate)==!ok);
    assert(dual.released==ok && peer_writes<=1 && vd_writes<=1);
    if(ok) {
        assert(dual.checks==5 && dual.retired && !dual.mapped && dual.peer.writes==1);
        assert(dual.peer.state==INTEL_PEER_DMA_MEMORY_DRAINED && dual.end<=vtd_native.begin);
        assert(peer_writes==1 && vd_writes==1 && vtd_returned());
    } else {
        assert(requester_command==3);
        if(strstr(argv[1],"requester-none") || strstr(argv[1],"late-peer"))assert(vtd_native.complete && !dual.released);
        else assert(!vtd_native.complete && vtd_native.retained);
        if(strstr(argv[1],"dual-"))assert(!vd_writes);
    }
    printf("dual-fixture: reads=%u writes=%u graphics=%u checks=%u released=%u\n",
        peer_reads,peer_writes,vd_writes,dual.checks,dual.released);
    return result;
}

int main(int argc,char **argv)
{
#ifndef _WIN32
    if(argc==2 && !strcmp(argv[1],"--fixture-server"))return fixture_server(dual_case);
#endif
    return dual_case(argc,argv);
}
