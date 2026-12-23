#ifndef CONTRACTS_H
#define CONTRACTS_H

/* Variant 4: functions 1 and 5 from the assignment. */
float sin_integral(float a, float b, float e);
float pi(int k);

typedef float (*IntegralFn)(float, float, float);
typedef float (*PiFn)(int);

#endif
