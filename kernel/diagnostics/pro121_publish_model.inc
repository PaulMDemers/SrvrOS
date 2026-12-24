/* Guest only. The synthetic consumer sees completed cache lines after a
 * modeled barrier. It cannot read the producer's private storage. */
static unsigned inject,observations,next_word;
static uint32_t pending_lines[1400*1024],visible_lines[1400*1024];
static void model_line(volatile uint32_t *p,unsigned i) {
    assert(i==next_word && i+16<=1400*1024);
    next_word+=16;
    if((inject==1 && observations==1 && i==0) ||
       (inject==2 && observations==11 && i==1200*1024-16))return;
    for(unsigned j=i;j<i+16;j++)pending_lines[j]=p[j];
}
static bool model_barrier(volatile uint32_t *p,unsigned pass,unsigned words,unsigned total) {
    unsigned band=observations/2;
    assert(pass==observations%2 && total==next_word && band<6);
    next_word=0;
    if(!(inject==3 && observations==1))
        for(unsigned j=0;j<total;j++)visible_lines[j]=pending_lines[j];
    if(inject==4 && observations==11)visible_lines[total-1]=1;
    if(inject==5 && observations==7)p[words-1]^=1;
    if(inject==6 && observations==5)p[words]=1;
    /* Logical raster order, separate from the producer's inverse check. */
    unsigned start=(band/3*1600+band%3*560)*2560;
    for(unsigned j=0;j<words;j++) {
        unsigned x=j%2560,y=j/2560;
        unsigned at=(y&~7u)*2560+(x>>7)*1024+(y&7)*128+(x&127);
        uint32_t expected=(start+j)*0x9e3779b1u+0x51a8b7c3u;
        if(visible_lines[at]!=(pass?expected:~expected))return false;
    }
    for(unsigned j=words;j<total;j++)if(visible_lines[j])return false;
    ++observations;
    return true;
}
