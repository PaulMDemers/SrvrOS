# Install refreshed launchers using the verified stage-two compiler.
set -e
cd /out/sdk
chmod +x stage2/cc1
chmod +x stage2/cc1plus
chmod +x stage2/gcc
chmod +x sdk/bin/gas
chmod +x sdk/bin/gld
sdk/bin/gas --version
sdk/bin/gld --version
stage2/gcc -DSRVRPORTS -DSRVROS_GCC14 -DSRVROS_GNU_CXX -DSRVROS_DESKTOP -o gcc.new port/driver.c
./gcc.new --version
cp gcc.new stage2/g++
chmod +x stage2/g++
mv gcc.new stage2/gcc
stage2/gcc --version
echo GCC_DISK_READY
