# The parent gitlinks select all in-tree build dependencies. Additional
# upstream checkouts supply the protocol header and two archive codecs.
set -e
export PATH=/fat/bin:/
work=/devkit
case "x$1" in xsingle) work=/out ;; x) ;; *) exit 2 ;; esac
cd $work/os
git rev-parse HEAD
git submodule update --init userspace/apps
git submodule update --init userspace/widgets
git submodule update --init --directory=/out/ports ports
cd $work/os/userspace/apps
git rev-parse HEAD
cd $work/os/userspace/widgets
git rev-parse HEAD
cd /out/ports
git rev-parse HEAD
git hash-object upstream/gcc/gcc-core-4.2.4.tar.bz2
git hash-object upstream/gdb/gdb-7.6.2.tar.bz2
git hash-object upstream/python3/Python-3.10.19.tar.xz
git submodule update --init upstream/cjson
git submodule update --init upstream/linenoise
git submodule update --init upstream/zlib
git submodule update --init upstream/lua
git submodule update --init upstream/awk
cd /out/ports/upstream/cjson
git rev-parse HEAD
cd /out/ports/upstream/linenoise
git rev-parse HEAD
cd /out/ports/upstream/zlib
git rev-parse HEAD
cd /out/ports/upstream/lua
git rev-parse HEAD
cd /out/ports/upstream/awk
git rev-parse HEAD
cd $work
git clone --revision=3a0526b700e356f0eac1b71a77697b3fd1c707a3 https://github.com/limine-bootloader/limine-protocol.git protocol
git clone --revision=1ea1ac188ad4b9cb662e3f8314673c63df95a589 https://github.com/libarchive/bzip2.git bzip2
git clone --revision=52f2742ffcc8e19ad8fed94c03b8b16337b28bd0 https://github.com/tukaani-project/xz-embedded.git xz
cd $work/protocol
git rev-parse HEAD
cd $work/bzip2
git rev-parse HEAD
cd $work/xz
git rev-parse HEAD
echo NATIVE_FETCH_READY
