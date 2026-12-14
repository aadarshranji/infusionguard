/* tinytest.h - minimal test macros. */
#ifndef TINYTEST_H
#define TINYTEST_H
#include <stdio.h>
#include <math.h>
static int tt_fail = 0, tt_pass = 0;
#define CHECK(cond) do { if (cond) tt_pass++; else { tt_fail++; \
    fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, tol) do { double _a = (a), _b = (b); if (fabs(_a - _b) <= (tol)) tt_pass++; \
    else { tt_fail++; fprintf(stderr, "  FAIL %s:%d: %s = %g, expected %g +- %g\n", \
    __FILE__, __LINE__, #a, _a, _b, (double)(tol)); } } while (0)
#define TT_DONE(name) do { printf("%-18s %3d passed, %d failed\n", name, tt_pass, tt_fail); \
    return tt_fail ? 1 : 0; } while (0)
#define MS(x) ((uint64_t)(x) * 1000000ull)
#endif
