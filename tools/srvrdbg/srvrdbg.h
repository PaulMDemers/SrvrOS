#ifndef SRVRDBG_H
#define SRVRDBG_H

/* Opt in with -DSRVRDBG and link srvrdbg.c. An instrumented function
 * enters once, may stop at any number of points, then leaves once. */
#ifdef SRVRDBG
enum srvrdbg_type { SRVRDBG_SIGNED, SRVRDBG_UNSIGNED, SRVRDBG_REAL, SRVRDBG_STRING };
struct srvrdbg_value {
    const char *name;
    enum srvrdbg_type type;
    union {
        long long integer;
        unsigned long long natural;
        double real;
        const char *text;
    } data;
};

void srvrdbg_visit(const char *file, int line, const char *function,
                   int enter, const struct srvrdbg_value *values, unsigned count);
void srvrdbg_leave(const char *function);

#define DBG_INT(x)  { #x, SRVRDBG_SIGNED,   { .integer = (x) } }
#define DBG_UINT(x) { #x, SRVRDBG_UNSIGNED, { .natural = (x) } }
#define DBG_REAL(x) { #x, SRVRDBG_REAL,     { .real = (x) } }
#define DBG_STR(x)  { #x, SRVRDBG_STRING,   { .text = (x) } }

/* A leading dummy value allows an empty list in standard C99. */
#define SRVRDBG_VISIT(enter, ...) do { \
    const struct srvrdbg_value srvrdbg_values_[] = { {0}, __VA_ARGS__ }; \
    srvrdbg_visit(__FILE__, __LINE__, __func__, (enter), srvrdbg_values_ + 1, \
                  sizeof(srvrdbg_values_) / sizeof(srvrdbg_values_[0]) - 1); \
} while (0)
#define DBG_ENTER(...) SRVRDBG_VISIT(1, __VA_ARGS__)
#define DBG_POINT(...) SRVRDBG_VISIT(0, __VA_ARGS__)
#define DBG_LEAVE() srvrdbg_leave(__func__)

#else
#define DBG_ENTER(...) ((void)0)
#define DBG_POINT(...) ((void)0)
#define DBG_LEAVE() ((void)0)
#endif
#endif
