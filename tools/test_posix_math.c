#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>

/* This extension is absent from some hosts' C11 headers. */
extern void sincosf(float, float *, float *);

static void close_to(double actual, double expected) {
    if (!(fabs(actual - expected) <= fabs(expected) * 2e-14)) {
        fprintf(stderr, "Expected %.17g, got %.17g\n", expected, actual);
        assert(0);
    }
}

int main(void) {
    float s, c;
    sincosf(1.0f, &s, &c);
    assert(s == sinf(1.0f) && c == cosf(1.0f));
    sincosf(-0.0f, &s, &c);
    assert(signbit(s) && c == 1.0f);
    assert(hypotf(-3, 4) == 5 && hypotf(FLT_MAX, 0) == FLT_MAX);
    assert(hypotf(FLT_TRUE_MIN, 0) == FLT_TRUE_MIN);
    assert(isinf(hypotf(NAN, INFINITY)) && isnan(hypotf(NAN, 1)));
    assert(copysign(-3.5, 0.0) == 3.5 && signbit(copysign(0.0, -0.0)));
    assert(hypot(-3.0, 4.0) == 5.0 && !signbit(hypot(-0.0, 0.0)));
    assert(isinf(hypot(NAN, -INFINITY)) && isnan(hypot(NAN, 2.0)));
    close_to(hypot(3e250, 4e250), 5e250);
    close_to(hypot(3e-250, 4e-250), 5e-250);
    close_to(sqrt(1e100), 1e50);
    close_to(sqrt(1e-300), 1e-150);
    close_to(sqrt(DBL_TRUE_MIN), 0x1p-537);
    assert(sqrt(2.25) == 1.5 && isnan(sqrt(-1.0)) && signbit(sqrt(-0.0)));
    close_to(sin(1e20), -0.6452512852657808);
    close_to(cos(1e20), 0.7639704044417283);
    close_to(sin(1e300), -0.8178819121159085);
    close_to(sin(-1e300), 0.8178819121159085);
    close_to(cos(DBL_MAX), -0.9999876894265599);
    close_to(tan(1.5707963267948966), 1.633123935319537e16);
    assert(signbit(sin(-0.0)) && isnan(cos(INFINITY)));
    close_to(atan(1.0), 0.7853981633974483);
    close_to(asin(0.7071067811865475), 0.7853981633974482);
    close_to(acos(0.7071067811865475), 0.7853981633974484);
    close_to(log(DBL_TRUE_MIN), -744.4400719213812);
    close_to(exp(709.5), 1.3549863193146328e308);
    assert(exp(-745.0) == DBL_TRUE_MIN);
    assert(pow(-2.0, 64.0) == 0x1p64 && pow(-2.0, -65.0) == -0x1p-65);
    assert(pow(1e200, -1.0) == 1e-200 && isnan(pow(-2.0, 0.5)));
    assert(fmod(1e300, 17.0) == 6.0 && fmod(-1e300, 17.0) == -6.0);
    assert(fmod(DBL_MAX, DBL_TRUE_MIN) == 0.0 && signbit(fmod(-4.0, 2.0)));
    puts("posix-math: PASS roots, large-angle trig, inverse trig, logs, powers and remainders");
}
