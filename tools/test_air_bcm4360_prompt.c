/* Host-only local input and erasure checks with synthetic keystrokes. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static const char *input;
static char output[4096];
static unsigned keyboards,drops,asked,derives;
static uint64_t now;
static bool fail_nonce,lose,handshake_only,interactive;
static unsigned xhci_keyboard_count(void) {return keyboards;}
static unsigned keyboard_dropped_count(void) {return drops;}
static void console_clear(void) {}
static void console_write(const char *s) {
    assert(strlen(output)+strlen(s)<sizeof output);
    strcat(output,s);
}
#ifdef SRVROS_AIR71_WPA
static bool visible=true;
static bool console_sync(void) {asked++;return visible;}
bool console_local_label(const char *s,size_t n) {return s && n && n<=32;}
#else
static void console_sync(void) {asked++;}
#endif
static uint64_t timer_monotonic_us(void) {return now;}
static void scheduler_yield(void) {now+=1000000;}
static bool keyboard_try_read_char(char *c) {
    if(!asked || !*input)return false;
    *c=*input++;
    if(lose) { drops++;lose=false; }
    return true;
}
#include "../kernel/src/air_bcm4360_prompt.inc"
bool wpa2_nonce_generate(uint8_t out[32]) {
    memset(out,0x77,32);
    return !fail_nonce;
}
bool wpa2_psk_pmk(const uint8_t *pass,size_t length,const uint8_t *name,size_t bytes,uint8_t out[32]) {
    assert(length==10 && !memcmp(pass,"dummy only",10));
    assert(bytes==AIR_HOME_SSID_SIZE && !memcmp(name,AIR_HOME_SSID,bytes));
    derives++;
    memset(out,0x55,32);return true;
}
static void check(const char *keys,bool success,unsigned prompts) {
    input=keys;asked=derives=0;output[0]=0;now=0;
    uint8_t pmk[32],sn[32];
    memset(pmk,1,sizeof pmk);memset(sn,1,sizeof sn);
    assert(bcm_local_prompt(pmk,sn,handshake_only,interactive)==success && derives==success && asked==prompts);
    assert(!strstr(output,"dummy"));
#ifdef SRVROS_AIR71_WPA
    assert(!strstr(output,AIR_HOME_SSID));
#endif
    for(unsigned i=0;i<32;i++)assert(pmk[i]==(success?0x55:0) && sn[i]==(success?0x77:0));
}
int main(void) {
    check("dummy only\n",false,0);
    keyboards=1;
#ifdef SRVROS_AIR71_WPA
    visible=false;check("dummy only\r",false,1);visible=true;
#endif
    handshake_only=true;
    check("dummy only\r",true,1);
#ifdef SRVROS_AIR71_WORKER
    assert(strstr(output,"two connections") && strstr(output,"three example.com GETs") && strstr(output,"Local link loss is simulated"));
#elif defined(SRVROS_AIR71_HTTP)
    assert(strstr(output,"gateway, DNS and HTTP (example.com)"));
#elif defined(SRVROS_AIR71_DHCP)
    assert(strstr(output,"encrypted DHCP") && !strstr(output,"HTTP"));
#else
    assert(strstr(output,"without IP traffic") && !strstr(output,"DHCP"));
#endif
    check("\n",false,1);
    handshake_only=false;
    interactive=true;
    check("dummy only\r",true,1);
    assert(strstr(output,"Disconnect") && strstr(output,"Return to console") && !strstr(output,"HTTP"));
    interactive=false;
    check("dummy only\r",true,1);
    check("bad\ndummy x\bonly\n",true,2);
    check("\n",false,1);
    check("dummy only",false,1);
    assert(now==120000000);
    check("dummy only\t\n\n",false,2);
    check("0123456789012345678901234567890123456789012345678901234567890123\n\n",false,2);
    lose=true;check("dummy only\n\n",false,2);
    fail_nonce=true;check("dummy only\n",false,1);
    puts("PASS hidden BCM4360 local input, cancellation, timeout, drops and nonce failure");
}
