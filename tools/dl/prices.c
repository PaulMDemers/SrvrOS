extern int unit_scale;
extern void record_event(int) __attribute__((weak));
static int ready;
__attribute__((constructor)) static void start(void) {
    ready = unit_scale == 100;
    if (record_event) record_event(2);
}
__attribute__((destructor)) static void stop(void) {
    if (record_event) record_event(3);
}
int price_cents(int units, int dollars, int cents) {
    return ready ? units * (unit_scale * dollars + cents) : -1;
}
