#include "srvrdbg.h"
#include <stdio.h>

static int multiply(int factor, int n) {
    DBG_ENTER(DBG_INT(factor), DBG_INT(n));
    int product = factor * n;
    DBG_POINT(DBG_INT(product));
    DBG_LEAVE();
    return product;
}

int main(void) {
    const char *label = "answer";
    int total = 0;
    DBG_ENTER(DBG_STR(label), DBG_INT(total));
    for (int i = 1; i <= 3; ++i) {
        DBG_POINT(DBG_INT(i), DBG_INT(total));
        total += multiply(7, i);
    }
    DBG_POINT(DBG_INT(total));
    printf("%s = %d\n", label, total);
    DBG_LEAVE();
    return total == 42 ? 0 : 1;
}
