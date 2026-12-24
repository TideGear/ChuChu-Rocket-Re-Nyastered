// Sine and arc tangent made only of IEEE additions, multiplications and divisions, so every compiler and C library gives the same bits. Online play needs that: the standard
// libraries of Windows, Linux, macOS and Android round these two differently now and then. Method: the classic argument reduction with Taylor/Lagrange-fitted kernels (as in fdlibm),
// good to about 1e-16 in double; the callers round to float.
#pragma once
namespace ccr {
namespace det {
inline double kernelSin(double x) {   // |x| <= pi/4
    const double z = x * x;
    return x + x * z * (-1.66666666666666324348e-01 + z * (8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)))));
}
inline double kernelCos(double x) {   // |x| <= pi/4
    const double z = x * x;
    return 1.0 - 0.5 * z + z * z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * (2.48015872894767294178e-05 + z * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))));
}
inline double sin(double x) {   // small arguments only (a few turns)
    const int k = (int)(x * 0.63661977236758134308 + (x < 0 ? -0.5 : 0.5));
    const double r = (x - k * 1.57079632673412561417e+00) - k * 6.07710050650619224932e-11;
    switch (k & 3) { case 0: return kernelSin(r); case 1: return kernelCos(r); case 2: return -kernelSin(r); default: return -kernelCos(r); }
}
inline double atan(double x) {
    static const double hi[4] = {4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00};
    static const double lo[4] = {2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17};
    static const double t[11] = {3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01, 9.09088713343650656196e-02, -7.69187620504482999495e-02,
                                 6.66107313738753120669e-02, -5.83357013379057348645e-02, 4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02};
    const bool neg = x < 0; if (neg) x = -x;
    int id = -1;
    if (x > 1e18) return neg ? -hi[3] : hi[3];
    if (x >= 0.4375) {
        if (x < 1.1875) { if (x < 0.6875) { id = 0; x = (2.0 * x - 1.0) / (2.0 + x); } else { id = 1; x = (x - 1.0) / (x + 1.0); } }
        else if (x < 2.4375) { id = 2; x = (x - 1.5) / (1.0 + 1.5 * x); }
        else { id = 3; x = -1.0 / x; }
    }
    const double z = x * x, w = z * z;
    const double s1 = z * (t[0] + w * (t[2] + w * (t[4] + w * (t[6] + w * (t[8] + w * t[10]))))), s2 = w * (t[1] + w * (t[3] + w * (t[5] + w * (t[7] + w * t[9]))));
    const double r = id < 0 ? x - x * (s1 + s2) : hi[id] - ((x * (s1 + s2) - lo[id]) - x);
    return neg ? -r : r;
}
inline float atan2(float y, float x) {
    const double pi = 3.14159265358979311600e+00;
    if (x == 0.0f) return y == 0.0f ? 0.0f : (float)(y > 0 ? pi / 2 : -pi / 2);
    const double a = atan((double)y / (double)x);
    if (x > 0) return (float)a;
    return (float)(y < 0 ? a - pi : a + pi);
}
} // namespace det
} // namespace ccr
