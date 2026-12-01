#include <srvros/sdhci.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct fixture { uint32_t status, arg, response[4], cmds[32]; unsigned n; uint16_t clock; uint8_t reset; int fault; };
static uint8_t r8(void *c,uint16_t r) { struct fixture *f=c; if(r==0x2f)return f->reset; if(r>=0x10 && r<0x20)return (uint8_t)(f->response[(r-0x10)/4]>>((r%4)*8)); assert(0);return 0; }
static uint16_t r16(void *c,uint16_t r) { struct fixture *f=c; if(r==0xfe)return 2; if(r==0x2c)return f->clock|2; assert(0);return 0; }
static uint32_t r32(void *c,uint16_t r) { struct fixture *f=c; if(r==0x24)return 1u<<16; if(r==0x30)return f->status; if(r==0x40)return (1u<<24)|(52u<<8); if(r>=0x10 && r<0x20)return f->response[(r-0x10)/4]; assert(0);return 0; }
static void w8(void *c,uint16_t r,uint8_t v) { struct fixture *f=c; if(r==0x2f) { assert(v==1); f->reset=f->fault==1?1:0; } else if(r==0x28)assert(v==0); else if(r==0x29)assert(v==15); else assert(0); }
static void w32(void *c,uint16_t r,uint32_t v) { struct fixture *f=c; if(r==0x30)f->status&=~v; else if(r==0x08)f->arg=v; else if(r==0x34||r==0x38){} else assert(0); }
static void w16(void *c,uint16_t r,uint16_t v) { struct fixture *f=c; if(r==0x2c){f->clock=v;return;} assert(r==0x0e); unsigned cmd=v>>8; assert(f->n<32); f->cmds[f->n++]=cmd; memset(f->response,0,sizeof(f->response)); switch(cmd) {
case 0: assert(f->arg==0 && (v&255)==0); break;
case 8: assert(f->arg==0x1aa && (v&255)==0x1a); f->response[0]=f->fault==2?0:0x1aa; break;
case 55: assert(f->arg==0); break;
case 41: assert(f->arg==0x40ff8000 && (v&255)==2); f->response[0]=f->fault==3?0:0xc0ff8000; break;
case 2: assert((v&255)==9); break;
case 3: f->response[0]=0x12340000; break;
case 9: assert(f->arg==0x12340000); f->response[3]=0x00400000; f->response[1]=0x000fff00; break;
case 7: assert(f->arg==0x12340000 && (v&255)==0x1b); break;
default: assert(0); }
f->status|=1; }
int main(void) { struct sdhci_pio_ops o={.read8=r8,.read16=r16,.read32=r32,.write8=w8,.write16=w16,.write32=w32}; struct fixture f={0}; struct sdhci_card c;
assert(sdhci_card_init(&c,o,&f,8)); assert(c.stage==SDHCI_CARD_READY && c.blocks==4194304 && c.rca==0x1234 && !c.pio.retired);
unsigned expected[]={0,8,55,41,2,3,9,7}; assert(f.n==8); for(unsigned n=0;n<8;n++)assert(f.cmds[n]==expected[n]);
memset(&f,0,sizeof(f)); f.fault=1; assert(!sdhci_card_init(&c,o,&f,3) && c.stage==SDHCI_CARD_RESET && c.pio.retired);
memset(&f,0,sizeof(f)); f.fault=2; assert(!sdhci_card_init(&c,o,&f,3) && c.stage==SDHCI_CARD_CMD8 && c.pio.retired);
memset(&f,0,sizeof(f)); f.fault=3; assert(!sdhci_card_init(&c,o,&f,3) && c.stage==SDHCI_CARD_ACMD41 && c.pio.retired);
puts("sdhci card tests passed"); }
