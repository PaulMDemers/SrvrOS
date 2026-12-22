# Use with make -f Makefile -f tools/pro121_combined.mk vm-pro121-combined
COMBINED := build/pro121-combined
COMBINED_FLAGS := -DSRVROS_PRO121_COMBINED_VM
COMBINED_ARCH := gdt fpu irq
COMBINED_KERNEL := $(filter-out $(addprefix build/kernel/src/arch/x86_64/,$(addsuffix .c.o,$(COMBINED_ARCH))),$(P121_GUEST_KERNEL))
COMBINED_OBJ := $(addprefix $(COMBINED)/,window.o scheduler.o process.o gdt.o fpu.o irq.o)
$(COMBINED_OBJ): Makefile tools/pro121_combined.mk kernel/src/arch/x86_64/pro121_cpu.h kernel/diagnostics/pro121_process_vm.h $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
$(COMBINED)/window.o: kernel/diagnostics/pro121_window_vm.c kernel/src/memory/vmm.c $(wildcard kernel/src/memory/vmm*.inc kernel/diagnostics/pro121_efi_*.h kernel/diagnostics/pro121_schedule*.inc)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(COMBINED_FLAGS) $(P121_GUEST_FLAGS) -DSRVROS_PRO121_SCHEDULE_VM -Wframe-larger-than=2048 -c $< -o $@
$(COMBINED)/scheduler.o: kernel/diagnostics/pro121_schedule_vm.c kernel/src/scheduler.c $(wildcard kernel/src/*.inc kernel/src/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(COMBINED_FLAGS) $(P121_GUEST_FLAGS) -DSRVROS_PRO121_SCHEDULE_VM -c $< -o $@
$(COMBINED)/process.o: kernel/diagnostics/pro121_process_vm.c kernel/src/process.c $(wildcard kernel/src/*.inc kernel/src/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(COMBINED_FLAGS) $(P121_GUEST_FLAGS) -DSRVROS_PRO121_PROCESS_VM -c $< -o $@
$(COMBINED)/%.o: kernel/src/arch/x86_64/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(COMBINED_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(COMBINED)/srvros.elf: $(COMBINED_OBJ) $(P121_SCHEDULE)/user.o $(P121_WINDOW)/fault.o $(P121_EFI)/snapshot.o $(COMBINED_KERNEL) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_window_vm_start --wrap=pmm_alloc_frames_above_tagged --wrap=isr_dispatch --wrap=irq_dispatch --wrap=uacpi_notify_all $(addprefix --wrap=,$(P121_SEAMS)) $(filter %.o,$^) -o $@
.PHONY: vm-pro121-combined
vm-pro121-combined: $(COMBINED)/srvros.elf $(LIMINE_DIR)/BOOTX64.EFI
	bash tools/pro121_window_vm.sh --combined
