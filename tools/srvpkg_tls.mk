# The verified SrvrPorts staging recipe selects the Mbed TLS translation units.
# Build these same units for the host verifier and the freestanding guest.
units := $(shell awk '/^\/devkit\/sdk\/bin\/cc / {print $$NF}' $(src)/build.sh)
ifeq ($(filter library/srvr_platform.c,$(units)),)
$(error Missing SrvrPorts Mbed TLS platform unit)
endif
objects := $(patsubst library/%.c,$(out)/%.o,$(units))

$(out)/libtls.a: $(objects)
	$(RM) $@
	$(AR) rcs $@ $^

$(out)/%.o: $(src)/library/%.c $(src)/.ready tools/srvpkg_tls.mk $(sdk)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(src)/include -I$(src)/library -c $< -o $@
