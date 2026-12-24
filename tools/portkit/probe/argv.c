#include <stdio.h>
#if !defined(ARG1) || !defined(ARG18)
#error incomplete argument list
#endif
int main(void) {
    puts("LONG_ARGV_OK");
    return 0;
}
