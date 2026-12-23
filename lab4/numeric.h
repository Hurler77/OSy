#ifndef NUMERIC_H
#define NUMERIC_H

#include <float.h>

#define MAX_STEPS 10000000
#define MAX_ENDPOINT 1000000.0f

/* A compiler constant, not a call to libm. */
static inline float invalid_result(void) { return __builtin_nanf(""); }

static inline int finite_float(float x) {
    return x == x && x >= -FLT_MAX && x <= FLT_MAX;
}

static inline int valid_integral(float a, float b, float e) {
    return finite_float(a) && finite_float(b) && finite_float(e) &&
           a >= -MAX_ENDPOINT && b <= MAX_ENDPOINT &&
           a <= b && e > 0 &&
           ((long double)b - a) / e <= MAX_STEPS;
}

static inline int valid_pi(int k) { return k > 0 && k <= MAX_STEPS; }

/* sin without the C math library. Reduce to [-pi/2, pi/2],
   then use the first 10 terms of the Taylor series. */
static inline long double my_sin(long double x) {
    const long double p = 3.1415926535897932384626433832795L;
    const long double period = 2 * p;
    long long turns = (long long)(x / period);
    x -= turns * period;
    if (x > p) x -= period;
    if (x < -p) x += period;
    if (x > p / 2) x = p - x;
    if (x < -p / 2) x = -p - x;
    long double term = x, sum = x;
    for (int i = 1; i < 10; ++i) {
        term *= -x * x / ((2 * i) * (2 * i + 1));
        sum += term;
    }
    return sum;
}

/* Return the number of complete steps; the final fractional interval
   is handled separately, so the integral never extends beyond b. */
static inline int complete_steps(float a, float b, float e) {
    return (int)(((long double)b - a) / e);
}

#endif
