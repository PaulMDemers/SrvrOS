/* Link the real PCI fence, mapping transaction and ROM reader against
 * the existing two host fixtures. Addresses below are synthetic. */
extern bool test_erom_map(struct air61_read_pass_result *);
static const uint32_t sample_rom[]={
    0x4bf80001,0x2a004211,3,0x18000005,0x181000c5,
    0x4bf81201,0x2a004211,0x103,0x18001005,0x181010c5,
    0x4bf83c01,0x01004411,0x203,0x18002005,0x08000135,0x08000000,0x181020c5,
    0x4bf83e01,0x02004211,0x303,0x18003005,0x181030c5,
    0x4bf81a01,0x11004211,0x403,0x18004005,0x181040c5,15
};
enum scenario { VALID, DIFFER, WRONG_TAG, NO_END, EXTEND, LOST_WINDOW, LOST_STATUS,
                BAD_OWNER, RESTORE_FAIL, WRONG_TARGET };
static enum scenario scenario;
static unsigned reads;
uint32_t test_erom_read(unsigned i) {
    assert(ep[1]==0x08100402 && ep[32]==ROM_PAGE && switches==1 && i<256);
    reads++;
    if (scenario==NO_END && i>=5) return 3;
    if (scenario==EXTEND && i==14) return 0x13d;
    if (scenario==EXTEND && i==15) return 15;
    if (scenario==EXTEND && i==16) return 0x1008;
    if (scenario==EXTEND && i==17) return 15;
    if (scenario==EXTEND && i==18) return 15;
    if (scenario==DIFFER && reads>sizeof sample_rom/4 && i==2) return 0x303;
    if (i==3) {
        if (scenario==LOST_WINDOW) ep[28]=0;
        if (scenario==LOST_STATUS) ext[1]|=1;
        if (scenario==BAD_OWNER) ep[32]=0x18002000;
        if (scenario==WRONG_TAG) return 2;
    }
    assert(i<sizeof sample_rom/4);
    return sample_rom[i];
}
int main(int argc,char **argv) {
    (void)argv;
    for (scenario=VALID;scenario<=WRONG_TARGET;scenario++) {
        reset();
        series.root=0x2000000;
        memset(&rom,0,sizeof rom);
        reads=0;
        emit=argc==2;
        if (scenario==RESTORE_FAIL) fault=STUCK;
        if (scenario==WRONG_TARGET) fault=IGNORE;
        pro112_fence_once(true,args);
        assert(passed && !switches);
        bool success=test_erom_map(&passes[1]);
        pro112_erom_finish();
        pro112_fence_exit();
        assert(success==(scenario==VALID || scenario==EXTEND));
        assert(reads==rom.loads && stores==1);
        if (scenario==BAD_OWNER) assert(switches==1 && ep[32]==0x18002000);
        else if (scenario==RESTORE_FAIL) assert(switches==2 && ep[32]==ROM_PAGE);
        else if (scenario==WRONG_TARGET) assert(switches==1 && !reads && ep[32]==D11_PAGE);
        else assert(switches==2 && ep[32]==D11_PAGE);
        if (scenario==NO_END) assert(reads==256);
        if (scenario==EXTEND) assert(reads==38);
        if (scenario>=WRONG_TAG && scenario<=BAD_OWNER && scenario!=NO_END && scenario!=EXTEND)
            assert(reads==4);
        if (scenario==VALID) assert(sw.ok && reads==2*sizeof sample_rom/4);
        if (emit) break;
    }
    return 0;
}
