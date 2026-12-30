/* Ordinary Ethernet worker. Connected routes and explicit CIDRs precede
 * DHCP defaults. A configured next hop must remain reachable on-link. */
#define ROUTE_LIMIT 16
struct route4_entry { uint32_t prefix,mask,gateway,metric; };
struct route6_entry { uint8_t prefix[16]; unsigned bits,link,metric; };
static struct route4_entry routes4[ROUTE_LIMIT];
static struct route6_entry routes6[ROUTE_LIMIT];
static unsigned count4,count6;
static uint32_t link_mask[2]={0xffffff00u,0xffffff00u};
static uint32_t lease_gateway[2];
static bool auto4[2],pim_enabled;

static bool token_starts(const char *s,const char *prefix) {
    while(*prefix) if(*s++!=*prefix++) return false;
    return true;
}
static bool token_end(char c) { return !c || c==' '; }
static bool token_is(const char *s,const char *word) {
    while(*word) if(*s++!=*word++) return false;
    return token_end(*s);
}
static bool route_number(const char **pos,unsigned max,unsigned *out) {
    const char *p=*pos;
    unsigned value=0;
    while(*p>='0' && *p<='9') {
        value=value*10+(*p++-'0');
        if(value>max) return false;
    }
    if(*pos==p) return false;
    *pos=p;*out=value;
    return true;
}
static bool route_v4_literal(const char **pos,uint32_t *ip) {
    uint32_t address=0;
    for(unsigned i=0;i<4;i++) {
        unsigned octet;
        if(!route_number(pos,255,&octet)) return false;
        address=(address<<8)|octet;
        if(i<3 && *(*pos)++!='.') return false;
    }
    *ip=address;
    return true;
}
/* IPv6 route prefixes are hexadecimal, with at most one :: gap. */
static bool route_v6_literal(const char **pos,uint8_t address[16]) {
    const char *p=*pos;
    unsigned used=0,gap=17;
    if(*p==':') {
        if(p[1]!=':') return false;
        gap=0;p+=2;
    }
    while(*p!='/') {
        unsigned value=0,digits=0;
        if(used==16) return false;
        while(*p!=':' && *p!='/') {
            unsigned c=*p++;
            if(c>='0' && c<='9') c-='0';
            else if((c|32)>='a' && (c|32)<='f') c=(c|32)-'a'+10;
            else return false;
            if(++digits>4) return false;
            value=value*16+c;
        }
        if(!digits) return false;
        write_be16(address+used,value);used+=2;
        if(*p==':') {
            p++;
            if(*p==':') {
                if(gap!=17) return false;
                gap=used;p++;
            } else if(*p=='/') return false;
        }
    }
    if(gap!=17) {
        if(used==16) return false;
        for(unsigned i=used;i>gap;i--) address[i-1+16-used]=address[i-1];
        clear_bytes(address+gap,16-used);
    } else if(used!=16) return false;
    *pos=p;
    return true;
}
static uint32_t prefix_mask(unsigned bits) {
    return bits?UINT32_MAX<<(32-bits):0;
}
static void add_route4(const char *p) {
    struct route4_entry r;
    unsigned bits;
    if(count4==ROUTE_LIMIT || !route_v4_literal(&p,&r.prefix) || *p++!='/' ||
       !route_number(&p,32,&bits) || *p++!=',' || !route_v4_literal(&p,&r.gateway) ||
       !r.gateway || r.gateway>=0xe0000000u || *p++!=',' ||
       !route_number(&p,65535,&r.metric) || !token_end(*p)) return;
    r.mask=prefix_mask(bits);
    if(!(r.prefix&~r.mask)) routes4[count4++]=r;
}
static void add_route6(const char *p) {
    struct route6_entry r;
    if(count6==ROUTE_LIMIT || !route_v6_literal(&p,r.prefix) || *p++!='/' ||
       !route_number(&p,128,&r.bits) || !token_starts(p,",eth")) return;
    p+=4;
    if(!route_number(&p,1,&r.link) || *p++!=',' || !route_number(&p,65535,&r.metric) ||
       !token_end(*p)) return;
    for(unsigned bit=r.bits;bit<128;bit++)
        if(r.prefix[bit/8]&(128u>>(bit%8))) return;
    routes6[count6++]=r;
}
static void boot_routes(const char *line) {
    count4=count6=0;auto4[0]=auto4[1]=pim_enabled=false;
    for(const char *p=line;p && *p;) {
        if(token_is(p,"srvros.eth0=dhcp")) auto4[0]=true;
        if(token_is(p,"srvros.eth1=dhcp")) auto4[1]=true;
        if(token_is(p,"srvros.pim=ssm")) pim_enabled=true;
        if(token_starts(p,"srvros.route4=")) add_route4(p+14);
        if(token_starts(p,"srvros.route6=")) add_route6(p+14);
        while(!token_end(*p)) p++;
        while(*p==' ') p++;
    }
}
static uint32_t link_address(bool second) { return second?second_address:local_ip; }
static bool connected4(bool second,uint32_t ip) {
    uint32_t own=link_address(second);
    return own && (!second || second_mac) && !((ip^own)&link_mask[second]);
}
static bool usable_host4(uint32_t address,uint32_t mask) {
    return address>>24 && address>>24!=127 && address<0xe0000000u &&
        (address&~mask) && (address|mask)!=UINT32_MAX;
}
static bool second_online(void) {
    return second_mac && second_address && !connected4(false,second_address) &&
           (!local_ip || !connected4(true,local_ip));
}
static bool valid_gateway4(bool second,uint32_t ip) {
    return connected4(second,ip) && ip!=link_address(second) &&
        usable_host4(ip,link_mask[second]) && (!second || second_online());
}
static uint32_t next_hop4(uint32_t ip) {
    if(connected4(false,ip) || (second_online() && connected4(true,ip))) return ip;
    const struct route4_entry *best=NULL;
    for(unsigned i=0;i<count4;i++) {
        const struct route4_entry *r=&routes4[i];
        if((ip&r->mask)!=r->prefix || (!valid_gateway4(false,r->gateway) &&
           !valid_gateway4(true,r->gateway))) continue;
        if(!best || r->mask>best->mask || (r->mask==best->mask && r->metric<best->metric)) best=r;
    }
    if(best) return best->gateway;
    if(auto4[0] && !lease_gateway[0]) return second_online()?lease_gateway[1]:0;
    return default_gateway_ip();
}
static bool ipv4_second(uint32_t ip) {
    return second_online() && connected4(true,next_hop4(ip));
}
