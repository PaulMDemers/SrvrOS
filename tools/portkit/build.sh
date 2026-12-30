# From a live shell after the native source fetch.
set -e
export PATH=/fat/bin:/
work=/devkit
layout=-DDUAL_WORKSPACE
layout_arg=$1
case "x$1" in
    xbootstrap) work=/out; layout="-DSINGLE_WORKSPACE -DPERSISTENT_BUILD"; layout_arg=single ;;
    xsingle) work=/out; layout=-DSINGLE_WORKSPACE ;;
    x) ;;
    *) exit 2 ;;
esac
sh $work/os/tools/portkit/unpack/build.sh "$layout_arg"
# Opt-in heap for parsers and compilers with many live allocations.
cd /build
cp $work/os/tools/devkit/heap.inc devkit_heap.inc
cp $work/os/tools/devkit/lock.h devkit_lock.h
echo '#include "compat.h"' > live-alloc.c
cat $work/os/userspace/lib/src/posix_alloc.c >> live-alloc.c
cc -I. -I/out/ports/srvros/tinycc/bootstrap -DSRVROS_DEVKIT_HEAP -Dboot_cas=port_heap_cas -Dboot_exchange=port_heap_exchange -r -o devkit-alloc.o live-alloc.c $work/os/tools/portkit/heap-lock.S
# Give large tools the developer ELF layout. Linking above the ordinary
# stack moves it up, leaving room for the interpreter's growing heap.
# Reuse the onboard SDK and keep the normal /fat/bin/cc unchanged.
mkdir -p /build/portkit-bin
cd /build/sdk/bootstrap/tinycc
cc -I. -DSRVROS_BIG_HEAP -c -o /build/portkit-bin/libtcc.o libtcc.c
cc -I. -DSRVROS_DEVKIT -DSRVROS_ARCHIVES -o /build/portkit-bin/cc cc.c /build/portkit-bin/libtcc.o tccpp.c tccgen.c tccelf.c tccrun.c x86_64-gen.c x86_64-link.c i386-asm.c tccasm.c
/build/portkit-bin/cc --version
cd $work/os
cc $layout -Ikernel/include -I/out/ports/srvros/portkit -o /build/srvrports tools/portkit/srvrports.c kernel/src/sha256.c
/build/srvrports list
