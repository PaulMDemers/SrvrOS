#include <srvros/display_profile.h>
#include <srvros/laptop_probe.h>
static uint32_t le32(const uint8_t *b) { return b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24; }
static bool equal(const uint8_t *a,const char *b,size_t n) { for(size_t i=0;i<n;i++) if(a[i]!=(uint8_t)b[i]) return false;return true; }
static bool table_header(const uint8_t *b,size_t size,const char *sig,size_t minimum) {
    return b && size>=minimum && size<=1024*1024 && equal(b,sig,4) && le32(b+4)==size;
}
static bool table(const uint8_t *b,size_t size,const char *sig,size_t minimum) {
    if(!table_header(b,size,sig,minimum))return false;
    uint8_t sum=0;for(size_t i=0;i<size;i++) sum+=b[i];return !sum;
}
enum { AIR_DSDT_BYTES = 35034, AIR_DSDT_SEGMENTS = 3, AIR_SEGMENT_BYTES = AIR_DSDT_BYTES / AIR_DSDT_SEGMENTS };
_Static_assert(AIR_DSDT_SEGMENTS * AIR_SEGMENT_BYTES == AIR_DSDT_BYTES, "complete DSDT coverage");

/* States of the original FNV-1a stream at byte offsets 0, 11678, 23356 and
 * 35034. Verifying every boundary lets the CPU multiply three independent
 * accumulators in parallel while reading every current table byte. */
static const uint64_t air_hash_boundary[] = {
    0xcbf29ce484222325ull, 0x9b322111cda74768ull, 0xb811e4396d0f8337ull, 0xe0f810cb41f75c0bull
};
struct air_digest {
    uint64_t hash[AIR_DSDT_SEGMENTS];
    uint8_t sum;
};
static inline uint64_t fnv_byte(uint64_t hash, uint8_t byte) {
    return (hash ^ byte) * 1099511628211ull;
}
static struct air_digest air_firmware_digest(const uint8_t *table_bytes) {
    struct air_digest digest = {{air_hash_boundary[0], air_hash_boundary[1], air_hash_boundary[2]}, 0};
    for (size_t offset = 0; offset < AIR_SEGMENT_BYTES; ++offset) {
        uint8_t first = table_bytes[offset];
        uint8_t middle = table_bytes[AIR_SEGMENT_BYTES + offset];
        uint8_t last = table_bytes[2 * AIR_SEGMENT_BYTES + offset];
        digest.hash[0] = fnv_byte(digest.hash[0], first);
        digest.hash[1] = fnv_byte(digest.hash[1], middle);
        digest.hash[2] = fnv_byte(digest.hash[2], last);
        digest.sum += first + middle + last;
    }
    return digest;
}
static bool gas(const uint8_t *b,uint16_t port,unsigned width) {
    if(b[0]!=1 || b[1]!=width || b[2] || b[3]>2 || (b[4]|(uint16_t)b[5]<<8)!=port) return false;
    for(unsigned i=6;i<12;i++) if(b[i]) return false;
    return true;
}
bool laptop_resources_parse(struct laptop_resources *out,const uint8_t *ec,size_t en,const uint8_t *fa,size_t fn) {
    if(!out || !table(ec,en,"ECDT",83) || !table(fa,fn,"FACP",244) || en!=83 ||
       !gas(ec+36,0x66,8) || !gas(ec+48,0x62,8) || le32(ec+60) || ec[64]!=0x4e ||
       !equal(ec+65,"\\_SB.PCI0.LPCB.EC",18) || le32(fa+64)!=0x1804 ||
       le32(fa+68) || fa[89]!=2 || le32(fa+80)!=0x1880 || fa[92]!=32 ||
       !gas(fa+172,0x1804,16) || !gas(fa+220,0x1880,0)) return false;
    *out=(struct laptop_resources){0x66,0x62,0x1804,0x1899,0x40};return true;
}
bool laptop_firmware_match(const uint8_t *b,size_t n) {
    if (n != AIR_DSDT_BYTES || !table_header(b,n,"DSDT",36)) return false;
    struct air_digest digest = air_firmware_digest(b);
    for (size_t i = 0; i < AIR_DSDT_SEGMENTS; ++i)
        if (digest.hash[i] != air_hash_boundary[i+1]) return false;
    return digest.sum == 0;
}
struct laptop_backlight laptop_backlight_decode(uint32_t cpu,uint32_t cd,uint32_t pch,uint32_t pd) {
    struct laptop_backlight b={0};
    if(!(pch&(1u<<31)) || cpu==UINT32_MAX || pch==UINT32_MAX || !((pd>>16)&65535)) return b;
    b.period=pd>>16;
    if(pch&(1u<<30)) { b.mode=2;b.duty=pd&65535; }
    else if(cpu&(1u<<31)) { b.mode=1;b.duty=cd&65535; }
    if(!b.mode || b.duty>b.period) return (struct laptop_backlight){0};
    return b;
}

/* Read-only display diagnostic identity captured on the local Pro11,2.
 * This does not authorize EC access or a brightness provider. */
bool laptop_pro_display_match(uint16_t gpu,uint16_t pch,const uint8_t *b,size_t n) {
    if(gpu!=0x0d26 || pch!=0x8c4b || !table(b,n,"DSDT",36) || n!=27679) return false;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<n;i++) hash=(hash^b[i])*1099511628211ull;
    return hash==0x5c5e79599c550767ull;
}

/* MacBookPro12,1: captured DSDT shared by SMC and panel identity checks. */
bool laptop_pro121_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *b,size_t n) {
    if(gpu!=0x162b || pch!=0x9cc3 || n!=35326 || !table(b,n,"DSDT",36)) return false;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<n;i++) hash=(hash^b[i])*1099511628211ull;
    return hash==0xb55a3f94ba18eeffull;
}

bool laptop_pro81_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *b,size_t n) {
    if(gpu!=0x0126 || pch!=0x1c49 || !table(b,n,"DSDT",36) || n!=28434) return false;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<n;i++) hash=(hash^b[i])*1099511628211ull;
    return hash==0x6bcf19e6397e3e77ull;
}

/* Both Air6 models share this firmware signature. It cannot select a provider. */
static bool air6_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *b,size_t n) {
    if(gpu!=0x0a26 || pch!=0x9c43 || !table(b,n,"DSDT",36) || n!=31777) return false;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<n;i++) hash=(hash^b[i])*1099511628211ull;
    return hash==0xaf9a47bc352dc6bfull;
}

bool laptop_air61_display_match(uint16_t gpu,uint16_t pch,const uint8_t *b,size_t n) {
    return display_profile_is_air61() && air6_firmware_match(gpu,pch,b,n);
}

bool laptop_air62_probe_match(uint16_t gpu,uint16_t pch,uint32_t subsystem,const uint8_t *b,size_t n) {
    return display_profile_is_air62_board() && subsystem==0x011b106b && air6_firmware_match(gpu,pch,b,n);
}

/* Both captures use the same passive PM1, EC status and GPE ports. */
static bool passive_power_ports(const uint8_t *e,size_t en,const uint8_t *f,size_t fn) {
    struct laptop_resources r;
    if(!laptop_resources_parse(&r,e,en,f,fn))return false;
    /* Captured FADT legacy/extended agreement for the exact read-only domains.
     * PM1 status/enable are 16 bits each; GPE0 is 16 status + 16 enable bytes. */
    return fn==244 && f[46]==9 && !f[47] && le32(f+56)==0x1800 && !le32(f+60) &&
        f[88]==4 && !le32(f+84) && !f[93] &&
        (f[148]==1 && f[149]==32 && !f[150] && f[151]<=3 && le32(f+152)==0x1800 && !le32(f+156)) && gas(f+160,0,0) && gas(f+232,0,0);
}

/* Air7,2 firmware 489.0.0.0.0. Check both legacy and extended pointers.
 * The caller must still check NVS coverage and translation before FACS use. */
uint64_t laptop_air72_sleep_resources(uint16_t gpu,uint16_t pch,uint32_t subsystem,
    const uint8_t *d,size_t dn,const uint8_t *e,size_t en,const uint8_t *f,size_t fn) {
    if(gpu!=0x1626 || pch!=0x9cc3 || subsystem!=0x011b106b ||
       !laptop_firmware_match(d,dn) || !passive_power_ports(e,en,f,fn) ||
       f[8]!=5 || !equal(f+10,"APPLE Apple00",14) || le32(f+48)!=0xb2 ||
       f[52]!=0xf0 || f[53]!=0xf1 || le32(f+112)!=0xc4a5 ||
       !le32(f+40) || le32(f+40)!=le32(f+140) || le32(f+144) ||
       le32(f+36)!=le32(f+132) || le32(f+136) || (le32(f+36)&63))return 0;
    return le32(f+36);
}

bool laptop_air61_power_resources(uint16_t gpu,uint16_t pch,const uint8_t *d,size_t dn,const uint8_t *e,size_t en,const uint8_t *f,size_t fn) {
    return laptop_air61_display_match(gpu,pch,d,dn) && passive_power_ports(e,en,f,fn);
}

/* Air7,2 shares this DSDT. Require the captured Air7,1 graphics subsystem
 * before reading status. This gate never grants runtime EC ownership. */
bool laptop_air71_power_resources(uint16_t gpu, uint16_t pch, uint32_t subsystem,
    const uint8_t *d, size_t dn, const uint8_t *e, size_t en, const uint8_t *f, size_t fn) {
    return gpu==0x1626 && pch==0x9cc3 && subsystem==0x011a106b &&
        laptop_firmware_match(d,dn) && passive_power_ports(e,en,f,fn);
}
