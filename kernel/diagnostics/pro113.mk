# Private build. Use make -f Makefile -f kernel/diagnostics/pro113.mk pro113-trial
# Build the no-warm-reset comparison in its own tree. Only xHCI differs.
ifeq ($(PRO113_NO_WPR),1)
P113 := build/pro113-no-wpr
P113_USB_FLAGS := -DSRVROS_PRO113_NO_WPR
else
P113 := build/pro113-trial
P113_USB_FLAGS :=
endif
P113_SRC := main monitor gui display_profile drivers/smc drivers/xhci
P113_OBJ := $(addprefix $(P113)/,$(addsuffix .c.o,$(P113_SRC))) $(P113)/pro113.o
P113_BASE := $(filter-out $(addprefix build/kernel/src/,$(addsuffix .c.o,$(P113_SRC))),$(KERNEL_OBJ))
P113_FLAGS := -DSRVROS_PRO113_TRIAL=14 -include kernel/diagnostics/pro113.h
$(P113)/drivers/xhci.c.o: private P113_FLAGS += $(P113_USB_FLAGS)
$(P113)/drivers/smc.c.o: private P113_FLAGS += -DSRVROS_PRO112_BATTERY_INFO -DSRVROS_PRO112_BATTERY_VALUES -DSRVROS_PRO112_BATTERY_DESKTOP
$(P113)/%.c.o: kernel/src/%.c kernel/diagnostics/pro113.h kernel/diagnostics/pro113.mk $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(P113_FLAGS) -c $< -o $@
$(P113)/pro113.o: kernel/diagnostics/pro113.c kernel/diagnostics/pro113.h $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(P113)/srvros.elf: $(P113_OBJ) $(P113_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --strip-debug --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
$(P113)/deskd.o: userspace/deskd/deskd.c $(ZIG) kernel/diagnostics/pro113.mk
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -I $(DESK_WIDGETS_INCLUDE) -DSRVROS_PRO113_TRIAL=14 -c $< -o $@
P113_DESK := $(subst build/userspace/deskd/deskd.c.o,$(P113)/deskd.o,$(DESKD_OBJ))
$(P113)/deskd.elf: $(USER_CRT0_OBJ) $(P113_DESK) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(P113_DESK) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) -o $@
-include $(P113_OBJ:.o=.d) $(P113)/deskd.d
.PHONY: pro113-trial
pro113-trial: $(P113)/srvros.elf $(P113)/deskd.elf $(USER_SHOTWORKER)

.PHONY: test-pro113
test-pro113: $(P113)/test-pro113 $(P113)/test-board
	$(P113)/test-board
	$(P113)/test-pro113 "$(PRO113_DSDT)"
$(P113)/test-pro113: tools/test_pro113.c kernel/diagnostics/pro113.c kernel/diagnostics/pro113.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
$(P113)/test-board: tools/test_display_profile.c kernel/src/display_profile.c kernel/diagnostics/pro113.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(P113_FLAGS) $(filter %.c,$^) -o $@
test-pro113: test-pro113-smc
.PHONY: test-pro113-smc
test-pro113-smc: $(P113)/test-smc
	$<
	$< reject
	$< fault
	$< keys
	$< range
$(P113)/test-smc: tools/test_pro113_smc.c kernel/src/battery_diagnostic.c userspace/widgets/src/battery.c kernel/src/drivers/smc_transport.c kernel/src/drivers/battery_cache.c tools/test_smc_service.c kernel/src/drivers/smc.c kernel/diagnostics/pro113.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include -I userspace/widgets/include $(P113_FLAGS) -DSRVROS_PRO112_BATTERY_INFO -DSRVROS_PRO112_BATTERY_VALUES -DSRVROS_PRO112_BATTERY_DESKTOP $(filter-out tools/test_smc_service.c kernel/src/drivers/smc.c,$(filter %.c,$^)) -Wl,--gc-sections -o $@

test-pro113: test-pro113-usb
.PHONY: test-pro113-usb
test-pro113-usb: $(P113)/test-usb
	$<
$(P113)/test-usb: tools/test_pro113_usb.c kernel/src/drivers/xhci.c kernel/diagnostics/pro113_usb.inc kernel/diagnostics/pro113_trace.inc kernel/diagnostics/pro113.mk $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(P113_USB_FLAGS) -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
