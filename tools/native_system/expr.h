/* Signed 64-bit arithmetic for expr without compiler overflow builtins. */
static int sub_checked(long a, long b, long *out) {
    *out = (unsigned long)a - (unsigned long)b;
    return ((a ^ b) & (a ^ *out)) < 0;
}
static int mul_checked(long a, long b, long *out) {
    unsigned long x = a < 0 ? 0UL - a : a;
    unsigned long y = b < 0 ? 0UL - b : b;
    unsigned long limit = (1UL << 63) - ((a ^ b) >= 0);
    if (x && y > limit / x) return 1;
    *out = (unsigned long)a * b;
    return 0;
}
#define __builtin_sub_overflow sub_checked
#define __builtin_mul_overflow mul_checked
