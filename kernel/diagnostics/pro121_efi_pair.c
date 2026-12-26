/* One early observer, one boot. No table walks, controller commands or
 * authority to continue with altered translation or interrupt routing. */
#include "pro121_efi_pair.h"
#include "pro121_vtd_sample.h"
#include "pro121_efi_snapshot.h"
#include <srvros/console.h>
#include <srvros/sha256.h>

static struct pro121_vtd_wire saved;
static uint64_t exited, sampled;
static bool started, attempted, stable, pointers_match;
static uint32_t observed;

static bool equal_bytes(const uint8_t *a,const uint8_t *b,size_t n) {
    for(size_t i=0;i<n;i++) if(a[i]!=b[i])return false;
    return true;
}

bool pro121_pair_valid(const struct pro121_vtd_wire *w,const struct pro121_efi_expected *x) {
    uint8_t digest[32];
    if(!w || !x || w->tag!=0x3132315654440001ull || w->unit!=0xfed91000 ||
       w->status!=0xc3000000 || !x->release || !x->nonce || !x->page || (x->page&4095) ||
       w->synthetic!=x->synthetic || w->release!=x->release || w->nonce!=x->nonce ||
       w->page!=x->page || w->measured<=x->nonce || w->measured>=x->exited)return false;
    sha256_digest((const uint8_t *)w,offsetof(struct pro121_vtd_wire,check),digest);
    return equal_bytes(w->check,digest,32) && !equal_bytes(w->pointers,(const uint8_t[32]){0},32);
}

bool pro121_pair_bind(const struct pro121_vtd_wire *w,const struct pro121_efi_expected *x,bool begin) {
    if(!pro121_pair_valid(w,x))return false;
    if(!begin)return started && exited==x->exited &&
        equal_bytes((const uint8_t *)&saved,(const uint8_t *)w,sizeof(saved));
    if(started)return false;
    saved=*w;
    exited=x->exited;
    started=true;
    return true;
}

bool pro121_pair_sample(pro121_read_word read,void *ctx,uint64_t root,uint32_t status) {
    if(!started || attempted || !read)return false;
    attempted=true;
    struct sample a,b;
    if(!sample_once(read,ctx,&a) || !sample_once(read,ctx,&b) ||
       !same_unit_and_pointers(&a,&b) || a.status!=b.status || a.version!=0x10 ||
       a.cap!=0xd2008c20660462ull || a.ecap!=0xf010da ||
       a.root!=root || a.status!=status)return false;
    sampled=pro121_ticks();
    if(sampled<=exited || sampled-saved.nonce>(1ull<<38))return false;
    uint64_t words[]={saved.release,saved.nonce,a.root,a.irta};
    uint8_t digest[32];
    sha256_digest((const uint8_t *)words,sizeof(words),digest);
    observed=a.status;
    stable=true;
    pointers_match=equal_bytes(saved.pointers,digest,32);
    return pointers_match;
}

bool pro121_pair_ready(void) {
    return stable && pointers_match && observed==0x41000000;
}

void pro121_pair_print(void) {
    if(!started) {
        console_write("pro121-vtd: no verified EFI observation, grants=0\n");
        return;
    }
    console_printf("pro121-vtd: v=1 synthetic=%u efi=%x kernel=%x stable=%u pointers_equal=%u expected=%u grants=0\n",
        saved.synthetic,saved.status,(uint64_t)observed,(uint64_t)stable,
        (uint64_t)pointers_match,(uint64_t)pro121_pair_ready());
    console_printf("pro121-vtd-time: start=%u measured=%u exit=%u sampled=%u\n",
        saved.nonce,saved.measured,exited,sampled);
}
