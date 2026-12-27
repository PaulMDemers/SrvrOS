set -e
export PATH=/fat/bin:/
cd /devkit/sdk
echo ignored >/dev/null
echo ignored >>/dev/null
cat </dev/null >/dev/null
cc -o output output.c
./output create
echo '#define ANSWER 41' > answer.h
gmake
./answer
echo '#define ANSWER 42' > answer.h
gmake -W answer.h
./answer
cc -shared -o add.so test_dlfcn_module.c
cc -shared -o client.so test_dlfcn_client.c add.so
cc -shared -o plugin.so test_dlfcn_client.c
cc -o dltest test_dlfcn_guest.c
./dltest /devkit/sdk/add.so /devkit/sdk/client.so /devkit/sdk/plugin.so
cc -DARG1 -DARG2 -DARG3 -DARG4 -DARG5 -DARG6 -DARG7 -DARG8 -DARG9 -DARG10 -DARG11 -DARG12 -DARG13 -DARG14 -DARG15 -DARG16 -DARG17 -DARG18 -o argv argv.c
./argv
cc -DSRVRDBG -o demo /devkit/sdk/demo.c srvrdbg.c
