#include <stdio.h>
extern int answer(void);
int main(void) {
    if (answer() != 42) return 1;
    puts("SDK_LINK_OK");
    return 0;
}
