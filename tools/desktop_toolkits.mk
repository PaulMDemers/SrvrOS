# The ordinary live disk and installer share this payload. Small device
# volumes and self-hosting rebuilds retain their own explicit bundle sets.
DESKTOP_TOOLKITS ?= auto
TOOLKIT_DIR := build/desktop-toolkits
# Refresh a staged client when its in-tree sources change. An unstaged
# build still follows the explicit port bootstrap described in docs/wayland.md.
QT_EDITOR_ELF := build/qt/native/target/bin/srvros_editor.elf
QT_VIEWER_ELF := build/qt/native/target/bin/srvros_viewer.elf
# A widgets reconfiguration can leave a stale viewer ELF in the output directory.
# Require both the staged binary and a target in the active Qt configuration.
ifneq ($(wildcard $(QT_VIEWER_ELF)),)
ifneq ($(shell grep -s -m1 '^build srvros_viewer:' build/qt/native/target/build.ninja),)
TOOLKIT_VIEWER := $(QT_VIEWER_ELF)
endif
endif
ifneq ($(wildcard $(QT_EDITOR_ELF)),)
QT_HOST_PREFIX ?= $(CURDIR)/build/qt/host/usr
ifneq ($(wildcard $(QT_HOST_PREFIX)/bin/ninja),)
$(QT_EDITOR_ELF) $(TOOLKIT_VIEWER): private export PATH := $(QT_HOST_PREFIX)/bin:$(PATH)
$(QT_EDITOR_ELF) $(TOOLKIT_VIEWER): private export LD_LIBRARY_PATH := $(QT_HOST_PREFIX)/lib/x86_64-linux-gnu$(if $(LD_LIBRARY_PATH),:$(LD_LIBRARY_PATH))
endif
# SDK staging replaces the entire sysroot. Do not let a parallel Ninja
# compile start until both the C++ headers and link response are ready.
$(QT_EDITOR_ELF): userspace/lib/include/srvros/document_state.h userspace/qt/editor.cpp userspace/qt/platform.h userspace/qt/document_picker.h \
    userspace/wayland/document_drop.h userspace/qt/document_identity.h userspace/lib/include/srvros/document_selection.h shared/include/srvros/document_identity.h userspace/wayland/toolkit_fonts.h userspace/lib/include/srvros/document_dialog.h | $(SDK_CXX_LINK)
	ninja -C build/qt/native/target -j2 srvros_editor $(if $(TOOLKIT_VIEWER),srvros_viewer)
ifneq ($(TOOLKIT_VIEWER),)
# Serialize Ninja invocations in the same Qt build tree under parallel make.
$(QT_VIEWER_ELF): userspace/qt/viewer.cpp userspace/qt/platform.h userspace/wayland/toolkit_fonts.h \
    userspace/wayland/document_drop.h userspace/qt/document_identity.h userspace/lib/include/srvros/document_selection.h shared/include/srvros/document_identity.h userspace/lib/include/srvros/desk_clipboard_formats.h | $(QT_EDITOR_ELF) $(SDK_CXX_LINK)
	ninja -C build/qt/native/target -j2 srvros_viewer
endif
endif
TOOLKIT_PORTS := build/gtk3/prefix/lib/libgtk-3.a build/gtk3/prefix/share/glib-2.0/schemas/gschemas.compiled \
    $(QT_EDITOR_ELF) $(TOOLKIT_VIEWER) build/wayland/lib/libwayland-server.a \
    build/wayland/lib/libffi.a build/wayland/lib/xdg.o
TOOLKIT_MISSING := $(filter-out $(wildcard $(TOOLKIT_PORTS)),$(TOOLKIT_PORTS))
ifeq ($(DESKTOP_TOOLKITS),auto)
TOOLKIT_ENABLED := $(if $(TOOLKIT_MISSING),0,1)
else ifeq ($(DESKTOP_TOOLKITS),1)
TOOLKIT_ENABLED := 1
else ifeq ($(DESKTOP_TOOLKITS),0)
TOOLKIT_ENABLED := 0
else
$(error DESKTOP_TOOLKITS must be auto, 0 or 1)
endif

# Invalidate both images when the choice changes, including 1 -> 0 -> 1.
.PHONY: FORCE_TOOLKIT_CONFIG
$(TOOLKIT_DIR)/enabled: FORCE_TOOLKIT_CONFIG
	@mkdir -p $(@D)
	@echo $(TOOLKIT_ENABLED) $(if $(TOOLKIT_VIEWER),viewer) > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv $@.tmp $@

$(EXFAT_IMAGE) build/srvros.ext4: $(TOOLKIT_DIR)/enabled
ifeq ($(TOOLKIT_ENABLED),1)
$(EXFAT_IMAGE) build/srvros.ext4: $(TOOLKIT_DIR)/editors.valid
$(EXFAT_IMAGE) build/srvros.ext4: private DEV_ARGS += --toolkit-fonts --bundle=$(TOOLKIT_DIR)/GtkEditor.app --bundle=$(TOOLKIT_DIR)/QtEditor.app \
    $(if $(TOOLKIT_VIEWER),--bundle=$(TOOLKIT_DIR)/ImageViewer.app)
endif

$(TOOLKIT_DIR)/editors.valid: $(TOOLKIT_DIR)/enabled tools/desktop_toolkits.mk tools/wayland_bundles.py tools/pack_runtime_elf.py \
    $(wildcard userspace/wayland/*.h userspace/gtk/*.[ch] userspace/lib/assets/fonts/DejaVu*.ttf userspace/lib/assets/fonts/LICENSE-DejaVu.txt) \
    $(addprefix userspace/wayland/,bridge.c clipboard.c dialog_service.c drag.c runtime.c outputs.c) \
    $(wildcard build/gtk3/prefix/lib/*.a build/gtk3/prefix/lib/pkgconfig/*.pc build/wayland/include/*.h) \
    build/userspace/desktop_runtime/libdeskruntime.a build/userspace/widgets/libdeskwidgets.a $(USER_SYSROOT)/.ready build/tools/srvapp-host$(HOST_EXE) \
    $(if $(TOOLKIT_MISSING),missing-toolkit-ports,$(TOOLKIT_PORTS))
	@mkdir -p $(@D)
	$(PYTHON) tools/wayland_bundles.py $(@D) --shared-fonts $(if $(TOOLKIT_VIEWER),--viewer) --inspector build/tools/srvapp-host$(HOST_EXE)
	touch $@

.PHONY: missing-toolkit-ports
missing-toolkit-ports:
	@echo "Missing $(TOOLKIT_MISSING). Build the toolkit ports as described in docs/wayland.md." >&2
	@exit 1
