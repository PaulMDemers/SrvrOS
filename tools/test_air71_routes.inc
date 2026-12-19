/* CS4208 mock. Only the disabled tag at node 0x11 can change. */
static unsigned tag,tag_writes;
static const unsigned caps[]={
    0,0,0xd043d,0xd043d,0xd043d,0xd043d,0x18051b,0x18051b,0x18051b,0x18051b,
    0x46631,0x46631,0x136711,0x136711,0x40631,0x1b0791,0x40058d,0x400581,
    0x400501,0x400501,0x400501,0x40040b,0x40040b,0x40048b,0x40048a,0x40000b,
    0x40000b,0x40000b,0x40000b,0x406301,0x406301,0x406201,0x406201,0x400381,
    0x400281,0x700200,0xf0e2c1
};
static unsigned mock_route(unsigned n,unsigned op){
    assert(n>=1 && n<=36);
    if(mode==48 && maps==9)clock_us+=1000; /* slow batch, individual GETs still timely */
    switch(op){
    case 0xf0011:return 0xc0000206;
    case 0xf1500:case 0xf1600:case 0xf1700:return 1;
    case 0xf1800:case 0xf1900:case 0xf1a00:return 0;
    case 0xf000e:return n==6 || n==7?3:1;
    case 0xf0200:return n==18?3:n==6?0x191715:n==7?0x1a1816:2;
    case 0xf0100:return 1;
    case 0xf000c:return n==16?0x1c:n==18?0x50:0x54;
    case 0xf1c00:
        if(n==16)return 0x002b4020;
        if(n==17 && mode!=40)return 0x400000f0;
        if(n==18)return mode==42?0x90170011:0x90100110;
        return 0x90170010;
    case 0xf0700:
        if(n==18)return mode==46 && maps==9?0:64;
        if(n==17 && (mode==41 || (mode==32 && maps>=5) || (mode==33 && tag_writes==2)))return 64;
        return 0;
    case 0xf0800:
        if(mode==47 && n==17 && maps==9)return 1;
        return n==17?tag:0;
    case 0xf0900:return mode==34 || (mode==45 && maps==9 && n==16)?0x80000000u:0;
    case 0xf0600:return mode==43 && n==2?16:0;
    case 0xa0000:return 0;
    case 0x7083e:case 0x70800:
        assert(n==17 && tag_writes<2 && op==(tag_writes?0x70800:0x7083e));
        assert(tag==(tag_writes?62:0));
        tag_writes++;
        if(mode!=35 && !(mode==36 && tag_writes==2))tag=op&63;
        return mode==37 && tag_writes==1?1:0;
    default:
        assert((op>>16)==11);
        if(n==2)return mode==44?0:255;
        return n==16?194:128;
    }
}
