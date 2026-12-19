#ifndef TEST_SBS_FIXTURE_H
#define TEST_SBS_FIXTURE_H
#include <assert.h>
#include <srvros/sbs_sample.h>
struct battery {
    uint8_t memory[256],mode,address,output;
    unsigned step,busy,transactions,mode_reads;
    bool obf,stall,change_mode;
    uint16_t words[32];
};
static uint8_t fixture_status(void *v) { struct battery *b=v;return b->stall?2:b->obf?1:0; }
static uint8_t fixture_data(void *v) { struct battery *b=v;assert(b->obf);b->obf=false;return b->output; }
static void fixture_command(void *v,uint8_t n) { struct battery *b=v;assert(n==0x80||n==0x81);b->mode=n;b->step=0; }
static void fixture_value(void *v,uint8_t n) {
    struct battery *b=v;
    if(!b->step++) {
        b->address=n;
        if(b->mode==0x80) {
            if(n==0x20&&b->busy&&!--b->busy) b->memory[0x20]=0;
            b->output=b->memory[n];b->obf=true;
        }
        return;
    }
    assert(b->mode==0x81);
    /* Only EC-SMBus command-bank request writes: never battery write-word. */
    assert(b->address==0x20||b->address==0x22||b->address==0x23);
    b->memory[b->address]=n;
    if(b->address!=0x20) return;
    assert(n==9 && b->memory[0x22]==0x16); /* ReadWord, battery address 0x0b. */
    unsigned cmd=b->memory[0x23];assert(cmd<32);
    uint16_t word=b->words[cmd];
    if(cmd==3 && b->change_mode && ++b->mode_reads==2) word^=0x8000;
    b->memory[0x24]=word;b->memory[0x25]=word>>8;b->busy=2;b->transactions++;
}
static void setup(struct sbs_sampler *s,struct ec_transport *e,struct battery *b) {
    *s=(struct sbs_sampler){0};*b=(struct battery){0};
    b->words[0x1a]=0x31;b->words[9]=12000;b->words[10]=(uint16_t)-250;
    b->words[13]=86;b->words[15]=4300;b->words[16]=5000;b->words[24]=6000;
    b->words[8]=2981;b->words[18]=120;b->words[19]=65535;b->words[22]=0xc0;
    ec_transport_init(e,(struct ec_io){b,fixture_status,fixture_data,fixture_command,fixture_value});
}
#endif
