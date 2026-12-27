# Add after the top-level Makefile. Disposable Q35 images only.
SB := tools/pro121_early/same_boot
SB_OUT := build/tests/pro121-same-boot
$(SB_OUT)/preloader.efi: $(SB)/preloader.zig boot/pro121-handoff/prelimine.zig tools/fixtures/air-efi/iommu_loader.zig $(AIR_EFI_PEER_SOURCES) $(AIR_EFI_PEER_TABLES) $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall $(AIR_EFI_PEER_TABLES) --dep loader --dep reader --dep peer_root -Mroot=$< --dep peer_root -Mloader=tools/fixtures/air-efi/iommu_loader.zig -Mreader=boot/pro121-handoff/prelimine.zig -I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig -femit-bin=$@

$(SB_OUT)/keep.elf: KEEP_FLAG := -DSRVROS_AIR_KEEP_BOOT_IOMMU
$(SB_OUT)/keep.elf $(SB_OUT)/default.elf: $(SB)/kernel.c $(SB)/compare.h kernel/diagnostics/pro121_vtd_sample.h $(SB)/fixture.mk kernel/src/limine_requests.c kernel/linker.ld $(AIR_LOADER_IOMMU_TEST)/peer.o $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) $(KEEP_FLAG) -mno-sse -mno-sse2 -c $< -o $@.o
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) $(KEEP_FLAG) -c kernel/src/limine_requests.c -o $@.requests.o
	$(LD) $(LDFLAGS) $@.o $@.requests.o $(AIR_LOADER_IOMMU_TEST)/peer.o -o $@

.PHONY: pro121-same-boot
pro121-same-boot: $(SB_OUT)/preloader.efi $(SB_OUT)/keep.elf $(SB_OUT)/default.elf build/intel-air-peer-preflight/AIRPEER.EFI $(LIMINE_DIR)/BOOTX64.EFI

$(SB_OUT)/test: $(SB)/test.c $(SB)/compare.h kernel/diagnostics/pro121_vtd_sample.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -O2 $< -o $@
.PHONY: test-pro121-same-boot
test-pro121-same-boot: pro121-same-boot $(SB_OUT)/test
	$(SB_OUT)/test

# Same kernel, additional notification marker for external VM observation.
EXIT_OUT := build/tests/pro121-exit
$(EXIT_OUT)/preloader.efi: $(SB)/exit.zig $(SB_OUT)/preloader.efi $(SB)/fixture.mk
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall $(AIR_EFI_PEER_TABLES) --dep loader --dep reader --dep peer_root -Mroot=$< --dep peer_root -Mloader=tools/fixtures/air-efi/iommu_loader.zig -Mreader=boot/pro121-handoff/prelimine.zig -I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig -femit-bin=$@
.PHONY: pro121-exit
pro121-exit: pro121-same-boot $(EXIT_OUT)/preloader.efi
	cp $(SB_OUT)/default.elf $(SB_OUT)/keep.elf $(EXIT_OUT)/
