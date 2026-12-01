#include <srvros/sdhci.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

struct fixture {
    uint32_t status, response, arg, present;
    unsigned words, commands, writes;
    int mode;
};
static uint32_t rd(void *ctx, uint16_t reg) {
    struct fixture *f = ctx;
    if (reg == 0x24) return f->present;
    if (reg == 0x30) return f->status;
    if (reg == 0x10) return f->response;
    if (reg == 0x20) {
        unsigned i = f->words++;
        if (f->words == 128 && f->mode != 3) f->status |= 2;
        return ((uint32_t)(uint8_t)(i * 4)) | ((uint32_t)(uint8_t)(i * 4 + 1) << 8) | ((uint32_t)(uint8_t)(i * 4 + 2) << 16) | ((uint32_t)(uint8_t)(i * 4 + 3) << 24);
    }
    assert(0); return 0;
}
static void wr32(void *ctx, uint16_t reg, uint32_t value) {
    struct fixture *f = ctx; ++f->writes;
    if (reg == 0x30) f->status &= ~value;
    else if (reg == 0x08) f->arg = value;
    else assert(0);
}
static void wr16(void *ctx, uint16_t reg, uint16_t value) {
    struct fixture *f = ctx; ++f->writes;
    if (reg == 0x04) assert(value == 512);
    else if (reg == 0x06) assert(value == 1);
    else if (reg == 0x0c) assert(value == 0x10);
    else if (reg == 0x0e) {
        assert(value == 0x113a); ++f->commands;
        if (f->mode == 1) f->status = 0x8000;
        else if (f->mode != 2) f->status = 0x21;
    } else assert(0);
}
static const struct sdhci_pio_ops ops = {.read32=rd, .write32=wr32, .write16=wr16};
int main(void) {
    struct sdhci_pio h; struct fixture f = {.present = 1u << 16};
    uint8_t out[512], saved[512]; memset(out, 0xa5, sizeof(out));
    assert(!sdhci_pio_init(&h, ops, &f, 0, 10));
    assert(sdhci_pio_init(&h, ops, &f, 100, 10));
    assert(!sdhci_pio_read_block(&h, 100, out) && f.writes == 0);
    assert(sdhci_pio_read_block(&h, 7, out) && f.arg == 7 && f.words == 128);
    for (unsigned i=0;i<512;++i) assert(out[i] == (uint8_t)i);
    for (int mode=1;mode<=4;++mode) {
        memset(&f, 0, sizeof(f)); f.present=1u<<16; f.mode=mode;
        if (mode==4) f.response=1u<<31;
        memset(out, 0x5a, sizeof(out)); memcpy(saved,out,sizeof(out));
        assert(sdhci_pio_init(&h, ops, &f, 100, 3));
        assert(!sdhci_pio_read_block(&h, 1, out));
        assert(h.retired && !memcmp(out,saved,sizeof(out)));
        unsigned n=f.writes; assert(!sdhci_pio_read_block(&h, 1, out) && f.writes==n);
    }
    memset(&f,0,sizeof(f)); assert(sdhci_pio_init(&h,ops,&f,1,3));
    assert(!sdhci_pio_read_block(&h,0,out) && h.retired && !f.writes);
    memset(&f, 0, sizeof(f)); f.present = (1u << 16) | 1u;
    assert(sdhci_pio_init(&h,ops,&f,1,3));
    assert(!sdhci_pio_read_block(&h,0,out) && h.retired && !f.writes);
    memset(&f, 0, sizeof(f)); f.present = 1u << 16; f.status = 0x8000;
    assert(sdhci_pio_init(&h,ops,&f,1,3));
    assert(!sdhci_pio_read_block(&h,0,out) && h.retired && !f.writes);
    puts("sdhci PIO tests passed");
}
