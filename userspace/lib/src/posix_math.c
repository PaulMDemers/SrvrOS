#include <math.h>
#include <stdint.h>

#define SRV_PI 3.14159265358979323846264338327950288
#define SRV_HALF_PI 1.57079632679489661923132169163975144
#define SRV_QUARTER_PI 0.78539816339744830961566084581987572
#define SRV_LN2 0.693147180559945309417232121458176568
#define SRV_LN10 2.30258509299404568401799145468436421
#define SRV_E 2.71828182845904523536028747135266250
#define SRV_INT_LIMIT 9223372036854775808.0

static double srv_nan(void) {
    return __builtin_nan("");
}

/* floor((2/pi) * 2^1280), least significant limb first. The extra bits
   beyond the largest binary64 exponent preserve the fractional product. */
static const uint64_t two_over_pi[] = {
    UINT64_C(0xf0cfbc209af4361d), UINT64_C(0x56033046fc7b6bab),
    UINT64_C(0x6bfb5fb11f8d5d08), UINT64_C(0x3d0739f78a5292ea),
    UINT64_C(0x7527bac7ebe5f17b), UINT64_C(0x4f463f669e5fea2d),
    UINT64_C(0x6d367ecf27cb09b7), UINT64_C(0xef2f118b5a0a6d1f),
    UINT64_C(0x1ff897ffde05980f), UINT64_C(0x9c845f8bbdf9283b),
    UINT64_C(0x3991d639835339f4), UINT64_C(0xe99c7026b45f7e41),
    UINT64_C(0xe88235f52ebb4484), UINT64_C(0xfe1deb1cb129a73e),
    UINT64_C(0x06492eea09d1921c), UINT64_C(0xb7246e3a424dd2e0),
    UINT64_C(0xfe5163abdebbc561), UINT64_C(0xdb6295993c439041),
    UINT64_C(0xfc2757d1f534ddc0), UINT64_C(0xa2f9836e4e441529),
};

static unsigned product_bit(const uint64_t *product, int bit) {
    return (unsigned)((product[bit / 64] >> (bit % 64)) & 1);
}

/* Return the nearest multiple of pi/2 mod 4 and its signed remainder. */
static unsigned reduce_angle(double value, double *remainder) {
    *remainder = value;
    if (fabs(value) <= SRV_QUARTER_PI) {
        return 0;
    }
    enum { limbs = sizeof(two_over_pi) / sizeof(two_over_pi[0]) };
    union { double number; uint64_t bits; } binary = { .number = value };
    uint64_t significand = (binary.bits & UINT64_C(0x000fffffffffffff)) | (UINT64_C(1) << 52);
    int exponent = (int)((binary.bits >> 52) & 0x7ff) - 1023;
    int point = 64 * limbs + 52 - exponent;
    uint64_t product[limbs + 1];
    uint64_t carry = 0;
    for (int i = 0; i < limbs; i++) {
        __uint128_t partial = (__uint128_t)two_over_pi[i] * significand + carry;
        product[i] = (uint64_t)partial;
        carry = (uint64_t)(partial >> 64);
    }
    product[limbs] = carry;
    unsigned quadrant = product_bit(product, point) | (product_bit(product, point + 1) << 1);
    unsigned round_up = product_bit(product, point - 1);
    if (round_up) {
        /* Complement before converting to floating point to retain tiny remainders. */
        carry = 1;
        for (int i = 0; i <= limbs; i++) {
            product[i] = ~product[i] + carry;
            carry = carry && product[i] == 0;
        }
        quadrant++;
    }
    int bit = point - 1;
    while (bit >= 0 && !product_bit(product, bit)) {
        bit--;
    }
    double fraction = 0.0;
    if (bit >= 0) {
        int scale = bit - point;
        double weight = 1.0;
        for (int i = 0; bit >= 0 && i < 56; i++, bit--) {
            fraction += product_bit(product, bit) * weight;
            weight *= 0.5;
        }
        fraction = ldexp(fraction, scale);
    }
    int negative = signbit(value) != 0;
    *remainder = (negative != (int)round_up ? -fraction : fraction) * SRV_HALF_PI;
    return (negative ? 0u - quadrant : quadrant) & 3;
}

double copysign(double magnitude, double sign) {
    union { double value; uint64_t bits; } x = { magnitude }, y = { sign };
    const uint64_t sign_mask = UINT64_C(1) << 63;
    x.bits = (x.bits & ~sign_mask) | (y.bits & sign_mask);
    return x.value;
}

/* Scaling by the larger operand keeps the intermediate square in [0,1]. */
double hypot(double x, double y) {
    x = copysign(x, 1.0);
    y = copysign(y, 1.0);
    if (isinf(x) || isinf(y)) return HUGE_VAL;
    if (isnan(x) || isnan(y)) return x + y;
    if (x < y) {
        double tmp = x;
        x = y;
        y = tmp;
    }
    if (y == 0.0) return x;
    double ratio = y / x;
    return x * sqrt(1.0 + ratio * ratio);
}

double fabs(double value) {
    if (value == 0.0) return 0.0;
    return value < 0.0 ? -value : value;
}

float fabsf(float value) {
    return (float)fabs(value);
}

long double fabsl(long double value) {
    return value < 0.0L ? -value : value;
}

double trunc(double value) {
    if (!isfinite(value) || value >= SRV_INT_LIMIT || value <= -SRV_INT_LIMIT) {
        return value;
    }
    return (double)(long long)value;
}

float truncf(float value) {
    return (float)trunc(value);
}

long double truncl(long double value) {
    if (value != value || value >= (long double)SRV_INT_LIMIT || value <= -(long double)SRV_INT_LIMIT) {
        return value;
    }
    return (long double)(long long)value;
}

double round(double value) {
    return value < 0.0 ? ceil(value - 0.5) : floor(value + 0.5);
}

float roundf(float value) {
    return (float)round(value);
}

long double roundl(long double value) {
    return (long double)round((double)value);
}

long long llround(double value) {
    return (long long)round(value);
}

long lrint(double value) {
    return (long)round(value);
}

double nearbyint(double value) {
    return round(value);
}

float nearbyintf(float value) {
    return (float)nearbyint(value);
}

double floor(double value) {
    if (!isfinite(value) || value >= SRV_INT_LIMIT || value <= -SRV_INT_LIMIT) {
        return value;
    }
    long long integer = (long long)value;
    if (value < 0.0 && (double)integer != value) {
        integer--;
    }
    return (double)integer;
}

float floorf(float value) {
    return (float)floor(value);
}

long double floorl(long double value) {
    return (long double)floor((double)value);
}

double ceil(double value) {
    if (!isfinite(value) || value >= SRV_INT_LIMIT || value <= -SRV_INT_LIMIT) {
        return value;
    }
    long long integer = (long long)value;
    if (value > 0.0 && (double)integer != value) {
        integer++;
    }
    return (double)integer;
}

float ceilf(float value) {
    return (float)ceil(value);
}

long double ceill(long double value) {
    return (long double)ceil((double)value);
}

double fmod(double left, double right) {
    if (right == 0.0 || !isfinite(left) || isnan(right)) {
        return srv_nan();
    }
    if (!isfinite(right)) {
        return left;
    }
    double remainder = fabs(left);
    double divisor = fabs(right);
    if (remainder < divisor) {
        return left;
    }
    int left_exponent, right_exponent;
    frexp(remainder, &left_exponent);
    frexp(divisor, &right_exponent);
    int shift = left_exponent - right_exponent;
    double scaled = ldexp(divisor, shift);
    if (!isfinite(scaled)) {
        scaled = ldexp(divisor, --shift);
    }
    for (; shift >= 0 && remainder >= divisor; shift--, scaled *= 0.5) {
        if (remainder >= scaled) {
            remainder -= scaled;
        }
    }
    return signbit(left) ? -remainder : remainder;
}

float fmodf(float left, float right) {
    return (float)fmod(left, right);
}

long double fmodl(long double left, long double right) {
    return (long double)fmod((double)left, (double)right);
}

double sqrt(double value) {
    if (value < 0.0 || isnan(value)) {
        return srv_nan();
    }
    if (value == 0.0 || isinf(value)) {
        return value;
    }
    int exponent;
    double mantissa = frexp(value, &exponent);
    if (exponent % 2) {
        mantissa *= 2.0;
        exponent--;
    }
    double guess = 1.0;
    for (int i = 0; i < 7; i++) {
        guess = 0.5 * (guess + mantissa / guess);
    }
    return ldexp(guess, exponent / 2);
}

float sqrtf(float value) {
    return (float)sqrt(value);
}

long double sqrtl(long double value) {
    return (long double)sqrt((double)value);
}

static double sin_small(double x) {
    double x2 = x * x;
    double term = x;
    double sum = x;
    for (int n = 1; n <= 8; n++) {
        term *= -x2 / ((2.0 * n) * (2.0 * n + 1.0));
        sum += term;
    }
    return sum;
}

static double cos_small(double x) {
    double x2 = x * x;
    double term = 1.0;
    double sum = 1.0;
    for (int n = 1; n <= 8; n++) {
        term *= -x2 / ((2.0 * n - 1.0) * (2.0 * n));
        sum += term;
    }
    return sum;
}

double sin(double value) {
    if (!isfinite(value)) return srv_nan();
    if (value == 0.0) return value;
    double x;
    unsigned quadrant = reduce_angle(value, &x);
    double result = quadrant & 1 ? cos_small(x) : sin_small(x);
    return quadrant & 2 ? -result : result;
}

float sinf(float value) {
    return (float)sin(value);
}

long double sinl(long double value) {
    return (long double)sin((double)value);
}

double cos(double value) {
    if (!isfinite(value)) return srv_nan();
    double x;
    unsigned quadrant = reduce_angle(value, &x);
    double result = quadrant & 1 ? sin_small(x) : cos_small(x);
    return quadrant == 1 || quadrant == 2 ? -result : result;
}

float cosf(float value) {
    return (float)cos(value);
}

void sincosf(float value, float *sine, float *cosine) {
    *sine = (float)sin(value);
    *cosine = (float)cos(value);
}

float hypotf(float x, float y) {
    if (isinf(x) || isinf(y)) return INFINITY;
    /* Every finite float square fits within double's exponent range. */
    return (float)sqrt((double)x * x + (double)y * y);
}

long double cosl(long double value) {
    return (long double)cos((double)value);
}

double tan(double value) {
    return sin(value) / cos(value);
}

float tanf(float value) {
    return (float)tan(value);
}

long double tanl(long double value) {
    return (long double)tan((double)value);
}

double atan(double value) {
    if (isnan(value) || value == 0.0) {
        return value;
    }
    if (value < 0.0) {
        return -atan(-value);
    }
    if (value > 1.0) {
        return SRV_HALF_PI - atan(1.0 / value);
    }
    double offset = 0.0;
    if (value > 0.41421356237309505) {
        value = (value - 1.0) / (value + 1.0);
        offset = SRV_QUARTER_PI;
    }
    double x2 = value * value;
    double term = value;
    double sum = value;
    for (int n = 1; n <= 20; n++) {
        term *= -x2;
        sum += term / (2.0 * n + 1.0);
    }
    return offset + sum;
}

float atanf(float value) {
    return (float)atan(value);
}

long double atanl(long double value) {
    return (long double)atan((double)value);
}

double atan2(double y, double x) {
    if (x > 0.0) {
        return atan(y / x);
    }
    if (x < 0.0 && y >= 0.0) {
        return atan(y / x) + SRV_PI;
    }
    if (x < 0.0 && y < 0.0) {
        return atan(y / x) - SRV_PI;
    }
    if (x == 0.0 && y > 0.0) {
        return SRV_HALF_PI;
    }
    if (x == 0.0 && y < 0.0) {
        return -SRV_HALF_PI;
    }
    return 0.0;
}

float atan2f(float y, float x) {
    return (float)atan2(y, x);
}

long double atan2l(long double y, long double x) {
    return (long double)atan2((double)y, (double)x);
}

double asin(double value) {
    if (value < -1.0 || value > 1.0) {
        return srv_nan();
    }
    return atan2(value, sqrt(1.0 - value * value));
}

float asinf(float value) {
    return (float)asin(value);
}

long double asinl(long double value) {
    return (long double)asin((double)value);
}

double acos(double value) {
    if (value < -1.0 || value > 1.0) {
        return srv_nan();
    }
    return atan2(sqrt(1.0 - value * value), value);
}

float acosf(float value) {
    return (float)acos(value);
}

long double acosl(long double value) {
    return (long double)acos((double)value);
}

double ldexp(double value, int exponent) {
    if (value == 0.0 || !isfinite(value)) {
        return value;
    }
    while (exponent > 1023) {
        value *= 0x1p1023;
        if (!isfinite(value)) return value;
        exponent -= 1023;
    }
    /* Keep the intermediate significand normal when the final result is subnormal. */
    while (exponent < -1022) {
        value *= 0x1p-969;
        if (value == 0.0) return value;
        exponent += 969;
    }
    union { uint64_t bits; double number; } scale = { .bits = (uint64_t)(exponent + 1023) << 52 };
    return value * scale.number;
}

float ldexpf(float value, int exponent) {
    return (float)ldexp(value, exponent);
}

long double ldexpl(long double value, int exponent) {
    return (long double)ldexp((double)value, exponent);
}

double scalbn(double value, int exponent) {
    return ldexp(value, exponent);
}

double frexp(double value, int *exponent) {
    if (exponent != 0) {
        *exponent = 0;
    }
    if (value == 0.0 || !isfinite(value)) {
        return value;
    }
    union { double number; uint64_t bits; } binary = { .number = value };
    int exp = (int)((binary.bits >> 52) & 0x7ff);
    if (!exp) {
        binary.number = value * 0x1p54;
        exp = (int)((binary.bits >> 52) & 0x7ff) - 54;
    }
    if (exponent != 0) {
        *exponent = exp - 1022;
    }
    binary.bits = (binary.bits & UINT64_C(0x800fffffffffffff)) | (UINT64_C(1022) << 52);
    return binary.number;
}

float frexpf(float value, int *exponent) {
    return (float)frexp(value, exponent);
}

long double frexpl(long double value, int *exponent) {
    return (long double)frexp((double)value, exponent);
}

double modf(double value, double *iptr) {
    double integer = trunc(value);
    if (iptr != 0) {
        *iptr = integer;
    }
    return value - integer;
}

float modff(float value, float *iptr) {
    double integer = 0.0;
    float fraction = (float)modf(value, &integer);
    if (iptr != 0) {
        *iptr = (float)integer;
    }
    return fraction;
}

double nextafter(double from, double to) {
    if (isnan(from) || isnan(to) || from == to) {
        return to;
    }
    union {
        double d;
        uint64_t u;
    } value = {.d = from};
    if ((from < to) == (from > 0.0)) {
        value.u++;
    } else {
        value.u--;
    }
    return value.d;
}

float nextafterf(float from, float to) {
    if (isnan(from) || isnan(to) || from == to) {
        return to;
    }
    union {
        float f;
        uint32_t u;
    } value = {.f = from};
    if ((from < to) == (from > 0.0f)) {
        value.u++;
    } else {
        value.u--;
    }
    return value.f;
}

double exp(double value) {
    if (isnan(value)) {
        return value;
    }
    if (value > 709.782712893384) {
        return HUGE_VAL;
    }
    if (value < -745.1332191019411) {
        return 0.0;
    }
    int k = (int)(value / SRV_LN2);
    double r = (value - (double)k * 0x1.62e42fee00000p-1) -
        (double)k * 0x1.a39ef35793c76p-33;
    double term = 1.0;
    double sum = 1.0;
    for (int i = 1; i < 28; i++) {
        term *= r / (double)i;
        sum += term;
    }
    return ldexp(sum, k);
}

double exp2(double value) {
    return exp(value * SRV_LN2);
}

float expf(float value) {
    return (float)exp(value);
}

long double expl(long double value) {
    return (long double)exp((double)value);
}

double log(double value) {
    if (value < 0.0 || isnan(value)) {
        return srv_nan();
    }
    if (value == 0.0) {
        return -HUGE_VAL;
    }
    if (isinf(value)) {
        return value;
    }
    int exponent = 0;
    double m = frexp(value, &exponent);
    m *= 2.0;
    exponent--;
    if (m > 1.4142135623730951) {
        m *= 0.5;
        exponent++;
    }
    double y = (m - 1.0) / (m + 1.0);
    double y2 = y * y;
    double term = y;
    double sum = y;
    for (int n = 1; n < 32; n++) {
        term *= y2;
        sum += term / (double)(2 * n + 1);
    }
    return 2.0 * sum + (double)exponent * SRV_LN2;
}

float logf(float value) {
    return (float)log(value);
}

long double logl(long double value) {
    return (long double)log((double)value);
}

double log2(double value) {
    return log(value) / SRV_LN2;
}

float log2f(float value) {
    return (float)log2(value);
}

long double log2l(long double value) {
    return (long double)log2((double)value);
}

double log10(double value) {
    return log(value) / SRV_LN10;
}

float log10f(float value) {
    return (float)log10(value);
}

long double log10l(long double value) {
    return (long double)log10((double)value);
}

double pow(double base, double exponent) {
    if (exponent == 0.0 || base == 1.0) {
        return 1.0;
    }
    if (isnan(base) || isnan(exponent)) {
        return srv_nan();
    }
    double magnitude = fabs(base);
    if (isinf(exponent)) {
        if (magnitude == 1.0) return 1.0;
        return (magnitude > 1.0) == (exponent > 0.0) ? HUGE_VAL : 0.0;
    }
    int integral = exponent == trunc(exponent);
    int small_integer = integral && fabs(exponent) < 0x1p53;
    int odd = small_integer && (long long)exponent % 2 != 0;
    int negative = signbit(base) && odd;
    if (base == 0.0) {
        double result = exponent > 0.0 ? 0.0 : HUGE_VAL;
        return negative ? -result : result;
    }
    if (isinf(base)) {
        double result = exponent > 0.0 ? HUGE_VAL : 0.0;
        return negative ? -result : result;
    }
    if (base < 0.0 && !integral) {
        return srv_nan();
    }
    if (small_integer && fabs(exponent) <= 1024.0) {
        uint64_t count = (uint64_t)fabs(exponent);
        double result = 1.0;
        double factor = exponent < 0.0 ? 1.0 / magnitude : magnitude;
        while (count > 0) {
            if ((count & 1) != 0) {
                result *= factor;
            }
            factor *= factor;
            count >>= 1;
        }
        return negative ? -result : result;
    }
    double result = exp(exponent * log(magnitude));
    return negative ? -result : result;
}

float powf(float base, float exponent) {
    return (float)pow(base, exponent);
}

long double powl(long double base, long double exponent) {
    return (long double)pow((double)base, (double)exponent);
}
