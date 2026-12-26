# Disposable Q35 fixture only. Invoke after the main Makefile.
RS := tools/pro121_early/reserve
RO := build/tests/pro121-reserve
$(RO)/peer: $(RS)/../ssd_context_fixture.c kernel/diagnostics/intel_peer_dma_tables.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready $(RS)/fixture.mk
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include -Ishared/include -I$(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@.emit
	$@.emit peer >$@.tmp && mv $@.tmp $@

$(RO)/%.efi: $(RS)/preloader.zig $(RS)/firmware.zig $(RO)/peer $(RS)/fixture.mk $(AIR_EFI_PEER_SOURCES) $(ZIG)
	printf %s '$*' >$@.case
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall --dep scenario --dep tree --dep peer_root -Mroot=$< -Mscenario=$@.case -Mtree=$(RO)/peer -I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig -femit-bin=$@

$(RO)/%.elf: $(RS)/%.c $(RS)/common.h $(RO)/peer $(RS)/fixture.mk kernel/src/limine_requests.c kernel/src/memory/pmm.c kernel/src/memory/pmm_boot_dma.h kernel/linker.ld $(ZIG)
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) -mno-sse -mno-sse2 -c $< -o $@.o
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) -mno-sse -mno-sse2 -c kernel/src/memory/pmm.c -o $@.pmm.o
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) -c kernel/src/limine_requests.c -o $@.requests.o
	$(LD) $(LDFLAGS) $@.o $@.pmm.o $@.requests.o -o $@

.PHONY: pro121-reserve-guest
pro121-reserve-guest: $(RO)/guest.elf $(RO)/held.efi $(RO)/gap.efi $(RO)/changed.efi $(RO)/reserved.efi $(RO)/child.efi $(RO)/context.efi $(LIMINE_DIR)/BOOTX64.EFI

.PHONY: pro121-firmware-guest
pro121-firmware-guest: $(RO)/firmware.elf $(RO)/firmware.efi $(LIMINE_DIR)/BOOTX64.EFI
