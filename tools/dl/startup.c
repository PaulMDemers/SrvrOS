#include <dlfcn.h>
#include <stdio.h>
extern int price_cents(int, int, int);
extern int unit_scale;
static unsigned events;
void record_event(int n) { events = 10 * events + n; }
__attribute__((constructor)) static void before_main(void) {
    if (events == 12 && unit_scale == 100 && price_cents(2, 3, 50) == 700)
        record_event(5);
}
int main(void) {
    if (events != 125 || dlsym(RTLD_DEFAULT, "unit_scale") != &unit_scale) return 1;
    puts("startup: dependencies ready before main");
    return 0;
}
