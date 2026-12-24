/* After both complete traces, each matched pair consists of one update
 * and its drain for each policy. There is no pending damage at switches. */
enum { SEL_STEPS=636, SHAPE_START=2*SEL_STEPS, SHAPE_CASES=40, SHAPE_ROUNDS=6,
       SEL_TOTAL=SHAPE_START+4*SHAPE_CASES*SHAPE_ROUNDS+2 };
_Static_assert(sizeof(sel_trace)/sizeof(sel_trace[0])==SEL_STEPS+2*SHAPE_CASES,"shape table");
_Static_assert(SEL_TOTAL==2234 && SEL_TOTAL<65536,"version and receipt bounds");

static unsigned shape_case(unsigned pair_index) {
    return (13*(pair_index%SHAPE_CASES)+7*(pair_index/SHAPE_CASES))%SHAPE_CASES;
}

static unsigned sel_index(unsigned step) {
    if(step<SHAPE_START)return step%SEL_STEPS;
    if(step>=SEL_TOTAL-2)return SEL_STEPS-2+step%2;
    return SEL_STEPS+2*shape_case((step-SHAPE_START)/4)+step%2;
}

static bool shape_hybrid(unsigned step) {
    if(step<SHAPE_START)return step>=SEL_STEPS;
    if(step>=SEL_TOTAL-2)return false;
    unsigned pair_index=(step-SHAPE_START)/4;
    return (shape_case(pair_index)+pair_index/SHAPE_CASES+(step-SHAPE_START)/2)%2;
}
