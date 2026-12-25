#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/diagnostics/pro112_dmar.h"

/* Synthetic header. The optional replay accepts the private ACPI file
 * without adding its bytes or firmware identity to the fixture. */
static const uint8_t layout[136]={
    'D','M','A','R',136,0,0,0,1,
    [36]=38,1,
    [48]=0,0,24,0,0,0,0,0,0,0,0xd9,0xfe,0,0,0,0,
    1,8,0,0,0,0,2,0,
    0,0,32,0,1,0,0,0,0,0x10,0xd9,0xfe,0,0,0,0,
    3,8,0,0,2,0xf0,31,0,4,8,0,0,0,0xf0,15,0,
    1,0,32,0,0,0,0,0,0,0,0x80,0x7b,0,0,0,0,0xff,0xff,0x9f,0x7f,0,0,0,0,
    1,8,0,0,0,0,2,0
};

static void checksum(uint8_t *p,size_t len) {
    p[4]=len;
    p[5]=len>>8;
    p[9]=0;
    uint8_t sum=0;
    for (size_t i=0;i<len;++i) sum+=p[i];
    p[9]=-sum;
}

static void reject(uint8_t *p,size_t len) {
    struct vtd_dmar d;
    memset(&d,0xff,sizeof d);
    checksum(p,len);
    assert(!vtd_dmar_parse(&d,p,len));
    assert(!d.units && !d.scope_count && !d.reserved_count && !d.include_all);
    assert(!vtd_dmar_unit(&d,VTD_PCI,0x200,0) && !vtd_dmar_unreserved(&d,1,1));
}

int main(int argc,char **argv) {
    uint8_t p[4096];
    if (argc==2) {
        FILE *f=fopen(argv[1],"rb");
        assert(f && fread(p,1,sizeof p,f)==sizeof layout && feof(f));
        assert(!fclose(f) && pro112_dmar_matches(p,sizeof layout));
        puts("PASS archived Pro DMAR routing and graphics exclusion");
        return 0;
    }
    struct vtd_dmar d;
    memcpy(p,layout,136);
    assert(!vtd_dmar_parse(NULL,p,136) && !vtd_dmar_parse(&d,NULL,136));
    checksum(p,136);
    assert(pro112_dmar_matches(p,136) && vtd_dmar_parse(&d,p,136));
    assert(!vtd_dmar_unit(&d,VTD_PCI,0xf0f8,0) && !vtd_dmar_unit(&d,VTD_PCI,0x200,1));
    assert(!vtd_dmar_unit(&d,VTD_IOAPIC,0xf0f8,0) && !vtd_dmar_unit(&d,VTD_IOAPIC,0x200,2));
    assert(vtd_dmar_unreserved(&d,0x1000,0x7b7ff000));
    assert(!vtd_dmar_unreserved(&d,0x1000,0x7b7ff001));
    assert(vtd_dmar_unreserved(&d,0x7fa00000,4096));
    assert(!vtd_dmar_unreserved(&d,0x7f9fffff,4096));
    assert(!vtd_dmar_unreserved(&d,0xfed8ffff,2) && !vtd_dmar_unreserved(&d,0xfed91fff,1));
    assert(!vtd_dmar_unreserved(&d,0xfeefffff,1) && !vtd_dmar_unreserved(&d,1,UINT64_MAX));
    assert(vtd_dmar_unreserved(&d,(1ull<<39)-1,1) && !vtd_dmar_unreserved(&d,1ull<<39,1));
    for (size_t len=0;len<136;++len) assert(!vtd_dmar_parse(&d,p,len));
    for (size_t i=0;i<136;++i) {
        p[i]^=1;
        assert(!vtd_dmar_parse(&d,p,136));
        p[i]^=1;
    }
    for (size_t i=36;i<136;++i) for (unsigned b=1;b<256;b<<=1) {
        memcpy(p,layout,136);
        p[i]^=b;
        checksum(p,136);
        assert(!pro112_dmar_matches(p,136));
    }
    for (size_t i=48;i<136;++i) {
        memcpy(p,layout,136);
        if (i==72 || i==104) {
            checksum(p,i);
            assert(vtd_dmar_parse(&d,p,i) && d.include_all==(i==104));
            assert(vtd_dmar_unit(&d,VTD_PCI,0x200,0)==(i==104 ? 0xfed91000 : 0));
        } else reject(p,i);
    }
    const uint8_t changes[][2]={{36,52},{37,3},{38,1},{48,2},{50,0},{52,1},{54,1},
        {56,1},{64,2},{65,10},{66,1},{68,1},{70,32},{71,8},{76,2},{81,0},{88,1},
        {96,3},{104,2},{108,1},{112,1},{120,254},{128,3}};
    for (unsigned i=0;i<sizeof changes/sizeof *changes;++i) {
        memcpy(p,layout,136);
        p[changes[i][0]]=changes[i][1];
        if (changes[i][0]==96) p[100]=2;
        reject(p,136);
    }
    memcpy(p,layout,136);
    memset(p+120,0xff,8);
    reject(p,136);
    memcpy(p,layout,136);
    memcpy(p+136,p+104,32);
    reject(p,168);
    memcpy(p,layout,136);
    memcpy(p+104,p+72,32);
    reject(p,136);
    memcpy(p,layout,136);
    memcpy(p+96,p+88,8);
    p[96]=4;
    reject(p,136);
    puts("PASS bounded DMAR scopes, register and reservation exclusion, malformed tables and 800 profile changes");
}
