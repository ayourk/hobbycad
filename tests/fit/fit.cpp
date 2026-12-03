// =====================================================================
//  tests/fit/fit.cpp — 2D B-spline least-squares fit
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  The STL->STEP cross-section-fit foundation: fit a smooth B-spline to a
//  sampled boundary within a tolerance, with fewer control points than data.
#include <hobbycad/brep/fit.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace hobbycad;
using namespace hobbycad::brep;
static int fails = 0;
static void ck(bool ok, const char* w) { std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", w); if (!ok) ++fails; }

// The fit's own maxError is computed by the code under test, so it cannot be
// the oracle. Evaluate the RETURNED curve here (de Boor on the poles, weights
// and flat knot vector, rational form) and measure each sample's distance to
// a dense polyline of it. Returns a huge value for a malformed result.
static Point2D deBoor(const BSplineFit2D& f, double u) {
    const int p = f.degree, n = (int)f.controlPoints.size();
    const std::vector<double>& k = f.knots;
    int s = p;                                   // span: k[s] <= u < k[s+1]
    while (s < n - 1 && u >= k[s + 1]) ++s;
    std::vector<double> X(p + 1), Y(p + 1), W(p + 1);
    for (int j = 0; j <= p; ++j) {
        const int i = s - p + j; const double w = f.weights[i];
        X[j] = f.controlPoints[i].x * w; Y[j] = f.controlPoints[i].y * w; W[j] = w;
    }
    for (int r = 1; r <= p; ++r)
        for (int j = p; j >= r; --j) {
            const int i = s - p + j;
            const double den = k[i + p - r + 1] - k[i];
            const double a = den > 0 ? (u - k[i]) / den : 0.0;
            X[j] = (1 - a) * X[j - 1] + a * X[j];
            Y[j] = (1 - a) * Y[j - 1] + a * Y[j];
            W[j] = (1 - a) * W[j - 1] + a * W[j];
        }
    return { X[p] / W[p], Y[p] / W[p] };
}
static double measuredMaxError(const BSplineFit2D& f, const std::vector<Point2D>& pts) {
    const int n = (int)f.controlPoints.size(), p = f.degree;
    if (!f.success || p < 1 || n < p + 1 || (int)f.weights.size() != n
        || (int)f.knots.size() != n + p + 1) return 1e300;
    const double u0 = f.knots[p], u1 = f.knots[n];
    const int M = 20000;
    std::vector<Point2D> c;
    for (int i = 0; i <= M; ++i) c.push_back(deBoor(f, u0 + (u1 - u0) * i / M));
    double worst = 0.0;
    for (const Point2D& q : pts) {
        double best = 1e300;
        for (int i = 0; i < M; ++i) {
            const double dx = c[i+1].x - c[i].x, dy = c[i+1].y - c[i].y;
            const double L2 = dx*dx + dy*dy;
            double t = L2 > 0 ? ((q.x - c[i].x)*dx + (q.y - c[i].y)*dy) / L2 : 0.0;
            t = t < 0 ? 0 : (t > 1 ? 1 : t);
            best = std::min(best, std::hypot(q.x - (c[i].x + t*dx), q.y - (c[i].y + t*dy)));
        }
        worst = std::max(worst, best);
    }
    return worst;
}

int main() {
    std::printf("2D B-spline least-squares fit\n");
    // 41 points sampled along a semicircle, radius 10, angle 0..pi
    std::vector<Point2D> pts;
    const int N = 40; const double R = 10.0;
    for (int i = 0; i <= N; ++i) { double a = M_PI * i / N; pts.push_back({R*std::cos(a), R*std::sin(a)}); }

    {
        auto f = fitBSpline2D(pts, 0.1);
        std::printf("    >> tol 0.1: success=%d maxErr=%.5f poles=%zu degree=%d\n",
                    (int)f.success, f.maxError, f.controlPoints.size(), f.degree);
        ck(f.success, "fit succeeds on a sampled semicircle");
        const double meas = measuredMaxError(f, pts);
        std::printf("    >> measured max distance of the samples to the returned curve: %.5f\n", meas);
        ck(meas <= 0.1, "max error within the 0.1 tolerance (measured on the returned curve)");
        ck(std::fabs(meas - f.maxError) < 1e-4, "the reported maxError matches the measured one");
        ck(f.controlPoints.size() >= 4 && f.controlPoints.size() < pts.size(),
           "fewer control points than data points, but a real polygon");
        ck(f.degree >= 3, "cubic or higher");
        ck(f.weights.size() == f.controlPoints.size(), "a weight per pole");
    }
    {
        auto loose = fitBSpline2D(pts, 0.2);
        auto tight = fitBSpline2D(pts, 0.01);
        std::printf("    >> loose 0.2 poles=%zu err=%.5f ; tight 0.01 poles=%zu err=%.5f\n",
                    loose.controlPoints.size(), loose.maxError,
                    tight.controlPoints.size(), tight.maxError);
        ck(loose.success && tight.success, "both tolerances fit");
        const double measT = measuredMaxError(tight, pts);
        std::printf("    >> tight: measured %.5f\n", measT);
        ck(measT <= 0.01, "tight fit is within 0.01 (measured on the returned curve)");
        ck(tight.controlPoints.size() >= loose.controlPoints.size(),
           "tighter tolerance uses at least as many control points");
    }
    {
        std::vector<Point2D> one{{0,0}};
        ck(!fitBSpline2D(one, 0.1).success, "a single point is rejected");
        ck(!fitBSpline2D(pts, 0.0).success, "a non-positive tolerance is rejected");
    }
    std::printf("%s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
}
