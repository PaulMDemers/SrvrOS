#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <srvros/sys.h>
#include <srvros/route.h>

static int number(const char *text,unsigned limit) {
    if(!*text) return -1;
    unsigned n=0;
    while(*text) {
        if(*text<'0' || *text>'9') return -1;
        n=10*n+*text++-'0';
        if(n>limit) return -1;
    }
    return (int)n;
}

int main(int argc,char **argv) {
    struct srv_route r={0};
    long result;
    if(argc==2 && (!strcmp(argv[1],"--help") || !strcmp(argv[1],"-h"))) goto usage;
    if(argc==1) {
        struct srv_net_status_info info;
        if(!srv_net_status_info(&info)) {
            printf("default via %u.%u.%u.%u\n",info.router_ip>>24,(info.router_ip>>16)&255,(info.router_ip>>8)&255,info.router_ip&255);
            printf("dns %u.%u.%u.%u\n",info.dns_ip>>24,(info.dns_ip>>16)&255,(info.dns_ip>>8)&255,info.dns_ip&255);
        }
    }
    if(argc==1 || (argc==2 && !strcmp(argv[1],"show"))) {
        for(unsigned i=0;;i++) {
            result=srv_syscall3(SYS_NET_ROUTE,SRV_ROUTE_GET,i,(uintptr_t)&r);
            if(result==SRV_ERR_NOENT) return 0;
            if(result) break;
            char prefix[64],gateway[32];
            if(!inet_ntop(r.family==4?AF_INET:AF_INET6,r.prefix,prefix,sizeof(prefix))) return 1;
            if(r.family==4 && !inet_ntop(AF_INET,r.gateway,gateway,sizeof(gateway))) return 1;
            printf("%s/%u via %s metric %u\n",prefix,r.bits,r.family==4?gateway:r.link?"eth1":"eth0",r.metric);
        }
    } else {
        unsigned op=!strcmp(argv[1],"add")?SRV_ROUTE_ADD:!strcmp(argv[1],"del")?SRV_ROUTE_DELETE:
            !strcmp(argv[1],"replace")?SRV_ROUTE_REPLACE:0;
        if(!op || argc!=(op==SRV_ROUTE_DELETE?4:5)) goto usage;
        char *slash=strchr(argv[2],'/');
        if(!slash) goto usage;
        *slash++=0;
        r.family=strchr(argv[2],':')?6:4;
        int bits=number(slash,r.family==6?128:32),metric=argc==5?number(argv[4],65535):0;
        if(bits<0 || metric<0 || inet_pton(r.family==6?AF_INET6:AF_INET,argv[2],r.prefix)!=1) goto usage;
        r.bits=bits;r.metric=metric;
        if(r.family==4) {
            if(inet_pton(AF_INET,argv[3],r.gateway)!=1) goto usage;
        } else if(!strcmp(argv[3],"eth1")) r.link=1;
        else if(strcmp(argv[3],"eth0")) goto usage;
        result=srv_syscall3(SYS_NET_ROUTE,op,0,(uintptr_t)&r);
        if(!result) return 0;
    }
    fprintf(stderr,"route failed (%ld)\n",result);
    return 1;
usage:
    fprintf(stderr,"route show | route add|replace PREFIX/LEN GATEWAY|ethN METRIC | route del PREFIX/LEN GATEWAY|ethN\n");
    return argc==2 && (!strcmp(argv[1],"--help") || !strcmp(argv[1],"-h"))?0:2;
}
