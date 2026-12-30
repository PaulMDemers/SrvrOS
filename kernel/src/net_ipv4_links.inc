/* The ordinary dual-NIC profile has two distinct connected /24s. Keep
 * the DHCP/default route on eth0. A conflicting secondary stays offline. */
static uint32_t primary_dns;
static uint32_t second_address=0x0a00030f,second_dns=0x0a000303;
static uint8_t second_bytes[4];
static const uint8_t *second_mac;
static struct arp_cache_entry second_arp[ARP_CACHE_ENTRIES];
static bool dynamic_multicast;

static uint32_t boot_ipv4(const char *line,const char *key,uint32_t fallback) {
    if(!line) return fallback;
    while(*line) {
        while(*line==' ') line++;
        unsigned i=0;
        while(key[i] && key[i]==line[i]) i++;
        if(key[i]) { while(*line && *line!=' ') line++;continue; }
        line+=i;
        uint32_t ip=0;
        for(unsigned part=0;part<4;part++) {
            unsigned digit=0,octet=0;
            while(*line>='0' && *line<='9') {
                if(++digit>3) return 0;
                octet=octet*10+(*line++-'0');
            }
            if(!digit || octet>255 || (part<3 && *line++!='.')) return 0;
            ip=(ip<<8)|octet;
        }
        if((*line && *line!=' ') || !(ip>>24) || (ip>>24)==127 || ip>=0xe0000000u ||
           !(ip&255) || (ip&255)==255) return 0;
        return ip;
    }
    return fallback;
}
void net_configure_links(const char *line,bool dynamic) {
    dynamic_multicast=dynamic;
    primary_dns=boot_ipv4(line,"srvros.dns0=",0);
    second_address=boot_ipv4(line,"srvros.eth1=",second_address);
    second_dns=boot_ipv4(line,"srvros.dns1=",(second_address&~255u)|3u);
    if(((second_dns^second_address)>>8)==0 && second_dns!=second_address) return;
    second_dns=0;
}
static bool second_online(void) {
    return second_mac && second_address && ((second_address^local_ip)>>8);
}
static bool ipv4_second(uint32_t ip) {
    return second_online() && !((ip^second_address)>>8);
}
static const uint8_t *ipv4_source(uint32_t ip) {
    return ipv4_second(ip)?second_bytes:local_ip_bytes;
}
static bool transmit4(bool second,uint8_t *frame,uint16_t n) {
    if(!second) return send_ethernet(frame,n);
    return second_online() && net_device_secondary_send && net_device_secondary_send(frame,n);
}
