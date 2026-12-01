#include <srvros/smc_keyboard_trial.h>
#include <assert.h>
#include <stdio.h>
struct mock { unsigned calls, fail_mask; uint8_t values[2][2]; };
static bool write_lksb(void *ctx,const uint8_t bytes[2]) {
    struct mock *m=ctx;unsigned i=m->calls++;assert(i<2);
    m->values[i][0]=bytes[0];m->values[i][1]=bytes[1];
    return !(m->fail_mask & (1u<<i));
}
int main(void) {
    struct smc_keyboard_trial_binding binding={true,true,true,5,100};
    struct smc_keyboard_trial_original original={true,{40,77}};
    struct mock m={0};struct smc_keyboard_trial_backend backend={&m,write_lksb};
    struct smc_keyboard_trial_result r=smc_keyboard_trial_run(&binding,&original,&backend,false,60);
    assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);
    r=smc_keyboard_trial_run(&binding,&original,&backend,true,101);assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);
    original.proven_and_current=false;r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);
    original.proven_and_current=true;binding.exact_identity=false;
    r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);binding.exact_identity=true;
    binding.control_semantics_verified=false;r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);binding.control_semantics_verified=true;
    binding.metadata_verified=false;r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);binding.metadata_verified=true;
    r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);
    assert(r.outcome==SMC_KEYBOARD_TRIAL_RESTORE_COMPLETED && r.restore_transaction_completed && r.writes==2 && !r.errors);
    assert(m.values[0][0]==60 && m.values[0][1]==77 && m.values[1][0]==40 && m.values[1][1]==77);
    m=(struct mock){.fail_mask=1};r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);
    assert(r.outcome==SMC_KEYBOARD_TRIAL_RESTORE_COMPLETED_AFTER_ERROR && r.errors==1 && r.restore_transaction_completed && m.calls==2 && m.values[1][0]==40);
    m=(struct mock){.fail_mask=2};r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);
    assert(r.outcome==SMC_KEYBOARD_TRIAL_UNCERTAIN && r.errors==1 && !r.restore_transaction_completed && m.calls==2);
    m=(struct mock){.fail_mask=3};r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);
    assert(r.outcome==SMC_KEYBOARD_TRIAL_UNCERTAIN && r.errors==2 && m.calls==2);
    original.bytes[0]=101;m=(struct mock){0};r=smc_keyboard_trial_run(&binding,&original,&backend,true,60);assert(r.outcome==SMC_KEYBOARD_TRIAL_REFUSED && !m.calls);
    puts("smc-keyboard-trial: PASS admission, bounds, exact bytes and ambiguous-write restore accounting");
}
