// Single-vCPU disposable KVM test only. Included from a private copy of misc.c.
extern int kvm_guest(void);
extern int pair_case(void);
extern int install_pair(const void *, size_t, size_t, void *);
extern void pair_notify(void);
extern int observe_return(void);
extern int restore_root(void);

static EFI_PHYSICAL_ADDRESS pair_space = 0x1fffffff;
static EFI_EVENT pair_event;

static _Noreturn void pair_end(unsigned int result) {
    if (!restore_root()) result = 8;
    __asm__ volatile ("outl %0,$0xf4" :: "a"(result) : "memory");
    for (;;) __asm__ volatile ("cli; hlt");
}

static void EFIAPI pair_signal(EFI_EVENT event, void *opaque) {
    (void)event;
    (void)opaque;
    pair_notify();
}

static void pair_prepare(void) {
    if (!kvm_guest() || !pair_case()) {
        for (;;) __asm__ volatile ("cli; hlt");
    }
    if (gBS->AllocatePages(AllocateMaxAddress, EfiLoaderData, 6, &pair_space))
        pair_end(3);
    if (gBS->CreateEvent(EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_NOTIFY, pair_signal, NULL, &pair_event))
        pair_end(4);
}

static void pair_start(void) {
    if (efi_desc_ver != 1 || efi_desc_size < sizeof(*efi_mmap) ||
        efi_mmap_size % efi_desc_size) pair_end(5);
    int rc = install_pair(efi_mmap, efi_mmap_size / efi_desc_size,
                          efi_desc_size, (void *)(uintptr_t)pair_space);
    if (rc) pair_end(rc);
}

static __attribute__((noinline)) _Noreturn void pair_after_exit(void) {
    int rc = observe_return();
    pair_end(rc ? rc : 0x21);
}
