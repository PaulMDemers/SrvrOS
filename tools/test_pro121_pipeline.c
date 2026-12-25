#include <assert.h>
#include <stdio.h>
#include "../kernel/diagnostics/pro121_pipeline.h"

#include "pro121_pipeline_fixture.h"

static void run(enum fault f,bool enabled,unsigned index) {
    struct simulation s={.epoch=7,.fault=f,.plane=true,.selector=0x01000012,.enabled=enabled,.index=index};
    struct p121_model m={0};
    struct p121_model_io io={&s,clock_us,held,read_word,select_bank,block,peer,
        snapshot,progress,issue,release,pause_step};
    bool success=f==OK || f==LAST_POLL;
    assert(p121_model_run(&m,io,7)==success);
    if(success) {
        assert(m.state==P121_RETURNED && m.completed==31 && m.posted &&
            m.issued==6 && m.polls==3 && s.release==1 && !s.closed);
        assert(m.queue==(enabled?QUEUE_FIRMWARE:QUEUE_DISABLED) && m.serial==9 &&
            m.retirement_polls==(f==LAST_POLL?256u:6u) && m.progress.memory==31 && m.progress.pipeline==31);
    } else {
        bool refused=f<=RESET || (f>=BAD_START && f<=OLD_BASELINE);
        assert(m.state==(refused?P121_REFUSED:P121_RETAINED) && s.blocks==!refused);
        if(f==UNCERTAIN)assert(s.writes==index+1 && m.issued==index);
        else if((f>=STUCK && f<=LATE) || f==REPLACED_PIN || f==NEW_HOLD || f==LATE_REGRESSION)
            assert(s.writes==1);
        else if((f>=POST_FAIL && f<=NO_REOPEN) || f==PIN_ON_RETURN || f==RETURN_HOLD)assert(s.writes==6);
        else assert(!s.writes);
        assert(s.release==(f==RELEASE_FAIL || f==NO_REOPEN || f==PIN_ON_RETURN || f==RETURN_HOLD));
        if(f==MISSING_PIPE || f==MISSING_MEMORY)
            assert(m.retirement_polls==256 && s.samples==256 && !s.bank_mask);
    }
    unsigned old=s.reads;
    assert(!p121_model_run(&m,io,7) && s.reads==old);
}
int main(void) {
    struct simulation s={.epoch=7,.plane=true};
    struct p121_model m={0};
    struct p121_model_io io={&s,clock_us,held,read_word,select_bank,block,peer,
        snapshot,progress,issue,release,pause_step};
    assert(intel_bdw_bcs_port_claim(&s) && !intel_bdw_bcs_port_seal());
    assert(!p121_model_run(&m,io,7) && m.state==P121_REFUSED && !s.blocks && !s.reads);
    assert(intel_bdw_bcs_port_release(&s) && intel_bdw_bcs_port_seal());
    unsigned cases=1;
    for(unsigned enabled=0;enabled<2;enabled++)for(enum fault f=OK;f<END;f++) {
        unsigned count=f==UNCERTAIN?6:(f==MISSING_PIPE || f==MISSING_MEMORY ||
            f==MISSING_HOLD || f==PARTIAL_MASK || f==NEW_HOLD || f==RETURN_HOLD)?5:1;
        for(unsigned i=0;i<count;i++) {
            run(f,enabled,i);
            ++cases;
        }
    }
    printf("Pro pipeline: %u synthetic cases, no native provider or mapping grant\n",cases);
}
