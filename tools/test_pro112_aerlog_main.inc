static void prepare_log(void) {
    now=0;
    reset();
    hf_next=2;
    for (unsigned i=0;i<2;i++)
        early[i]=(struct hf_snapshot){rp[18],0x70110043,0x08100006,0x123c10,0x10110143,rp[18]};
    efi_ok=true;
    fault_at=0;
}
static void expect_log(bool ok) {
    pro112_fence_once(true,args);
    assert(!tracing && stable==(unsigned)ok && refused==(unsigned)!ok && copies==(ok?2u:0u));
    unsigned saved=step;
    pro112_fence_once(true,args);
    pro112_fence_exit();
    assert(step==saved && stable+refused==1 && stores<=1);
}
int main(int argc,char **argv) {
    (void)argv;
    if (argc==2) {
        prepare_log(); emit=true; expect_log(true);
        return 0;
    }
    for (unsigned boot=0;boot<2;boot++) {
        rp[18]=0x10000e|(boot<<16);
        prepare_log(); pending=999; expect_log(true); assert(step==68);
        for (unsigned i=1;i<=68;i++) {
            for (unsigned mode=0;mode<2;mode++) {
                prepare_log(); fault_at=i; corrupt=mode;
                expect_log(false);
                unsigned pos=(i-1)%24;
                assert(step==((mode && pos>=20)?68:i));
            }
        }
        prepare_log(); efi_ok=false; expect_log(false); assert(!step);
        prepare_log(); early[1].device^=1; expect_log(false); assert(!step);
        prepare_log(); hf_next=1; expect_log(false); assert(!step);
        prepare_log(); pending=1000; expect_log(false); assert(!step);
        prepare_log(); ignored=true; expect_log(false); assert(!step);
        prepare_log(); late=true; expect_log(false); assert(!step);
        prepare_log(); stopped=true; expect_log(false); assert(!step);
        prepare_log(); count=3; expect_log(false); assert(!step && !stores);
    }
    puts("PASS: two RP03 states, 272 injected read faults and 16 denied admissions");
}
