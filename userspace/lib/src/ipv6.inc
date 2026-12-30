/* RFC 4291 literals, including a final embedded dotted quad. Keep the
 * caller's output untouched on a malformed or overlong address. */
static int parse_ipv6(const char *s,void *out) {
    unsigned char bytes[16]={0};
    int used=0,gap=-1;
    if(*s==':') {
        if(s[1]!=':') return 0;
        gap=0;s+=2;
    }
    while(*s) {
        const char *start=s;
        unsigned word=0;
        if(used==16) return 0;
        while(*s && *s!=':' && *s!='.') {
            unsigned c=(unsigned char)*s++;
            if(c>='0' && c<='9') c-='0';
            else if((c|32)>='a' && (c|32)<='f') c=(c|32)-'a'+10;
            else return 0;
            if(s-start>4) return 0;
            word=word*16+c;
        }
        if(start==s) return 0;
        if(*s=='.') {
            struct in_addr addr;
            if(used>12 || inet_pton(AF_INET,start,&addr)!=1) return 0;
            memcpy(bytes+used,&addr,4);used+=4;break;
        }
        bytes[used++]=word>>8;bytes[used++]=word;
        if(!*s) break;
        if(!*++s) return 0;
        if(*s==':') {
            if(gap>=0) return 0;
            gap=used;s++;
        }
    }
    if(gap>=0) {
        if(used==16) return 0;
        memmove(bytes+gap+16-used,bytes+gap,used-gap);
        memset(bytes+gap,0,16-used);
    } else if(used!=16) return 0;
    memcpy(out,bytes,16);return 1;
}

static const char *format_ipv6(const unsigned char *bytes,char *out,socklen_t size) {
    char text[INET6_ADDRSTRLEN];
    unsigned words[8],best=8,run=0,count=0,pos=0;
    for(unsigned i=0;i<8;i++) {
        words[i]=bytes[2*i]*256u+bytes[2*i+1];
        count=words[i]?0:count+1;
        if(count>run && count>=2) { best=i+1-count;run=count; }
    }
    if(best==0 && run==5 && words[5]==0xffff) {
        snprintf(text,sizeof(text),"::ffff:%u.%u.%u.%u",bytes[12],bytes[13],bytes[14],bytes[15]);
    } else {
        for(unsigned i=0;i<8;) {
            if(i==best) { text[pos++]=':';text[pos++]=':';i+=run;continue; }
            if(pos && text[pos-1]!=':') text[pos++]=':';
            pos+=snprintf(text+pos,sizeof(text)-pos,"%x",words[i++]);
        }
        text[pos]=0;
    }
    if(strlen(text)>=size) { errno=ENOSPC;return NULL; }
    strcpy(out,text);return out;
}

static int endpoint(const struct posix_socket *s,const struct sockaddr *addr,socklen_t len,
                    uint32_t *ip,uint16_t *port,int binding) {
    if(!addr || len<sizeof(struct sockaddr_in)) { errno=EINVAL;return -1; }
    if(addr->sa_family!=s->domain) { errno=EAFNOSUPPORT;return -1; }
    if(s->domain==AF_INET6) {
        if(len<sizeof(struct sockaddr_in6)) { errno=EINVAL;return -1; }
        const struct sockaddr_in6 *a=(const struct sockaddr_in6 *)addr;
        *port=ntohs(a->sin6_port);
        if(IN6_IS_ADDR_UNSPECIFIED(&a->sin6_addr)) *ip=binding?0:SRV_IP6_LOOP;
        else if(IN6_IS_ADDR_V4MAPPED(&a->sin6_addr) && !s->v6only) {
            uint32_t v4;
            memcpy(&v4,a->sin6_addr.s6_addr+12,4);
            *ip=ntohl(v4);
            if(SRV_IP6_KEY(*ip)) { errno=EINVAL;return -1; }
        } else {
            unsigned scope=a->sin6_scope_id;
            if(!scope && IN6_IS_ADDR_MULTICAST(&a->sin6_addr)) scope=s->multicast_if;
            if(!scope && SRV_IP6_KEY(s->bind_ip) && s->bind_ip!=SRV_IP6_LOOP)
                scope=SRV_IP6_SECOND(s->bind_ip)?3:1;
            if(scope && scope!=1 && (scope!=3 || !secondary_interface())) { errno=ENODEV;return -1; }
            long id=srv_syscall3(SYS_NET_IPV6,SRV_IP6_INTERN,scope,(long)&a->sin6_addr);
            if(id<0) { errno=EAFNOSUPPORT;return -1; }
            if(binding && id!=SRV_IP6_LOOP && (id&~SRV_IP6_ALT)!=SRV_IP6_LINK) {
                struct in6_addr current;
                if(srv_syscall3(SYS_NET_IPV6,SRV_IP6_ADDRESS,SRV_IP6_SECOND(id)?SRV_IP6_ALT_PREFIX:SRV_IP6_PREFIX_ADDR,(long)&current)<0 ||
                   memcmp(&current,&a->sin6_addr,16)) { errno=EADDRNOTAVAIL;return -1; }
            }
            *ip=id;
        }
    } else {
        const struct sockaddr_in *a=(const struct sockaddr_in *)addr;
        *port=ntohs(a->sin_port);
        *ip=ntohl(a->sin_addr.s_addr);
        if(SRV_IP6_KEY(*ip)) { errno=EINVAL;return -1; }
        if(!binding && !*ip) *ip=INADDR_LOOPBACK;
    }
    return 0;
}

static int fill_endpoint(int family,uint32_t ip,uint16_t port,struct sockaddr *out,socklen_t *len) {
    if(family!=AF_INET6 && !SRV_IP6_KEY(ip)) return fill_sockaddr(ip,port,out,len);
    if(!out || !len) { errno=EINVAL;return -1; }
    struct sockaddr_in6 a={.sin6_family=AF_INET6,.sin6_port=htons(port)};
    if(SRV_IP6_KEY(ip)) {
        if(srv_syscall3(SYS_NET_IPV6,SRV_IP6_ADDRESS,ip,(long)&a.sin6_addr)<0) {
            errno=EINVAL;return -1;
        }
        if(IN6_IS_ADDR_LINKLOCAL(&a.sin6_addr)) a.sin6_scope_id=SRV_IP6_SECOND(ip)?3:1;
    } else if(ip) {
        a.sin6_addr.s6_addr[10]=a.sin6_addr.s6_addr[11]=255;
        uint32_t v4=htonl(ip);memcpy(a.sin6_addr.s6_addr+12,&v4,4);
    }
    memcpy(out,&a,*len<sizeof(a)?*len:sizeof(a));*len=sizeof(a);return 0;
}
