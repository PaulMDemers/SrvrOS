// Only for the disposable Q35/KVM mapping tests.
static void number(uint64_t n)
{
    for (int shift = 60; shift >= 0; shift -= 4) {
        unsigned char digit = "0123456789abcdef"[(n >> shift) & 15];
        __asm__ volatile("outb %0,$0xe9" :: "a"(digit));
    }
    __asm__ volatile("outb %0,$0xe9" :: "a"((unsigned char)' '));
}

int kvm_guest(void)
{
    uint32_t b,c,d;
    cpuid(1, &b, &c, &d);
    if (!(c >> 31)) return 0;
    cpuid(0x40000000, &b, &c, &d);
    return b == 0x4b4d564b && c == 0x564b4d56 && d == 0x4d;
}
