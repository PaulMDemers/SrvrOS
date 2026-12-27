# Independent SDK probes for explicit dlopen and link-time dependencies.
DL_BUILD := build/dynamic
DL_COMPILE = $(CC) $(filter-out -g -MMD -MP -I shared/include userspace/lib/include,$(USER_CFLAGS)) -I$(USER_SYSROOT)/include -fPIC
DL_SHARED = $(LD) -m elf_x86_64 -shared -z now -z relro -z max-page-size=4096
DL_PROBES := $(addprefix $(DL_BUILD)/,dlprobe startup startup-missing consumer.so broken.so)
$(DL_BUILD)/%.o: tools/dl/%.c $(USER_SYSROOT)/.ready tools/dl/build.mk
	mkdir -p $(@D)
	$(DL_COMPILE) -c $< -o $@

$(DL_BUILD)/libscale.so: $(DL_BUILD)/scale.o
	$(DL_SHARED) --hash-style=gnu -soname libscale.so $< -o $@

$(DL_BUILD)/libprices.so: $(DL_BUILD)/prices.o $(DL_BUILD)/libscale.so
	$(DL_SHARED) --hash-style=sysv -soname libprices.so -rpath '$$ORIGIN/lib' $^ -o $@

$(DL_BUILD)/consumer.so: $(DL_BUILD)/consumer.o
	$(DL_SHARED) $< -o $@

$(DL_BUILD)/broken.so: $(DL_BUILD)/broken.o $(DL_BUILD)/libprices.so
	$(DL_SHARED) $^ -o $@

$(DL_BUILD)/startup: $(DL_BUILD)/startup.o $(DL_BUILD)/libprices.so $(DL_BUILD)/libscale.so
	$(LD) @$(USER_SYSROOT)/dynamic-link.rsp -rpath /fat/apps/invoice.app:/fat/apps/invoice.app/lib \
	    --export-dynamic-symbol=record_event $^ -o $@

$(DL_BUILD)/startup-missing: $(DL_BUILD)/startup.o $(DL_BUILD)/libprices.so $(DL_BUILD)/libscale.so
	$(LD) @$(USER_SYSROOT)/dynamic-link.rsp -rpath /fat/apps/invoice.app/missing $^ -o $@

$(DL_BUILD)/dlprobe: $(DL_BUILD)/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $< $(USER_LIB_A) -o $@

.PHONY: dynamic-probes test-dynamic-link
dynamic-probes: $(DL_PROBES)
test-dynamic-link: dynamic-probes $(IMAGE)
	$(PYTHON) tools/dynamic_link.py --build $(DL_BUILD) --iso $(IMAGE) $(DL_FLAGS)

# Exercise one shared C++ runtime across the executable and its plugins.
DL_CXX_SHARED = $(LD) @$(SDK_CXX_SHARED)
$(DL_BUILD)/quote.o $(DL_BUILD)/exceptions.o $(DL_BUILD)/cxx_start.o: $(DL_BUILD)/%.o: tools/dl/%.cc $(SDK_CXX_RSP)
	mkdir -p $(@D)
	$(CXX) @$(SDK_CXX_RSP) -O1 -fPIC -c $< -o $@

$(DL_BUILD)/libquote.so: $(DL_BUILD)/quote.o $(SDK_CXX_SHARED)
	$(DL_CXX_SHARED) -soname libquote.so $< -o $@

$(DL_BUILD)/exceptions: $(DL_BUILD)/exceptions.o $(SDK_CXX_LINK)
	$(LD) $< @$(SDK_CXX_LINK) -o $@

$(DL_BUILD)/cxx-start: $(DL_BUILD)/cxx_start.o $(DL_BUILD)/libquote.so $(SDK_CXX_DYNAMIC)
	$(LD) $< @$(SDK_CXX_DYNAMIC) --export-dynamic-symbol=quote_event --export-dynamic-symbol=quote_sequence -rpath '$$ORIGIN' $(DL_BUILD)/libquote.so -o $@

.PHONY: cxx-dynamic-probes test-cxx-dynamic
cxx-dynamic-probes: $(DL_BUILD)/exceptions $(DL_BUILD)/cxx-start
test-cxx-dynamic: cxx-dynamic-probes $(IMAGE)
	$(PYTHON) tools/mk_exfat_image.py $(DL_BUILD)/cxx.exfat exceptions=$(DL_BUILD)/exceptions cxx-start=$(DL_BUILD)/cxx-start libquote.so=$(DL_BUILD)/libquote.so
	$(PYTHON) tools/cxx_sdk_smoke.py --disk $(DL_BUILD)/cxx.exfat --iso $(IMAGE) $(DL_FLAGS) \
	    --probe exceptions "exceptions: cross-library catch, TLS isolation and deferred unload passed"
	$(PYTHON) tools/cxx_sdk_smoke.py --disk $(DL_BUILD)/cxx.exfat --iso $(IMAGE) $(DL_FLAGS) \
	    --probe cxx-start "startup: TLS, local static and global destruction passed"
