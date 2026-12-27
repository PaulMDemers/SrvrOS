# The RAM disk fits only one complete USB export.
set -e
cd /build/sdk/system
test -f mkiso
test -f ../kernel/srvros.elf
rm -f srvros.img
./mkiso usb
