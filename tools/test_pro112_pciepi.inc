/* Link the actual PCI owner and mapping owner to a single fake endpoint. */
extern bool test_erom_map(struct air61_read_pass_result *);
enum scenario { VALID, WRONG_PI, ALL_ONES, DIFFER, LOST_WINDOW, LOST_STATUS,
                BAD_OWNER, LOST_FENCE, RESTORE_FAIL, WRONG_TARGET, LATE_DRIFT };
static enum scenario scenario;
static unsigned reads;
uint16_t test_pi_read(uint64_t va) {
    assert(va==0xffffc001c0000800ull && ep[32]==0x18003000 && ep[1]==0x08100402);
    assert(ep[28]==0x18101000 && switches==1 && reads<2);
    reads++;
    if (scenario==LOST_WINDOW) ep[28]=0;
    if (scenario==LOST_STATUS) ext[1]|=1;
    if (scenario==BAD_OWNER) ep[32]=0x18002000;
    if (scenario==LOST_FENCE) ep[1]|=4;
    if (scenario==ALL_ONES) return UINT16_MAX;
    if (scenario==DIFFER && reads==2) return 0x3457;
    return scenario==WRONG_PI?0x2456:0x3456;
}
int main(int argc,char **argv) {
    for (scenario=VALID;scenario<=LATE_DRIFT;scenario++) {
        reset();
        series.root=0x2000000;
        memset(&pi,0,sizeof pi);
        reads=0;
        emit=argc==2;
        if (emit && !strcmp(argv[1],"wrong")) scenario=WRONG_PI;
        if (scenario==RESTORE_FAIL) fault=STUCK;
        if (scenario==WRONG_TARGET) fault=IGNORE;
        if (scenario==LATE_DRIFT) fault=DRIFT;
        pro112_fence_once(true,args);
        assert(passed && !switches);
        bool success=test_erom_map(&passes[1]);
        pro112_pi_finish();
        pro112_fence_exit();
        assert(success==(scenario==VALID || scenario==WRONG_PI || scenario==LATE_DRIFT));
        assert(stores==1 && pi.loads==reads && !pro112_pi_switch());
        if (scenario==WRONG_TARGET) assert(!reads && switches==1 && ep[32]==D11_PAGE);
        else if (scenario==BAD_OWNER) assert(reads==1 && switches==1 && ep[32]==0x18002000);
        else if (scenario==LOST_FENCE) assert(reads==1 && switches==1 && ep[32]==TARGET_PAGE);
        else {
            assert(switches==2);
            if (scenario==RESTORE_FAIL) assert(ep[32]==TARGET_PAGE && !sw.ok);
            else if (scenario==LATE_DRIFT) assert(!sw.ok && ep[32]==0x18002000);
            else assert(ep[32]==D11_PAGE);
            if (scenario==LOST_WINDOW || scenario==LOST_STATUS || scenario==ALL_ONES) assert(reads==1);
            else assert(reads==2);
        }
        if (success && scenario!=LATE_DRIFT) assert(sw.ok && pi.match);
        if (emit) break;
    }
}
