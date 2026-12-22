#ifndef SRVROS_PRO121_PASS_H
#define SRVROS_PRO121_PASS_H
/* Diagnostic only. Do not assume that the frame counter changes at line 0.
 * A unique modular distance must fit the measured time and frame delta.
 * Wait for a full revolution plus guard and a complete subsequent traverse
 * of 320..1087, even for an anchor sampled partway through that region. */
static unsigned pass_distance(const struct upload_stamp *a,const struct upload_stamp *b) {
    if(!a->begin || a->end<a->begin || b->begin<a->end || b->end<b->begin ||
       a->end-a->begin>50 || b->end-b->begin>50 || b->end-a->begin>45000 ||
       a->frame!=a->after || b->frame!=b->after || a->line>=1646 || b->line>=1646)return 0;
    uint32_t frames=b->frame-a->frame;
    if(!frames || frames>3)return 0;
    uint64_t low=b->begin-a->end,high=b->end-a->begin;
    unsigned need=(319+1646-a->line)%1646+1+768+8;
    for(unsigned n=(b->line+1646-a->line)%1646;n<3*1646;n+=1646) {
        if(n<1646+8 || n<need || frames<n/1646 || frames>n/1646+1)continue;
        if((n-1)*5440ull*998 <= (high+1)*537*1000 &&
           (n+1)*5440ull*1002 >= (low?low-1:0)*537*1000)return n;
    }
    return 0;
}
#endif
