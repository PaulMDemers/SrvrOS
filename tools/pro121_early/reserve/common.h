/* Standalone Q35 test kernel support, one translation unit per image. */
#include <limine.h>
#include <srvros/pmm.h>
#include <srvros/latency.h>
#include <srvros/halt.h>

extern volatile uint64_t limine_base_revision[];
extern volatile struct limine_hhdm_request hhdm_request;
extern volatile struct limine_memmap_request memmap_request;

static void say(const char *s)
{
    while (*s) __asm__ volatile("outb %0, $0xe9" :: "a"(*s++));
}
static _Noreturn void finish(const char *s)
{
    say(s);
    __asm__ volatile("outl %0, $0xf4" :: "a"(16u));
    for (;;) __asm__ volatile("cli; hlt");
}

void console_printf(const char *s, ...) { (void)s; }
void console_write(const char *s) { (void)s; }
void halt_forever(void) { finish("unexpected allocator halt\n"); }
void latency_enter(enum latency_site site) { (void)site; }
void latency_leave(enum latency_site site) { (void)site; }
