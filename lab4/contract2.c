#include "contracts.h"
#include "numeric.h"

/* Composite trapezoids with the same partition as implementation 1. */
float sin_integral(float a, float b, float e) {
    if (!valid_integral(a, b, e)) return invalid_result();
    int n = complete_steps(a, b, e);
    long double sum = 0, x = a, left = my_sin(x);
    for (int i = 1; i <= n; ++i) {
        long double next = (long double)a + (long double)i * e;
        long double right = my_sin(next);
        sum += (left + right) * e / 2;
        x = next;
        left = right;
    }
    if (x < b) sum += (left + my_sin(b)) * ((long double)b - x) / 2;
    return (float)sum;
}

/* Wallis product: pi = 2 * product(4i^2 / (4i^2 - 1)). */
float pi(int k) {
    if (!valid_pi(k)) return invalid_result();
    long double product = 1;
    for (int i = 1; i <= k; ++i) {
        long double t = 2.0L * i;
        product *= (t / (t - 1)) * (t / (t + 1));
    }
    return (float)(2 * product);
}
