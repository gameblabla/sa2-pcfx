/* The few functions the converters need. sin and cos follow fdlibm. */
#include "gen.h"

#define PIO2_HI 1.57079632673412561417e+00
#define PIO2_LO 6.07710050650619224932e-11

static double ksin(double x, double y) {
    double z = x * x, v = z * x, w = z * z;
    double r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * 2.75573137070700676789e-06)
        + z * w * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10);
    return x - ((z * (0.5 * y - v * r) - y) - v * -1.66666666666666324348e-01);
}

static double kcos(double x, double y) {
    double z = x * x, w = z * z;
    double r = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * 2.48015872894767294178e-05))
        + w * w * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11));
    double hz = 0.5 * z;
    w = 1.0 - hz;
    return w + (((1.0 - w) - hz) + (z * r - x * y));
}

/* |x| stays small here, so two parts of pi/2 are plenty. */
static double trig(double x, int shift) {
    double n = m_round(x * 6.36619772367581382433e-01);
    double r = x - n * PIO2_HI, w = n * PIO2_LO, y = r - w, tail = (r - y) - w;
    switch (((i64)n + shift) & 3) {
    case 0: return ksin(y, tail);
    case 1: return kcos(y, tail);
    case 2: return -ksin(y, tail);
    default: return -kcos(y, tail);
    }
}
double m_sin(double x) { return trig(x, 0); }
double m_cos(double x) { return trig(x, 1); }

static double scale2(double x, int n) {
    union { u64 u; double d; } s = { (u64)(1023 + n) << 52 };
    return x * s.d;
}

double m_exp(double x) {
    double k = m_round(x * 1.44269504088896338700e+00);
    double hi = x - k * 6.93147180369123816490e-01, lo = k * 1.90821492927058770002e-10;
    double r = hi - lo, t = r * r;
    double c = r - t * (1.66666666666666019037e-01 + t * (-2.77777777770154933936e-03 + t * (6.61375632143793436117e-05
        + t * (-1.65339022054652515390e-06 + t * 4.13813679705723846039e-08))));
    return scale2(1.0 - ((lo - (r * c) / (2.0 - c)) - hi), (int)k);
}

double m_pow2(double x) {
    double k = m_round(x);
    return scale2(m_exp((x - k) * 6.93147180559945286227e-01), (int)k);
}

double m_log10(double x) {
    union { double d; u64 u; } v = { x };
    int e = (int)(v.u >> 52) - 1023;
    v.u = (v.u & 0x000fffffffffffffull) | 0x3ff0000000000000ull;
    if (v.d > 1.41421356237309504880) v.d *= 0.5, e++;
    double s = (v.d - 1) / (v.d + 1), z = s * s, sum = 0, term = s;
    for (int i = 1; i < 30; i += 2) sum += term / i, term *= z;
    return e * 3.01029995663981195214e-01 + 2 * sum * 4.34294481903251827651e-01;
}

/* The modified Bessel function I0, by its series. */
double m_i0(double x) {
    double q = x * x / 4, term = 1, sum = 1;
    for (int k = 1; k < 40; k++) term *= q / ((double)k * k), sum += term;
    return sum;
}
