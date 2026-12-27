# Build the developer-only Limine variant with the live SDK. Keep the stock
# EFI app in system/ for subsequent standalone image builds.
set -e
export PATH=/fat/bin:/
cd /build/sdk/nasm
gmake -r CC=/fat/bin/cc
cd /build/sdk/uefi
gmake -r CC=/fat/bin/cc
cc -mno-sse -I. -Iinc -Ilibc-compat -I../kernel/kernel/include -DUEFI -DCOM_OUTPUT=1 -DE9_OUTPUT=1 -c -o selector.o /out/srvros-work/selector.c
mv boot.o direct.o
mv selector.o boot.o
mv ../system/BOOTX64.EFI direct.efi
./pe64
mv ../system/BOOTX64.EFI /build/selector.efi
mv direct.efi ../system/BOOTX64.EFI
mv direct.o boot.o
