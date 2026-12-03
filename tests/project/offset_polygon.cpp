// =====================================================================
//  tests/project/offset_polygon.cpp — geometry::offsetPolygon's contract
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  "positive = outward, negative = inward" for a counter-clockwise
//  polygon. The implementation had it backwards (the counter-clockwise
//  perpendicular of an edge points INTO such a polygon) and nothing
//  noticed, because nothing called it until text frames took a margin
//  from it. Areas are the check: they do not care how the corners are
//  joined.
#include <hobbycad/geometry/algorithms.h>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace hobbycad;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
static double area(const std::vector<Point2D>& p) {
    double a = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Point2D& u = p[i];
        const Point2D& v = p[(i + 1) % p.size()];
        a += u.x * v.y - v.x * u.y;
    }
    return a / 2.0;
}

int main() {
    std::printf("offset polygon\n");
    const std::vector<Point2D> box{{0, 0}, {60, 0}, {60, 30}, {0, 30}};   // counter-clockwise
    const auto in = geometry::offsetPolygon(box, -2.0, 0);
    const auto out = geometry::offsetPolygon(box, 2.0, 0);
    check(in.size() == 1 && std::fabs(area(in[0]) - 56.0 * 26.0) < 1e-9,
          "a negative distance shrinks a counter-clockwise box by it on every side (miter)");
    check(out.size() == 1 && std::fabs(area(out[0]) - 64.0 * 34.0) < 1e-9,
          "a positive distance grows it (miter)");
    const auto roundOut = geometry::offsetPolygon(box, 2.0, 1);
    const auto roundIn = geometry::offsetPolygon(box, -2.0, 1);
    check(roundOut.size() == 1 && area(roundOut[0]) > 60.0 * 30.0 + 2.0 * 2.0 * 90.0
              && area(roundOut[0]) < 64.0 * 34.0,
          "round joins grow it too, with the corners rounded off");
    check(roundIn.size() == 1 && area(roundIn[0]) < 60.0 * 30.0 && area(roundIn[0]) > 50.0 * 20.0,
          "and shrink it for a negative distance, the arcs on the inner side");
    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
