/* Q35 guest only. The adapter links to synthetic register pages, time,
 * aliases and firmware. It has no native PCI or wake writer. */
#include <limine.h>
#include <stdint.h>
extern int pro121_pat_vm(unsigned,char *);
extern volatile struct limine_executable_cmdline_request executable_cmdline_request;
static _Noreturn void stop(unsigned code,const char *s) {
    while(*s)__asm__ volatile("outb %0,$0xe9"::"a"(*s++));
    __asm__ volatile("outl %0,$0xf4"::"a"(code));
    for(;;)__asm__ volatile("cli; hlt");
}
#define assert(x) do { if(!(x))stop(17,"FAIL " #x "\n"); } while(0)

_Noreturn void pro121_stream_failure(const char *why) {
    stop(17,why);
}

static uint32_t fw(unsigned selector,unsigned bytes) {
    __asm__ volatile("outw %w0,%w1"::"a"(selector),"d"(0x510));
    uint32_t value=0;
    for(unsigned i=0;i<bytes;i++) {
        uint8_t b;
        __asm__ volatile("inb %w1,%0":"=a"(b):"d"(0x511));
        value|=(uint32_t)b<<(8*i);
    }
    return value;
}

_Noreturn void pro121_pat_vm_start(void) {
    uint32_t a,b,c,d;
    __asm__ volatile("cli; cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    if(!(c>>31))for(;;)__asm__ volatile("hlt");
    assert(fw(0,4)==0x554d4551 && fw(5,2)==1);
    uint64_t mode;
    __asm__ volatile("mov %%cr4,%0":"=r"(mode));
    __asm__ volatile("mov %0,%%cr4"::"r"(mode|0x600):"memory");
    __asm__ volatile("mov %%cr0,%0":"=r"(mode));
    __asm__ volatile("mov %0,%%cr0"::"r"((mode&~12ull)|65538):"memory");
    assert(executable_cmdline_request.response);
    char *arg=executable_cmdline_request.response->cmdline;
    assert(arg);
    unsigned which=0;
    for(unsigned i=0;i<4;i++) {
        assert(arg[i]>='0' && arg[i]<='9');
        which=10*which+arg[i]-'0';
    }
    assert(arg[4]==' ' && which<=1717);
    assert(!pro121_pat_vm(which,arg+5));
    if(which>=100)stop(18,"REFUSED PAT observation, wake cleanup verified\n");
    stop(16,"PASS 8 read-only PAT loads, wake cleanup verified\n");
}
