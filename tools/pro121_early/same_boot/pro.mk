# Diagnostic-only builds. No dependencies from normal images or install targets.
VP := build/pro121-vtd-pair
VP_SRC := tools/pro121_early/same_boot/pro.mk
VP_FLAGS := -DPRO121_EFI_AGENTS -DPRO121_PROVIDER_HOLD -DPRO121_WAKE_SURVEY -DPRO121_VTD_PAIR -Wframe-larger-than=2048
$(VP)/%.inner: boot/pro121-handoff/agent_%.zig $(wildcard boot/pro121-handoff/*.zig) $(AIR_EFI_PEER_SOURCES) $(ZIG) $(VP_SRC)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall --dep peer_root -Mroot=$< -I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig -femit-bin=$@
$(VP)/%.efi: $(VP)/%.inner boot/pro121-handoff/agent_origin.zig $(ZIG)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall --dep payload -Mroot=boot/pro121-handoff/agent_origin.zig -Mpayload=$< -femit-bin=$@
.SECONDARY: $(VP)/vtd.inner $(VP)/vtd_vector.inner
.PHONY: pro121-pair-efi
pro121-pair-efi: $(VP)/vtd.efi $(VP)/vtd_vector.efi

VP_HEADERS := $(wildcard kernel/diagnostics/pro121_efi_*.h) kernel/diagnostics/pro121_vtd_sample.h kernel/diagnostics/pro121_efi_routes.inc $(VP_SRC) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
$(VP)/%.o: kernel/diagnostics/pro121_efi_%.c $(VP_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(VP_FLAGS) -c $< -o $@
VP_WLAN := build/kernel/src/drivers/bcm43602_probe.c.o
$(VP)/inventory.o: kernel/src/drivers/bcm43602_probe.c $(wildcard kernel/src/drivers/bcm43602*.inc) $(VP_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_VTD_PAIR -c $< -o $@
VP_BASE := $(VP)/import.o $(VP)/pair.o $(VP)/return.o $(P121_EFI)/snapshot.o
$(VP)/native.elf: $(VP_BASE) $(VP)/native.o $(VP)/inventory.o $(P121_EFI)/port.o $(filter-out $(VP_WLAN),$(KERNEL_OBJ)) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(VP)/vm.elf: $(VP_BASE) $(VP)/vm.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
.PHONY: pro121-pair
pro121-pair: pro121-pair-efi $(VP)/native.elf $(VP)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI

$(VP)/test-pro: tools/pro121_early/same_boot/test_pro.c tools/test_bcm43602_probe.c $(VP)/inventory.o kernel/diagnostics/pro121_efi_pair.c kernel/src/drivers/intel_dma_observe.c kernel/src/sha256.c
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_dma_observe.c kernel/src/sha256.c -o $@
.PHONY: test-pro121-pair vm-pro121-pair
test-pro121-pair: $(VP)/test-pro
	@set -e; for n in $$(seq 0 60); do $< $$n; done
	@echo "PASS 61 inventory scenarios, 128 wire mutations, binding and drift checks"
vm-pro121-pair: pro121-pair
	PRO121_VTD_TEST=1 PRO121_SEPARATE_OBSERVER=1 ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --agents relay
