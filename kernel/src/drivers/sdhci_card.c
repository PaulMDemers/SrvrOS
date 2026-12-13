#include <srvros/sdhci.h>

/* Restricted legacy-voltage, block-addressed SD initialization. The caller
 * owns PCI discovery/mapping and controller lifetime. */
enum {
    ARG=0x08, CMD=0x0e, RESP=0x10, PRESENT=0x24, HOST_CONTROL=0x28,
    POWER=0x29, CLOCK=0x2c, RESET=0x2f, STATUS=0x30,
    STATUS_ENABLE=0x34, SIGNAL_ENABLE=0x38, CAPS=0x40, VERSION=0xfe,
    CMD_INHIBIT=1, DATA_INHIBIT=2, CARD_PRESENT=1u<<16,
    DONE=1, ERROR=0xffff8000u, R1_ERROR=0xfff9a000u,
    OCR_READY=1u<<31, OCR_CCS=1u<<30
};
struct init {
    struct sdhci_pio_ops o; void *ctx; uint32_t limit;
};
static bool wait8(struct init *i, uint16_t r, uint8_t mask, uint8_t want) {
    for (uint32_t n=0;n<i->limit;n++)
        if ((i->o.read8(i->ctx,r)&mask)==want) return true;
    return false;
}
static bool wait16(struct init *i, uint16_t r, uint16_t mask, uint16_t want) {
    for (uint32_t n=0;n<i->limit;n++)
        if ((i->o.read16(i->ctx,r)&mask)==want) return true;
    return false;
}
static bool idle(struct init *i, uint32_t mask) {
    for (uint32_t n=0;n<i->limit;n++) {
        uint32_t p=i->o.read32(i->ctx,PRESENT);
        if (!(p&CARD_PRESENT)) return false;
        if (!(p&mask)) return true;
    }
    return false;
}
static bool command(struct init *i, uint8_t cmd, uint32_t arg, uint16_t flags,
                    uint32_t *response) {
    if (!idle(i,CMD_INHIBIT)) return false;
    uint32_t old=i->o.read32(i->ctx,STATUS);
    if (old&ERROR) return false;
    i->o.write32(i->ctx,STATUS,DONE);
    i->o.write32(i->ctx,ARG,arg);
    i->o.write16(i->ctx,CMD,((uint16_t)cmd<<8)|flags);
    for (uint32_t n=0;n<i->limit;n++) {
        if (!(i->o.read32(i->ctx,PRESENT)&CARD_PRESENT)) return false;
        uint32_t s=i->o.read32(i->ctx,STATUS);
        if (s&ERROR) return false;
        if (s&DONE) {
            i->o.write32(i->ctx,STATUS,DONE);
            if (response) *response=i->o.read32(i->ctx,RESP);
            return true;
        }
    }
    return false;
}
static bool command_r1(struct init *i, uint8_t cmd, uint32_t arg, uint16_t flags) {
    uint32_t r;
    return command(i,cmd,arg,flags,&r) && !(r&R1_ERROR);
}

bool sdhci_card_init(struct sdhci_card *card, struct sdhci_pio_ops ops,
                     void *context, uint32_t poll_limit) {
    if (!card) return false;
    card->stage=SDHCI_CARD_INVALID; card->blocks=0; card->rca=0;
    card->pio.retired=true;
    if (!ops.read8 || !ops.read16 || !ops.read32 || !ops.write8 ||
        !ops.write16 || !ops.write32 || !poll_limit) return false;
    struct init i={ops,context,poll_limit};
    card->stage=SDHCI_CARD_RESET;
    ops.write32(context,SIGNAL_ENABLE,0);
    ops.write8(context,RESET,1);
    if (!wait8(&i,RESET,1,0)) return false;
    card->stage=SDHCI_CARD_CAPABILITIES;
    uint16_t version=ops.read16(context,VERSION)&0xff;
    uint32_t cap=ops.read32(context,CAPS), base=(cap>>8)&0xff;
    if ((version!=1 && version!=2) || !(cap&(1u<<24)) || !base) return false;
    /* Both v2/v3 accept power-of-two divisors. Largest divisor is 256. */
    uint32_t divisor=1;
    while (base*1000000u/divisor>400000u && divisor<256) divisor*=2;
    if (base*1000000u/divisor>400000u) return false;
    uint16_t encoded=divisor==1 ? 0 : (uint16_t)(divisor/2);
    card->stage=SDHCI_CARD_CLOCK;
    ops.write8(context,HOST_CONTROL,0);
    ops.write8(context,POWER,0x0f); /* 3.3 V + bus power */
    ops.write16(context,CLOCK,(uint16_t)((encoded<<8)|1));
    if (!wait16(&i,CLOCK,2,2)) return false;
    ops.write16(context,CLOCK,(uint16_t)((encoded<<8)|5));
    ops.write32(context,STATUS_ENABLE,0xffffffffu);
    ops.write32(context,STATUS,0xffffffffu);
    card->stage=SDHCI_CARD_PRESENT;
    if (!idle(&i,CMD_INHIBIT|DATA_INHIBIT)) return false;
    card->stage=SDHCI_CARD_CMD0;
    if (!command(&i,0,0,0,0)) return false;
    card->stage=SDHCI_CARD_CMD8;
    uint32_t r;
    if (!command(&i,8,0x1aa,0x1a,&r) || (r&0xfff)!=0x1aa) return false;
    card->stage=SDHCI_CARD_ACMD41;
    bool ready=false;
    for (uint32_t n=0;n<1024 && n<poll_limit;n++) {
        if (!command_r1(&i,55,0,0x1a) || !command(&i,41,0x40ff8000,0x02,&r)) return false;
        if (r&OCR_READY) { ready=(r&OCR_CCS)!=0; break; }
    }
    if (!ready) return false;
    card->stage=SDHCI_CARD_CMD2;
    if (!command(&i,2,0,0x09,0)) return false; /* R2: 136-bit, CRC */
    card->stage=SDHCI_CARD_CMD3;
    if (!command(&i,3,0,0x1a,&r) || !(r>>16) || (r&0xe000u)) return false;
    card->rca=(uint16_t)(r>>16);
    card->stage=SDHCI_CARD_CMD9;
    if (!command(&i,9,(uint32_t)card->rca<<16,0x09,0)) return false;
    /* SDHCI strips the low CRC byte from R2; reassemble CSD [127:0]. */
    uint32_t w0=(ops.read32(context,0x1c)<<8)|ops.read8(context,0x1b);
    uint32_t w1=(ops.read32(context,0x18)<<8)|ops.read8(context,0x17);
    uint32_t w2=(ops.read32(context,0x14)<<8)|ops.read8(context,0x13);
    if ((w0>>30)!=1) return false;
    uint32_t csize=((w1&0x3f)<<16)|(w2>>16);
    card->blocks=((uint64_t)csize+1)*1024;
    card->stage=SDHCI_CARD_CMD7;
    if (!command_r1(&i,7,(uint32_t)card->rca<<16,0x1b) || !idle(&i,DATA_INHIBIT)) return false;
    if (!sdhci_pio_init(&card->pio,ops,context,card->blocks,poll_limit)) return false;
    card->stage=SDHCI_CARD_READY;
    return true;
}
