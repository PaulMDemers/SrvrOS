// Attended x64 EFI observation. No MMIO reads, page-table changes, runtime
// services, disk writes, normal boot continuation or device grants.
#include "cpu_mapping.c"
#include <srvros/font5x7.h>

#define HIGH 0xffff8000fed91000ull
struct panel { uint64_t base, size; uint32_t width, height, stride, format; };
struct services {
    uint8_t pad[0xe8];
    uintptr_t (__attribute__((ms_abi)) *ExitBootServices)(void *, uintptr_t);
};
struct point {
    struct context c;
    struct walk w;
    int error;
    uint64_t entries[6];
};
static struct point pre[2], post[2];
static struct panel screen;
static uint64_t release_id, pages[TABLE_LIMIT];
static unsigned used;
static bool collecting;
static uint32_t before_smi;
static const void *memory;
static size_t descriptors, step;
static unsigned scale;
static uint64_t last_byte;

static bool known(uint64_t address)
{
    for (unsigned i = 0; i < used; i++) if (pages[i] == address) return true;
    return false;
}

// survey() checks the EFI descriptor and table cache type first. Freeze the
// list after the very first walk. Never chase a new post-exit table pointer.
static const volatile uint64_t *approved(uint64_t address)
{
    if (!known(address)) {
        if (!collecting || used >= TABLE_LIMIT) return NULL;
        pages[used++] = address;
    }
    return identity(address);
}

static bool context_equal(const struct context *x, const struct context *y)
{
    return x->root == y->root && x->cr4 == y->cr4 && x->efer == y->efer &&
           x->large == y->large && x86_cache_equal(&x->cache, &y->cache);
}

// Recheck actual paging slots independently of the decoded summary.
// For output RAM, require a writable identity mapping over the entire span.
static bool path(uint64_t va, uint64_t *slots, bool write)
{
    uint64_t page = pre[0].c.root;
    bool user = true;
    for (unsigned level = 4; level; --level) {
        if (page == TARGET || !known(page)) return false;
        unsigned shift = 12 + 9 * (level - 1);
        uint64_t entry = identity(page)[(va >> shift) & 511];
        if (!(entry & 1) || (write && !(entry & 2))) return false;
        user &= !!(entry & 4);
        if (slots && level >= 2) slots[4-level] = entry & ~0x60ull;
        page = entry & FLAGS_MASK;
        if (level == 1 || (entry & 128)) {
            if (level == 4 || (slots && level != 2)) return false;
            if (level > 1) page &= ~PAGE;
            const uint64_t mask = (1ull << shift) - 1;
            return !user && !(page & mask) &&
                   (page | (va & mask)) == (slots ? TARGET : va);
        }
    }
    return false;
}

static bool output_safe(void)
{
    uint64_t root;
    __asm__ volatile("mov %%cr3,%0" : "=r"(root) :: "memory");
    if (root != pre[0].c.root) return false;
    for (uint64_t v = screen.base; v <= last_byte; v += PAGE)
        if (!path(v, NULL, true)) return false;
    return true;
}

static bool expected(const struct report *r)
{
    const struct mapping low = {TARGET,2,1,0,1,0,0,6,0};
#ifdef TERMINAL_OVMF
    return r->identity == 1 && r->aliases == 1 && !r->non_uc && r->wp &&
           r->uc_slots == 0x88 && !__builtin_memcmp(&r->direct,&low,sizeof(low));
#else
    const struct mapping high = {HIGH,2,1,0,1,0,0,6,0};
    return r->identity == 1 && r->aliases == 2 && !r->non_uc && r->wp &&
           r->uc_slots == 8 && !__builtin_memcmp(&r->direct,&low,sizeof(low)) &&
           !__builtin_memcmp(&r->other,&high,sizeof(high));
#endif
}

static bool same_entries(const struct point *a, const struct point *b)
{
    return !__builtin_memcmp(a->entries,b->entries,sizeof(a->entries));
}

static int measure(struct point p[2])
{
    struct context end;
    for (unsigned i = 0; i < 2; i++) {
        struct point *x = &p[i];
        if (!sample(&x->c) || !context_equal(&pre[0].c,&x->c)) return 1;
        x->w = (struct walk){memory,descriptors,step,&x->c,approved,0,{0}};
        collecting = x == pre;
        x->error = survey(&x->w);
        collecting = false;
        if (x->error) return 2;
        if (!expected(&x->w.r) || !path(TARGET,x->entries,false)
#ifndef TERMINAL_OVMF
            || !path(HIGH,x->entries+3,false)
#endif
            ) x->error = DRIFT;
    }
    if (!sample(&end) || !context_equal(&p[1].c,&end)) return 1;
    if (!equal(&p[0].w,&p[1].w) || !same_entries(p,p+1)) return 2;
    return p[0].error || p[1].error || !same_entries(pre,p) ? 3 : 0;
}

// Only the inherited visible framebuffer is written. No reads, BLT,
// mode switches, flips or new mappings. Every line has a fixed extent.
enum { COLS=62, ROWS=10 };
static char text[ROWS][COLS];
static unsigned row, col;
static void put(char c)
{
    if (row < ROWS && col < COLS) text[row][col++] = c;
}
static void label(const char *s)
{
    while (*s) put(*s++);
}
static void hex(uint64_t n, unsigned digits)
{
    while (digits) put("0123456789abcdef"[(n >> (4 * --digits)) & 15]);
}
static void line(unsigned r, const char *s)
{
    row = r; col = 0; label(s);
}
static void mapping(unsigned i, const char *name, const struct mapping *m)
{
    line(i,name); hex(m->address,16); label(" L"); hex(m->level,1);
    label(" WUX "); hex(m->writable,1); hex(m->user,1); hex(m->executable,1);
    label(" IDX "); hex(m->index,1); label(" MPE ");
    hex(m->mt,1); hex(m->pt,1); hex(m->effective,1);
}
static void render(void)
{
    volatile uint32_t *fb = (volatile uint32_t *)(uintptr_t)screen.base;
    for (unsigned r=0; r<ROWS; r++) for (unsigned y=0; y<10*scale; y++) {
        unsigned gy=y/scale;
        size_t at=(size_t)(r*10*scale+y+16)*screen.stride+16;
        for (unsigned c=0; c<COLS; c++) {
            unsigned ch=(unsigned char)text[r][c];
            unsigned bits=ch >= 32 && ch <= 126 && gy<7 ? srv_font5x7[ch-32][gy] : 0;
            for (unsigned x=0; x<6; x++) {
                uint32_t color=(bits & (32u >> (x+1))) ? 0xffffff : 0x102030;
                for (unsigned j=0; j<scale; j++) fb[at++]=color;
            }
        }
    }
    __asm__ volatile("sfence" ::: "memory");
}
static void title(const char *state)
{
    __builtin_memset(text,' ',sizeof(text));
#ifdef TERMINAL_OVMF
    line(0,"VM ONLY ");
#else
    line(0,"PRO STOP ");
#endif
    label(state); label(" "); hex(release_id,16);
    line(8,"NO VT-D READ   NO GRANT   PHOTOGRAPH ALL LINES");
    line(9,"POWER OFF AND RESTART FOR UBUNTU");
}
static _Noreturn void hold(void)
{
    for (;;) __asm__ volatile("cli; hlt" ::: "memory");
}
__attribute__((noinline)) static _Noreturn void after_exit(void)
{
    int rc=measure(post);
    if (!output_safe()) hold(); // Keep the pre-exit panel in place.
    bool pair=rc==0;
    bool full=pair && equal(&pre->w,&post->w);
    title(pair ? "EXIT MATCH" : "EXIT REFUSED");
    line(1,"RC "); hex(rc,2); label(" WALK "); hex(post->error,2);
    label(" PAIR "); hex(pair,1); label(" WHOLE "); hex(full,1);
    line(2,"TABLES HEX "); hex(pre->w.r.tables,4); label(" TO "); hex(post->w.r.tables,4);
    label(" N "); hex(post->w.r.aliases,2); label(" WP "); hex(post->w.r.wp,1);
    label(" UC "); hex(post->w.r.uc_slots,2);
    mapping(3,"I ",&post->w.r.direct); mapping(4,"A ",&post->w.r.other);
    line(5,"MAP "); hex(pre->w.hash,16); label(" TO "); hex(post->w.hash,16);
    line(6,"SMI ");
#ifndef TERMINAL_OVMF
    uint64_t smi=0;
    msr(NULL,0x34,&smi);
    hex(before_smi,8); label(" TO "); hex(smi,8);
#else
    label("NA");
#endif
    uint32_t crc=~0u;
    for (unsigned i=0; i<7*COLS; i++) {
        crc ^= ((unsigned char *)text)[i];
        for (unsigned j=0; j<8; j++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    line(7,"CRC "); hex(~crc,8);
    render();
    hold();
}

int pro121_terminal(struct services *gBS, void *efi_image_handle, uintptr_t efi_mmap_key,
                    const void *map, size_t n, size_t stride, const struct panel *p,
                    uint64_t id, uint32_t smi)
{
    screen=*p; memory=map; descriptors=n; step=stride; release_id=id; before_smi=smi;
#ifdef TERMINAL_OVMF
    scale=2;
    if (screen.base < 0x80000000 || screen.base >= 0xf0000000) return 4;
#else
    scale=6;
    if (p->base!=0xb0000000 || p->width!=2560 || p->height!=1600) return 4;
#endif
    if (!id || screen.format>1 || screen.base % PAGE || screen.stride!=screen.width ||
        screen.width>4096 || screen.height>2160 || screen.width<16+COLS*6*scale ||
        screen.height<16+ROWS*10*scale || screen.size<(uint64_t)screen.stride*screen.height*4)
        return 4;
    last_byte=screen.base+(16+ROWS*10*scale)*screen.stride*4-1;
    int rc=measure(pre);
    if (rc) return rc;
    for (unsigned i=0; i<used; i++) if (!path(pages[i],NULL,false)) return 2;
    if (!output_safe()) return 4;
#ifndef TERMINAL_OVMF
    uint64_t check;
    if (!msr(NULL,0x34,&check) || (uint32_t)check!=smi) return 5;
#endif
    title("WAIT - NO RESULT");
    line(2,"IF THIS REMAINS FOR 30 SECONDS TAKE A PHOTO");
    render();
    uintptr_t status;
#if defined(TERMINAL_OVMF) && defined(TERMINAL_BAD_KEY)
    efi_mmap_key ^= 1; // Exercise failed exit in a disposable guest only.
#endif
    // Pinned Limine service call and successful x64 return barrier.
    // A failed exit is terminal. No retry or firmware calls after the attempt.
    status = gBS->ExitBootServices(efi_image_handle, efi_mmap_key);
    if (status) {
        __asm__ volatile("cli" ::: "memory");
        if (output_safe()) {
            title("EXIT FAILED");
            line(1,"EFI "); hex(status,16);
            render();
        }
        hold();
    }
    __asm__ volatile("cli" ::: "memory");
    after_exit();
}
