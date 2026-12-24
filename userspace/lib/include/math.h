#ifndef SRVROS_POSIX_MATH_H
#define SRVROS_POSIX_MATH_H

#ifdef __TINYC__
/* TinyCC 0.9.27 has no GCC floating-point builtins. Constant folding
 * a finite product gives the IEEE positive infinity for each format. */
#define HUGE_VAL (1e300 * 1e300)
#define HUGE_VALF (1e30F * 1e30F)
#define HUGE_VALL (1e4900L * 1e4900L)
#define INFINITY HUGE_VALF
#define NAN (((union { unsigned u; float f; }){0x7fc00000u}).f)
#else
#define HUGE_VAL (__builtin_huge_val())
#define HUGE_VALF (__builtin_huge_valf())
#define HUGE_VALL (__builtin_huge_vall())
#define INFINITY (__builtin_huge_valf())
#define NAN (__builtin_nanf(""))
#endif

#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4

#ifdef __TINYC__
#define signbit(v) (((union { double d; unsigned long bits; }){(double)(v)}).bits >> 63)
#define fpclassify(v) (isnan(v) ? FP_NAN : isinf(v) ? FP_INFINITE : (v) == 0 ? FP_ZERO : \
    ((v) < 0 ? -(v) : (v)) < (sizeof(v) == sizeof(float) ? 0x1p-126L : \
    sizeof(v) == sizeof(double) ? 0x1p-1022L : 0x1p-16382L) ? FP_SUBNORMAL : FP_NORMAL)
#else
#define fpclassify(value) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, (value))
#define signbit(value) __builtin_signbit(value)
#endif
#define isnan(value) ((value) != (value))
#define isinf(value) (!isnan(value) && isnan((value) - (value)))
#define isfinite(value) (!isnan(value) && !isinf(value))
#define isnormal(value) (fpclassify(value) == FP_NORMAL)

#define isgreater(left, right) (!isnan(left) && !isnan(right) && (left) > (right))
#define isgreaterequal(left, right) (!isnan(left) && !isnan(right) && (left) >= (right))
#define isless(left, right) (!isnan(left) && !isnan(right) && (left) < (right))
#define islessequal(left, right) (!isnan(left) && !isnan(right) && (left) <= (right))
#define islessgreater(left, right) (!isnan(left) && !isnan(right) && (left) != (right))
#define isunordered(left, right) (isnan(left) || isnan(right))

#ifdef __cplusplus
extern "C" {
#endif

double copysign(double magnitude, double sign);
double hypot(double x, double y);
double fabs(double value);
float fabsf(float value);
long double fabsl(long double value);
double floor(double value);
float floorf(float value);
long double floorl(long double value);
double ceil(double value);
float ceilf(float value);
long double ceill(long double value);
double trunc(double value);
float truncf(float value);
long double truncl(long double value);
double round(double value);
float roundf(float value);
long double roundl(long double value);
long long llround(double value);
long lrint(double value);
double nearbyint(double value);
float nearbyintf(float value);
double fmod(double left, double right);
float fmodf(float left, float right);
long double fmodl(long double left, long double right);
double sqrt(double value);
float sqrtf(float value);
long double sqrtl(long double value);
double sin(double value);
float sinf(float value);
long double sinl(long double value);
double cos(double value);
float cosf(float value);
void sincosf(float value, float *sine, float *cosine);
float hypotf(float x, float y);
long double cosl(long double value);
double tan(double value);
float tanf(float value);
float tanhf(float value);
long double tanl(long double value);
double atan(double value);
float atanf(float value);
long double atanl(long double value);
double atan2(double y, double x);
float atan2f(float y, float x);
long double atan2l(long double y, long double x);
double asin(double value);
float asinf(float value);
long double asinl(long double value);
double acos(double value);
float acosf(float value);
long double acosl(long double value);
double exp(double value);
float expf(float value);
float expm1f(float value);
long double expl(long double value);
double exp2(double value);
double log(double value);
float logf(float value);
long double logl(long double value);
double log2(double value);
float log2f(float value);
long double log2l(long double value);
double log10(double value);
float log10f(float value);
long double log10l(long double value);
double pow(double base, double exponent);
float powf(float base, float exponent);
long double powl(long double base, long double exponent);
double ldexp(double value, int exponent);
float ldexpf(float value, int exponent);
long double ldexpl(long double value, int exponent);
double scalbn(double value, int exponent);
double frexp(double value, int *exponent);
float frexpf(float value, int *exponent);
long double frexpl(long double value, int *exponent);
double modf(double value, double *iptr);
float modff(float value, float *iptr);
double nextafter(double from, double to);
float nextafterf(float from, float to);

#ifdef __cplusplus
}
#endif

#endif
