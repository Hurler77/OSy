#include "contracts.h"
#include "numeric.h"

/* Left rectangles, with a shortened final interval if necessary. */
float sin_integral(float a, float b, float e) {
    if (!valid_integral(a, b, e)) return invalid_result();
    int n = complete_steps(a, b, e);
    long double sum = 0;
    for (int i = 0; i < n; ++i) {
        long double x = (long double)a + (long double)i * e;
        sum += my_sin(x) * e;
    }
    long double x = (long double)a + (long double)n * e;
    if (x < b) sum += my_sin(x) * ((long double)b - x);
    return (float)sum;
}

/* Leibniz series: pi = 4 * (1 - 1/3 + 1/5 - ...). */
float pi(int k) {
    if (!valid_pi(k)) return invalid_result();
    long double sum = 0;
    for (int i = 0; i < k; ++i) {
        long double term = 1.0L / (2 * i + 1);
        sum += i % 2 == 0 ? term : -term;
    }
    return (float)(4 * sum);
}
