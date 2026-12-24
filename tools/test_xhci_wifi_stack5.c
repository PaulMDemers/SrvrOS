/* Actual native USB/key owner + unrenamed production net.c/registry/provider.
 * MMIO/USB and AP are modeled. Public OpenSSL AP crypto is independent. */
#include <srvros/net.h>
#include <srvros/net_device.h>
#include <srvros/mt76_net5.h>
#include <srvros/dns_wire.h>
static void stack_test_progress(void);
static void stack_test_connection(unsigned);
struct xhci_device;
static bool stack_test_reload_firmware(struct xhci_device *,const uint8_t *,uint64_t);
static bool stack_test_nonce(uint8_t [32]);
static bool stack_test_message3(uint8_t *,size_t,size_t *);
#define SRVROS_XHCI_STACK5_TEST
/* Rename only historical test_xhci's aborting stubs and its unused legacy
 * callsites. Production net.c and mt76_net5 objects retain their real symbols. */
#define net_device_register legacy_stub_net_device_register
#define net_device_select legacy_stub_net_device_select
#define net_device_name legacy_stub_net_device_name
#define net_device_send legacy_stub_net_device_send
#define net_device_retire legacy_stub_net_device_retire
#define net_handle_ethernet_frame legacy_stub_net_handle_ethernet_frame
#define net_notify_rx legacy_stub_net_notify_rx
bool net_device_register(const struct net_device_ops *);
bool net_device_select(void);
const char *net_device_name(void);
bool net_device_send(const uint8_t *,uint16_t);
bool net_device_retire(const struct net_device_ops *);
void net_handle_ethernet_frame(const uint8_t *,uint16_t);
void net_notify_rx(void);
#define STREAM5_TEST_MAIN legacy_stream5_main
#include "test_xhci_wifi_stream5.c"
#undef net_device_register
#undef net_device_select
#undef net_device_name
#undef net_device_send
#undef net_device_retire
#undef net_handle_ethernet_frame
#undef net_notify_rx
#include "fixtures/mt76-stack5-peer.h"
#ifdef SRVROS_RTL8188CU_IP_TEST
#include <openssl/evp.h>
#endif
static bool stack_test_nonce(uint8_t out[32]){return stack5_peer_nonce(out);}
static bool stack_test_message3(uint8_t *out,size_t cap,size_t *size){return stack5_peer_message3(out,cap,size);}
#include <sys/wait.h>
#include <unistd.h>
#include <setjmp.h>
#if defined(SRVROS_NETGEAR_AUTO_FIXTURE) && defined(__linux__)
#include <ucontext.h>
static unsigned netgear_auto_case;
#else
#define netgear_auto_case 0
#endif
void *kmalloc(size_t n){return malloc(n);}
void kfree(void *p){free(p);}
static unsigned stack_process;
struct process *process_current(void){return (struct process *)&stack_process;}
bool process_should_exit_current(void){return false;}
bool process_signal_pending_current(void){return false;}
void process_file_poll_wake(void){}
void process_tcp_wake(uint64_t handle) { (void)handle; process_file_poll_wake(); }
uint64_t scheduler_current_thread_id(void){return 1;}
void scheduler_yield(void){test_time+=10000;}
static scheduler_thread_fn resident_thread;
static scheduler_wait_condition_fn resident_eligible;
static jmp_buf resident_wait;
static bool in_resident,resident_parked;
static bool desktop_wait_service,desktop_timer_running,desktop_replug_wait_service,desktop_hub_resolver;
static void resident_turn(void);
#ifndef SRVROS_XHCI_HTTP5_HOST_TEST
bool scheduler_spawn(const char *name,scheduler_thread_fn entry,void *arg){
 assert(!strcmp(name,"net-poll") && entry && !arg && !resident_thread);
 resident_thread=entry;
 return true;
}
bool scheduler_spawn_io_service(const char *name,scheduler_thread_fn entry,void *arg,scheduler_wait_condition_fn eligible){
 assert(!strcmp(name,"net-wifi") && entry && !arg && eligible && !resident_thread);
 resident_thread=entry;resident_eligible=eligible;
 return true;
}
#endif
bool scheduler_wait_timeout(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *a,uint64_t end){
 (void)q;(void)fn;(void)a;(void)end;test_time+=10000;
 if(in_resident)longjmp(resident_wait,1);
 if(desktop_timer_running)net_timer_tick();
 if(desktop_wait_service || (desktop_replug_wait_service && resident_thread && resident_eligible(NULL)))resident_turn();
 return false;
}
bool scheduler_wait(struct scheduler_wait_queue *q,scheduler_wait_condition_fn fn,void *a){
 (void)q;assert(in_resident && !fn(a));resident_parked=true;
 longjmp(resident_wait,1);
}
static void resident_turn(void){
 assert(resident_thread && !in_resident);
#ifdef SRVROS_RTL8188CU_IP_TEST
 if(bu_station_desktop_fixture && bu_ip.live)bu_model_depth_tick();
#endif
 in_resident=true;
 if(!setjmp(resident_wait)){resident_thread(NULL);assert(0);}
 in_resident=false;
}
static struct {
 uint8_t response[8][1600];size_t length[8];unsigned head,count;
 uint64_t tx_pn,rx_pn,ack_release;unsigned ack_noise;unsigned arp,tcp,udp,icmp,dhcp,dns,case_id;
 uint32_t server_seq,client_ack,dhcp_xid;unsigned response_offset;
 bool quiet,bad_mic,wrong_event,drop_tx,closed,native_dhcp_clock;
 bool frozen,provider_loss,wrong_payload;unsigned arp_replies,arp_noise_left,background_left,m1_repeats;uint64_t held_ticket;
 uint8_t deferred_dns[1514];size_t deferred_dns_size;
} ap;
static bool http_reconnect_peer,http_reconnect_peer_no_fin;
static uint8_t http_peer_request[4159];static unsigned http_peer_length;
static unsigned reconnect_case_id,reconnect_hook_count,connection_dhcp_fault,reconnect_m3_noise;
static unsigned reconnect_noise(void){return reconnect_case_id==11?2u:reconnect_case_id==12?3u:(reconnect_case_id==10 || (reconnect_case_id>=16 && reconnect_case_id<=18))?1u:0u;}
static bool reconnect_keys_seen[WIFI_STREAM5_CONTEXTS];
static uint8_t reconnect_first_tk[16];
static bool reconnect_seeded;
static uint32_t reconnect_seed[2][8];
static unsigned reconnect_slot;
static uint64_t reconnect_old_epoch,reconnect_old_token;
static struct wifi_stream5_state reconnect_old_stream;
static struct wifi_fence5_native_state reconnect_old_fence;
static unsigned char reconnect_old_usb[MT76_DATA5_USB_MAX];
static size_t reconnect_old_usb_size;
static uint8_t reconnect_old_physical[10][4096];
static uint8_t reconnect_old_mpdu[1600];
static size_t reconnect_old_mpdu_size;
static void stack_test_connection(unsigned generation){
 assert(generation==reconnect_hook_count++);
 if(!generation){
  assert(!wifi_stack5_net.identity && !wifi_stream5.attempted);
 }else{
  assert(wifi_stream5_current==&wifi_stream5_slots[generation] && (wifi_stream5_slots[generation-1].connection_closed ||
         (wifi_desktop5.recovering && wifi_stack5_slots[generation-1].removed_slot_disabled)));
  assert(wifi_stack5_net.state==MT76_NET5_DOWN && !wifi_stack5_net.attached && !wifi_stack5_net.io.context);
  if(wifi_desktop5.reconnect || wifi_desktop5.replug)assert(wifi_desktop5.scopes[generation-1].disconnected);
  else if(http_reconnect_peer)assert(wifi_http_reconnect5.probe[0].result.complete && wifi_http_reconnect5.probe[0].result.disconnected);
  else assert(wifi_reconnect5.probe[0].complete && wifi_reconnect5.probe[0].disconnected);
  reconnect_old_stream=wifi_stream5_slots[generation-1];reconnect_old_fence=wifi_fence5_first;
  for(unsigned i=0;i<10;i++)memcpy(reconnect_old_physical[i],i<2?(void *)wifi_stream5_slots[generation-1].ring[i]:(void *)wifi_stream5_slots[generation-1].buffer[(i-2)/4][(i-2)%4],4096);
  if(reconnect_case_id==8)pool_used=(wifi_stream5_slots[generation-1].physical[0]-(uint64_t)pool)/PMM_FRAME_SIZE;
  reconnect_old_epoch=wifi_stack5_net.epoch;reconnect_old_token=wifi_stack5_net.next_token;
 }
 assert(stack5_peer_generation(generation+1));
 if(generation && reconnect_old_usb_size){uint8_t frame[1514];size_t bytes=0;uint64_t pn=0;
  assert(!stack5_peer_open(reconnect_old_usb,reconnect_old_usb_size,frame,sizeof frame,&bytes,&pn));}
 http_peer_length=0;
 memset(&ap,0,sizeof ap);ap.case_id=connection_dhcp_fault?connection_dhcp_fault:55;
 if(generation && reconnect_case_id==142)ap.case_id=42; /* No ACK on reconnect. */
 if(generation && reconnect_case_id==9){assert(reconnect_old_mpdu_size);memcpy(ap.response[0],reconnect_old_mpdu,reconnect_old_mpdu_size);ap.length[0]=reconnect_old_mpdu_size;ap.count=1;}
 sim.tx_seen=sim.rx_seen=sim.response=sim.index=sim.noise_left=0;sim.m1=sim.m3=false;
 if(!generation && reconnect_case_id==4){sim.fault=36;sim.fault_at=9;}
 if(generation && reconnect_case_id==5)sim.fail_nonce=true;
 if(generation && reconnect_case_id==19)ap.case_id=24;
 if(generation && reconnect_case_id>=25 && reconnect_case_id<=28){ap.case_id=66+reconnect_case_id-25;reconnect_m3_noise=8;}
 if(generation && reconnect_case_id>=20 && reconnect_case_id<=24){
  ap.case_id=24;memset(&radio_sim,0,sizeof radio_sim);radio_sim.mode=reconnect_case_id-19;
 }
 if(generation && reconnect_case_id==3){struct xhci_trb old={.parameter_low=(uint32_t)wifi_stream5_slots[0].sync[0].pointer,.parameter_high=wifi_stream5_slots[0].sync[0].pointer>>32,.status=1u<<24,.control=(33u<<10)|(1u<<24)};stream_enqueue(&old,0);}
}
static unsigned ap_u16(const uint8_t *p){return (unsigned)p[0]*256+p[1];}
static uint32_t ap_u32(const uint8_t *p){return (uint32_t)ap_u16(p)*65536+ap_u16(p+2);}
static void ap_p16(uint8_t *p,unsigned n){p[0]=n>>8;p[1]=n;}
static void ap_p32(uint8_t *p,uint32_t n){ap_p16(p,n>>16);ap_p16(p+2,n);}
static unsigned ap_sum(const uint8_t *p,size_t n,unsigned sum){for(size_t i=0;i<n;i+=2)sum+=(unsigned)p[i]*256+(i+1<n?p[i+1]:0);while(sum>>16)sum=(sum&65535)+(sum>>16);return sum;}
static const uint8_t ap_mac[6]={2,9,8,7,6,5};
static const uint32_t ap_ip=0x0a000202;
static void ap_enqueue(const uint8_t *eth,size_t n){
 assert(ap.count<8);unsigned at=(ap.head+ap.count)%8;size_t bytes=0;
 assert(stack5_peer_seal(eth,n,++ap.rx_pn,ap.response[at],sizeof ap.response[at],&bytes));
 if(ap.bad_mic)ap.response[at][bytes-1]^=1;
 if(wifi_stream5.connection_mode && reconnect_hook_count==1 && !reconnect_old_mpdu_size){reconnect_old_mpdu_size=bytes;memcpy(reconnect_old_mpdu,ap.response[at],bytes);}
 ap.length[at]=bytes;ap.count++;
}
static void ap_ip_header(uint8_t *reply,const uint8_t *request,unsigned proto,size_t body){
 memset(reply,0,1514);memcpy(reply,hs_spa,6);memcpy(reply+6,ap_mac,6);ap_p16(reply+12,0x800);uint8_t *ip=reply+14;ip[0]=0x45;ap_p16(ip+2,20+body);ip[8]=64;ip[9]=proto;ap_p32(ip+12,ap_ip);memcpy(ip+16,request+26,4);ap_p16(ip+10,~ap_sum(ip,20,0));
}
static void ap_udp_reply(const uint8_t *p,size_t n){
 uint8_t r[1514];const uint8_t *u=p+34;unsigned size=ap_u16(u+4);assert(n>=42 && size>=8 && n==34+size);
 unsigned sport=ap_u16(u),dport=ap_u16(u+2);size_t body=size-8;uint8_t *v=r+42;
 if(sport==68 && dport==67){
  ap.dhcp++;assert(body>=240 && u[8]==1 && u[9]==1 && u[10]==6);unsigned type=0,requested=0,selected_server=0;bool client_id=false,parameters=false;for(size_t i=240;i<body;){unsigned k=u[8+i++];if(k==255)break;if(!k)continue;assert(i<body);unsigned z=u[8+i++];assert(z<=body-i);if(k==53){assert(z==1);type=u[8+i];}if(k==61){assert(z==7 && u[8+i]==1 && !memcmp(u+9+i,hs_spa,6));client_id=true;}if(k==55){assert(z==4 && u[8+i]==1 && u[9+i]==3 && u[10+i]==6 && u[11+i]==15);parameters=true;}if(k==50){assert(z==4);requested=ap_u32(u+8+i);}if(k==54){assert(z==4);selected_server=ap_u32(u+8+i);}i+=z;}assert((type==1 || type==3) && client_id && parameters);
  assert(!memcmp(p+6,hs_spa,6) && ap_u32(p+26)==0 && ap_u32(p+30)==0xffffffff && ap_sum(p+14,20,0)==65535);
  assert(!memcmp(u+8+28,hs_spa,6) && (ap_u16(u+8+10)&0x8000) && !ap_u32(u+8+12));
  if(type==1){assert(!requested && !selected_server);if(ap.dhcp_xid)assert(ap.dhcp_xid==ap_u32(u+12));ap.dhcp_xid=ap_u32(u+12);}
  else{assert(ap.dhcp_xid==ap_u32(u+12) && requested==0x0a00020f && selected_server==ap_ip);}
  if((ap.case_id==1 || ap.case_id==11) && ap.dhcp==1)return;
  if(ap.case_id==56 || ap.case_id==57){
   if(ap.case_id==57)for(unsigned i=0;i<(ap.dhcp==1?7u:2u);i++){
    uint8_t noise[42]={0};memcpy(noise,hs_spa,6);memcpy(noise+6,ap_mac,6);ap_p16(noise+12,0x806);
    ap_p16(noise+14,1);ap_p16(noise+16,0x800);noise[18]=6;noise[19]=4;ap_p16(noise+20,2);
    memcpy(noise+22,ap_mac,6);ap_p32(noise+28,ap_ip);memcpy(noise+32,hs_spa,6);ap_p32(noise+38,0x0a00020f);
    ap_enqueue(noise,sizeof noise);
   }
   return;
  }
  if(ap.case_id==65){
   /* Saved no-Offer pattern: only the retry is reflected, plus a short
    * unrelated multicast IPv4 delivery; neither is a server reply. */
   assert(type==1);
   if(ap.dhcp==2){
    ap.ack_noise=64;
    memcpy(r,p,n);memcpy(r,hs_spa,6);ap_enqueue(r,n);
    uint8_t noise[1514];ap_ip_header(noise,p,6,28);noise[0]|=1;
    ap.rx_pn=1ull<<47;ap_enqueue(noise,62);
   }
   return;
  }
  if(ap.case_id>=62 && ap.case_id<=64){
   /* Model the hardware pattern: first Discover echoed, late Offer after the
    * existing Discover retry, then Request echoed with no/delayed ACK. */
   memcpy(r,p,n);memcpy(r,hs_spa,6);
   if(type==3 && ap.case_id==64)r[46]^=1; /* wrong transaction, valid IPv4 */
   ap_enqueue(r,n);
   if(type==1 && ap.dhcp==1){
    uint8_t noise[1514];ap_ip_header(noise,p,6,20);noise[0]|=1;
    /* Use a valid group PN above the synthetic M3 RSC, not a replay. */
    ap.rx_pn=1ull<<47;
    ap_enqueue(noise,54);return;
   }
   if(type==3){
    if(ap.case_id!=63)return;
    ap.ack_noise=16;ap.ack_release=test_time+350000;
   }
  }
  /* A unicast AP echo of client UDP is authenticated, not a server reply. */
  if((ap.case_id==60 || ap.case_id==61) && type==1){memcpy(r,p,n);memcpy(r,hs_spa,6);ap_enqueue(r,n);}
  if((ap.case_id==60 || ap.case_id==61) && type==3){ap.ack_noise=68;if(ap.case_id==60)ap.ack_release=test_time+350000;}
#ifdef SRVROS_RTL8188CU_IP_TEST
  if(rtl_station_no_offer && type==1)return;
#endif
  if((ap.case_id==42 || ap.case_id==61) && type==3)return; /* no ACK, not a parser rejection */
  if(ap.case_id==76 && type==3 && ap.dhcp==2)return; /* Lose just the first ACK. */
  body=274;ap_ip_header(r,p,17,8+body);memset(v,0,body);v[0]=2;v[1]=1;v[2]=6;memcpy(v+4,u+12,4);ap_p32(v+16,0x0a00020f);memcpy(v+28,hs_spa,6);ap_p32(v+236,0x63825363);unsigned at=240;v[at++]=53;v[at++]=1;v[at++]=type==1?2:5;
  const unsigned kinds[]={54,1,3,6,51};const uint32_t values[]={0x0a000202,0xffffff00,0x0a000202,0x0a000202,3600};for(unsigned i=0;i<5;i++){v[at++]=kinds[i];v[at++]=4;ap_p32(v+at,values[i]);at+=4;}v[at++]=255;assert(at==body);ap_p32(r+30,0xffffffff);ap_p16(r+24,0);ap_p16(r+24,~ap_sum(r+14,20,0));ap_p16(r+34,67);ap_p16(r+36,68);
#ifdef SRVROS_RTL8188CU_IP_TEST
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_NAK && type==3) {
   v[242]=6;
   memset(v+16,0,4);
  }
#endif
  if(ap.case_id==77 && type==3){v[242]=6;memset(v+16,0,4);}
  bool group_dhcp=type==1 && (ap.case_id==70 || ap.case_id==71);
#ifdef SRVROS_RTL8188CU_IP_TEST
  group_dhcp|=bu_station_desktop_fixture;
#endif
  if(group_dhcp){
   memset(r,0xff,6);
   /* The synthetic M3 supplies a nonzero initial GTK replay counter. */
   if(ap.rx_pn<(1ull<<47))ap.rx_pn=1ull<<47;
  }
 }else if(dport==53){
  if(ap.case_id==59)return;
  ap.dns++;assert(body>=17 && ap_u16(u+12)==1);size_t query=body;body+=16;ap_ip_header(r,p,17,8+body);memcpy(v,u+8,query);ap_p16(v+2,0x8180);ap_p16(v+6,1);ap_p16(v+8,0);ap_p16(v+10,0);uint8_t *a=v+query;ap_p16(a,0xc00c);ap_p16(a+2,1);ap_p16(a+4,1);ap_p32(a+6,60);ap_p16(a+10,4);ap_p32(a+12,ap_ip);ap_p16(r+34,53);ap_p16(r+36,sport);
 }else{
  assert(dport==9000 && body==256);ap.udp++;ap_ip_header(r,p,17,8+body);memcpy(v,u+8,body);ap_p16(r+34,dport);ap_p16(r+36,sport);
 }
 ap_p16(r+38,8+body);ap_p16(r+40,0);bool saved_bad_mic=ap.bad_mic;
 if(sport==68 && dport==67 && ap.case_id==71)ap.bad_mic=true;
 if(sport==68 && dport==67 && ap.dhcp==2){
  if(ap.case_id==43)v[4]^=1;
  if(ap.case_id==44)v[267]=99; /* omit lease, preserve complete options */
  if(ap.case_id==45)ap_p16(r+40,1); /* bad nonzero UDP checksum */
  if(ap.case_id==46)ap_p32(r+30,0x0a000210); /* unconfigured destination */
  if(ap.case_id==47)v[242]=2; /* duplicate Offer instead of ACK */
  if(ap.case_id==48)v[242]=6; /* NAK remains a refusal */
  if(ap.case_id==49)ap_p32(r+26,0x0a000204); /* changed server source */
  if(ap.case_id==50)v[267]=54; /* duplicate server option */
  if(ap.case_id==51)ap_p16(r+20,0x2000); /* fragment */
  if(ap.case_id==52)ap_p16(r+38,7); /* short UDP header */
  ap_p16(r+24,0);ap_p16(r+24,~ap_sum(r+14,20,0));
  if(ap.case_id==53)ap.bad_mic=true;
  if(ap.case_id==54){v[240]=51;v[241]=0;} /* malformed before option53 */
 }
 ap_enqueue(r,42+body);ap.bad_mic=saved_bad_mic;
}
static void ap_http_request_check(void){
 static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
 static const char suffix[]=" HTTP/1.0\r\nHost: httpbin.org\r\nConnection: close\r\n\r\n";
 assert(http_peer_length==4159 && !memcmp(http_peer_request,"GET /base64/",12));
 assert(!memcmp(http_peer_request+12+4096,suffix,sizeof suffix-1));
 unsigned body=0;
 for(unsigned i=12;i<12+4096;i+=4){
  unsigned word=0;for(unsigned j=0;j<4;j++){const char *p=strchr(alphabet,http_peer_request[i+j]);assert(p && *p);word=(word<<6)|(unsigned)(p-alphabet);}
  for(unsigned j=0;j<3;j++){assert(((word>>(16-8*j))&255)==(unsigned)('A'+body%26));body++;}
 }
 assert(body==3072);
}
static const char stack_request[]="GET / HTTP/1.0\r\nHost: example.test\r\n\r\n";
static const char stack_header[]="HTTP/1.0 200 OK\r\nContent-Length: 3072\r\n\r\n";
static void ap_tcp_reply(const uint8_t *p,unsigned flags,uint32_t seq,uint32_t ack,const uint8_t *body,size_t n){
 uint8_t r[1514];ap_ip_header(r,p,6,20+n);if(http_reconnect_peer){memcpy(r+26,p+30,4);ap_p16(r+24,0);ap_p16(r+24,~ap_sum(r+14,20,0));}uint8_t *t=r+34;ap_p16(t,80);ap_p16(t+2,ap_u16(p+34));ap_p32(t+4,seq);ap_p32(t+8,ack);t[12]=0x50;t[13]=flags;ap_p16(t+14,65535);if(n)memcpy(t+20,body,n);ap_p16(t+16,~ap_sum(t,20+n,ap_sum(r+26,8,6+20+n)));ap_enqueue(r,54+n);
}
static void ap_arp_request(void){
 uint8_t r[42]={0};memcpy(r,hs_spa,6);memcpy(r+6,ap_mac,6);ap_p16(r+12,0x806);ap_p16(r+14,1);ap_p16(r+16,0x800);r[18]=6;r[19]=4;ap_p16(r+20,1);memcpy(r+22,ap_mac,6);ap_p32(r+28,ap_ip);ap_p32(r+38,0x0a00020f);ap_enqueue(r,sizeof r);
}
static void ap_freeze(void){ap.frozen=true;test_time_step=0;wifi_stack5.services=WIFI_STACK5_POLLS-12;}
static void ap_packet(const uint8_t *p,size_t n){
 assert(n>=42 && !memcmp(p+6,hs_spa,6));unsigned protocol=ap_u16(p+12);
 if(protocol==0x806){
  assert(n==42 && ap_u32(p+38)==ap_ip);
  if(ap_u16(p+20)==2){ap.arp_replies++;if(ap.arp_noise_left){ap.arp_noise_left--;ap_arp_request();}else if(ap.deferred_dns_size){ap_udp_reply(ap.deferred_dns,ap.deferred_dns_size);ap.deferred_dns_size=0;}return;}
  assert(ap_u16(p+20)==1);ap.arp++;if(ap.case_id==13){ap_freeze();return;}
  uint8_t r[42]={0};memcpy(r,hs_spa,6);memcpy(r+6,ap_mac,6);ap_p16(r+12,0x806);ap_p16(r+14,1);ap_p16(r+16,0x800);r[18]=6;r[19]=4;ap_p16(r+20,2);memcpy(r+22,ap_mac,6);ap_p32(r+28,ap_ip);memcpy(r+32,hs_spa,6);memcpy(r+38,p+28,4);ap_enqueue(r,sizeof r);return;
 }
 assert(protocol==0x800 && p[14]==0x45 && ap_u16(p+16)==n-14 && ap_sum(p+14,20,0)==65535);
 if(p[23]==17){
  if(ap.case_id==17 && ap_u16(p+36)==53){ap_freeze();return;}
  if(ap.case_id==16 && ap_u16(p+36)==53){memcpy(ap.deferred_dns,p,n);ap.deferred_dns_size=n;ap.arp_noise_left=9;ap_arp_request();return;}
  ap_udp_reply(p,n);
  if(ap.case_id==14 && ap_u16(p+36)==53)ap.provider_loss=true;
    return;
 }
 if(p[23]==1){uint8_t r[1514];ap.icmp++;if(ap.case_id==18){ap_freeze();return;}ap_ip_header(r,p,1,n-34);memcpy(r+34,p+34,n-34);r[34]=0;if(ap.case_id==12)r[42]^=1;ap_p16(r+36,0);ap_p16(r+36,~ap_sum(r+34,n-34,0));ap_enqueue(r,n);if(ap.case_id==19 && ap.icmp==1)ap_arp_request();return;}
 assert(p[23]==6);ap.tcp++;const uint8_t *t=p+34;unsigned header=(t[12]>>4)*4,size=(unsigned)n-34;assert(header>=20 && header<=size && ap_u16(t+2)==80 && ap_sum(t,size,ap_sum(p+26,8,6+size))==65535);uint32_t seq=ap_u32(t+4);unsigned flags=t[13];
 bool server_first_fin=http_reconnect_peer || wifi_desktop5.reconnect || desktop_hub_resolver;
 if(flags&2){assert(flags==2);ap.server_seq=9000;ap_tcp_reply(p,0x12,ap.server_seq++,seq+1,NULL,0);}
 else if(size>header){
#ifdef SRVROS_RTL8188CU_IP_TEST
  if(netgear_auto_case || bu_test_replug_case){
   static const char request[]="GET / HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\n\r\n";
   static const uint8_t response[]="HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK";
   assert(size-header==sizeof request-1 && !memcmp(t+header,request,sizeof request-1));
   ap_tcp_reply(p,0x18,ap.server_seq,seq+size-header,response,11);ap.server_seq+=11;
   ap_tcp_reply(p,0x19,ap.server_seq,seq+size-header,response+11,sizeof response-12);
   ap.server_seq+=sizeof response-11;
   return;
  }
  if(rtl_station_ip_fixture || bu_station_ip_fixture){
   static const char request[]="GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n";
   static const uint8_t headers[]="HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
   assert(size-header==sizeof request-1 && !memcmp(t+header,request,sizeof request-1));
   ap_tcp_reply(p,0x18,ap.server_seq,seq+size-header,headers,15);ap.server_seq+=15;
   ap_tcp_reply(p,0x18,ap.server_seq,seq+size-header,headers+15,sizeof headers-16);ap.server_seq+=sizeof headers-16;
   return;
  }
#endif
  if(http_reconnect_peer){
   assert(size-header<=sizeof http_peer_request-http_peer_length);
   memcpy(http_peer_request+http_peer_length,t+header,size-header);http_peer_length+=size-header;
   ap_tcp_reply(p,0x10,ap.server_seq,seq+size-header,NULL,0);
   if(http_peer_length<sizeof http_peer_request)return;
   ap_http_request_check();
  }else assert(size-header==sizeof stack_request-1 && !memcmp(t+header,stack_request,sizeof stack_request-1));
  uint8_t bytes[sizeof stack_header-1+3072];memcpy(bytes,stack_header,sizeof stack_header-1);for(unsigned i=0;i<3072;i++)bytes[sizeof stack_header-1+i]=(uint8_t)('A'+i%26);
  for(unsigned at=0;at<sizeof bytes;){unsigned count=(unsigned)sizeof bytes-at;if(count>1100)count=1100;bool last=server_first_fin && !http_reconnect_peer_no_fin && at+count==sizeof bytes;ap_tcp_reply(p,last?0x19:0x18,ap.server_seq,seq+size-header,bytes+at,count);ap.server_seq+=count+(unsigned)last;at+=count;}
 }else if(flags&1){
  bool sent_fin=server_first_fin;
#ifdef SRVROS_NETGEAR_AUTO_FIXTURE
  sent_fin=sent_fin || netgear_auto_case || bu_test_replug_case;
#endif
  ap_tcp_reply(p,sent_fin?0x10:0x11,ap.server_seq,seq+1,NULL,0);
  if(!sent_fin)ap.server_seq++;
  ap.closed=true;
 }
 else {
#ifdef SRVROS_RTL8188CU_IP_TEST
  if((rtl_station_ip_fixture || bu_station_ip_fixture) && flags==0x14){ap.closed=true;return;}
#endif
  assert(flags==0x10);
 }
}
#ifdef SRVROS_RTL8188CU_IP_TEST
static bool rtl_test_register(const struct net_device_ops *ops) {
 assert((rtl_station_ip_fixture && ops==&rtl_ip.ops) ||
        (bu_station_ip_fixture && ops==&bu_ip.ops));
 return net_device_register(ops);
}
static bool rtl_test_retire(const struct net_device_ops *ops) {
 assert((rtl_station_ip_fixture && ops==&rtl_ip.ops) ||
        (bu_station_ip_fixture && ops==&bu_ip.ops));
 return net_device_retire(ops);
}
static void rtl_test_ethernet(const uint8_t *frame,uint16_t length) {
 assert((rtl_station_ip_fixture && rtl_ip.live) || (bu_station_ip_fixture && bu_ip.live));
 net_handle_ethernet_frame(frame,length);
}
static void rtl_test_ap_tx(const uint8_t *raw,size_t length) {
 size_t n=raw[0]|(unsigned)raw[1]<<8;
 unsigned pad=raw[7]>>2;
 unsigned check=0;
 for(unsigned i=0;i<32;i+=2)check^=raw[i]|(unsigned)raw[i+1]<<8;
 assert(!check && raw[2]==32 && raw[3]==0x8c && raw[5]==7 && pad<=1 && n+32+8*pad==length);
 if(!ap.tx_pn){
  const uint8_t *mpdu=raw+32+8*pad;
  uint8_t digest[32];unsigned bytes=0;uint64_t fingerprint=0;
  assert(n>40 && EVP_Digest(mpdu+32,n-32,digest,&bytes,EVP_sha256(),NULL) && bytes==sizeof digest);
  for(unsigned i=0;i<8;i++)fingerprint=(fingerprint<<8)|digest[i];
  unsigned seq=(mpdu[22]|(unsigned)mpdu[23]<<8)>>4;
  assert(rtl_ip.first_tx.fingerprint==fingerprint && rtl_ip.first_tx.mpdu==n &&
         rtl_ip.first_tx.sequence==seq && (rtl_station_desktop_fixture || seq==5));
 }
 uint8_t wire[1580]={0},eth[1514];
 unsigned span=(20+n+3)&~3u,descriptor=span|(1u<<19)|(1u<<24)|(2u<<25);
 for(unsigned i=0;i<4;i++)wire[i]=descriptor>>(i*8);
 wire[7]=0x20;wire[8]=1;wire[9]=255;wire[10]=n;wire[11]=n>>8;wire[23]=128;
 memcpy(wire+24,raw+32+8*pad,n);
 assert(wire[26]==0x3a && wire[27]==1); /* duration is outside CCMP AAD */
 wire[26]=60;wire[27]=0;
 size_t size=0;uint64_t pn=0;
 assert(stack5_peer_open(wire,span+8,eth,sizeof eth,&size,&pn) && pn==++ap.tx_pn);
 ap_packet(eth,size);
}
static void rtl_test_ap_rx(unsigned offset) {
 if(!ap.count || !rtl_passive.pending)return;
 size_t n=ap.length[ap.head];
 uint8_t *raw=rtl_passive.buffer;
 memset(raw,0,28+n);
 raw[0]=n+4;raw[1]=(n+4)>>8;
 memcpy(raw+24,ap.response[ap.head],n);
 ap.head=(ap.head+1)%8;ap.count--;
 rtl_radio_transfer_event(offset,rtl_passive.trb,13,4096-28-n);
 rtl_radio_station_rx_complete();
}

static void bu_test_ip_tx(const uint8_t *raw,size_t length) {
 size_t n=raw[0]|(unsigned)raw[1]<<8,offset=raw[2];
 unsigned check=0;
 for(unsigned i=0;i<32;i+=2)check^=raw[i]|(unsigned)raw[i+1]<<8;
 assert(!check && (offset==48 || offset==56) && raw[3]==4 && raw[5]==7 &&
        raw[6]==8 && raw[13]==5 && n+offset==length && length%512);
 assert((raw[offset+1]&0x40) && !(raw[7]&0xc0));
 uint8_t wire[1580]={0},eth[1514];
 unsigned span=(20+n+3)&~3u,descriptor=span|(1u<<19)|(1u<<24)|(2u<<25);
 for(unsigned i=0;i<4;i++)wire[i]=descriptor>>(i*8);
 wire[7]=0x20;wire[8]=1;wire[9]=255;wire[10]=n;wire[11]=n>>8;wire[23]=128;
 assert(24+n<=sizeof wire);
 memcpy(wire+24,raw+offset,n);
 assert(ap_u16(wire+26)==0x3a01); /* Radio fills duration outside CCMP AAD. */
 wire[26]=60;wire[27]=0;
 size_t size=0;uint64_t pn=0;
 assert(stack5_peer_open(wire,span+8,eth,sizeof eth,&size,&pn) && pn==++ap.tx_pn);
 bool syn_packet=size>=54 && ap_u16(eth+12)==0x800 && eth[23]==6 && ap_u16(eth+36)==80 && eth[47]==2;
 bool syn=syn_packet && !bu_ip.syn_ordinal;
 struct packet_observation packet=packet_observe(eth,size);
 bool discover=bu_station_desktop_fixture && packet.role==4 && packet.message==1 && !ap.dhcp;
 bool request=bu_station_desktop_fixture && packet.role==4 && packet.message==3;
 bool retry=request && bu_ip.request_ordinal;
 enum bu_ip_packet kind=bu_ip_classify(eth,size,false);
 bool arp=bu_station_desktop_fixture && kind==BU_IP_ARP_REQUEST && !bu_ip.arp_ordinal;
 bool dns=bu_station_desktop_fixture && kind==BU_IP_DNS && !bu_ip.dns_ordinal;
 unsigned tag=syn && !bu_station_desktop_fixture?BU_STA_SYN_TAG:syn || discover || request || arp || dns?
    bu_station_data_tag(bu_rx_owner->station)+(retry?24:syn?20:discover?4:request?8:arp?12:16):0;
 assert(raw[10]==(tag?8:0) && raw[24]==tag);
 if(discover) {
  const struct bu_rx *rx=bu_rx_owner;
  assert(bu_model.station_authorized_at && test_time>=bu_model.station_authorized_at &&
         test_time-rx->station->m4_tx.completed_us>=120000 && rx->posted-rx->completed==4 &&
         rx->station->handshake.emissions==2 && rx->station->handshake.install_handoffs==1);
  bu_model.discover_report_tag=tag;
 }
 if(request) {
  assert(size==42+sizeof bu_model.first_request);
  if(retry) {
   assert(!memcmp(bu_model.first_request,eth+42,sizeof bu_model.first_request) &&
          bu_ip.probe.dhcp_observation.request_retries==1);
  } else memcpy(bu_model.first_request,eth+42,sizeof bu_model.first_request);
  if(!bu_station_desktop_retry_blocked)bu_model.request_report_tag=tag;
  /* Device completion and the radio report are independent of the
   * modeled AP forwarding the decrypted Request to its DHCP service. */
  if(bu_ip.generation<=2 && bu_test_dhcp_delivery==BU_TEST_DHCP_REQUEST_DROPPED)return;
  if(bu_ip.generation<=2 && bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_MISSING)ap.case_id=42;
  if(!retry && bu_test_dhcp_delivery==BU_TEST_DHCP_RETRY_RECOVERS)return;
  if(retry && bu_station_desktop_late_ack)return;
  if(bu_station_desktop_retry_blocked)return;
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_DELAYED)ap.ack_release=test_time+5000;
 }
 if(arp)bu_model.arp_report_tag=tag;
 if(dns)bu_model.dns_report_tag=tag;
 if(syn) {
  bu_model.syn_report_tag=tag;
 }
 if(syn_packet && (bu_station_ip_syn_noack ||
                   (bu_station_desktop_diagnostics_offline && bu_ip.generation==2)))return;
 ap_packet(eth,size);
}

static void bu_test_ip_out_event(uint64_t pointer) {
 unsigned index=xhci.event_dequeue;
 bool cycle=xhci.event_cycle;
 for(unsigned i=0;i<XHCI_EVENT_TRB_COUNT;i++){
  if((xhci.event_ring[index].control&1)!=cycle){
   unsigned completion=bu_station_desktop_retry_blocked && bu_ip.posted==1?6u:1u;
   xhci.event_ring[index]=(struct xhci_trb){
       .parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,
       .status=completion<<24,.control=(32u<<10)|(4u<<24)|(BU_EAPOL_DCI<<16)|cycle};
   return;
  }
  if(++index==XHCI_EVENT_TRB_COUNT){index=0;cycle=!cycle;}
 }
 assert(!"modeled event ring full");
}

static void bu_test_ip_rx(void) {
 const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
 if(bu_station_desktop_fixture && dhcp->started && !dhcp->finished)test_time+=16;
 bool packet_ready=ap.count && !(bu_station_desktop_late_ack && ap.dhcp==2 &&
     !dhcp->finished) && !(bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_BEATS_RETRY &&
     ap.dhcp==2 && !dhcp->request_retries) && test_time>=ap.ack_release;
 if((!packet_ready && !bu_model.syn_report_tag && !bu_model.discover_report_tag && !bu_model.request_report_tag &&
     !bu_model.arp_report_tag && !bu_model.dns_report_tag) ||
    (xhci.event_ring[xhci.event_dequeue].control&1)==xhci.event_cycle)return;
 struct bu_rx *rx=bu_rx_owner;
 unsigned ordinal=bu_model_rx_ordinal();
 if(ordinal>=rx->posted)return;
 if(bu_ip.probe.dhcp_observation.accepted_ack && bu_model.rx_noise<bu_station_ip_rx_noise){
  bu_model_station_receive(0,0);
  bu_model.rx_noise++;
  return;
 }
 uint8_t *raw=rx->buffer+(ordinal%rx->slots)*BU_RX_BYTES;
 size_t actual=0;
 if(bu_model.discover_report_tag) {
  actual=bu_model_ccx_record(raw,true,bu_model.discover_report_tag,0,false);
  bu_model.discover_report_tag=0;
 }
 if(bu_model.request_report_tag) {
  actual+=bu_model_ccx_record(raw+actual,true,bu_model.request_report_tag,0,false);
  bu_model.request_report_tag=0;
 }
 if(bu_model.arp_report_tag) {
  actual+=bu_model_ccx_record(raw+actual,true,bu_model.arp_report_tag,0,false);
  bu_model.arp_report_tag=0;
 }
 if(bu_model.dns_report_tag) {
  actual+=bu_model_ccx_record(raw+actual,true,bu_model.dns_report_tag,0,false);
  bu_model.dns_report_tag=0;
 }
 if(bu_model.syn_report_tag) {
  actual+=bu_model_ccx_record(raw+actual,true,bu_model.syn_report_tag,bu_station_ip_syn_noack?0x40:0,false);
  bu_model.syn_report_tag=0;
 }
 if(packet_ready) {
  size_t size=ap.length[ap.head];
  if(bu_station_desktop_late_ack && ap.dhcp==2) {
   /* Three rejected copies in the same USB aggregate before the valid GTK
    * frame. Even the bad MIC has the correct PN; it must not consume it. */
   const size_t span=(28+size+7)&~7u;
   for(unsigned fault=0;fault<3;fault++) {
    uint8_t *record=raw+actual;
    memset(record,0,span);
    record[0]=size+4;record[1]=(size+4)>>8;
    memcpy(record+24,ap.response[ap.head],size);
    if(fault==0)record[1]|=0x40;
    if(fault==1)record[1]|=0x80;
    if(fault==2)record[24+size-1]^=1;
    actual+=span;
   }
  }
  memset(raw+actual,0,28+size);
  raw[actual]=size+4;raw[actual+1]=(size+4)>>8;
  memcpy(raw+actual+24,ap.response[ap.head],size);
  actual+=28+size;
  ap.head=(ap.head+1)%8;ap.count--;
 }
 uint64_t pointer=bu_model_rx_active_trb();
 bu_model.rx_cursor+=16;
 context_write32(rx->device->output_context,BU_RX_DCI,2,(uint32_t)bu_model.rx_cursor);
 xhci.event_ring[xhci.event_dequeue]=(struct xhci_trb){
    .parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,
    .status=(13u<<24)|(BU_RX_BYTES-(unsigned)actual),
    .control=(32u<<10)|(4u<<24)|(BU_RX_DCI<<16)|xhci.event_cycle};
}

static unsigned rtl_test_desktop_commands;
static void rtl_test_desktop_hub_refusals(void) {
 for(unsigned fault=0;fault<4;fault++) {
  struct xhci_device *d=rtl_hub_fixture(),*hub=&xhci.devices[0];
  rtl_probe_case=rtl_probe_hub_requests=rtl_probe_device_requests=0;
  native_boundary_mmio_hook=rtl_probe_model;
  assert(xhci_rtl8188cu_capture_identity());
  native_boundary_mmio_hook=NULL;
  rtl_test_clock=true;test_time_step=100;
  control_model=fault?hub:NULL;
  hub_model_status=fault==3?0x10503:0x503;
  service_hub_changes();
  assert(hub->hub_status_pending && hub->control_pending);
  struct xhci_trb *event=&xhci.event_ring[xhci.event_dequeue];
  if(fault==1)event->parameter_low^=0x10;
  if(fault==2)event->control|=4;
  control_model=NULL;
  uint64_t enqueue=hub->ep0_enqueue,started=test_time;
  assert(!wifi_hub_check_port(d,hub) && hub->ep0_enqueue==enqueue && test_time-started<=10200);
  assert(hub->hub_status_pending==(fault!=3) && hub->control_pending==(fault!=3) &&
         d->removed==(fault==3) && !xhci.devices[2].removed && !xhci.devices[3].removed && !freed);
 }
 puts("rtl8188cu: PASS hub handoff retains an unanswered or invalid TD and rejects port replacement");
}

static struct srv_wifi_select rtl_test_desktop_request(const struct srv_wifi_snapshot *snapshot,unsigned index) {
 return (struct srv_wifi_select){.version=SRV_WIFI_VERSION,.size=sizeof(struct srv_wifi_select),
    .owner=snapshot->owner,.generation=snapshot->generation,.index=index};
}

static bool rtl_test_desktop_begin(void *context) {
 struct srv_wifi_snapshot row;
 assert(!context && wifi_service_snapshot(0,&row)==SRV_WIFI_OK && row.adapter_count==1 &&
        row.generation==1 && row.count==1 && row.row[0].channel==10 &&
        !strcmp(row.row[0].name,"Demers2.4") && (row.flags&SRV_WIFI_CONTROL));
 struct srv_wifi_select request=rtl_test_desktop_request(&row,0);
 assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
 rtl_test_desktop_commands=1;
 return true;
}

static void rtl_test_desktop_traffic(unsigned count) {
 int64_t socket=net_udp_open();
 assert(socket>0);
 uint8_t payload[256],reply[sizeof payload];
 for(unsigned i=0;i<count;i++) {
  memset(payload,(int)i,sizeof payload);
  assert(net_udp_sendto_mode((uint64_t)socket,ap_ip,9000,payload,sizeof payload,true)==sizeof payload);
  for(unsigned j=0;j<4;j++)resident_turn();
  uint32_t remote=0;
  uint16_t port=0;
  assert(net_udp_recvfrom((uint64_t)socket,reply,sizeof reply,&remote,&port,true)==sizeof reply);
  assert(!memcmp(payload,reply,sizeof reply) && remote==ap_ip && port==9000);
 }
 assert(net_close((uint64_t)socket)==0);
}

static unsigned bu_test_desktop_commands,bu_test_dhcp_failures;
static uint32_t bu_test_previous_xid;
#if defined(SRVROS_NETGEAR_AUTO_FIXTURE) && defined(__linux__)
#include "test_xhci_netgear_auto.inc"
#endif
#include "test_xhci_netgear_replug.inc"
#if defined(SRVROS_NETGEAR_AUTO_FIXTURE) && defined(__linux__)
static unsigned netgear_replug_check_case;
static bool netgear_fixture_replug_check(void) {
 struct srv_wifi_snapshot view;
 assert(bu_test_replug_phase==4 && bu_desktop.replacement && !bu_desktop.gate && !test_io_active &&
        wifi_service_snapshot(0,&view)==SRV_WIFI_OK && view.generation==2 &&
        view.owner!=bu_test_old_owner && (view.flags&SRV_WIFI_CONNECTED) && !ap.dns && !ap.tcp);
 if(netgear_replug_check_case==2)ap.case_id=59;
 if(netgear_replug_check_case==4) {
  struct srv_wifi_select disconnect=rtl_test_desktop_request(&view,SRV_WIFI_NONE);
  assert(wifi_service_request(SRV_WIFI_DISCONNECT,&disconnect)==SRV_WIFI_OK);
 }
 int status=netgear_replug_check_main();
 struct srv_net_status_info net;
 assert(!netgear_socket && ap.icmp==1 && !net_status_info(&net) && !net.tcp_connection_count);
 assert(status==(bu_test_replug_checks_fail?1:0));
 if(netgear_replug_check_case==2)assert(!ap.dns && !ap.tcp);
 else assert(ap.dns==1 && (ap.closed==!bu_test_replug_checks_fail));
 bu_test_replug_phase=5;
 return !status;
}
#endif
static bool bu_test_desktop_begin(void *context) {
 struct srv_wifi_snapshot row;
 assert(!context && wifi_service_snapshot(0,&row)==SRV_WIFI_OK && row.adapter_count==1 &&
        row.generation==1 && row.count==1 && row.row[0].channel==10 &&
        !strcmp(row.adapter,"Netgear USB Wi-Fi") && !strcmp(row.row[0].name,"Demers2.4"));
#if defined(SRVROS_NETGEAR_AUTO_FIXTURE) && defined(__linux__)
 if(netgear_auto_case)return netgear_fixture_begin();
#endif
 if(bu_test_replug_case)return bu_test_replug_begin(&row);
 struct srv_wifi_select request=rtl_test_desktop_request(&row,0);
 assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
 bu_test_desktop_commands=1;
 return true;
}

static bool bu_test_desktop_running(void *context) {
#if defined(SRVROS_NETGEAR_AUTO_FIXTURE) && defined(__linux__)
 if(netgear_auto_case)return netgear_fixture_run();
#endif
 if(bu_test_replug_case)return bu_test_replug_running();
 if(bu_test_desktop_commands==4 && bu_desktop.disconnected==2)return false;
 struct srv_wifi_snapshot row;
 assert(!context && wifi_service_snapshot(0,&row)==SRV_WIFI_OK);
 if((row.flags&SRV_WIFI_DISCONNECTED) && bu_station_desktop_no_offer) {
  const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
  assert(row.generation==2 && bu_ip.discover_xid==ap.dhcp_xid && bu_ip.discover_ordinal==1 &&
         dhcp->end_reason==NET_DHCP_TIME_LIMIT && dhcp->elapsed_us>=2000000 &&
         dhcp->discover_queued==2 && ap.dhcp==2 &&
         !dhcp->accepted_offer && !dhcp->request_queued &&
         !bu_ip.dhcp && !bu_desktop.worker && bu_ip.probe.disconnected &&
         bu_desktop.station.keys.phase==WPA2_CCMP_EMPTY);
  return false;
 }
 if((row.flags&SRV_WIFI_DISCONNECTED) && bu_station_desktop_late_ack) {
  const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
  const struct bu_dhcp_rx_trace *offer=&bu_ip.dhcp_rx[BU_DHCP_OFFER];
  const struct bu_dhcp_rx_trace *late=&bu_ip.dhcp_rx[BU_DHCP_LATE];
  assert(row.generation==2 && bu_ip.request_xid==ap.dhcp_xid && bu_ip.request_ordinal==2 &&
         !bu_ip.ack_waiting && bu_ip.ack_late==1 && !bu_ip.ack_wrong_xid &&
         dhcp->accepted_offer==1 && dhcp->request_queued==2 && dhcp->request_retries==1 &&
         bu_ip.request_retry_ordinal==3 && !dhcp->accepted_ack &&
         bu_ip.first_ack_us && !bu_ip.dhcp && !bu_desktop.worker && bu_ip.probe.disconnected &&
         bu_desktop.station.keys.phase==WPA2_CCMP_EMPTY);
  assert(offer->group_ethernet==1 && late->completions==1 && late->records==4 && late->group==4 &&
         late->group_crc==1 && late->group_icv==1 && late->group_ccmp_reject==1 &&
         !late->group_llc_reject && late->group_ethernet==1);
  const struct bu_dhcp_mac_sample *watch=&bu_ip.dhcp_mac[BU_MAC_LATE];
  assert(watch->attempted && watch->report.sampled==4 && watch->report.restored && watch->dma_valid==7 &&
         watch->completed>bu_ip.dhcp_mac[BU_MAC_VERDICT].completed_before);
  return false;
 }
 if((row.flags&SRV_WIFI_DISCONNECTED) && bu_test_dhcp_delivery==BU_TEST_DHCP_NAK) {
  const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
  assert(row.generation==2 && dhcp->end_reason==NET_DHCP_NAK && dhcp->naks==1 &&
         dhcp->request_queued==1 && !dhcp->request_retries && !dhcp->accepted_ack &&
         !bu_ip.dhcp && !bu_desktop.worker && bu_ip.probe.disconnected);
  return false;
 }
 if((row.flags&SRV_WIFI_DISCONNECTED) && bu_ip.generation<=2 &&
    (bu_test_dhcp_delivery==BU_TEST_DHCP_REQUEST_DROPPED || bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_MISSING)) {
  const struct net_bounded_probe *p=&bu_ip.probe;
  const struct net_dhcp_observation *dhcp=&p->dhcp_observation;
  const struct bu_tx_observation *tx=&bu_model.desktop_request;
  const struct bu_tx_observation *retry=&bu_model.desktop_request_retry;
  struct srv_net_status_info status;
  assert(bu_ip.generation==++bu_test_dhcp_failures && row.generation==bu_ip.generation+1 &&
         dhcp->end_reason==NET_DHCP_TIME_LIMIT && dhcp->accepted_offer==1 &&
         dhcp->request_queued==2 && dhcp->request_retries==1 && !dhcp->accepted_ack && !dhcp->rejected &&
         bu_ip.discover_xid==bu_ip.request_xid && bu_ip.request_xid==ap.dhcp_xid &&
         bu_ip.request_xid==bu_ip.request_retry_xid && bu_ip.request_xid!=bu_test_previous_xid &&
         bu_ip.request_ordinal==2 && bu_ip.request_retry_ordinal==3 &&
         bu_ip.posted==3 && bu_ip.completed==3 && tx->usb && tx->depth==4 && bu_ccx_acked(&tx->radio) &&
         retry->usb && retry->depth==4 && bu_ccx_acked(&retry->radio) && retry->tag!=tx->tag &&
         retry->submitted_us>=tx->submitted_us+250000 && retry->submitted_us>=tx->completed_us);
  assert(ap.dhcp==(bu_test_dhcp_delivery==BU_TEST_DHCP_REQUEST_DROPPED?1u:3u) &&
         !bu_ip.ack_waiting && !bu_ip.ack_late && !bu_ip.dhcp && !bu_ip.dns && !bu_desktop.worker &&
         !bu_ip.failed && !bu_ip.live && p->failed && p->protocol_failed && p->disconnected &&
         bu_desktop.station.keys.phase==WPA2_CCMP_EMPTY && !bu_rx_owner->device->bulk_pending &&
         !net_status_info(&status) && !status.local_ip && !status.dhcp_configured);
  bu_test_previous_xid=bu_ip.request_xid;
  struct srv_wifi_select request=rtl_test_desktop_request(&row,0);
  request.generation=bu_ip.generation;
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_STALE);
  request.generation=row.generation;
  assert(!ap.count && stack5_peer_generation(1));
  memset(&ap,0,sizeof ap);
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
  return true;
 }
 if(bu_station_desktop_retry_blocked && (row.flags&SRV_WIFI_FAILED)) {
  struct srv_wifi_select request=rtl_test_desktop_request(&row,0);
  assert(row.generation==1 && !bu_ip.dhcp && bu_ip.failed &&
         bu_model.desktop_request.completion==6 && !bu_ip.probe.dhcp_observation.request_retries &&
         !bu_ip.probe.disconnected && bu_desktop.station.keys_erased &&
         wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_UNAVAILABLE);
  return false;
 }
 if((row.flags&SRV_WIFI_CONNECTED) && (bu_test_desktop_commands&1)) {
  struct srv_net_status_info status;
  assert(resident_thread && net_status_info(&status)==0 && status.dhcp_configured &&
         bu_ip.generation==row.generation && bu_desktop.station.keys.generation==row.generation &&
         ap.dhcp==2 && !ap.dns && !ap.tcp);
  const struct bu_station *sta=&bu_desktop.station;
  assert(bu_ip.dhcp_rx[BU_DHCP_OFFER].group_ethernet==1 && bu_ip.dhcp_rx[BU_DHCP_ACK].group_ethernet==1);
  const struct bu_dhcp_mac_sample *before=&bu_ip.dhcp_mac[BU_MAC_REQUEST],*after=&bu_ip.dhcp_mac[BU_MAC_VERDICT];
  const struct bu_dhcp_rx_trace *offer=&bu_ip.dhcp_rx[BU_DHCP_OFFER];
  assert(before->attempted && after->attempted && before->report.sampled==4 && after->report.sampled==4 &&
         before->report.restored && after->report.restored && before->report.selector==0x56 &&
         before->dma_valid==7 && after->dma_valid==7 && after->state==1 &&
         before->posted_before-before->completed_before==4 && before->completed==before->completed_before+1 &&
         before->posted-before->completed==3 && sta->request_tx.depth==4 &&
         before->end_us<=sta->request_tx.submitted_us && after->start_us>=bu_ip.first_ack_us &&
         after->counters[0]-before->counters[0]==4 && !bu_ip.dhcp_mac[BU_MAC_LATE].attempted);
  assert(offer->dtim==1 && offer->dtim_group==1 && offer->first_dtim_us==offer->last_dtim_us &&
         offer->first_dtim_us>=before->start_us && offer->last_dtim_us<=sta->request_tx.submitted_us);
  assert(sta->m4_tx.usb && sta->discover_tx.usb && bu_ccx_acked(&sta->m4_tx.radio) &&
         bu_ccx_acked(&sta->discover_tx.radio) && sta->m4_tx.depth==4 && sta->discover_tx.depth==4 &&
         sta->discover_tx.tag==sta->m4_tx.tag+4 && sta->m4_tx.completed_us<=sta->discover_tx.submitted_us &&
         bu_ip.discover_xid && bu_ip.discover_xid==ap.dhcp_xid);
  assert(sta->request_tx.usb && bu_ccx_acked(&sta->request_tx.radio) && sta->request_tx.depth==4 &&
         sta->request_tx.tag==sta->discover_tx.tag+4 && bu_ip.request_xid==ap.dhcp_xid &&
         bu_ip.ack_waiting==1 && bu_ip.first_ack_us && !bu_ip.ack_late && !bu_ip.ack_wrong_xid);
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_DELAYED)
   assert(ap.ack_release && bu_ip.first_ack_us>=ap.ack_release);
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_RETRY_RECOVERS)
   assert(bu_ip.request_retry_ordinal==3 && bu_ip.request_retry_xid==ap.dhcp_xid &&
          sta->request_retry_tx.usb && sta->request_retry_tx.depth==4 &&
          bu_ccx_acked(&sta->request_retry_tx.radio) && bu_ip.probe.dhcp_observation.request_retries==1);
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_BEATS_RETRY)
   assert(!bu_ip.request_retry_ordinal && bu_ip.posted==2 && bu_ip.completed==2 &&
          bu_ip.probe.dhcp_observation.request_retries==1);
  if(bu_station_desktop_diagnostics_offline) {
   uint32_t remote=0;
   if(row.generation==1) {
    ap.case_id=59;
    assert(net_dns_resolve("example.com",&remote)<0 && ap.dns==0 && sta->dns_tx.usb);
   } else {
    assert(net_dns_resolve("example.com",&remote)==0 && remote && ap.dns==1);
    assert(net_connect(remote,80,false)<0 && sta->syn_tx.usb && bu_ccx_acked(&sta->syn_tx.radio));
   }
   assert(wifi_service_snapshot(row.owner,&row)==SRV_WIFI_OK && (row.flags&SRV_WIFI_CONNECTED));
  }
  assert(net_ping(status.router_ip,0x6400+row.generation,100,NULL)==0);
  rtl_test_desktop_traffic(bu_test_desktop_commands==1?70:2);
  struct srv_wifi_select request=rtl_test_desktop_request(&row,SRV_WIFI_NONE);
  assert(wifi_service_request(SRV_WIFI_DISCONNECT,&request)==SRV_WIFI_OK);
  bu_test_desktop_commands++;
 } else if((row.flags&SRV_WIFI_DISCONNECTED) && bu_test_desktop_commands==2) {
  struct srv_net_status_info status;
  assert(row.generation==2u+bu_test_dhcp_failures &&
         !net_status_info(&status) && !status.local_ip && !status.dhcp_configured &&
         bu_ip.probe.disconnected && !bu_desktop.worker && !bu_ip.live &&
         !bu_desktop.up.eapol.cycle && bu_rx_owner->posted>=BU_RX_RING_TDS);
  struct srv_wifi_select request=rtl_test_desktop_request(&row,0);
  request.generation=row.generation-1;
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_STALE);
  request.generation=row.generation;
  assert(!ap.count && stack5_peer_generation(1));
  memset(&ap,0,sizeof ap);
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
  bu_test_desktop_commands++;
 }
 assert(!(row.flags&SRV_WIFI_FAILED));
 return true;
}

static bool rtl_test_desktop_running(void *context) {
 struct srv_wifi_snapshot row;
 assert(!context && wifi_service_snapshot(0,&row)==SRV_WIFI_OK);
 if(rtl_test_desktop_commands==4 && rtl_desktop.disconnected==2)return false;
 if((row.flags&SRV_WIFI_CONNECTED) && (rtl_test_desktop_commands&1)) {
  struct srv_net_status_info status;
  assert(resident_thread && net_status_info(&status)==0 && status.dhcp_configured && ap.dhcp==2 &&
         ap.icmp==1 && ap.dns==1 && rtl_station.keys.generation==row.generation);
  assert(rtl_ip.discover_xid && rtl_ip.discover_xid==ap.dhcp_xid);
  rtl_test_desktop_traffic(row.generation==1?70:2);
  struct srv_wifi_select request=rtl_test_desktop_request(&row,SRV_WIFI_NONE);
  assert(wifi_service_request(SRV_WIFI_DISCONNECT,&request)==SRV_WIFI_OK);
  rtl_test_desktop_commands++;
 } else if((row.flags&SRV_WIFI_DISCONNECTED) && rtl_test_desktop_commands==2) {
  struct srv_net_status_info status;
  assert(row.generation==2 && !net_status_info(&status) && !status.local_ip && !status.dhcp_configured);
  assert(rtl_station.tx_reused && rtl_ip.registered && !rtl_ip.live && !rtl_desktop.worker);
  struct srv_wifi_select request=rtl_test_desktop_request(&row,0);
  request.generation=1;
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_STALE);
  request.generation=2;
  assert(!ap.count && stack5_peer_generation(2));
  memset(&ap,0,sizeof ap);
  rtl_station_test_m1=false;
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
  rtl_test_desktop_commands++;
 }
 assert(!(row.flags&SRV_WIFI_FAILED));
 return true;
}
#endif
static void stack_test_progress(void){
 if(wifi_stream5.connection_mode && wifi_stream5.data_active){
  unsigned g=wifi_stream5_index();
  if(!reconnect_keys_seen[g]){
   assert(wifi_stream5.mac.session_active && wifi_stream5.exchange.session_active);
   assert(wifi_stream5.exchange.keys.phase==WPA2_CCMP_ACTIVE && !wifi_stream5.exchange.keys.tx_pn && !wifi_stream5.data_pn);
   assert(wifi_stream5.exchange.keys.generation==wifi_stream5.epoch);
   if(g)assert(memcmp(reconnect_first_tk,wifi_stream5.exchange.keys.tk,16));
   else memcpy(reconnect_first_tk,wifi_stream5.exchange.keys.tk,16);
   reconnect_keys_seen[g]=true;
  }
 }

 if(wifi_stream5.connection_mode && wifi_stream5.data_active && wifi_stream5.epoch>reconnect_old_epoch && reconnect_hook_count==2 && !ap.tx_pn && !ap.rx_pn){
  if(reconnect_case_id==1){
   struct mt76_net5 before=wifi_stack5_net;
   assert(!wifi_stack5_owned(&wifi_stream5_slots[0],reconnect_old_epoch));
   assert(!wifi_stack5_service(&wifi_stream5_slots[0],reconnect_old_epoch));
   assert(!mt76_net5_tx_complete(&wifi_stack5_net,reconnect_old_epoch,reconnect_old_token,true));
   assert(!memcmp(&before,&wifi_stack5_net,sizeof before));
  }
  if(reconnect_case_id==2 || reconnect_case_id==15){struct mt76_dma5_lease *old=&wifi_stream5_slots[0].lease[1];struct xhci_trb e={.parameter_low=(uint32_t)(reconnect_case_id==15?wifi_stream5_slots[0].physical[1]+126*16:old->trb),.parameter_high=old->trb>>32,.status=(13u<<24)|4096,.control=(32u<<10)|(9u<<16)|(1u<<24)};stream_enqueue(&e,0);return;}
 }

 if(wifi_stream5.connection_mode && wifi_stream5.data_active && reconnect_hook_count==1 && !ap.tx_pn && !ap.rx_pn){
  if(reconnect_case_id==13){wifi_stream5.dma.positions=63;return;}
  if(reconnect_case_id==14){wifi_stream5.ring[0][127].control^=2;return;}
 }
 if(!wifi_stream5.data_active){
  /* Fault only the modeled AP response,after actual AUTH publication. The
   * production owner,decoder,timeout,cleanup and workload remain unmodified. */
  if(ap.case_id==21 && sim.response==1)sim.response=0;
  if(ap.case_id==24 && !wifi_stream5.pending[0] && wifi_stream5.pending[1] && sim.tx_seen==1)
   sim.response=sim.rx_seen<25?6:0;
  bool negative=(ap.case_id==22 || ap.case_id==23) && sim.response==1 && !wifi_stream5.pending[0] && wifi_stream5.pending[1];
  unsigned page=wifi_stream5.lease[1].index;
  bool m3=sim.response==4 && !wifi_stream5.pending[0] && wifi_stream5.pending[1];
  bool m3_noise=m3 && ap.case_id==69 && reconnect_m3_noise;
  bool first_repeat=ap.case_id>=72 && ap.case_id<=75 && reconnect_hook_count==1;
  bool repeat_m1=m3 && (ap.case_id==67 || first_repeat) && ap.m1_repeats<(ap.case_id==75?2u:1u);
  if(m3 && ap.case_id==66)sim.response=0; /* no M3 reaches native RX */
  if(repeat_m1){sim.response=3;ap.m1_repeats++;}
  if(m3_noise){sim.response=6;reconnect_m3_noise--;}
  if((ap.case_id==66 || ap.case_id==67) && wifi_stream5.exchange.m2_sent)test_time+=1000;
  stream_test_progress();
  if(m3 && ap.case_id==68)wifi_stream5.buffer[1][page][36+32+81]^=1;
  if(repeat_m1 && ap.case_id==73)wifi_stream5.buffer[1][page][36+32+16]^=1; /* replay counter */
  if(repeat_m1 && ap.case_id==74)wifi_stream5.buffer[1][page][36+32+17]^=1; /* ANonce */
  if(repeat_m1 && first_repeat)sim.response=4;
  if(m3_noise)sim.response=4;

  if(negative)stream_le16(wifi_stream5.buffer[1][page]+36+(ap.case_id==22?28:24),ap.case_id==22?13:1);
  if((ap.case_id==21 || ap.case_id==24) && wifi_stream5.exchange.auth_sent && !wifi_stream5.exchange.auth_matched)test_time+=1000;
  return;
 }
 if(wifi_stream5.pending[0] && wifi_stream5.lease[0].ticket!=ap.held_ticket){
  struct mt76_dma5_lease *l=&wifi_stream5.lease[0];
  if(ap.drop_tx)return;
  assert(sim.tx_seen+1==wifi_stream5.posts[0]);sim.tx_seen++;
  if(wifi_stream5.connection_mode && reconnect_hook_count==1 && !reconnect_old_usb_size){reconnect_old_usb_size=l->length;memcpy(reconnect_old_usb,wifi_stream5.buffer[0][l->index],l->length);}
  uint8_t eth[1514];size_t n=0;uint64_t pn=0;assert(stack5_peer_open(wifi_stream5.buffer[0][l->index],l->length,eth,sizeof eth,&n,&pn));assert(pn==++ap.tx_pn);ap_packet(eth,n);
  if(ap.case_id==58 && ap.dhcp){ap.held_ticket=l->ticket;return;}
  if(ap.case_id==15 && ap.icmp==64){ap.held_ticket=l->ticket;return;}
  if(wifi_stream5.paired){struct xhci_trb e;stream_test_paired_event(0,l->length,&e);stream_enqueue(&e,0);return;}
  uint64_t q=wifi_stream5.physical[0]+16*wifi_stream5.enqueue[0];context_write32(wifi_stream5.d->output_context,8,0,1);context_write32(wifi_stream5.d->output_context,8,2,q|wifi_stream5.cycle[0]);context_write32(wifi_stream5.d->output_context,8,3,q>>32);
  struct xhci_trb e={.parameter_low=l->trb,.parameter_high=l->trb>>32,.status=1u<<24,.control=(32u<<10)|(8u<<16)|((uint32_t)wifi_stream5.slot<<24)};if(ap.wrong_event)e.parameter_low+=16;stream_enqueue(&e,0);if(ap.case_id==9)stream_enqueue(&e,1);return;
 }
 if(wifi_stream5.pending[1]){
  if(ap.case_id>=10 && !ap.frozen && !ap.count){
   /* Native DHCP checks its deadline once per poll. The provider services
    * the ring both before and after RX. Keep both simulated idle advances
    * plus clock reads inside the fixture's 1 ms observation tolerance. */
   test_time+=ap.native_dhcp_clock?400:1000;
  }
  unsigned bytes=0;
  if(ap.ack_noise && (ap.dhcp==2 || (ap.case_id>=62 && ap.case_id<=64))){uint8_t beacon[64]={0x80};bytes=stream_wrap(beacon,sizeof beacon);ap.ack_noise--;}
  else if(ap.ack_release && test_time<ap.ack_release){test_time+=1000;}
  else if(wifi_stream5.connection_mode && reconnect_noise() && ap.background_left){uint8_t beacon[24]={0x80};bytes=stream_wrap(beacon,sizeof beacon);ap.background_left--;}
  else if(ap.count){bytes=stream_wrap(ap.response[ap.head],(unsigned)ap.length[ap.head]);ap.head=(ap.head+1)%8;ap.count--;if(wifi_stream5.connection_mode && reconnect_noise())ap.background_left=reconnect_noise();}
  else if(!ap.quiet && wifi_stack5.boundary){uint8_t beacon[24]={0x80};bytes=stream_wrap(beacon,sizeof beacon);}
  if(bytes && wifi_stream5.paired){struct xhci_trb e;stream_test_paired_event(1,bytes,&e);stream_enqueue(&e,0);return;}
  if(bytes){struct mt76_dma5_lease *l=&wifi_stream5.lease[1];uint64_t q=wifi_stream5.posts[1]%wifi_stream5_positions()?wifi_stream5.physical[1]+16*wifi_stream5.enqueue[1]:wifi_stream5.physical[1]+wifi_stream5_positions()*16;unsigned cycle=wifi_stream5.posts[1]%wifi_stream5_positions()?(unsigned)wifi_stream5.cycle[1]:l->cycle;context_write32(wifi_stream5.d->output_context,9,0,1);context_write32(wifi_stream5.d->output_context,9,2,q|cycle);context_write32(wifi_stream5.d->output_context,9,3,q>>32);struct xhci_trb e={.parameter_low=l->trb,.parameter_high=l->trb>>32,.status=(13u<<24)|(4096-bytes),.control=(32u<<10)|(9u<<16)|((uint32_t)wifi_stream5.slot<<24)};if(ap.provider_loss)wifi_stream5.d->removed=true;stream_enqueue(&e,0);return;}
 }
 if(xhci.command_pending && wifi_fence5_native.round)stream_test_progress();
}
static bool stack_guard_current(void *c){struct mt76_net5 *p=c;return p==&wifi_stack5_net && p->state==MT76_NET5_UP && wifi_stack5_owned(&wifi_stream5,p->epoch);}
static bool stack_guard_retry(void *c){struct mt76_net5 *p=c;return stack_guard_current(c) && !p->count && !p->pending && p->submitted==p->completed && !wifi_stack5.tx_token && !wifi_stream5.pending[0];}
static bool stack_poll_until_idle(struct mt76_net5 *p,unsigned limit){for(unsigned i=0;i<limit;i++){test_time+=1000;net_device_poll(32,false);if(p->state!=MT76_NET5_UP)return false;if(!p->count && !p->pending && !wifi_stack5.tx_token && !ap.count && !wifi_stream5.cached_present && !wifi_stream5.ready_rx && !wifi_stack5.boundary && !wifi_fence5_native.round)return true;}return false;}
static bool stack_exercise(void *context,struct mt76_net5 *p){
 assert(context==&ap && p==&wifi_stack5_net && wifi_stream5.exchange.handshake.install_handoffs==1);
 assert(net_init_bounded_probe());assert(!strcmp(net_device_name(),"mt76-ccmp"));
 size_t span=7;bool present=true;uint64_t pn=wifi_stream5.data_pn;
 assert(!wifi_stack5_ready(&wifi_stream5,p->epoch+1));
 assert(!wifi_stack5_receive(&wifi_stream5,p->epoch+1,p->rx,sizeof p->rx,&span,&present) && !span && !present);
 assert(!wifi_stack5_receive(&wifi_stream5,p->epoch,p->rx,sizeof p->rx-1,&span,&present));
 assert(wifi_stream5.data_pn==pn);
 if(ap.case_id==7){test_time=wifi_stack5.last-100;assert(!mt76_net5_service(p));return false;}
 if(ap.case_id==8){test_time_step=0;wifi_stack5.services=WIFI_STACK5_POLLS-1;assert(mt76_net5_service(p));assert(!mt76_net5_service(p) && wifi_stream5.failed);return false;}
 if(ap.case_id==6){uint8_t a[42]={0};memset(a,255,6);memcpy(a+6,hs_spa,6);a[12]=8;a[13]=6;ap_p16(a+14,1);ap_p16(a+16,0x800);a[18]=6;a[19]=4;ap_p16(a+20,1);memcpy(a+22,hs_spa,6);ap_p32(a+28,0x0a00020f);ap_p32(a+38,ap_ip);assert(net_device_send(a,sizeof a));assert(mt76_net5_service(p) && p->pending && wifi_stream5.pending[0]);return true;}
 const struct net_dhcp_retry_guard guard={p,stack_guard_current,stack_guard_retry};
 if(ap.case_id==4){ap.drop_tx=true;assert(net_dhcp_request_discover_retry(&guard)<0);assert(p->pending && wifi_stream5.pending[0] && wifi_stream5.data_pn==1);return false;}
 if(ap.case_id==5 || ap.case_id==9){ap.wrong_event=ap.case_id==5;assert(net_dhcp_request_discover_retry(&guard)<0);assert(wifi_stream5.failed && p->pending && wifi_stream5.data_pn==1);return false;}
 if(net_dhcp_request_discover_retry(&guard)<0)return false;
 struct srv_net_status_info status;assert(!net_status_info(&status) && status.dhcp_configured && status.local_ip==0x0a00020f && status.router_ip==ap_ip);
 uint32_t resolved=0;if(net_dns_resolve("example.com",&resolved)<0)return false;assert(resolved==ap_ip && ap.dns==1);
 uint64_t elapsed=0;if(net_ping(ap_ip,17,100,&elapsed)<0)return false;
 int64_t udp=net_udp_open();assert(udp>0);uint8_t payload[256],out[256];
 for(unsigned i=0;i<52;i++){
  for(unsigned j=0;j<sizeof payload;j++)payload[j]=(uint8_t)(i+73*j);
  assert(net_udp_sendto_mode((uint64_t)udp,ap_ip,9000,payload,sizeof payload,true)==sizeof payload);
  if(!stack_poll_until_idle(p,2000)){assert(ap.quiet || ap.bad_mic || paired_fault);return false;}
  uint32_t ip=0;uint16_t port=0;int64_t n=net_udp_recvfrom((uint64_t)udp,out,sizeof out,&ip,&port,true);if(n<0)return false;
  assert(n==sizeof payload && ip==ap_ip && port==9000 && !memcmp(out,payload,sizeof out));
 }
 assert(!net_close((uint64_t)udp));
 int64_t tcp=net_connect(ap_ip,80,true);assert(tcp>0);if(!stack_poll_until_idle(p,2000))return false;
 assert(net_respond((uint64_t)tcp,stack_request,sizeof stack_request-1,true)==sizeof stack_request-1);if(!stack_poll_until_idle(p,2000))return false;
 uint8_t bytes[4096];int64_t n=net_read((uint64_t)tcp,(char *)bytes,sizeof bytes,true);assert(n==sizeof stack_header-1+3072 && !memcmp(bytes,stack_header,sizeof stack_header-1));for(unsigned i=0;i<3072;i++)assert(bytes[sizeof stack_header-1+i]==(uint8_t)('A'+i%26));
 if(!stack_poll_until_idle(p,2000))return false;
 assert(!net_close((uint64_t)tcp));if(!stack_poll_until_idle(p,2000))return false;assert(ap.closed);
 assert(wifi_stream5.wraps[0]>=1 && wifi_stream5.wraps[1]>=1 && p->received && p->submitted==p->completed && wifi_stream5.dma.borrowed==wifi_stream5.dma.released);
 if(!wifi_stream5.paired)assert(wifi_stream5.wraps[0]==1);
 return true;
}
static void stack_case(unsigned which){
 stream_setup();memset(&wifi_stack5,0,sizeof wifi_stack5);memset(&wifi_stack5_net,0,sizeof wifi_stack5_net);memset(&ap,0,sizeof ap);ap.case_id=which;ap.quiet=which==2;ap.bad_mic=which==3;bool good=xhci_wifi_capture_stack5(stack_exercise,&ap);
 if(which<2){assert(good && wifi_stream5.complete && wifi_stream5.retired && wifi_stack5.retired && wifi_stack5.detached && !wifi_stack5_net.io.context);assert(ap.dhcp==(which==1?3u:2u) && ap.udp==52 && ap.icmp==1 && ap.dns==1);}
 else{assert(!good && !wifi_stream5.complete);if(which==2 || which>=4)assert(wifi_stream5.failed && !wifi_stream5.retired && !wifi_stack5.detached && wifi_stack5_net.io.context);}
 assert(wifi_stream5.exchange.keys_erased && !wifi_stream5.exchange.handshake.keys_may_live);reset_test();
}
static void probe_setup(unsigned which){stream_setup();memset(&wifi_stack5,0,sizeof wifi_stack5);memset(&wifi_stack5_net,0,sizeof wifi_stack5_net);memset(&wifi_stack5_probe_result,0,sizeof wifi_stack5_probe_result);memset(&ap,0,sizeof ap);ap.case_id=which;}
static bool resident_exercise(void *context,struct mt76_net5 *p){
 assert(context==&ap && p==&wifi_stack5_net);
 struct net_bounded_probe scope={0};
 const struct net_bounded_probe_io io={&wifi_stream5,wifi_stack5_probe_current,wifi_stack5_probe_retry};
 uint64_t deadline=wifi_stack5.start+WIFI_STACK5_TOTAL_US;
 assert(net_bounded_probe_init_connection(&scope,&io,&p->ops,p->epoch,deadline));
 assert(!net_bounded_connection_start_worker(&scope,NULL) && !resident_thread);
 assert(net_dhcp_request_bounded(&scope)>0);
 assert(net_bounded_connection_start_worker(&scope,NULL) && scope.closed && resident_thread);
 assert(!net_bounded_connection_start_worker(&scope,NULL));
 int64_t udp=net_udp_open();
 assert(udp>0 && !net_bounded_connection_stop_worker(&scope));
 uint8_t payload[256],reply[sizeof payload];
 for(unsigned i=0;i<22;i++){
  memset(payload,(int)i,sizeof payload);
  int64_t sent=net_udp_sendto_mode((uint64_t)udp,ap_ip,9000,payload,sizeof payload,true);
  if(i==0 && sent==SRV_ERR_AGAIN){
   /* The first normal socket can queue ARP. Only the resident worker polls
    * the native provider while the client yields and retries. */
   for(unsigned j=0;j<8;j++)resident_turn();
   sent=net_udp_sendto_mode((uint64_t)udp,ap_ip,9000,payload,sizeof payload,true);
  }
  assert(sent==sizeof payload);
  unsigned expected=ap.udp+1;
  for(unsigned j=0;j<20 && (ap.udp!=expected || p->pending || p->count || ap.count);j++)resident_turn();
  resident_turn();
  uint32_t remote=0;
  uint16_t port=0;
  assert(net_udp_recvfrom((uint64_t)udp,reply,sizeof reply,&remote,&port,true)==sizeof reply);
  assert(!memcmp(payload,reply,sizeof reply) && remote==ap_ip && port==9000);
  if(i==10){
   /* No client or HTTP supervisor drives USB during this quiet interval. */
   uint64_t services=wifi_stack5.services;
   for(unsigned j=0;j<250;j++)resident_turn();
   assert(wifi_stack5.services>services && !wifi_stream5.failed);
  }
 }
 assert(!net_close((uint64_t)udp) && !p->pending && !p->count);
 assert(net_bounded_connection_stop_worker(&scope) && scope.disconnected);
 assert(!net_bounded_connection_stop_worker(&scope));
 uint64_t services=wifi_stack5.services;
 resident_turn();
 assert(resident_parked && wifi_stack5.services==services);
 struct srv_net_status_info status;
 assert(!net_status_info(&status) && !status.dhcp_configured && !status.local_ip);
 return true;
}
static void paired_case(unsigned fault){
 assert(fault<=5);
 probe_setup(0);
 if(fault==5){
  ap.quiet=true;
  assert(xhci_wifi_capture_stack5_paired(resident_exercise,&ap));
  assert(resident_parked && wifi_stream5.retired && wifi_stack5.retired && wifi_stack5.detached);
  assert(wifi_stream5.wraps[0] && wifi_stream5.wraps[1] && ap.udp==22);
  puts("xhci paired Wi-Fi: PASS resident production worker after DHCP, traffic across idle, IP withdrawal, parked worker and native retirement");
  return;
 }
 paired_fault=fault;
 ap.quiet=true;
 assert(xhci_wifi_capture_stack5_paired(stack_exercise,&ap)==!fault);
 assert(!wifi_fence5_native.bound && !wifi_stream5.dma.wraps);
 if(fault){
  const struct xhci_trb *event=&wifi_stream5.fault_event;
  assert(wifi_stream5.failed && wifi_stream5.active && !wifi_stream5.retired &&
         !wifi_stack5.detached && wifi_stream5.fault_event_valid && (event->control&4));
  if(fault==1){
   assert((event->parameter_low|((uint64_t)event->parameter_high<<32))==paired_first_tx_cookie);
   assert(wifi_stream5.wraps[0]==1 && wifi_stream5.pending[0] && wifi_stream5.completions[0]==15);
  }else assert(wifi_stream5.pending[1] && !wifi_stream5.ready_rx);
 }else {
  assert(wifi_stream5.wraps[0]>=4 && wifi_stream5.wraps[1]>=3 && paired_tx_with_rx_pending);
  assert(wifi_stream5.commands==6 && wifi_stream5.stop_events[0]==1 && wifi_stream5.stop_events[1]==1);
  assert(ap.dhcp==2 && ap.dns==1 && ap.udp==52 && ap.closed && wifi_stream5.exchange.keys_erased);
  assert(wifi_stream5.retired && wifi_stack5.detached && wifi_stack5.retired);
 }
 printf("xhci paired Wi-Fi: PASS case%u TX wraps=%u RX wraps=%u TX reuse with pending RX=%u; modeled controller, physical acceptance=0\n",
        fault,wifi_stream5.wraps[0],wifi_stream5.wraps[1],paired_tx_with_rx_pending);
}
static void desktop_storage_turn(struct xhci_device *disk){
 assert(xhci.storage_sync_owner==disk && disk->bulk_pending && xhci.sync_users==1);
 assert(resident_eligible && resident_eligible(NULL) && wifi_stream5_storage_shared());
 uint64_t page=disk->bulk_buffer_phys;
 disk->bulk_buffer_phys=wifi_stream5.pages[0][0];
 assert(!wifi_stream5_storage_shared() && !wifi_stream5_owned(&wifi_stream5,false) && !resident_eligible(NULL));
 disk->bulk_buffer_phys=page;
 xhci.command_pending=true;
 assert(!resident_eligible(NULL));
 xhci.command_pending=false;
 uint64_t completed=wifi_stack5_net.completed;
 for(unsigned i=0;i<5;i++)resident_turn();
 assert(wifi_stack5_net.completed>completed && !wifi_stream5.failed);
 uint64_t ptr=disk->bulk_trb;
 struct xhci_trb done={.parameter_low=ptr,.parameter_high=ptr>>32,.status=1u<<24,
  .control=32u<<10|((uint32_t)disk->bulk_dci<<16)|((uint32_t)disk->slot_id<<24)};
 stream_enqueue(&done,0);
 test_storage_wait_hook=NULL;
}
static bool desktop_model_removed;
static unsigned desktop_data_windows;
static uint64_t desktop_first_generation;
static uint32_t desktop_dhcp_ids[2];
static void desktop_assert_wifi_binding(struct xhci_device *device,bool active){
 struct srv_device_info info;
 uint64_t index=(uint64_t)(device-xhci.devices);
 assert(xhci_device_snapshot(index,&info)==(int64_t)index+1);
 assert(info.device==device->slot_id && info.vendor_id==0x7392 && info.product_id==0xa711);
 assert(((info.flags&SRV_DEVICE_WIFI)!=0)==active && !(info.flags&SRV_DEVICE_NETWORK));
}

static bool desktop_begin(void *context){
 assert(context==&ap && !wifi_stream5.attempted);
 desktop_assert_wifi_binding(wifi_cal5.d,true);
 struct srv_wifi_snapshot s;
 assert(wifi_service_snapshot(0,&s)==SRV_WIFI_OK && s.owner && s.generation && s.count==1);
 assert(s.flags==(SRV_WIFI_READY|SRV_WIFI_CONTROL) && s.row[0].channel==161);
 desktop_first_generation=s.generation;
 struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,s.owner,s.generation,0,0};
 assert(wifi_service_request(SRV_WIFI_CONNECT,&req)==SRV_WIFI_OK);
 assert(wifi_service_request(SRV_WIFI_CONNECT,&req)==SRV_WIFI_BUSY);
 return true;
}
static void desktop_socket_dns(uint64_t udp){
 const uint8_t query[]={0x73,0x72,1,0,0,1,0,0,0,0,0,0,
     7,'e','x','a','m','p','l','e',3,'c','o','m',0,0,1,0,1};
 struct srv_net_status_info status;
 assert(net_status_info(&status)==0 && status.dns_ip==ap_ip);
 assert(net_udp_sendto_mode(udp,status.dns_ip,53,query,sizeof query,true)==sizeof query);
 for(unsigned i=0;i<12;i++)resident_turn();
 uint8_t reply[512];
 uint32_t source,resolved=0;
 uint16_t port;
 int64_t bytes=net_udp_recvfrom(udp,reply,sizeof reply,&source,&port,true);
 assert(bytes>0 && source==status.dns_ip && port==53 &&
        srv_dns_parse_a(reply,(size_t)bytes,0x7372,"example.com",&resolved)==1 && resolved==ap_ip);
}

static bool desktop_running(void *context){
 assert(context==&ap);
 if(wifi_desktop5.reconnect && wifi_desktop5.connections==1 && !wifi_desktop5.connected &&
    !wifi_desktop5.connect.serial){
  struct srv_wifi_snapshot view;
  struct srv_net_status_info status;
  assert(wifi_service_snapshot(wifi_desktop5.owner,&view)==0 && (view.flags&SRV_WIFI_DISCONNECTED));
  assert(view.generation==desktop_first_generation+1);
  assert(!net_status_info(&status) && !status.dhcp_configured && !status.local_ip);
  assert((status.link_flags&SRV_NET_LINK_CLIENT_ONLY) && !status.listener_count);
  resident_turn();
  assert(resident_parked && !resident_eligible(NULL));
  struct srv_wifi_select request={SRV_WIFI_VERSION,sizeof request,view.owner,desktop_first_generation,0,0};
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_STALE);
  request.generation=view.generation;
  assert(wifi_service_request(SRV_WIFI_CONNECT,&request)==SRV_WIFI_OK);
 }
 if(!wifi_desktop5.connected || ap.closed)return true;
 assert(wifi_stream5.resident && wifi_stream5.exchange.session_active && !wifi_desktop5.gate);
 desktop_assert_wifi_binding(wifi_stream5.d,true);
 struct srv_wifi_snapshot s;
 assert(wifi_service_snapshot(wifi_desktop5.owner,&s)==0 && (s.flags&SRV_WIFI_CONNECTED));
 if(desktop_model_removed){wifi_stream5.d->removed=true;return true;}
 int64_t udp=net_udp_open();assert(udp>0);
 uint8_t payload[256]={0x79},reply[256];
 int64_t result=net_udp_sendto_mode((uint64_t)udp,ap_ip,9000,payload,sizeof payload,true);
 if(result==SRV_ERR_AGAIN){for(unsigned i=0;i<8;i++)resident_turn();result=net_udp_sendto_mode((uint64_t)udp,ap_ip,9000,payload,sizeof payload,true);}
 assert(result==sizeof payload);
 struct xhci_device *disk=&xhci.devices[1];
 if(!disk->present){
  *disk=(struct xhci_device){.present=true,.slot_id=2};
  void *ring,*bounce;
  assert(alloc_frame_zero(&disk->bulk_ep[1].ring_phys,&ring) && alloc_frame_zero(&disk->bulk_buffer_phys,&bounce));
  disk->bulk_ep[1].ring=ring;disk->bulk_ep[1].dci=3;disk->bulk_ep[1].cycle=true;
  disk->bulk_buffer=bounce;
 }
 memset(disk->bulk_buffer,0x5a,4096);
 uint8_t data[512];uint32_t actual=0;
 test_io_active=true;test_storage_wait_hook=desktop_storage_turn;
 assert(storage_bulk_transfer(disk,true,data,sizeof data,&actual) && actual==sizeof data);
 test_io_active=false;
 assert(!test_storage_wait_hook && !xhci.storage_sync_owner && data[0]==0x5a && data[511]==0x5a);
 uint32_t remote;
 uint16_t port;
 assert(net_udp_recvfrom((uint64_t)udp,reply,sizeof reply,&remote,&port,true)==sizeof reply);
 assert(!memcmp(reply,payload,sizeof reply));
 uint64_t before=test_time;test_time+=20000000;
 for(unsigned i=0;i<180;i++){
  payload[0]=(uint8_t)i;
  assert(net_udp_sendto_mode((uint64_t)udp,ap_ip,9000,payload,sizeof payload,true)==sizeof payload);
  for(unsigned j=0;j<5;j++)resident_turn();
  assert(net_udp_recvfrom((uint64_t)udp,reply,sizeof reply,&remote,&port,true)==sizeof reply);
  assert(!memcmp(reply,payload,sizeof reply) && remote==ap_ip && port==9000);
 }
 assert(test_time-before>15000000 && wifi_stream5.posts[0]>80 && wifi_stream5.record_count==WIFI_STREAM5_RX+WIFI_STREAM5_TX);
 if(desktop_hub_resolver)desktop_socket_dns((uint64_t)udp);
 assert(!net_close((uint64_t)udp));
 if(wifi_desktop5.reconnect || desktop_hub_resolver){
  if(wifi_desktop5.reconnect){
   struct srv_net_status_info connected;
   assert(!net_status_info(&connected) && connected.dhcp_configured &&
          (connected.link_flags&SRV_NET_LINK_CLIENT_ONLY) && !connected.listener_count);
  }
  assert(ap.dhcp==(ap.case_id==76?3u:2u) && ap.dhcp_xid && desktop_data_windows<2);
  desktop_dhcp_ids[desktop_data_windows]=ap.dhcp_xid;
  uint32_t resolved=0;
  desktop_wait_service=true;
  assert(!net_dns_resolve("example.com",&resolved) && resolved==ap_ip && ap.dns==(desktop_hub_resolver?3u:wifi_home_pmk?2u:1u));
  desktop_wait_service=false;
  int64_t tcp=net_connect(resolved,80,true);
  assert(tcp>0);
  for(unsigned i=0;i<12;i++)resident_turn();
  assert(net_respond((uint64_t)tcp,stack_request,sizeof stack_request-1,true)==sizeof stack_request-1);
  for(unsigned i=0;i<24;i++)resident_turn();
  char bytes[4096];
  int64_t n=net_read((uint64_t)tcp,bytes,sizeof bytes,true);
  assert(n==sizeof stack_header-1+3072 && !memcmp(bytes,stack_header,sizeof stack_header-1));
  for(unsigned i=0;i<3072;i++)assert(bytes[sizeof stack_header-1+i]==(char)('A'+i%26));
  assert(net_read((uint64_t)tcp,bytes,sizeof bytes,true)==0);
  assert(!net_close((uint64_t)tcp));
  for(unsigned i=0;i<12;i++)resident_turn();
  assert(ap.closed);
  desktop_data_windows++;
 }
 struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,s.owner,s.generation,SRV_WIFI_NONE,0};
 assert(wifi_service_request(SRV_WIFI_DISCONNECT,&req)==SRV_WIFI_OK);
 ap.closed=true;
 return true;
}
static void desktop_home_dhcp_failure(unsigned which){
 probe_setup(0);test_io_gate_allowed=desktop_timer_running=desktop_replug_wait_service=true;
 unsigned slot=which==142;
 bool parent_failed=which==242;
 if(slot)reconnect_case_id=which;
 else connection_dhcp_fault=parent_failed?42:which;
 sim.parent_after_fail=parent_failed;
 memset(sim.credential,0,sizeof sim.credential);
 assert(!xhci_wifi_home_run(&ap,desktop_begin,desktop_running,NULL,NULL,hs_pmk));
 const struct net_bounded_probe *p=&wifi_desktop5.scopes[slot];
 const struct mt76_wpa5 *e=&wifi_stream5.exchange;
 if(which==58){
  assert(ap.held_ticket && !p->disconnected && !wifi_stream5.retired);
  assert(!xhci_wifi_desktop5_return_safe() && test_io_active && !wifi_home_pmk);
  puts("Home DHCP: PASS unconfirmed USB transmission holds controller");
  return;
 }
 assert(e->keys_activated && e->keys_erased && e->leave_sent && !e->unsafe && !e->complete);
 assert(p->failed && p->protocol_failed && p->closed && p->disconnected);
 assert(p->dhcp_observation.end_reason==(which==77?NET_DHCP_NAK:NET_DHCP_TIME_LIMIT));
 assert(p->dhcp_observation.request_retries==(which==56 || which==77?0u:1u));
 assert(wifi_desktop5.connections==slot && wifi_desktop5.disconnects==slot && desktop_data_windows==slot);
 assert(!wifi_home_pmk && !wifi_desktop5.connected && !wifi_desktop5.data_verified[slot]);
 assert(wifi_stream5.connection_closed && wifi_stream5.retired && wifi_stack5.detached);
 assert(xhci_wifi_desktop5_return_safe()==!parent_failed && test_io_active==parent_failed);
 if(!parent_failed)assert(wifi_stack5_net.state==MT76_NET5_RETIRED);
 struct srv_wifi_snapshot view;
 assert(!wifi_service_snapshot(wifi_desktop5.owner,&view) && (view.flags&SRV_WIFI_FAILED));
 printf("Home DHCP: PASS case=%u attempt=%u reason=%llu retries=%llu DMA retired, USB held=%u\n",
  which,slot+1,(unsigned long long)p->dhcp_observation.end_reason,
  (unsigned long long)p->dhcp_observation.request_retries,parent_failed);
}
static void desktop_home_reject(unsigned which){
 probe_setup(0);test_io_gate_allowed=desktop_timer_running=true;
 bool second=which==25, parent_failed=which==26;
 if(second)reconnect_case_id=25; /* Drop M3 only on connection two. */
 else connection_dhcp_fault=parent_failed?21:which;
 sim.parent_after_fail=parent_failed;
 desktop_replug_wait_service=true;
 memset(sim.credential,0,sizeof sim.credential);
 assert(!xhci_wifi_home_run(&ap,desktop_begin,desktop_running,NULL,NULL,hs_pmk));
 const struct mt76_wpa5 *e=&wifi_stream5.exchange;
 assert(e->attempted && e->auth_sent && !e->complete && e->keys_erased && !e->unsafe);
 assert(e->m2_sent==(which>=66 || second) && !e->keys_installed && !e->keys_activated && !e->leave_sent);
 assert(!wifi_home_pmk && wifi_desktop5.connections==(unsigned)second &&
        wifi_desktop5.disconnects==(unsigned)second && desktop_data_windows==(unsigned)second);
 if(second)assert(wifi_stack5_net.state==MT76_NET5_RETIRED && wifi_stream5_slots[0].connection_closed);
 else assert(!wifi_stack5_net.identity);
 assert(!wifi_stream5.data_sends && !wifi_stack5.running && !ap.dhcp);
 assert(wifi_desktop5.handshake_rejected && wifi_stream5.retired && wifi_stream5.events_empty);
 assert(xhci_wifi_desktop5_return_safe()==!parent_failed && test_io_active==parent_failed);
 assert(!wifi_stream5.connection_closed && !wifi_stream5.complete && !wifi_desktop5.connected);
 struct srv_wifi_snapshot view;
 assert(!wifi_service_snapshot(wifi_desktop5.owner,&view) && (view.flags&SRV_WIFI_FAILED));
 if(parent_failed)xhci_wifi_desktop5_print_hold();
 printf("Home rejection %u PASS connection=%u failed, DMA retired, USB held=%u\n",
        which,(unsigned)second+1,parent_failed);
}
static bool desktop_probe_row(void *context){
 struct srv_wifi_snapshot s;
 assert(context==&ap && !wifi_stream5.attempted && !wifi_home_pmk);
 desktop_assert_wifi_binding(wifi_cal5.d,true);
 assert(wifi_service_snapshot(0,&s)==SRV_WIFI_OK && s.owner && s.generation && s.adapter_count==1);
 assert(s.flags==(SRV_WIFI_READY|SRV_WIFI_CONTROL) && s.count==1 && s.row[0].channel==161 &&
        (s.row[0].flags&SRV_WIFI_ROW_SELECTABLE));
 return true;
}
static bool desktop_probe_close(void *context){assert(context==&ap);return false;}
static void desktop_probe_case(void){
 probe_setup(0);test_io_gate_allowed=desktop_timer_running=true;
 memset(sim.credential,0,sizeof sim.credential);
 assert(!xhci_wifi_capture_desktop_reconnect5(&ap,desktop_probe_row,desktop_probe_close));
 assert(wifi_desktop5.started && !wifi_desktop5.connections && !wifi_desktop5.connect.serial);
 assert(!wifi_stream5.attempted && !wifi_stack5_net.identity && !ap.dhcp && !wifi_home_pmk);
 assert(xhci_wifi_desktop5_return_safe() && !test_io_active);
 desktop_assert_wifi_binding(wifi_cal5.d,false);
 puts("Air Edimax probe PASS selectable provider and safe USB return without Connect");
}
static void desktop_reconnect_case(bool home){
 probe_setup(0);test_io_gate_allowed=desktop_timer_running=true;
 if(home){
  desktop_replug_wait_service=true;
  assert(!xhci_wifi_home_run(&ap,desktop_begin,desktop_running,NULL,NULL,NULL));
  wifi_home_pmk=hs_pmk;
  assert(!wifi_stream5_credentials());
  wifi_home_pmk=NULL;
  memset(sim.credential,0,sizeof sim.credential);
  assert(xhci_wifi_home_run(&ap,desktop_begin,desktop_running,NULL,NULL,hs_pmk));
  assert(!wifi_home_pmk && wifi_desktop5.data_verified[0] && wifi_desktop5.data_verified[1]);
  for(unsigned i=0;i<2;i++)for(unsigned j=0;j<32;j++)assert(!wifi_stream5_slots[i].pmk[j]);
 }else assert(xhci_wifi_capture_desktop_reconnect5(&ap,desktop_begin,desktop_running));
 assert(wifi_desktop5.connections==2 && wifi_desktop5.disconnects==2 && desktop_data_windows==2);
 assert(desktop_dhcp_ids[0]!=desktop_dhcp_ids[1]);
 assert(wifi_desktop5.scopes[0].disconnected && wifi_desktop5.scopes[1].disconnected);
 assert(wifi_desktop5.epochs[0]<wifi_desktop5.epochs[1] && wifi_desktop5.tokens[0]<wifi_desktop5.tokens[1]);
 assert(reconnect_hook_count==2 && reconnect_old_epoch==wifi_desktop5.epochs[0] && reconnect_old_token==wifi_desktop5.tokens[0]);
 const struct wifi_stream5_state *old=&wifi_stream5_slots[0];
 for(unsigned i=0;i<10;i++){
  const void *p=i<2?(const void *)old->ring[i]:(const void *)old->buffer[(i-2)/4][(i-2)%4];
  assert(!memcmp(p,reconnect_old_physical[i],4096));
 }
 struct srv_wifi_snapshot view;
 assert(wifi_service_snapshot(wifi_desktop5.owner,&view)==0 && (view.flags&SRV_WIFI_CLOSED));
 assert(wifi_stack5.retired && !test_io_active && xhci_wifi_desktop5_return_safe());
 puts("xhci desktop Wi-Fi: PASS same-boot fresh WPA and DHCP twice, DNS and exact HTTP body twice, shared storage and two separate retirements");
}

static bool desktop_reattach_running(void *context){
 if(!wifi_desktop5.return_safe)return desktop_running(context);
 struct xhci_device *old=&xhci.devices[0];
 if(!native_boundary_mmio_hook){
  resident_turn();
  assert(wifi_stack5.retired && wifi_stream5.retired && resident_parked && !resident_eligible(NULL));
  assert(xhci.devices[1].present && !xhci.devices[1].bulk_failed);
  native_boundary_mmio_hook=root_reattach_model;
  port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
  port_model.state|=XHCI_PORTSC_CSC;
 }else if(old->slot_disabled && !(port_model.state&XHCI_PORTSC_CCS))
  port_model.state|=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
 return true;
}

static void desktop_reattach_setup(void){
 probe_setup(0);test_io_gate_allowed=true;
 struct xhci_device *old=&xhci.devices[0];
 static uint64_t dcbaa[256];xhci.dcbaa=dcbaa;xhci.max_slots=8;xhci.port_count=2;
 dcbaa[1]=old->output_context_phys;
 void *ring;
 assert(alloc_frame_zero(&old->ep0_ring_phys,&ring));old->ep0_ring=ring;
 old->port_id=1;old->speed=3;old->addressed=true;
 old->wifi_identity=(struct mt76_identity){0x76100002,0x76502000};
 port_model.active=port_model.connected=true;
 port_model.change_during_first_reset=true;
 port_model.state=(3u<<10)|XHCI_PORTSC_PP|XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
 wifi_probe_enabled=wifi_firmware_enabled=true;
}
static void desktop_reattach_case(void){
 desktop_reattach_setup();
 struct xhci_device *old=&xhci.devices[0];
 assert(xhci_wifi_capture_desktop_reattach5(&ap,desktop_begin,desktop_reattach_running));
 assert(old->removed && old->slot_disabled && old->wifi_replaced && wifi_stack5.retired && resident_parked);
 struct xhci_device *fresh=device_by_slot(1),*disk=&xhci.devices[1];
 assert(fresh==&xhci.devices[2] && fresh->firmware.configured && !fresh->firmware.attempted);
 assert(port_model.resets==2 && root_reattach_commands==4 && root_reattach_controls==7 && !test_io_active && !freed);
 struct srv_wifi_snapshot wifi;
 assert(wifi_service_snapshot(wifi_desktop5.owner,&wifi)==SRV_WIFI_STALE);
 struct srv_device_info info;
 assert(xhci_device_snapshot(0,&info)==2 && info.device==disk->slot_id);
 assert(xhci_device_snapshot(2,&info)==3 && info.device==fresh->slot_id);
 uint8_t data[512];uint32_t actual=0;
 test_io_active=true;complete_device=disk;complete_at=test_time+1;
 assert(storage_bulk_transfer(disk,true,data,sizeof data,&actual) && actual==sizeof data);
 test_io_active=false;
 assert(!xhci.storage_sync_owner && !disk->bulk_failed && data[0]==0x5a && data[511]==0x5a);
 puts("xhci desktop Wi-Fi: PASS clean native disconnect, old provider invalidation, fresh USB reattachment, and workspace bulk transfer after replug");
}

static const uint8_t desktop_test_firmware[]={0xfe};
static unsigned desktop_reload_count,desktop_checkpoint_count,desktop_runway_commands;
static uint64_t desktop_old_owner;
static bool desktop_replug_began,desktop_replug_queued;

static bool stack_test_reload_firmware(struct xhci_device *replacement,const uint8_t *image,uint64_t size){
 struct xhci_device *old=&xhci.devices[0];
 assert(wifi_desktop5.replug && wifi_radio5_bank==1 && wifi_desktop5.gate);
 assert(desktop_checkpoint_count==(wifi_desktop5.idle_loss?0u:1u) && desktop_reload_count++==0);
 assert(old->slot_disabled && replacement==&xhci.devices[2] && device_by_slot(1)==replacement);
 assert(replacement->firmware.configured && !replacement->firmware.attempted);
 assert(image==desktop_test_firmware && size==sizeof desktop_test_firmware);
 struct srv_wifi_snapshot view;
 assert(wifi_service_snapshot(desktop_old_owner,&view)==SRV_WIFI_STALE);
 assert(!wifi_cal5.d && !wifi_join5.attempted && !wifi_peer5.binding.generation);
 replacement->firmware.attempted=replacement->firmware.ready=true;
 return true;
}

static bool desktop_replug_checkpoint(void){
 assert(desktop_replug_began && desktop_checkpoint_count++==0);
 assert(xhci.devices[0].slot_disabled && xhci.devices[2].firmware.configured);
 assert(!wifi_desktop5.gate && !test_io_active && !wifi_stack5_net.attached);
 assert(wifi_desktop5.scopes[0].disconnected && wifi_desktop5.data_verified[0]);
 desktop_assert_wifi_binding(&xhci.devices[2],false);
 return true;
}

static bool desktop_replug_complete_parent(bool (*after)(void),bool primary){
 assert(primary && !wifi_radio5_bank);
 bool okay=after();
 /* Model the production parent's inverse RF/USB cleanup. */
 wifi_join5.active=false;
 return okay;
}

static void desktop_replug_command_model(uint64_t offset,uint32_t value){
 if(offset!=xhci.db_base || value)return;
 unsigned index=(unsigned)(xhci.command_enqueue+62)%63;
 assert(index==61+desktop_runway_commands++ && wifi_desktop5.gate && test_io_active);
 assert((xhci.command_ring[index].control>>10)==XHCI_TRB_TYPE_NOOP);
 uint64_t pointer=xhci.command_ring_phys+16*index;
 struct xhci_trb done={.parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,
  .status=1u<<24,.control=XHCI_TRB_TYPE_COMMAND_COMPLETION<<10};
 stream_enqueue(&done,0);
}

static bool desktop_replug_parent(void){
 struct xhci_device *fresh=&xhci.devices[2];
 assert(desktop_reload_count==1 && fresh->firmware.ready && wifi_desktop5.gate &&
        wifi_prime5.enabled && wifi_cal5.cleanup_enabled && wifi_survey5.enabled && wifi_join5.radio_enabled);
 native_boundary_mmio_hook=desktop_replug_command_model;
 xhci.command_enqueue=61;
 /* The replacement is a powered-up adapter. Its MAC registers cannot
  * retain the disconnected chip's enabled TX/RX state. */
 if(wifi_desktop5.recovering && !wifi_desktop5.idle_loss){
  assert(sim.mac==12);
  sim.mac=0;sim.filter=0x17f97;sim.txop=0x583f;
 }
 stream_fixture_parent(fresh);
 /* The modeled calibration parent is stopped and its inverse RX pages
  * remain frozen, as required by the real pre-stream ownership checks. */
 wifi_cal5.stopped=wifi_cal5.cleanup_frozen=true;
 for(unsigned i=0;i<8;i++){
  void *page;
  assert(alloc_frame_zero(&wifi_cal5.cleanup_physical[i],&page));
  wifi_cal5.cleanup_buffer[i]=page;
  wifi_cal5.cleanup_pin[i]=(uintptr_t)page;
 }
 assert(wifi_cal5_cleanup_held());
 assert(wifi_join5.peer.generation==wifi_radio5_generation() && wifi_cal5.d==fresh);
 bool okay=wifi_join5_after();
 wifi_join5.active=false;
 return okay;
}

static bool desktop_replug_begin(void *context){
 assert(!desktop_replug_began);
 desktop_replug_began=true;
 desktop_old_owner=wifi_desktop5.owner;
 return desktop_begin(context);
}

static bool desktop_replug_running(void *context){
 if(!wifi_radio5_bank && !wifi_desktop5.return_safe){
  if(wifi_desktop5.connected && !ap.closed){
   assert(ap.dhcp==2 && ap.icmp==1 && ap.dns==1 && wifi_desktop5.data_verified[0]);
   desktop_dhcp_ids[0]=ap.dhcp_xid;
  }
  return desktop_running(context);
 }
 if(!wifi_radio5_bank){
  if(!native_boundary_mmio_hook){
   resident_turn();
   assert(wifi_stack5.detached && !wifi_stack5.retired && resident_parked);
   assert(xhci.devices[1].present && !xhci.devices[1].bulk_failed);
   native_boundary_mmio_hook=root_reattach_model;
   port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
   port_model.state|=XHCI_PORTSC_CSC;
   stream_test_before_connection=desktop_replug_parent;
  }else if(xhci.devices[0].slot_disabled && !(port_model.state&XHCI_PORTSC_CCS))
   port_model.state|=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
  return true;
 }
 if(!desktop_replug_queued){
  struct srv_wifi_snapshot view;
  assert(wifi_service_snapshot(desktop_old_owner,&view)==SRV_WIFI_STALE);
  assert(wifi_service_snapshot(0,&view)==SRV_WIFI_OK && view.owner!=desktop_old_owner);
  assert(view.generation==2 && view.count==1 && view.row[0].channel==161 && !wifi_desktop5.gate);
  desktop_assert_wifi_binding(&xhci.devices[2],true);
  struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,view.owner,view.generation,0,0};
  assert(wifi_service_request(SRV_WIFI_CONNECT,&req)==SRV_WIFI_OK);
  desktop_replug_queued=true;
 }
 if(wifi_desktop5.connected && !ap.closed){
  assert(ap.dhcp==2 && ap.icmp==1 && ap.dns==1 && wifi_desktop5.data_verified[1]);
  desktop_dhcp_ids[1]=ap.dhcp_xid;
 }
 return desktop_running(context);
}

static unsigned air_replug_prompts;
static void air_replug_prompt(void){
 assert(!air_replug_prompts++ && wifi_desktop5.return_safe && wifi_stack5.detached);
 assert(wifi_desktop5.disconnect.serial && !wifi_desktop5.gate && wifi_home_pmk==hs_pmk);
}
static void desktop_replug_case(bool home){
 desktop_reattach_setup();
 desktop_timer_running=desktop_replug_wait_service=true;
 stream_test_outer_capture=desktop_replug_complete_parent;
 xhci.devices[0].firmware.image=desktop_test_firmware;
 xhci.devices[0].firmware.image_size=sizeof desktop_test_firmware;
 if(home){
  memset(sim.credential,0,sizeof sim.credential);
  assert(!xhci_wifi_home_replug(&ap,desktop_replug_begin,desktop_replug_running,desktop_replug_checkpoint,NULL,hs_pmk));
  assert(xhci_wifi_home_replug(&ap,desktop_replug_begin,desktop_replug_running,desktop_replug_checkpoint,air_replug_prompt,hs_pmk));
  assert(air_replug_prompts==1 && !wifi_home_pmk && !wifi_home_replug_prompt);
  for(unsigned i=0;i<2;i++)for(unsigned j=0;j<32;j++)assert(!wifi_stream5_slots[i].pmk[j]);
 }else assert(xhci_wifi_capture_desktop_replug5(&ap,desktop_replug_begin,desktop_replug_running,
                                        desktop_replug_checkpoint));
 assert(desktop_checkpoint_count==1 && desktop_reload_count==1 && desktop_replug_queued);
 assert(desktop_runway_commands==2 && !xhci.command_cycle && xhci.command_enqueue==6);
 assert(wifi_desktop5.connections==2 && wifi_desktop5.disconnects==2 && reconnect_hook_count==2);
 assert(desktop_dhcp_ids[0] && desktop_dhcp_ids[1] && desktop_dhcp_ids[0]!=desktop_dhcp_ids[1]);
 assert(wifi_desktop5.epochs[0]==1 && wifi_desktop5.epochs[1]==2 &&
        wifi_desktop5.tokens[0]<wifi_desktop5.tokens[1]);
 assert(wifi_desktop5.scopes[0].disconnected && wifi_desktop5.scopes[1].disconnected);
 assert(!wifi_desktop5.gate && !test_io_active && !freed && xhci_wifi_desktop5_return_safe());
 assert(reconnect_keys_seen[0] && reconnect_keys_seen[1]);
 const struct wifi_stream5_state *old=&wifi_stream5_slots[0];
 for(unsigned i=0;i<10;i++){
  const void *p=i<2?(const void *)old->ring[i]:(const void *)old->buffer[(i-2)/4][(i-2)%4];
  assert(!memcmp(p,reconnect_old_physical[i],4096));
 }
 assert(wifi_stack5_net.state==MT76_NET5_RETIRED && wifi_stack5_net.registry_drained &&
        !net_device_selected_is(&wifi_stack5_net.ops) && !net_device_poll(1,false));
 assert(xhci.devices[0].slot_disabled && xhci.devices[2].firmware.ready);
 desktop_assert_wifi_binding(&xhci.devices[2],false);
 puts("xhci desktop Wi-Fi: PASS native disconnect, same-slot re-enumeration, fresh radio ownership and WPA, DHCP, ping, DNS, UDP and shared USB storage on both lifetimes, with exact driver inventory binding");
}

static bool surprise_invited,surprise_pulled,surprise_resumed,surprise_home,surprise_after;
static int64_t lost_tcp,lost_udp;
static void surprise_prompt(void){
 assert(!surprise_invited && wifi_desktop5.connected && !wifi_desktop5.disconnect.serial);
 surprise_invited=true;
}
static bool surprise_running(void *context){
 unsigned lost=surprise_after?1:0;
 if(surprise_after && !wifi_radio5_bank && !wifi_desktop5.recovering){
  if(wifi_desktop5.disconnect.serial)return true; /* First close precedes rearm. */
  if(!wifi_desktop5.connections){
   if(wifi_desktop5.connected && !wifi_desktop5.disconnect.serial){
    struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,desktop_old_owner,1,SRV_WIFI_NONE,0};
    assert(wifi_service_request(SRV_WIFI_DISCONNECT,&req)==SRV_WIFI_OK);
   }
   return true;
  }
  if(!wifi_desktop5.connected && !wifi_desktop5.connect.serial){
   struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,desktop_old_owner,2,0,0};
   assert(wifi_service_request(SRV_WIFI_CONNECT,&req)==SRV_WIFI_OK);
   return true;
  }
 }
 if(wifi_radio5_bank){
  struct srv_wifi_snapshot snapshot;
  assert(wifi_service_snapshot(desktop_old_owner,&snapshot)==SRV_WIFI_STALE);
  assert(!wifi_service_snapshot(0,&snapshot) && snapshot.owner!=desktop_old_owner &&
         snapshot.generation==lost+2 && (snapshot.flags&(SRV_WIFI_CONNECTING|SRV_WIFI_CONNECTED|SRV_WIFI_DISCONNECTING)));
  if(wifi_desktop5.connected && !surprise_resumed){
   if(surprise_home){
    uint8_t byte=0;
    assert(net_error(lost_tcp)==SRV_NETERR_RESET && net_respond(lost_tcp,"x",1,true)<0);
    assert(net_udp_sendto_mode(lost_udp,ap_ip,9000,&byte,1,true)<0);
    assert(!net_close(lost_tcp) && !net_close(lost_udp));
   }
   assert(wifi_desktop5.data_verified[lost+1] && wifi_stack5_net.epoch==lost+2);
   assert(!mt76_net5_tx_complete(&wifi_stack5_net,lost+1,reconnect_old_token,true));
   surprise_resumed=true;
   return desktop_running(context);
  }
  return true;
 }
 if(wifi_desktop5.recovering){
  assert(xhci.devices[0].slot_disabled && !test_io_active);
  if(xhci.devices[2].present)return true;
  assert(!xhci.dcbaa[1]);
  assert(wifi_stack5.detached && !wifi_stack5_net.attached && !wifi_stack5_net.io.context);
  if(!(port_model.state&XHCI_PORTSC_CCS))port_model.state|=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
  stream_test_before_connection=desktop_replug_parent;
 }else if(!surprise_pulled && ((surprise_invited && ap.icmp>=13) || (surprise_home && wifi_desktop5.connected))){
  if(surprise_home){
   lost_udp=net_udp_open();
   lost_tcp=net_connect(ap_ip,80,true);
   assert(lost_udp>0 && lost_tcp>0);
  }
  assert(wifi_stream5.pending[1] && wifi_desktop5.connected && !wifi_desktop5.disconnect.serial);
  surprise_pulled=true;
  native_boundary_mmio_hook=root_reattach_model;
  port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
  port_model.state|=XHCI_PORTSC_CSC;
 }
 return true;
}
static void surprise_setup(void){
 desktop_reattach_setup();
 struct xhci_device *disk=&xhci.devices[1];
 *disk=(struct xhci_device){.present=true,.slot_id=2};
 void *ring,*bounce;
 assert(alloc_frame_zero(&disk->bulk_ep[1].ring_phys,&ring) && alloc_frame_zero(&disk->bulk_buffer_phys,&bounce));
 disk->bulk_ep[1].ring=ring;disk->bulk_ep[1].dci=3;disk->bulk_ep[1].cycle=true;
 disk->bulk_buffer=bounce;
 desktop_timer_running=desktop_replug_wait_service=true;
 stream_test_outer_capture=desktop_replug_complete_parent;
 xhci.devices[0].firmware.image=desktop_test_firmware;
 xhci.devices[0].firmware.image_size=sizeof desktop_test_firmware;
 memset(sim.credential,0,sizeof sim.credential);
}
static void desktop_surprise_case(void){
 surprise_setup();
 if(surprise_home)assert(xhci_wifi_home_run(&ap,desktop_replug_begin,surprise_running,desktop_replug_checkpoint,NULL,hs_pmk));
 else assert(xhci_wifi_home_run(&ap,desktop_replug_begin,surprise_running,desktop_replug_checkpoint,
                                surprise_prompt,hs_pmk));
 assert(surprise_invited!=surprise_home && surprise_pulled && surprise_resumed && desktop_reload_count==1);
 assert(wifi_desktop5.return_safe && !test_io_active && !wifi_home_pmk);
 unsigned lost=surprise_after?1:0;
 assert(wifi_stream5_index()==lost+1 && reconnect_hook_count==lost+2);
 for(unsigned i=0;i<=lost+1;i++){
  assert(wifi_stream5_slots[i].exchange.keys_erased && wifi_stream5_slots[i].exchange.leave_sent==(i!=lost));
  assert(wifi_desktop5.scopes[i].disconnected && wifi_desktop5.data_verified[i] && reconnect_keys_seen[i]);
 }
 assert(wifi_stack5_net.registry_drained && wifi_desktop5.disconnects==lost+1 && !freed);
 puts("PASS Edimax live gateway traffic, surprise unplug, verified slot disable, same-port auto-reconnect and final disconnect");
}

static bool idle_after_disconnect, idle_selected, simultaneous_disconnect;
static bool idle_begin(void *context){
 if(idle_after_disconnect || simultaneous_disconnect)return desktop_replug_begin(context);
 assert(context==&ap && wifi_desktop5.owner);
 desktop_old_owner=wifi_desktop5.owner;
 return true;
}
static bool idle_running(void *context){
 assert(context==&ap);
 if(wifi_desktop5.recovering && !wifi_radio5_bank){
  assert(!wifi_desktop5.resume && wifi_desktop5.idle_loss==!simultaneous_disconnect &&
         xhci.devices[0].slot_disabled && !test_io_active);
  if(!xhci.devices[2].present){
   if(!(port_model.state&XHCI_PORTSC_CCS))port_model.state|=XHCI_PORTSC_CCS|XHCI_PORTSC_CSC;
   stream_test_before_connection=desktop_replug_parent;
  }
  return true;
 }
 if(wifi_desktop5.connected){
  if(!wifi_desktop5.disconnect.serial){
   struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,wifi_desktop5.owner,wifi_stream5.epoch,SRV_WIFI_NONE,0};
   assert(wifi_service_request(SRV_WIFI_DISCONNECT,&req)==SRV_WIFI_OK);
   if(simultaneous_disconnect && !wifi_radio5_bank){
    assert(!wifi_desktop5.connect_requested && !wifi_desktop5.disconnect.serial);
    native_boundary_mmio_hook=root_reattach_model;
    port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
    port_model.state|=XHCI_PORTSC_CSC;
    assert(device_removed(wifi_desktop5.device));
    struct srv_wifi_snapshot view;
    assert(wifi_service_snapshot(desktop_old_owner,&view)==SRV_WIFI_STALE);
   }
  }
 }else if(wifi_radio5_bank && !idle_selected){
  struct srv_wifi_snapshot view;
  assert(wifi_service_snapshot(desktop_old_owner,&view)==SRV_WIFI_STALE);
  assert(!wifi_service_snapshot(0,&view) && view.flags==(SRV_WIFI_READY|SRV_WIFI_CONTROL));
  assert(view.generation==2 && view.owner && view.owner!=desktop_old_owner);
  struct srv_wifi_select req={SRV_WIFI_VERSION,sizeof req,view.owner,view.generation,0,0};
  assert(!wifi_service_request(SRV_WIFI_CONNECT,&req));
  idle_selected=true;
 }else if(!wifi_radio5_bank && ((!idle_after_disconnect && !simultaneous_disconnect) || wifi_desktop5.connections)){
  assert(!wifi_desktop5.connect.serial && !wifi_desktop5.gate);
  native_boundary_mmio_hook=root_reattach_model;
  port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
  port_model.state|=XHCI_PORTSC_CSC;
 }
 return true;
}
static void desktop_idle_case(void){
 surprise_setup();
 assert(xhci_wifi_home_run(&ap,idle_begin,idle_running,simultaneous_disconnect?desktop_replug_checkpoint:NULL,NULL,hs_pmk));
 assert(idle_selected && wifi_desktop5.return_safe && !test_io_active && !wifi_home_pmk);
 assert(wifi_stack5_net.registry_drained && wifi_desktop5.disconnects==(idle_after_disconnect?2u:1u));
 puts("PASS Edimax idle reattachment waits for manual selection and fresh credentials exchange");
}

static unsigned desktop_active_remove_fault;
static bool desktop_active_remove_injected;
static bool desktop_active_remove_running(void *context){
 assert(context==&ap);
 bool early=desktop_active_remove_fault==3;
 if(desktop_active_remove_injected || (early?ap.icmp<19:!wifi_desktop5.connected))return true;
 struct srv_wifi_snapshot snapshot;
 assert(wifi_service_snapshot(wifi_desktop5.owner,&snapshot)==SRV_WIFI_OK);
 assert(snapshot.flags&(early?SRV_WIFI_CONNECTING:SRV_WIFI_CONNECTED));
 assert(wifi_desktop5.endurance_passed==!early && ap.icmp==(early?19u:61u) && ap.dns==1 && ap.dhcp==2);
 assert(wifi_stack5_net.state==MT76_NET5_UP && wifi_stream5.pending[1]);
 desktop_assert_wifi_binding(wifi_stream5.d,true);
 desktop_active_remove_injected=true;
 native_boundary_mmio_hook=root_reattach_model;
 if(desktop_active_remove_fault==2)wifi_stream5.d->removed=true;
 else {
  port_model.state&=~(XHCI_PORTSC_CCS|XHCI_PORTSC_PED);
  port_model.state|=XHCI_PORTSC_CSC;
  if(early)assert(device_removed(wifi_stream5.d));
 }
 return true;
}
static void desktop_active_remove_case(unsigned fault){
 desktop_reattach_setup();
 desktop_timer_running=desktop_replug_wait_service=true;
 desktop_active_remove_fault=fault;
 root_reattach_fault=fault==1;
 bool completed=xhci_wifi_capture_desktop_active_remove5(&ap,desktop_begin,desktop_active_remove_running);
 bool early=fault==3;
 assert(desktop_active_remove_injected && !freed);
 assert(wifi_desktop5.endurance_passed==!early);
 assert(wifi_stream5.exchange.keys_erased && !wifi_stream5.exchange.leave_sent);
 if(fault && !early){
  assert(!completed && !xhci_wifi_desktop5_return_safe() && test_io_active && !xhci.devices[0].slot_disabled);
  assert(root_reattach_commands==(fault==1?1u:0u) && !wifi_stack5.retired);
  return;
 }
 assert(completed==!early && xhci_wifi_desktop5_return_safe() && !test_io_active && root_reattach_commands==1);
 assert(xhci.devices[0].slot_disabled && !xhci.dcbaa[1] && wifi_stack5.retired &&
        wifi_stack5_net.registry_drained && !net_device_selected_is(&wifi_stack5_net.ops));
 assert(wifi_desktop5.scopes[0].disconnected && !resident_eligible(NULL));
 struct srv_net_status_info status;
 assert(!net_status_info(&status) && !status.local_ip && !status.dhcp_configured);
 desktop_assert_wifi_binding(&xhci.devices[0],false);
 struct xhci_device *disk=&xhci.devices[1];
 void *ring,*bounce;
 *disk=(struct xhci_device){.present=true,.slot_id=2};
 assert(alloc_frame_zero(&disk->bulk_ep[1].ring_phys,&ring) && alloc_frame_zero(&disk->bulk_buffer_phys,&bounce));
 disk->bulk_ep[1].ring=ring;disk->bulk_ep[1].dci=3;disk->bulk_ep[1].cycle=true;
 disk->bulk_buffer=bounce;memset(bounce,0x5a,4096);
 uint8_t data[512];uint32_t actual=0;
 native_boundary_mmio_hook=NULL;
 test_io_active=true;complete_device=disk;complete_at=test_time+1;
 assert(storage_bulk_transfer(disk,true,data,sizeof data,&actual) && actual==sizeof data);
 test_io_active=false;
 assert(!xhci.storage_sync_owner && !disk->bulk_failed && data[0]==0x5a && data[511]==0x5a);
 puts(early?"xhci desktop Wi-Fi: PASS safe early removal preserves shared storage and leaves endurance incomplete":
  "xhci desktop Wi-Fi: PASS 60 paced gateway replies, live USB removal, exact Disable Slot, key/registry retirement, and shared storage");
}

static void desktop_case(bool removed){
 probe_setup(0);test_io_gate_allowed=true;desktop_model_removed=removed;
 bool done=xhci_wifi_capture_desktop5(&ap,desktop_begin,desktop_running);
 if(removed){
  assert(!done && !xhci_wifi_desktop5_return_safe() && wifi_desktop5.connected && test_io_active);
  assert(wifi_stack5.failed && wifi_stream5.failed && wifi_stream5.dma.state==MT76_DMA5_FAULT);
  assert(wifi_stack5_net.attached && !wifi_stack5.detached && !wifi_stream5.retired);
  puts("xhci desktop Wi-Fi: PASS removal retires no unproven DMA or live provider");
  return;
 }
 assert(done && xhci_wifi_desktop5_return_safe());
 struct srv_wifi_snapshot s;
 assert(wifi_service_snapshot(wifi_desktop5.owner,&s)==0 && (s.flags&SRV_WIFI_CLOSED));
 assert(ap.udp==181 && wifi_stream5.retired && wifi_stack5.detached && wifi_stack5.retired);
 uint64_t services=wifi_stack5.services;resident_turn();
 assert(resident_parked && wifi_stack5.services==services);
 assert(!test_io_active && !xhci.storage_sync_owner);
 puts("xhci desktop Wi-Fi: PASS System request lifecycle, paced USB storage and Wi-Fi overlap, traffic beyond diagnostic limits, exact disconnect; modeled hardware and scheduler");
}
static unsigned desktop_hub_padding,desktop_hub_first;
static void desktop_hub_command_model(uint64_t offset,uint32_t value){
 if(offset!=xhci.db_base || value)return;
 unsigned index=(unsigned)(xhci.command_enqueue+62)%63;
 assert(index==desktop_hub_first+desktop_hub_padding++ && wifi_desktop5.gate && test_io_active);
 assert((xhci.command_ring[index].control>>10)==XHCI_TRB_TYPE_NOOP);
 uint64_t pointer=xhci.command_ring_phys+16*index;
 stream_enqueue(&(struct xhci_trb){.parameter_low=(uint32_t)pointer,.parameter_high=pointer>>32,
  .status=1u<<24,.control=XHCI_TRB_TYPE_COMMAND_COMPLETION<<10},0);
}
static void desktop_hub_case(bool resolver,bool reconnect){
 probe_setup(0);test_io_gate_allowed=true;desktop_timer_running=true;
 desktop_hub_resolver=resolver;
 struct xhci_device *wifi=wifi_cal5.d,*hub=&xhci.devices[2];
 xhci.port_count=1;
 *(uint32_t *)(registers+xhci.op_base+XHCI_OP_PORTS)=XHCI_PORTSC_CCS|XHCI_PORTSC_PED;
 *hub=(struct xhci_device){.present=true,.addressed=true,.configured=true,
  .slot_id=3,.port_id=1,.speed=3,.hub_ports=4};
 wifi->addressed=true;wifi->speed=3;wifi->port_id=1;
 wifi->parent_slot_id=3;wifi->hub_port_id=2;wifi->route_string=2;
 apply_hub_port_status(hub,2,0x503);
 desktop_hub_first=reconnect?60:51;
 xhci.command_enqueue=desktop_hub_first;
 native_boundary_mmio_hook=desktop_hub_command_model;
 if(reconnect){
  assert(xhci_wifi_capture_desktop_reconnect5(&ap,desktop_begin,desktop_running));
  assert(desktop_hub_padding==63-desktop_hub_first && !xhci.command_cycle);
  assert(wifi_desktop5.connections==2 && wifi_desktop5.disconnects==2 && desktop_data_windows==2);
  assert(desktop_dhcp_ids[0]!=desktop_dhcp_ids[1] && wifi_stack5.retired &&
         xhci_wifi_desktop5_return_safe() && !test_io_active && !xhci.storage_sync_owner);
  assert(wifi_hub_path_present(wifi) && hub->configured && !hub->removed);
  puts("xhci desktop Wi-Fi: PASS routed Edimax at command frontier 60 through two DHCP, DNS and HTTP lifetimes");
  return;
 }
 assert(xhci_wifi_capture_desktop5(&ap,desktop_begin,desktop_running));
 assert(desktop_hub_padding==12 && !xhci.command_cycle);
 assert(ap.dhcp==2 && ap.icmp==1 && ap.dns==(resolver?3u:1u) && ap.udp==181);
 assert(wifi_desktop5.data_verified[0] && wifi_desktop5.disconnect.serial && wifi_stack5.retired);
 assert(xhci_wifi_desktop5_return_safe() && !test_io_active && !xhci.storage_sync_owner);
 assert(wifi_hub_path_present(wifi) && hub->configured && !hub->removed);
 puts("xhci desktop Wi-Fi: PASS routed Edimax session at frontier 51, exact command wrap, DHCP, gateway ping, DNS, UDP, shared storage and orderly retirement");
 if(resolver)puts("xhci desktop Wi-Fi: PASS delayed socket DNS, kernel DNS and HTTP on the resident hub path");
}
#ifndef SRVROS_XHCI_HTTP5_HOST_TEST
bool survey5_test_RF_parent(bool (*)(void),bool);
static void desktop_rf_case(void){
 stream_test_outer_capture=survey5_test_RF_parent;
 desktop_case(false);
 puts("xhci desktop Wi-Fi: PASS held channel-161 RF owner through desktop data, USB storage, disconnect and exact RF inverse");
}
#endif
static void probe_size_projection(void){
 probe_setup(10);assert(xhci_wifi_capture_stack5_probe());batch_trace=true;fputs("wifi-stack5-size-projection: synthetic=1 acceptance=0\n",stdout);
 wifi_stream5.record_count=WIFI_STREAM5_TX+WIFI_STREAM5_RX;wifi_stream5.completions[1]=WIFI_STREAM5_RX;
 for(unsigned i=0;i<wifi_stream5.record_count;i++){struct wifi_stream5_record *r=&wifi_stream5.records[i];unsigned dir=i>=WIFI_STREAM5_TX,token=dir?i-WIFI_STREAM5_TX+1:i+1;*r=(struct wifi_stream5_record){.ticket=i+1,.token=token,.pn=75,.direction=dir,.page=3,.cycle=1,.bytes=1580,.ethernet=dir?1514:0,.reason=9,.kind=(!dir && i>=4 && i<79)?5:0};r->event=(struct xhci_trb){.parameter_low=0xfffff3e0,.parameter_high=UINT32_MAX,.status=(dir?13u:1u)<<24,.control=(255u<<24)|((dir?9u:8u)<<16)|(32u<<10)|1};}
 for(unsigned phase=0;phase<10;phase++)for(unsigned d=0;d<2;d++)for(unsigned w=0;w<8;w++)wifi_stream5.snapshots[phase][d][w]=UINT32_MAX;
 for(unsigned i=0;i<6;i++){wifi_stream5.sync[i].slot=255;wifi_stream5.sync[i].pointer=wifi_stream5.sync[i].event_pointer=wifi_stream5.sync[i].dequeue=UINT64_MAX;}
 wifi_stream5.wraps[0]=1;wifi_stream5.wraps[1]=3;wifi_stream5.posts[0]=80;wifi_stream5.posts[1]=252;wifi_stream5.data_sends=75;wifi_stream5.data_received=252;wifi_stream5.data_after_txwrap=16;wifi_stream5.data_after_rxwrap=189;wifi_stream5.dma.wraps=4;wifi_stream5.dma.borrowed=wifi_stream5.dma.released=252;
 wifi_stream5.fault_event_valid=true;wifi_stream5.fault_event=(struct xhci_trb){UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX};wifi_stream5.fault_phase=9;wifi_fence5_native.count=8;
 for(unsigned i=0;i<8;i++){struct wifi_fence5_native_command *r=&wifi_fence5_native.commands[i];r->id.pointer=UINT64_MAX-16;r->id.dequeue=UINT64_MAX-4095;r->id.type=15+(i&1);r->id.dci=9;r->id.slot=255;r->consumed=true;r->event=(struct xhci_trb){0xfffffff0,UINT32_MAX,1u<<24,(255u<<24)|(33u<<10)|1};if(!(i&1)){r->stop=(struct xhci_trb){0xfffff3e0,UINT32_MAX,27u<<24,(255u<<24)|(9u<<16)|(32u<<10)|1};r->stop_dequeue=UINT64_MAX-4095;}}
 wifi_stack5_net.enqueued=wifi_stack5_net.submitted=wifi_stack5_net.completed=75;wifi_stack5_net.received=252;wifi_stack5.services=WIFI_STACK5_POLLS;wifi_stack5.start=0;wifi_stack5.last=WIFI_STACK5_TOTAL_US;
 wifi_stream5.exchange.polls=wifi_stream5.exchange.ignored=80000;wifi_stream5.exchange.status=wifi_stream5.exchange.aid=65535;
 wifi_stream5.auth_observation.present=wifi_stream5.auth_observation.peer=wifi_stream5.auth_observation.ok=wifi_stream5.auth_observation.invalid=wifi_stream5.auth_observation.rejected=20000;wifi_stream5.auth_observation.clocks=20001;wifi_stream5.auth_observation.first=0;wifi_stream5.auth_observation.last=UINT64_MAX;wifi_stream5.auth_observation.rollback=true;
 struct mt76_stack5_probe *r=&wifi_stack5_probe_result;r->retries=1;r->setup_tx=11;r->data_tx=75;r->arp=75;r->polls=MT76_STACK5_POLLS;r->services=WIFI_STACK5_POLLS;r->elapsed_us=WIFI_STACK5_TOTAL_US;for(unsigned i=0;i<64;i++)r->ping_pn[i]=12+i;
 (void)wifi_stream5_finish(false);
 /* Final fields are Boolean-width;the production format is emitted here only
  * for sizing after its actual callback/retirement path passed above. */
 console_write("wifi-stack5-final: complete=1 detached=1 provider_retired=1 retained=1 backend_retired=0\n");mt76_stack5_probe_emit(r);
}
static unsigned alternate_sends;
static bool alternate_send(void *c,const uint8_t *p,uint16_t n){(void)c;(void)p;(void)n;alternate_sends++;assert(0);return false;}
static uint64_t alternate_poll(void *c,uint64_t n,bool verbose){(void)c;(void)n;(void)verbose;return 0;}
static bool alternate_link(void *c,struct net_device_link *out){(void)c;*out=(struct net_device_link){.up=true};return true;}
static void probe_setup(unsigned);
/* Real original RX leases through slot63; noise is supplied only while
 * preparing earlier slots. No positive boundary test relies on the old
 * stack_test_progress synthetic beacon-at-boundary escape hatch. */
static void boundary_noise_completion(void){
 assert(wifi_stream5.pending[1]);uint8_t beacon[24]={0x80};
 unsigned bytes=stream_wrap(beacon,sizeof beacon);struct mt76_dma5_lease *l=&wifi_stream5.lease[1];
 uint64_t q=wifi_stream5.posts[1]%wifi_stream5_positions()?wifi_stream5.physical[1]+16*wifi_stream5.enqueue[1]:wifi_stream5.physical[1]+wifi_stream5_positions()*16;
 unsigned cycle=wifi_stream5.posts[1]%wifi_stream5_positions()?(unsigned)wifi_stream5.cycle[1]:l->cycle;
 context_write32(wifi_stream5.d->output_context,9,2,q|cycle);
 struct xhci_trb e={.parameter_low=l->trb,.parameter_high=l->trb>>32,.status=(13u<<24)|(4096-bytes),.control=(32u<<10)|(9u<<16)|((uint32_t)wifi_stream5.slot<<24)};
 stream_enqueue(&e,0);assert(wifi_stream5_dispatch());assert(wifi_stream5_collect(MT76_WPA5_DATA,false));
}
static struct xhci_trb boundary_hid_event;
static unsigned boundary_hid_arrivals;
extern bool http_native_test_current(struct http_network_probe *);
static void boundary_hid_arrive(void){
 if(!wifi_stack5.boundary || wifi_fence5_native.round)return;
 native_boundary_clock_hook=NULL;boundary_hid_arrivals++;
 stream_enqueue(&boundary_hid_event,0);
}
static bool active_stop_exercise(struct mt76_net5 *p){
 unsigned mode=ap.case_id-28;assert(mode<12);
 assert(net_init_bounded_probe() && net_device_selected_is(&p->ops));ap.quiet=true;
 while(wifi_stream5.posts[1]<63){if(wifi_stream5.pending[1])boundary_noise_completion();assert(mt76_net5_service(p));}
 boundary_noise_completion();assert(mt76_net5_service(p) && wifi_fence5_native.round);
 assert(mt76_net5_service(p) && xhci.command_pending);
 struct wifi_fence5_native_command *r=&wifi_fence5_native.commands[wifi_fence5_native.count-1];
 assert(r->id.type==15 && r->id.dci==9 && !r->stop_event && !r->latched);
 struct http_network_probe h={0};
 struct http_network_probe_io io={.context=&wifi_stream5,.current=wifi_stack5_probe_current,.epoch=p->epoch,.start_us=wifi_stack5.start,.deadline_us=wifi_stack5.start+WIFI_STACK5_TOTAL_US};
 h.self=(uintptr_t)&h;h.io=h.io_guard=io;h.source=h.source_guard=&io;
 h.last_us=test_time;h.last_tick=timer_ticks();h.result.phase=HTTP_NET_DRAIN;
 assert(http_native_test_current(&h));
 uint64_t ring=wifi_stream5.physical[1],ptr=mode==1?ring:ring+63*16;
 unsigned cycle=mode==1?(wifi_stream5.dma.cycle[1]^1u):wifi_stream5.dma.cycle[1];
 struct xhci_trb stop={.parameter_low=ptr,.parameter_high=ptr>>32,.status=27u<<24,.control=(32u<<10)|(9u<<16)|((uint32_t)wifi_stream5.slot<<24)};
 struct xhci_trb cc={.parameter_low=r->id.pointer,.parameter_high=r->id.pointer>>32,.status=1u<<24,.control=(33u<<10)|((uint32_t)wifi_stream5.slot<<24)};
 assert((context_read32(wifi_stream5.d->output_context,9,0)&7)==1);
 if(mode==2)dispatch_transfer_event(&cc);
 else{
  if(mode==3)stop.parameter_low-=16;
  if(mode==9)stop.control^=1u<<24;
  if(mode==10)stop.status=26u<<24;
  /* The controller publishes this event before its final context write. */
  dispatch_transfer_event(&stop);
  if(mode==11)dispatch_transfer_event(&stop);
  if(mode<2){assert(r->stop_event && !r->latched && !r->stop_dequeue);assert(http_native_test_current(&h));}
  context_write32(wifi_stream5.d->output_context,9,0,mode==5?1:3);
  uint64_t deq=ptr|cycle;
  if(mode==4)deq^=1;
  if(mode==6)deq=ring+16+cycle;
  if(mode==7)deq|=2;
  context_write32(wifi_stream5.d->output_context,9,2,deq);context_write32(wifi_stream5.d->output_context,9,3,deq>>32);
  if(mode==8)cc.status=2u<<24;
  dispatch_transfer_event(&cc);
 }
 if(mode>=2){
  assert(!http_native_test_current(&h) && h.guard_failed && h.result.phase==HTTP_NET_DRAIN && h.result.reason==HTTP_NET_OWNER);
  assert(!wifi_stack5.failed && !wifi_stream5.failed && wifi_stream5.phase==3 && !wifi_stream5.fault_phase);
  assert(wifi_fence5_native.round && wifi_fence5_native.failed && xhci.command_pending && !wifi_stream5.dma.wraps && wifi_stream5.dma.state==MT76_DMA5_FAULT);
  assert(wifi_stream5.exchange.keys.phase==WPA2_CCMP_ACTIVE);
  return false;
 }
 assert(r->latched && r->stop_dequeue==(ptr|cycle) && http_native_test_current(&h));
 for(unsigned i=0;i<24 && wifi_fence5_native.round;i++){
  assert(wifi_fence5_step());
  if(xhci.command_pending){
   r=&wifi_fence5_native.commands[wifi_fence5_native.count-1];if(r->latched)continue;
   assert(r->id.type==16);context_write32(wifi_stream5.d->output_context,9,0,3);
   context_write32(wifi_stream5.d->output_context,9,2,r->id.dequeue);context_write32(wifi_stream5.d->output_context,9,3,r->id.dequeue>>32);
   cc.parameter_low=r->id.pointer;cc.parameter_high=r->id.pointer>>32;dispatch_transfer_event(&cc);
  }
 }
 assert(!wifi_fence5_native.round && !wifi_fence5_native.failed && wifi_stream5.dma.wraps==1 && http_native_test_current(&h));
 assert(!h.guard_failed && !h.result.reason && wifi_stream5.exchange.keys.phase==WPA2_CCMP_ACTIVE);
 return false; /* No HTTP child was run by this callback-level fixture. */
}
static bool boundary_exercise(void *context,struct mt76_net5 *p){
 assert(context==&ap && p==&wifi_stack5_net);ap.quiet=true;
 if(ap.case_id>=28 && ap.case_id<40)return active_stop_exercise(p);
 if(ap.case_id==24){
  assert(wifi_stack5_probe_current(&wifi_stream5,p->epoch));
  assert(net_init_bounded_probe() && !net_device_selected_is(&p->ops));
  assert(!wifi_stack5_probe_current(&wifi_stream5,p->epoch));
  assert(!wifi_stream5.failed && !wifi_stack5.failed && !p->enqueued && !alternate_sends);
  return false;
 }
 assert(net_init_bounded_probe() && net_device_selected_is(&p->ops));
 while(wifi_stream5.posts[1]<63){
  if(wifi_stream5.pending[1])boundary_noise_completion();
  assert(mt76_net5_service(p));
 }
 assert(wifi_stream5.dma.cursor[1]==63 && wifi_stream5.pending[1]);
 assert(mt76_net5_service(p) && !wifi_stack5.boundary && wifi_stack5_ready(&wifi_stream5,p->epoch));
 if(ap.case_id==40){
  boundary_noise_completion();
  boundary_hid_event=(struct xhci_trb){.parameter_low=xhci.command_ring_phys,.parameter_high=xhci.command_ring_phys>>32,.status=1u<<24,.control=(33u<<10)|((uint32_t)wifi_stream5.slot<<24)};
  boundary_hid_arrivals=0;native_boundary_clock_hook=boundary_hid_arrive;
  uint64_t enq=xhci.command_enqueue;
  assert(mt76_net5_service(p) && boundary_hid_arrivals==1 && wifi_stack5.boundary && !wifi_fence5_native.round);
  assert(!mt76_net5_service(p) && wifi_fence5_native.failed && wifi_fence5_native.fault_event_valid && wifi_stream5.failed);
  assert(wifi_stream5.dma.state==MT76_DMA5_FAULT && !wifi_fence5_native.count && xhci.command_enqueue==enq && !wifi_stream5.dma.wraps);
  assert(!wifi_stream5.retired && !wifi_stack5.retired);
  return false;
 }
 if(ap.case_id==26){
  boundary_noise_completion();
  struct xhci_device *hid=&xhci.devices[1];void *ring=NULL,*buffer=NULL;
  *hid=(struct xhci_device){.present=true,.slot_id=8,.hid_mouse=true,.interrupt_ready=true,.interrupt_cycle=true,.interrupt_dci=3,.interrupt_max_packet=8};
  assert(alloc_frame_zero(&hid->interrupt_ring_phys,&ring));hid->interrupt_ring=ring;
  assert(alloc_frame_zero(&hid->interrupt_buffer_phys,&buffer));hid->interrupt_buffer=buffer;
  submit_interrupt_poll(hid);assert(hid->interrupt_pending);
  boundary_hid_event=(struct xhci_trb){.parameter_low=hid->interrupt_trb,.parameter_high=hid->interrupt_trb>>32,.status=1u<<24,.control=(32u<<10)|(3u<<16)|(8u<<24)};
  boundary_hid_arrivals=0;native_boundary_clock_hook=boundary_hid_arrive;
  uint64_t enq=xhci.command_enqueue,events=xhci.command_events;
  assert(mt76_net5_service(p));
  assert(boundary_hid_arrivals==1 && wifi_stack5.boundary && !wifi_fence5_native.round);
  assert(!wifi_fence5_native.failed && wifi_stream5.dma.state==MT76_DMA5_RUNNING);
  assert(xhci.command_enqueue==enq && xhci.command_events==events && !xhci.command_pending);
  assert(mt76_net5_service(p) && hid->interrupt_success==1);
  for(unsigned i=0;i<2000 && (wifi_stack5.boundary || wifi_fence5_native.round);i++)assert(mt76_net5_service(p));
  assert(!wifi_stack5.boundary && !wifi_fence5_native.round && wifi_stream5.wraps[1]==1);
 }
 if(ap.case_id==27){
  uint64_t start=test_time;
  while(test_time-start<800000){test_time+=1000;assert(mt76_net5_service(p));}
  struct mt76_stack5_observation o={0};
  assert(wifi_stream5.pending[1] && !wifi_stack5.boundary && wifi_stack5_probe_observe(&wifi_stream5,p->epoch,&o) && o.drained);
  assert(wifi_stack5_terminal_rx_handoff(&wifi_stream5,p->epoch));
  assert(wifi_stack5.terminal_pending && p->state==MT76_NET5_CLOSING && !wifi_stream5.failed);
  return false;
 }
 const struct net_dhcp_retry_guard guard={p,stack_guard_current,stack_guard_retry};
 assert(net_dhcp_request_discover_retry(&guard)>=0);
 assert(stack_poll_until_idle(p,2000) && ap.dhcp==2 && p->received==2 && p->submitted==p->completed);
 assert(wifi_stream5.wraps[1]==1 && !wifi_stream5.failed && !wifi_stack5.failed);
 return true;
}
static void boundary_case(unsigned which){
 probe_setup(which);
 if(which==24){struct net_device_ops ops={.name="foreign",.context=&alternate_sends,.priority=1000,.send=alternate_send,.poll=alternate_poll,.link=alternate_link};memcpy(ops.mac,hs_spa,6);assert(net_device_register(&ops));}
 bool good=xhci_wifi_capture_stack5(boundary_exercise,&ap);
 if(which==25 || which==26)assert(good && wifi_stream5.retired && wifi_stack5.retired && wifi_stack5.detached);
 else assert(!good);
 assert(!native_boundary_clock_hook && wifi_stream5.exchange.keys_erased);
 reset_test();
}
static void probe_case(unsigned which){
 probe_setup(which);
 if(which==20){struct net_device_ops ops={.name="mt76-ccmp",.context=&alternate_sends,.priority=1000,.send=alternate_send,.poll=alternate_poll,.link=alternate_link};memcpy(ops.mac,hs_spa,6);assert(net_device_register(&ops));}
 bool good=xhci_wifi_capture_stack5_probe();struct mt76_stack5_probe *r=&wifi_stack5_probe_result;
 if(which>=21 && which<=23){
  const struct mt76_wpa5 *s=&wifi_stream5.exchange;
  assert(!good && s->attempted && s->auth_sent && !s->auth_matched && !s->assoc_sent && !s->assoc_matched);
  assert(s->sends==2 && s->polls && !s->unsafe && !s->ignored && !s->aid && s->status==(which==22?13:0));
  assert(s->keys_erased && !s->keys_installed && !s->keys_activated && !s->leave_sent && !s->handshake.keys_may_live);
  assert(!r->attempted && !r->version && !r->complete && !r->started && !r->matched && !r->private_erased);
  assert(wifi_stream5.posts[0]==1 && !wifi_stream5.data_sends && !wifi_stack5.services && !wifi_stack5_net.enqueued && !ap.dhcp);
  assert(!wifi_stream5.failed && wifi_stream5.restored && !wifi_stream5.retired && !wifi_stack5.retired && !wifi_stack5.detached);
  assert(wifi_stream5.dma.borrowed==wifi_stream5.dma.released && !wifi_stream5.dma.faults);
  assert(wifi_stream5.auth_observation.clocks>=2 && !wifi_stream5.auth_observation.rollback && !wifi_stream5.auth_observation.ok);
  assert(wifi_stream5.auth_observation.present==(which==21?0u:1u) && wifi_stream5.auth_observation.peer==(which==21?0u:1u));
  assert(wifi_stream5.auth_observation.rejected==(which==22) && wifi_stream5.auth_observation.invalid==(which==23));
  reset_test();return;
 }
 if(which==10 || which==11 || which==19){
  if(!good)fprintf(stderr,"probe refused phase%u reason%u net%u pings%u tx%llu rx%u native%u fence%u services%llu\n",r->phase,r->reason,wifi_stack5_net.state,r->matched,(unsigned long long)wifi_stream5.data_sends,(unsigned)wifi_stream5.posts[1],wifi_stream5.failed,wifi_fence5_native.failed,(unsigned long long)wifi_stack5.services);
  assert(good && r->complete && r->matched==64 && r->exact==64 && r->body_bytes==2048 && r->private_erased);
  assert(wifi_stream5.retired && wifi_stack5.retired && wifi_stack5.detached && !wifi_stack5_net.io.context && ap.icmp==64 && !ap.udp && !ap.tcp && ap.dns==1 && ap.dhcp==(which==11?3u:2u));
  assert(r->retries==(which==11) && wifi_stack5.icmp_count==64);
  for(unsigned i=0;i<64;i++)assert(r->ping_pn[i] && (!i || r->ping_pn[i]>r->ping_pn[i-1]));
  if(which==19){unsigned gaps=0;for(unsigned i=1;i<64;i++)gaps+=r->ping_pn[i]>r->ping_pn[i-1]+1;assert(ap.arp_replies==1 && gaps==1);}
 }else{
  assert(!good && !r->complete && r->private_erased && r->reason);
  if(which==12)assert(r->phase==MT76_STACK5_PING && !r->matched && ap.icmp==1);
  if(which==13 || which==17)assert(r->phase==MT76_STACK5_DNS && wifi_stream5.failed && !wifi_stream5.retired);
  if(which==14)assert(r->phase==MT76_STACK5_DNS && wifi_stream5.d->removed && !wifi_stream5.retired);
  if(which==15)assert(r->matched==63 && wifi_stack5_net.pending && wifi_stream5.pending[0] && !wifi_stack5.detached && !wifi_stream5.retired);
  if(which==16)assert(r->reason==MT76_STACK5_CREDIT && !r->started && !ap.icmp);
  if(which==18)assert(r->phase==MT76_STACK5_PING && !r->matched && wifi_stream5.failed && !wifi_stream5.retired);
  if(which==20)assert(r->reason==MT76_STACK5_INITIALIZATION && !alternate_sends && !wifi_stream5.data_sends && !ap.dhcp);
 }
 assert(wifi_stream5.exchange.keys_erased && !wifi_stream5.exchange.handshake.keys_may_live);reset_test();
}
/* Real bounded net.c API through registry/provider/CCMP and the production
 * xHCI dispatcher/fence path. Only the AP reply and USB/MMIO are modeled.
 * Successful DHCP is not a claim to run an HTTP ELF or a prepared worker. */
static struct net_bounded_probe native_dhcp;
static bool native_dhcp_exercise(void *context,struct mt76_net5 *p){
 assert(context==&ap && p==&wifi_stack5_net && net_init_bounded_probe());
 ap.quiet=true;
 /* Force DHCP across a real modeled receive-ring boundary, without synthetic
  * boundary noise: original leases carry beacons before the transaction. */
 while(wifi_stream5.posts[1]<62){
  if(wifi_stream5.pending[1])boundary_noise_completion();
  assert(mt76_net5_service(p));
 }
 struct net_bounded_probe_io io={&wifi_stream5,wifi_stack5_probe_current,wifi_stack5_probe_retry};
 assert(net_bounded_probe_init(&native_dhcp,&io,p->epoch,wifi_stack5.start+WIFI_STACK5_TOTAL_US));
 ap.native_dhcp_clock=true;
 int64_t result=net_dhcp_request_bounded(&native_dhcp);
 ap.native_dhcp_clock=false;
 const struct net_dhcp_observation *o=&native_dhcp.dhcp_observation;
 assert(o->version==1 && o->started && o->finished && o->discovers==1 && o->discover_queued==1 &&
  o->requests==1 && o->request_queued==1 && o->accepted_offer==1 && o->have_offer && o->request_sent &&
  !native_dhcp.dhcp_retries && o->polls>0 && o->polls<20000 && o->elapsed_us<=2001000);
 if(ap.case_id==41){
  assert(result==0x0a00020f && o->success && o->configured && o->end_reason==NET_DHCP_SUCCESS &&
   o->frames==2 && o->ipv4==2 && o->udp==2 && o->dhcp==2 && o->offers==1 && o->acks==1 &&
   o->accepted_ack==1 && !o->rejected && !o->reject_mask && o->last_options==63);
 }else{
  assert(result<0 && !o->success && !o->configured && !o->accepted_ack &&
   o->end_reason==NET_DHCP_TIME_LIMIT && o->elapsed_us>=2000000);
  unsigned reason=0;
  switch(ap.case_id){
   case 42:case 53:assert(o->frames==1 && o->dhcp==1 && o->acks==0);break;
   case 43:reason=NET_DHCP_RX_XID;break;
   case 44:reason=NET_DHCP_RX_ACK_CONFIG;assert(o->acks==1 && o->last_options==31);break;
   case 45:reason=NET_DHCP_RX_UDP_CHECKSUM;assert(o->dhcp==1);break;
   case 46:reason=NET_DHCP_RX_IP_DESTINATION;assert(o->ipv4==2 && o->udp==1);break;
   case 47:reason=NET_DHCP_RX_OFFER_STATE;assert(o->offers==2 && !o->acks);break;
   case 48:reason=NET_DHCP_RX_MESSAGE;assert(o->naks==1 && !o->acks);break;
   case 49:reason=NET_DHCP_RX_ACK_BINDING;assert(o->acks==1);break;
   case 50:reason=NET_DHCP_RX_OPTION_DUPLICATE;assert(o->acks==1);break;
   case 51:reason=NET_DHCP_RX_IP_FRAGMENT;break;
   case 52:reason=NET_DHCP_RX_UDP_LENGTH;break;
   case 54:reason=NET_DHCP_RX_OPTION_SHAPE;assert(!o->last_message && o->last_options==32 && !o->acks);break;
   default:assert(0);
  }
  assert(o->rejected==(reason?1u:0u) && o->first_reject==reason && o->last_reject==reason &&
   o->reject_mask==(reason?1ull<<reason:0));
 }
 struct net_dhcp_observation kept=*o;
 assert(stack_poll_until_idle(p,2000));
 assert(!memcmp(&kept,o,sizeof kept)); /* no observation outside this call */
 bool finished=net_bounded_probe_finish(&native_dhcp);
 assert(finished==(ap.case_id==41) && native_dhcp.closed && !native_dhcp.source);
 assert(!memcmp(&kept,o,sizeof kept));
 assert(wifi_stream5.wraps[1]==(ap.case_id==42?0u:1u) && !wifi_stream5.failed && !wifi_stack5.failed);
 return result>=0;
}
static void native_dhcp_case(unsigned which){
 probe_setup(which);bool good=xhci_wifi_capture_stack5(native_dhcp_exercise,&ap);
 assert(good==(which==41));
 if(good)assert(wifi_stream5.retired && wifi_stack5.retired && wifi_stack5.detached);
 assert(wifi_stream5.exchange.keys_erased && !wifi_stream5.exchange.handshake.keys_may_live);
 if(batch_trace){
  struct http_network_probe emitted={0};
  emitted.bootstrap.dhcp_observation=native_dhcp.dhcp_observation;
  fputs("native-dhcp-fixture: actual_net_provider_crypto=1 modeled_usb=1 http_process=0 acceptance=0\n",stdout);
  http_network_probe_emit(&emitted);
 }
 reset_test();
}
static void reconnect_case(unsigned which){
 assert(which<19);stream_setup();sim.parent_after_fail=which==7;xhci.command_enqueue=which==6?47:41;reconnect_case_id=which;reconnect_hook_count=0;sim.link=which>=16;sim.fault=which==17?40:which==18?41:0;
 if(reconnect_seeded){for(unsigned d=0;d<2;d++)for(unsigned i=0;i<8;i++)context_write32(wifi_cal5.d->output_context,d?8:9,i,reconnect_seed[d][i]);wifi_cal5.d->slot_id=(uint8_t)reconnect_slot;}
 assert(xhci_wifi_capture_reconnect5_probe()==(which<2 || which==9 || which==10 || which==11 || which==16));
 if(which<2 || which==9 || which==10 || which==11 || which==16){
  assert(wifi_reconnect5.complete && wifi_reconnect5.connections==2 && reconnect_hook_count==2 && reconnect_keys_seen[0] && reconnect_keys_seen[1]);
  assert(wifi_reconnect5.epochs[1]==wifi_reconnect5.epochs[0]+1 && wifi_reconnect5.tokens[1]>wifi_reconnect5.tokens[0]);
  assert(wifi_reconnect5.probe[0].matched==64 && wifi_reconnect5.probe[1].matched==64 && ap.dhcp==2 && ap.dns==1 && ap.icmp==64);
  assert(wifi_stack5_net.state==MT76_NET5_RETIRED && wifi_stack5_net.registry_drained);
  assert(!memcmp(&reconnect_old_stream,&wifi_stream5_slots[0],sizeof reconnect_old_stream));
  assert(!memcmp(&reconnect_old_fence,&wifi_fence5_first,sizeof reconnect_old_fence));
  assert(wifi_stream5_slots[0].exchange.keys_erased && wifi_stream5_slots[1].exchange.keys_erased);
  assert(wifi_stream5_slots[0].data_pn==wifi_stream5_slots[1].data_pn);
  if(which==9){unsigned rejected=0;for(unsigned i=0;i<wifi_stream5.record_count;i++)if(wifi_stream5.records[i].direction && !wifi_stream5.records[i].ethernet && wifi_stream5.records[i].reason==MT76_DATA5_CCMP)rejected++;assert(rejected>=1 && wifi_stream5.data_received==68);}

 }else{assert(!wifi_reconnect5.complete && !wifi_reconnect5.provider_retired && (which==7?wifi_reconnect5.connections==2:wifi_reconnect5.connections<2));if(which==6 || which==8)assert(wifi_reconnect5.connections==1 && !wifi_stream5.posts[0] && !wifi_stream5.posts[1] && !wifi_stream5.commands && !wifi_stream5.physical[0]);}
 if(which==10 || which==11 || which==16){assert(wifi_stream5_slots[0].dma.positions==127 && wifi_stream5.dma.positions==127);assert(wifi_stream5_slots[0].wraps[0]==0 && wifi_stream5.wraps[0]==0 && wifi_stream5_slots[0].wraps[1]==1 && wifi_stream5.wraps[1]==1);assert(wifi_stream5_slots[0].posts[1]>127 && wifi_stream5.posts[1]>127);}
 if(which==12){assert(reconnect_hook_count==1 && !wifi_reconnect5.connections && wifi_stream5.failed && wifi_stream5.posts[1]==WIFI_STREAM5_RX-8 && !wifi_stream5.fault_event_valid && !wifi_fence5_native.round && !xhci.command_pending);assert(wifi_reconnect5.probe[0].dhcp && wifi_reconnect5.probe[0].dns && wifi_reconnect5.probe[0].matched>0 && wifi_reconnect5.probe[0].matched<64);}
 if(which==13 || which==14){assert(reconnect_hook_count==1 && !wifi_reconnect5.connections && wifi_stream5.failed && wifi_stream5.data_sends==0);}

 if(which<2 || which==8 || which==9 || which==10 || which==11 || which==16)for(unsigned i=0;i<10;i++)assert(!memcmp(reconnect_old_physical[i],i<2?(void *)wifi_stream5_slots[0].ring[i]:(void *)wifi_stream5_slots[0].buffer[(i-2)/4][(i-2)%4],4096));
 for(unsigned i=0;i<2;i++)for(unsigned n=0;n<32;n++)assert(!wifi_stream5_slots[i].pmk[n]);
 memset(reconnect_first_tk,0,sizeof reconnect_first_tk);
 assert(!xhci_wifi_capture_reconnect5_probe());
 printf("xhci-reconnect5: PASS case%u completed_connections=%u; no kernel/controller reset between generations; modeled USB/AP; hardware acceptance=0\n",which,wifi_reconnect5.connections);
}
/* Exercise the production connection runner, not the older direct DHCP seam.
 * Only the independent AP peer injects faults; kernel timing/parser are intact. */
static void connection_dhcp_receipt(unsigned fault){
 assert(!fault || (fault>=42 && fault<=54) || fault==56 || fault==57);
 stream_setup();reconnect_case_id=0;reconnect_hook_count=0;connection_dhcp_fault=fault;
 bool good=xhci_wifi_capture_reconnect5_probe();assert(good==!fault);
 assert(reconnect_hook_count==(fault?1u:2u));
 for(unsigned g=0;g<(fault?1u:2u);g++){
  const struct mt76_stack5_probe *r=&wifi_reconnect5.probe[g];const struct net_dhcp_observation *o=&r->dhcp_observation;
  assert(r->attempted && r->private_erased && r->connection_scope && o->version==1 && o->started && o->finished);
  assert(o->success==!fault && o->success==r->dhcp && o->polls<=r->polls && o->elapsed_us<=r->elapsed_us);
  assert(wifi_stream5_slots[g].exchange.keys_erased);
  if(!fault)assert(r->complete && r->disconnected && o->accepted_offer==1 && o->accepted_ack==1 && o->end_reason==NET_DHCP_SUCCESS);
  else{
   assert(!r->complete && r->phase==MT76_STACK5_DHCP && r->reason==MT76_STACK5_DHCP_FAILED && o->end_reason==NET_DHCP_TIME_LIMIT);
   if(fault>=56)assert(o->discovers==2 && o->discover_queued==2 && r->retries==1 && !o->requests && !o->accepted_offer && !o->rejected && o->frames==(fault==57?9u:0u) && !o->ipv4);
   else assert(o->accepted_offer==1 && o->requests==1 && !o->accepted_ack);
  }
 }
 printf("stack-dhcp-fixture: actual_connection_runner=1 fault=%u modeled_usb=1 acceptance=0\n",fault);
}
#ifndef STACK5_TEST_MAIN
#define STACK5_TEST_MAIN main
#endif
int STACK5_TEST_MAIN(int argc,char **argv){
#ifdef SRVROS_RTL8188CU_IP_TEST
#if defined(SRVROS_NETGEAR_AUTO_FIXTURE) && defined(__linux__)
 if(argc==4 && (!strcmp(argv[1],"--rtl8822bu-auto") || !strcmp(argv[1],"--rtl8822bu-auto-offline"))){
  netgear_auto_case=!strcmp(argv[1],"--rtl8822bu-auto")?1:2;
  bu_station_ip_fixture=bu_station_desktop_fixture=true;
  bu_station_desktop_diagnostics_offline=netgear_auto_case==2;
  batch_trace=test_io_gate_allowed=desktop_timer_running=desktop_replug_wait_service=true;
  assert(stack5_peer_generation(1));
  test_rtl8822bu_firmware(argv[2],argv[3],true);
  assert(bu_desktop.connected==2 && bu_desktop.disconnected==2 && bu_ip.retired &&
         netgear_child_exited && !netgear_socket && ap.icmp==1 && ap.dns==1 &&
         (netgear_auto_case==1?netgear_child_result==0 && ap.closed:netgear_child_result==1));
  puts("rtl8822bu: PASS unattended user program through two native desktop owner cycles and TCP retirement");
  return 0;
 }
 if(argc==4 && (!strcmp(argv[1],"--rtl8822bu-replug-check") ||
                 !strcmp(argv[1],"--rtl8822bu-replug-check-dns-failure") ||
                 !strcmp(argv[1],"--rtl8822bu-replug-check-http-failure") ||
                 !strcmp(argv[1],"--rtl8822bu-replug-check-disconnect-queued"))){
  netgear_replug_check_case=!strcmp(argv[1],"--rtl8822bu-replug-check")?1:
      !strcmp(argv[1],"--rtl8822bu-replug-check-dns-failure")?2:
      !strcmp(argv[1],"--rtl8822bu-replug-check-http-failure")?3:4;
  bu_test_replug_case=1;
  bu_test_replug_check=netgear_fixture_replug_check;
  bu_test_replug_checks_fail=netgear_replug_check_case==2 || netgear_replug_check_case==3;
  bu_station_desktop_diagnostics_offline=netgear_replug_check_case==3;
  bu_station_ip_fixture=bu_station_desktop_fixture=true;
  batch_trace=test_io_gate_allowed=desktop_timer_running=desktop_replug_wait_service=true;
  assert(stack5_peer_generation(1));
  test_rtl8822bu_firmware(argv[2],argv[3],true);
  assert(bu_desktop.check_attempted && bu_desktop.check_passed==!bu_test_replug_checks_fail);
  printf("rtl8822bu: PASS automatic post-replug checks case=%u through the native USB and network owner\n",
      netgear_replug_check_case);
  return 0;
 }
#endif
 if(argc==4 && (!strcmp(argv[1],"--rtl8822bu-replug") || !strcmp(argv[1],"--rtl8822bu-replug-wrong-device") ||
                 !strcmp(argv[1],"--rtl8822bu-replug-exit-wait"))){
  bu_test_replug_case=!strcmp(argv[1],"--rtl8822bu-replug")?1:!strcmp(argv[1],"--rtl8822bu-replug-wrong-device")?2:3;
  bu_station_ip_fixture=bu_station_desktop_fixture=true;
  batch_trace=test_io_gate_allowed=desktop_timer_running=desktop_replug_wait_service=true;
  assert(stack5_peer_generation(1));
  test_rtl8822bu_firmware(argv[2],argv[3],true);
  printf("rtl8822bu: PASS native hub replug trial case=%u with modeled USB and AP\n",bu_test_replug_case);
  return 0;
 }
 if(argc==4 && (!strcmp(argv[1],"--rtl8822bu-desktop") || !strcmp(argv[1],"--rtl8822bu-desktop-no-offer") ||
                 !strcmp(argv[1],"--rtl8822bu-desktop-late-ack") || !strcmp(argv[1],"--rtl8822bu-desktop-retry-blocked") ||
                 !strcmp(argv[1],"--rtl8822bu-desktop-request-dropped") || !strcmp(argv[1],"--rtl8822bu-desktop-ack-missing") ||
                 !strcmp(argv[1],"--rtl8822bu-desktop-ack-delayed") || !strcmp(argv[1],"--rtl8822bu-desktop-retry-recovers") ||
                 !strcmp(argv[1],"--rtl8822bu-desktop-ack-beats-retry") || !strcmp(argv[1],"--rtl8822bu-desktop-nak") ||
                 !strcmp(argv[1],"--rtl8822bu-desktop-diagnostics-offline"))){
  bu_station_ip_fixture=bu_station_desktop_fixture=true;
  bu_station_desktop_no_offer=!strcmp(argv[1],"--rtl8822bu-desktop-no-offer");
  bu_station_desktop_late_ack=!strcmp(argv[1],"--rtl8822bu-desktop-late-ack");
  if(!strcmp(argv[1],"--rtl8822bu-desktop-request-dropped"))bu_test_dhcp_delivery=BU_TEST_DHCP_REQUEST_DROPPED;
  if(!strcmp(argv[1],"--rtl8822bu-desktop-ack-missing"))bu_test_dhcp_delivery=BU_TEST_DHCP_ACK_MISSING;
  if(!strcmp(argv[1],"--rtl8822bu-desktop-ack-delayed"))bu_test_dhcp_delivery=BU_TEST_DHCP_ACK_DELAYED;
  if(!strcmp(argv[1],"--rtl8822bu-desktop-retry-recovers"))bu_test_dhcp_delivery=BU_TEST_DHCP_RETRY_RECOVERS;
  if(!strcmp(argv[1],"--rtl8822bu-desktop-ack-beats-retry"))bu_test_dhcp_delivery=BU_TEST_DHCP_ACK_BEATS_RETRY;
  if(!strcmp(argv[1],"--rtl8822bu-desktop-nak"))bu_test_dhcp_delivery=BU_TEST_DHCP_NAK;
  bu_station_desktop_retry_blocked=!strcmp(argv[1],"--rtl8822bu-desktop-retry-blocked");
  bu_station_desktop_diagnostics_offline=!strcmp(argv[1],"--rtl8822bu-desktop-diagnostics-offline");
  batch_trace=true;
  if(bu_station_desktop_no_offer)ap.case_id=56;
  test_io_gate_allowed=true;
  desktop_timer_running=desktop_replug_wait_service=true;
  assert(stack5_peer_generation(1));
  test_rtl8822bu_firmware(argv[2],argv[3],true);
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_NAK) {
   assert(!bu_desktop.connected && bu_ip.retired);
   puts("rtl8822bu: PASS native matching DHCP NAK suppresses the retransmission");
   return 0;
  }
  if(bu_station_desktop_retry_blocked) {
   assert(!bu_desktop.connected && bu_ip.retired);
   puts("rtl8822bu: PASS native original DHCP Request USB failure refuses retry and retires the connection");
   return 0;
  }
  if(bu_station_desktop_no_offer) {
   assert(!bu_desktop.connected && !bu_desktop.disconnected && bu_ip.retired);
   puts("rtl8822bu: PASS native Discover ACK, full two-second Offer window with same-XID retry, and clean retirement");
   return 0;
  }
  if(bu_station_desktop_late_ack) {
   assert(!bu_desktop.connected && !bu_desktop.disconnected && bu_ip.retired);
   puts("rtl8822bu: PASS native Request radio ACK and late encrypted DHCP ACK preserved without installing a lease");
   puts("rtl8822bu: PASS native group RX distinguishes USB CRC/ICV, CCMP MIC refusal, and good Ethernet in the late window");
   return 0;
  }
  assert(bu_desktop.connected==2 && bu_desktop.disconnected==2 &&
         bu_test_desktop_commands==4 && bu_ip.retired && ap.udp==2);
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_REQUEST_DROPPED || bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_MISSING) {
   assert(bu_test_dhcp_failures==2);
   puts(bu_test_dhcp_delivery==BU_TEST_DHCP_REQUEST_DROPPED?
        "rtl8822bu: PASS native two USB/radio-acknowledged Requests with no AP delivery, followed by same-boot recovery":
        "rtl8822bu: PASS native two AP-delivered Requests with no server ACK, followed by same-boot recovery");
  }
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_DELAYED)
   puts("rtl8822bu: PASS native delayed DHCP ACKs accepted before timeout");
  puts("rtl8822bu: PASS native desktop WPA2/DHCP, resident local data with TX/RX wrap, and fresh same-boot generation");
  puts("rtl8822bu: PASS separate M4 and Discover radio receipts with matched DHCP transaction");
  puts("rtl8822bu: PASS native desktop Request radio receipt and accepted DHCP ACK in both generations");
  puts("rtl8822bu: PASS native MAC selector restore, DMA snapshots, DTIM receipt and four-deep refill before Request");
  puts("rtl8822bu: PASS native 120 ms post-M4 hold with delayed AP authorization and one key install per connection");
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_RETRY_RECOVERS)
   puts("rtl8822bu: PASS native same-XID Request retransmit recovers the lease with a fresh protected frame");
  if(bu_test_dhcp_delivery==BU_TEST_DHCP_ACK_BEATS_RETRY)
   puts("rtl8822bu: PASS native incoming ACK suppresses the already queued retransmit");
  if(bu_station_desktop_diagnostics_offline)
   puts("rtl8822bu: PASS native local data remains available after DNS and HTTP connection timeouts");
  return 0;
 }
 if(argc==4 && (!strcmp(argv[1],"--rtl8822bu-ip") || !strcmp(argv[1],"--rtl8822bu-ip-backlog") ||
                !strcmp(argv[1],"--rtl8822bu-ip-no-offer") || !strcmp(argv[1],"--rtl8822bu-ip-no-arp") ||
                !strcmp(argv[1],"--rtl8822bu-ip-stall") || !strcmp(argv[1],"--rtl8822bu-ip-rx-limit") ||
                !strcmp(argv[1],"--rtl8822bu-ip-rx-wrap") || !strcmp(argv[1],"--rtl8822bu-ip-rx-link-stop") ||
                !strcmp(argv[1],"--rtl8822bu-ip-auth-no-reply") || !strcmp(argv[1],"--rtl8822bu-ip-auth-ack-no-reply") ||
                !strcmp(argv[1],"--rtl8822bu-ip-syn-noack"))){
  bu_station_ip_fixture=true;
  bu_station_ip_no_offer=!strcmp(argv[1],"--rtl8822bu-ip-no-offer");
  bu_station_ip_stall=!strcmp(argv[1],"--rtl8822bu-ip-stall");
  bu_station_ip_backlog=!strcmp(argv[1],"--rtl8822bu-ip-backlog");
  bu_station_ip_no_arp=!strcmp(argv[1],"--rtl8822bu-ip-no-arp");
  bu_station_ip_auth_ack_no_reply=!strcmp(argv[1],"--rtl8822bu-ip-auth-ack-no-reply");
  bu_station_ip_auth_no_reply=bu_station_ip_auth_ack_no_reply || !strcmp(argv[1],"--rtl8822bu-ip-auth-no-reply");
  bu_station_ip_syn_noack=!strcmp(argv[1],"--rtl8822bu-ip-syn-noack");
  /* The ordinary DHCP/HTTP exchange completes eleven receives. */
  if(!strcmp(argv[1],"--rtl8822bu-ip-rx-limit"))bu_station_ip_rx_noise=BU_TEST_RX_LIMIT_NOISE;
  if(!strcmp(argv[1],"--rtl8822bu-ip-rx-link-stop"))bu_station_ip_rx_noise=BU_TEST_RX_LINK_STOP_NOISE;
  if(!strcmp(argv[1],"--rtl8822bu-ip-rx-wrap"))bu_station_ip_rx_noise=BU_TEST_RX_WRAP_NOISE;
  if(bu_station_ip_no_offer)ap.case_id=56;
  if(bu_station_ip_no_arp)ap.case_id=13;
  assert(stack5_peer_generation(1));
  test_rtl8822bu_firmware(argv[2],argv[3],true);
  const struct bu_auth_trace *auth=&bu_model.auth_trace;
  const struct bu_ccx_report *report=&bu_model.auth_report,*syn=&bu_model.syn_report;
  assert(auth->usb && auth->rx_completed==1 && report->matches==1 &&
         report->other==1 && report->short_report==1 && !report->conflicts);
  if(bu_station_ip_auth_no_reply) {
   assert(report->format==2 && auth->reply==RTL_CU_REPLY_OTHER && auth->elapsed_us && !bu_ip.opened && !bu_ip.live);
   assert(bu_model.auth_ring_logs==1 && bu_model.auth_filter_logs==1);
   if(bu_station_ip_auth_ack_no_reply) {
    assert(bu_ccx_acked(report) && !auth->crc && !auth->subtype && !auth->ap_auth &&
           !auth->ap_auth_bad && auth->ap_beacons==1 && auth->ap_management==1);
    puts("rtl8822bu: PASS extended Auth ACK, target beacon, no Auth reply and read-only RX snapshot");
   } else {
    assert(report->status==0x40 && auth->crc==1 && auth->subtype==1 && !auth->ap_auth && auth->ap_auth_bad==1);
    puts("rtl8822bu: PASS Auth USB completed, extended CCX non-ACK and no admitted AP reply");
   }
   return 0;
  }
  assert(report->format==1 && bu_ccx_acked(report) && auth->reply==RTL_CU_REPLY_OK && auth->subtype==1);
  assert(auth->ap_management==1 && auth->ap_unicast==1 && auth->ap_auth==1 && !auth->ap_auth_bad && !bu_model.auth_filter_logs);
  assert(bu_ip.opened && bu_ip.retired && !bu_ip.live && !bu_ip.rx && !bu_ip.up);
  const struct net_dhcp_observation *dhcp=&bu_ip.probe.dhcp_observation;
  if(bu_station_ip_stall) {
   assert(bu_ip.failed && !bu_ip.drained && bu_ip.posted==1 && !bu_ip.completed && !bu_ip.dhcp);
   puts("rtl8822bu: PASS stalled protected OUT retired without reusing its DMA buffer");
  } else if(bu_station_ip_no_offer) {
   assert(!bu_ip.failed && bu_ip.drained && bu_ip.posted==bu_ip.completed && !bu_ip.dhcp && !ap.udp);
   assert(dhcp->discover_queued && dhcp->polls && dhcp->elapsed_us && !dhcp->offers && !dhcp->accepted_offer);
   puts("rtl8822bu: PASS no DHCP Offer, bounded retry and clean native teardown");
  } else if(bu_station_ip_no_arp) {
   assert(bu_ip.dhcp && !bu_ip.dns && !bu_ip.http && bu_ip.drained && !bu_ip.failed);
   assert(bu_ip.traffic[BU_IP_ARP_REQUEST].completed==1 && !bu_ip.traffic[BU_IP_ARP_REPLY].received &&
          !bu_ip.traffic[BU_IP_DNS].posted && !bu_ip.traffic[BU_IP_HTTP].posted);
   puts("rtl8822bu: PASS missing ARP reply after DHCP, no DNS or HTTP submission, clean teardown");
  } else if(bu_station_ip_syn_noack) {
   assert(bu_ip.dhcp && bu_ip.dns && !bu_ip.http && bu_ip.drained && !bu_ip.failed);
   assert(bu_ip.syn_ordinal==5 && bu_ip.syn_depth==4 && bu_ip.completed==bu_ip.syn_ordinal);
   assert(syn->format==2 && syn->matches==1 && syn->status==0x40 && !bu_ccx_acked(syn) &&
          !bu_ip.traffic[BU_IP_HTTP].received && bu_model.station_posts==5);
   puts("rtl8822bu: PASS SYN USB completion separated from radio non-ACK and missing TCP reply");
  } else {
   assert(bu_ip.finished && bu_ip.drained && bu_ip.dhcp && bu_ip.dns && bu_ip.http==204 &&
          bu_ip.posted==bu_ip.completed && bu_ip.received && ap.dhcp==2 && ap.tcp && ap.closed);
   assert(dhcp->offers==1 && dhcp->acks==1 && dhcp->accepted_offer==1 && dhcp->accepted_ack==1);
   assert(bu_ip.traffic[BU_IP_ARP_REQUEST].completed && bu_ip.traffic[BU_IP_ARP_REPLY].received &&
          bu_ip.traffic[BU_IP_DNS].completed==1 && bu_ip.traffic[BU_IP_DNS].received==1 &&
          bu_ip.traffic[BU_IP_HTTP].completed && bu_ip.traffic[BU_IP_HTTP].received);
   assert(bu_ip.syn_ordinal==5 && bu_ip.syn_depth==4 && syn->format==2 && syn->matches==1 && bu_ccx_acked(syn));
   puts("rtl8822bu: PASS tagged first SYN radio ACK, TCP reply and HTTP");
   puts("rtl8822bu: PASS native xHCI CCMP and real DHCP, DNS, HTTP 204 and teardown");
   puts("rtl8822bu: PASS tagged Auth CCX ACK and matching AP response");
   if(bu_station_ip_backlog) {
    assert(bu_model.backlog_injected);
    puts("rtl8822bu: PASS Auth backlog recovery with four queued receives through HTTP");
   }
   if(bu_station_ip_rx_noise==BU_TEST_RX_LIMIT_NOISE) {
    assert(bu_model.rx_noise==BU_TEST_RX_LIMIT_NOISE && bu_model.leave_rx_injected && bu_model.station_posts==5);
    puts("rtl8822bu: PASS former RX descriptor cap at Leave with four queued 32 KiB receives");
   }
   if(bu_station_ip_rx_noise==BU_TEST_RX_LINK_STOP_NOISE) {
    assert(bu_model.rx_noise==BU_TEST_RX_LINK_STOP_NOISE && bu_model.rx_links==1 &&
           (bu_model.rx_cursor&~1ull)==(bu_model.rx_ring&~1ull)+BU_RX_RING_TDS*16);
    puts("rtl8822bu: PASS Stop at the RX Link TRB with the previous consumer cycle");
   }
   if(bu_station_ip_rx_noise==BU_TEST_RX_WRAP_NOISE) {
    assert(bu_model.rx_noise==BU_TEST_RX_WRAP_NOISE && bu_model.rx_links==2);
    puts("rtl8822bu: PASS two RX ring wraps through HTTP and Leave");
   }
  }
  return 0;
 }
 if(argc==4 && !strcmp(argv[1],"--rtl8188cu-desktop")){
  rtl_station_ip_fixture=rtl_station_desktop_fixture=true;
  rtl_station_report_fixture=RTL_CU_CCX_ACKED;
  test_io_gate_allowed=true;
  desktop_timer_running=desktop_replug_wait_service=true;
  assert(stack5_peer_generation(1));
  test_rtl8188cu_passive(argv[2],argv[3]);
  assert(xhci_rtl8188cu_desktop_return_safe() && rtl_desktop.connected==2 &&
         rtl_desktop.disconnected==2 && rtl_test_desktop_commands==4 && rtl_ip.retired && ap.udp==2);
  puts("rtl8188cu: PASS native desktop Connect, resident traffic, TX wrap, Disconnect and fresh same-boot generation");
  rtl_test_desktop_hub_refusals();
  return 0;
 }
 if(argc==4 && (!strcmp(argv[1],"--rtl8188cu-ip") || !strcmp(argv[1],"--rtl8188cu-no-offer") ||
       !strcmp(argv[1],"--rtl8188cu-no-report") || !strcmp(argv[1],"--rtl8188cu-stale-report") ||
       !strcmp(argv[1],"--rtl8188cu-other-report"))){
  rtl_station_ip_fixture=true;
  rtl_station_no_offer=!strcmp(argv[1],"--rtl8188cu-no-offer");
  rtl_station_report_fixture=!strcmp(argv[1],"--rtl8188cu-no-report")?RTL_CU_CCX_MISSING:
   !strcmp(argv[1],"--rtl8188cu-stale-report")?RTL_CU_CCX_UNAVAILABLE:
   !strcmp(argv[1],"--rtl8188cu-other-report")?RTL_CU_CCX_OTHER_EVENT:
   rtl_station_no_offer?RTL_CU_CCX_NO_ACK:RTL_CU_CCX_ACKED;
  assert(stack5_peer_generation(1));
  test_rtl8188cu_passive(argv[2],argv[3]);
  const struct net_dhcp_observation *dhcp=&rtl_ip.probe.dhcp_observation;
  assert(rtl_ip.opened && rtl_ip.retired && rtl_ip.drained && dhcp->started && dhcp->finished &&
         dhcp->discover_queued==dhcp->discovers && dhcp->discover_queued);
  assert(rtl_ip.first_tx.result==rtl_station_report_fixture);
  switch(rtl_station_report_fixture){
   case RTL_CU_CCX_ACKED:
   case RTL_CU_CCX_NO_ACK:
    assert(rtl_ip.first_tx.requested && rtl_ip.first_tx.polls==1 && rtl_ip.first_tx.event==0x83 &&
           rtl_ip.first_tx.retries==2 && !rtl_radio_model.reg[RTL_CU_C2H_OWNER]);
    assert(!!(rtl_ip.first_tx.status&RTL_CU_CCX_ACK)==(rtl_station_report_fixture==RTL_CU_CCX_ACKED));
    break;
   case RTL_CU_CCX_MISSING:
    assert(rtl_ip.first_tx.requested && rtl_ip.first_tx.polls && !rtl_ip.first_tx.event);
    break;
   case RTL_CU_CCX_UNAVAILABLE:
    assert(!rtl_ip.first_tx.requested && !rtl_ip.first_tx.polls && rtl_ip.first_tx.initial_owner==0xff &&
           rtl_radio_model.reg[RTL_CU_C2H_OWNER]==0xff);
    break;
   default:
    assert(rtl_ip.first_tx.requested && rtl_ip.first_tx.polls==1 && rtl_ip.first_tx.event==0x81 &&
           rtl_radio_model.reg[RTL_CU_C2H_OWNER]==0xff);
  }
  printf("rtl8188cu: PASS native Discover fingerprint and CCX result %u\n",rtl_ip.first_tx.result);
  if(rtl_station_no_offer){
   assert(!rtl_ip.dhcp && !rtl_ip.dns && !rtl_ip.http && !dhcp->offers &&
          !dhcp->accepted_offer && !dhcp->requests && !dhcp->accepted_ack && !dhcp->rejected);
   assert(dhcp->end_reason==NET_DHCP_POLL_LIMIT || dhcp->end_reason==NET_DHCP_TIME_LIMIT);
   assert(ap.dhcp==dhcp->discover_queued && ap.tx_pn==ap.dhcp && rtl_ip.completed==ap.dhcp);
   puts("rtl8188cu: PASS native encrypted Discover without Offer and clean USB retirement");
   return 0;
  }
  assert(dhcp->end_reason==NET_DHCP_SUCCESS && dhcp->accepted_offer==1 && dhcp->accepted_ack==1 &&
         dhcp->requests==1 && dhcp->request_queued==1);
  assert(rtl_ip.retired && rtl_ip.drained && rtl_ip.dhcp && rtl_ip.dns && rtl_ip.http==204 &&
         ap.dhcp==2 && ap.dns==1 && ap.closed && rtl_ip.completed==ap.tx_pn);
  puts("rtl8188cu: PASS native encrypted xHCI, DHCP, DNS and HTTP through production stack and OpenSSL peer");
  return 0;
 }
#endif
 if(argc==2 && !strcmp(argv[1],"--desktop-case")){desktop_case(false);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-hub")){desktop_hub_case(false,false);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-hub-resolver")){desktop_hub_case(true,false);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-hub-reconnect")){desktop_hub_case(false,true);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-removed")){desktop_case(true);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-reconnect")){desktop_reconnect_case(false);return 0;}
 if(argc==3 && !strcmp(argv[1],"--desktop-home-dhcp")){
  unsigned which=(unsigned)strtoul(argv[2],NULL,0);
  if(which==76){
   connection_dhcp_fault=76;
   desktop_reconnect_case(true);
   for(unsigned i=0;i<2;i++)assert(wifi_desktop5.scopes[i].dhcp_observation.request_retries==1);
  }else desktop_home_dhcp_failure(which);
  return 0;
 }
 if(argc==3 && !strcmp(argv[1],"--desktop-home-reject")){desktop_home_reject((unsigned)strtoul(argv[2],NULL,0));return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-probe")){desktop_probe_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-home")){desktop_reconnect_case(true);return 0;}
 if(argc==3 && !strcmp(argv[1],"--desktop-active-remove")){
  unsigned fault=(unsigned)strtoul(argv[2],NULL,0);assert(fault<=3);
  desktop_active_remove_case(fault);return 0;
 }
 if(argc==2 && !strcmp(argv[1],"--desktop-disconnect-unplug")){simultaneous_disconnect=true;desktop_idle_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-idle")){desktop_idle_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-idle-after")){idle_after_disconnect=true;desktop_idle_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-hotplug-after")){surprise_home=surprise_after=true;desktop_surprise_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-hotplug")){surprise_home=true;desktop_surprise_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-surprise")){desktop_surprise_case();return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-replug")){desktop_replug_case(false);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-air-replug")){desktop_replug_case(true);return 0;}
 if(argc==2 && !strcmp(argv[1],"--desktop-reattach")){desktop_reattach_case();return 0;}
#ifndef SRVROS_XHCI_HTTP5_HOST_TEST
 if(argc==2 && !strcmp(argv[1],"--desktop-rf")){desktop_rf_case();return 0;}
#endif
 if(argc==3 && !strcmp(argv[1],"--paired-case")){paired_case((unsigned)strtoul(argv[2],NULL,0));return 0;}
 if(argc==3 && !strcmp(argv[1],"--trace-connection-dhcp")){batch_trace=true;connection_dhcp_receipt((unsigned)strtoul(argv[2],NULL,0));return 0;}
 if((argc==2 || argc==19) && !strcmp(argv[1],"--trace-reconnect")){
  if(argc==19){for(unsigned d=0;d<2;d++)for(unsigned i=0;i<8;i++)reconnect_seed[d][i]=(uint32_t)strtoull(argv[2+d*8+i],NULL,0);reconnect_slot=(unsigned)strtoul(argv[18],NULL,0);assert(reconnect_slot && reconnect_slot<256);reconnect_seeded=true;}
  batch_trace=true;puts("wifi-reconnect5-host: modeled_usb=1 acceptance=0");reconnect_case(10);return 0;
 }
 if(argc==3 && !strcmp(argv[1],"--trace-reconnect-case")){batch_trace=true;puts("wifi-reconnect5-host: modeled_usb=1 acceptance=0");reconnect_case((unsigned)strtoul(argv[2],NULL,0));return 0;}
 if(argc==3 && !strcmp(argv[1],"--reconnect-case")){reconnect_case((unsigned)strtoul(argv[2],NULL,0));return 0;}
 if(argc==3 && !strcmp(argv[1],"--trace-dhcp")){
  unsigned which=(unsigned)strtoul(argv[2],NULL,0);assert(which>=41 && which<55);
  batch_trace=true;native_dhcp_case(which);return 0;
 }
 if(argc==2 && (!strcmp(argv[1],"--trace-auth-loss") || !strcmp(argv[1],"--trace-auth-negative") || !strcmp(argv[1],"--trace-auth-malformed"))){batch_trace=true;probe_case(!strcmp(argv[1],"--trace-auth-loss")?21:!strcmp(argv[1],"--trace-auth-negative")?22:23);return 0;}
 if(argc==2 && !strcmp(argv[1],"--size-projection")){probe_size_projection();return 0;}
 if((argc==2 || argc==11 || argc==19) && (!strcmp(argv[1],"--trace") || !strcmp(argv[1],"--trace-retry") || !strcmp(argv[1],"--trace-arp"))){
  probe_setup(!strcmp(argv[1],"--trace-retry")?11:!strcmp(argv[1],"--trace-arp")?19:10);
  if(argc==11 || argc==19){for(unsigned i=0;i<8;i++)context_write32(wifi_cal5.d->output_context,9,i,(uint32_t)strtoull(argv[i+2],NULL,0));if(argc==19)for(unsigned i=0;i<8;i++)context_write32(wifi_cal5.d->output_context,8,i,(uint32_t)strtoull(argv[i+10],NULL,0));wifi_cal5.d->slot_id=(uint8_t)strtoul(argv[argc-1],NULL,0);}
  batch_trace=true;assert(xhci_wifi_capture_stack5_probe());return 0;
 }
 if(argc==3 && !strcmp(argv[1],"--case")){unsigned n=(unsigned)strtoul(argv[2],NULL,0);if(n<10)stack_case(n);else if(n<24)probe_case(n);else if(n<41)boundary_case(n);else native_dhcp_case(n);return 0;}assert(argc==1);
 for(unsigned i=0;i<55;i++){pid_t p=fork();assert(p>=0);if(!p){if(i<10)stack_case(i);else if(i<24)probe_case(i);else if(i<41)boundary_case(i);else native_dhcp_case(i);exit(0);}int status=0;assert(waitpid(p,&status,0)==p && WIFEXITED(status) && WEXITSTATUS(status)==0);}
 puts("xhci-stack5: PASS55 cases actual encrypted owner/registry/production IP,quiet RX63/TX liveness,shared HID frontier retry/command-debt refusal,12 native Stop ordering/context cases through real HTTP OWNER check,14 bounded-DHCP observation cases through native encrypted RX plus DHCP/DNS/64exact40-byteICMP/retirement;independent OpenSSL AP,modeled USB/MMIO,no ELF or hardware acceptance");return 0;
}
