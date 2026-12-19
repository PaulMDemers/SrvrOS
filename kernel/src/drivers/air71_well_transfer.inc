/* Only the dedicated transfer image. State bits 0/1 mean BIOS/driver.
 * No transition targets zero. Each read flushes the preceding posted
 * store and checks all four physical ON indications. */
struct well_io {
    void *ctx;
    bool (*owned)(void *);
    uint32_t (*read)(void *,unsigned);
    void (*write)(void *,unsigned,uint32_t);
};
struct well_record {
    unsigned states[5],writes;
    bool restored,complete;
};
static unsigned well_readback(const struct well_io *io) {
    if(!io->owned(io->ctx))return 0;
    unsigned state=0;
    for(unsigned i=0;i<4;i++){
        uint32_t v=io->read(io->ctx,i);
        if((v&0x7fffffffu)!=0x40000000u)return 0;
        state|=(v>>31)<<i;
    }
    return state<=3 && io->owned(io->ctx)?state:0;
}

static bool well_step(const struct well_io *io,struct well_record *r,
                      unsigned from,unsigned to) {
    unsigned bit=from^to;
    if(!from || !to || (bit!=1 && bit!=2) || !(from&to) ||
       r->writes>=4 || well_readback(io)!=from)return false;
    /* Immediately recheck the covering request before clearing a bit. */
    if(!(to&bit) && io->read(io->ctx,bit==1?1:0)!=0xc0000000u)return false;
    r->writes++;
    io->write(io->ctx,bit==1?0:1,(to&bit)?0xc0000000u:0x40000000u);
    return well_readback(io)==to;
}

bool air71_well_transfer(const struct well_io *io,struct well_record *r) {
    static const unsigned path[]={1,3,2,3,1};
    *r=(struct well_record){0};
    uint64_t start=timer_monotonic_us();
    r->states[0]=well_readback(io);
    if(r->states[0]!=1)return true; /* Refused before any mutation. */
    for(unsigned i=1;i<5;i++){
        if(timer_monotonic_us()-start>=10000 ||
           !well_step(io,r,path[i-1],path[i]))break;
        r->states[i]=path[i];
        if(i==2 && (!timer_delay_us(100) || well_readback(io)!=2))break;
    }
    /* On an interrupted forward move, recover only from a proved state.
     * A failed BIOS set or driver clear is never retried blindly. */
    if(!r->writes)return true;
    unsigned now=well_readback(io);
    if(now==2 && r->writes==2 && r->states[1]==3){
        if(!well_step(io,r,2,3))return false;
        now=3;
    }
    if(now==3 && r->writes<4 && !r->states[4]){
        if(!well_step(io,r,3,1))return false;
    }
    r->restored=well_readback(io)==1 && well_readback(io)==1;
    r->complete=r->restored && r->states[4]==1 && timer_monotonic_us()-start<10000;
    return r->restored;
}
