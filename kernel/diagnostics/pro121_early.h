/* VM only. Model the independent scan from the original native observation
 * and a fresh guest PM time on return. No display registers or uploads. */
#ifndef SRVROS_EARLY_VM
#error disposable deadline VM only
#endif
struct origin { unsigned line, bracket, entry, replace; };
/* 68c73db79a93b2ed, 13 short waits with positive time left at entry.
 * Replacement is the start of the next composition, relative to query. */
static const struct origin origins[]={
    {806,12,1053,5342},{805,11,1050,5320},{801,11,1046,5335},
    {801,11,1044,5618},{831,11,1059,4978},{789,12,1043,5357},
    {787,11,1036,5356},{786,12,1041,5338},{783,11,1036,5349},
    {779,12,1043,5357},{777,11,1039,5357},{774,11,1045,5355},
    {772,12,1038,5361}
};
enum { CASES=13, LEADS=5, SAMPLES=2*CASES*LEADS };
enum { LATE=1, PHASE=2, UNCERTAIN=4, REPLACED=8 };
struct observation { uint64_t begin,end,low,high,flags; };
static struct observation results[SAMPLES];

static unsigned lead(unsigned i) {
    /* Rotate order within each case and reverse under load. */
    unsigned n=(i%LEADS+i/LEADS%CASES)%LEADS;
    return 200*(i<SAMPLES/2?n:LEADS-1-n);
}
static uint64_t early_delay(unsigned i) {
    const struct origin *o=&origins[i/LEADS%CASES];
    return ((1090-o->line)*5440+536)/537+250-o->entry-lead(i);
}
static unsigned validate(uint64_t begin,uint64_t end,uint64_t low,uint64_t high,
                         uint64_t expected,uint64_t first,uint64_t last) {
    unsigned flags=0;
    if(!expected || expected!=first || first!=last)flags|=REPLACED;
    if(begin>end || end-begin>50 || low>high || high-low>10)flags|=UNCERTAIN;
    if(end>3500)flags|=LATE;
    /* This request missed the current window. Only the next opening is
     * eligible, including its continuation after wrap. Never alias a full turn. */
    if(low<1090 || high>1646+156)flags|=PHASE;
    return flags;
}
static void revalidate(unsigned i,uint64_t requested,uint64_t generation) {
    const struct origin *o=&origins[i/LEADS%CASES];
    struct observation *r=&results[i];
    uint64_t start=timer_monotonic_us();
    r->begin=o->entry+start-requested;
    uint64_t first=generation+(r->begin>=o->replace);
    r->low=o->line+(r->begin-o->bracket-1)*537/5440;
    r->end=o->entry+timer_monotonic_us()-requested;
    uint64_t last=generation+(r->end>=o->replace);
    r->high=o->line+((r->end+1)*537+5439)/5440;
    r->flags=validate(r->begin,r->end,r->low,r->high,generation,first,last);
    REQUIRE(!validate(3000,3010,1090,1093,generation,generation,generation));
    REQUIRE(validate(3000,3010,1090,1093,generation,generation,generation+1)==REPLACED);
    REQUIRE(validate(3000,3010,1089,1091,generation,generation,generation)==PHASE);
    REQUIRE(validate(3000,3051,1090,1096,generation,generation,generation)==UNCERTAIN);
    REQUIRE(validate(3499,3501,1090,1091,generation,generation,generation)==LATE);
}
