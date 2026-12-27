/* A data export, a weak host callback and a dependency constructor. */
extern void record_event(int) __attribute__((weak));
int unit_scale;
__attribute__((constructor)) static void start(void) {
    unit_scale = 100;
    if (record_event) record_event(1);
}
__attribute__((destructor)) static void stop(void) {
    if (record_event) record_event(4);
}
