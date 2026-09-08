#include "math.h"
#include <stdint.h>

double fabs(double x)
{
    return (x < 0.0) ? -x : x;
}

double floor(double x)
{
    double r;
    __asm__ volatile("fldl %1; frndint; fstpl %0" : "=m"(r) : "m"(x));
    return r;
}

double ceil(double x)
{
    double r;
    __asm__ volatile(
        "fldl %1; frndint; fldl %1; fcompp; fstsw %%ax; sahf; jbe 1f; fld1; faddp; 1: fstpl %0"
        : "=m"(r)
        : "m"(x)
        : "ax", "st");
    return r;
}

double fmod(double x, double y)
{
    if (y == 0.0) return 0.0;
    double q = (double)(long)(x / y);
    return x - q * y;
}