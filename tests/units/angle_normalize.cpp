// =====================================================================
//  tests/units/angle_normalize.cpp — the promised ranges hold at the edges
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  normalizeAngle360 promises [0, 360) and normalizeAngle180 [-180, 180).
//  Both used to return the excluded endpoint for an input a hair below a
//  wrap point: -1e-15 + 360 rounds to exactly 360.0. arm64 hit it through
//  ellipseParamDeg, whose atan2 saw -1e-17 where x86 sees 0 (GCC contracts
//  a*b+c into FMA on aarch64 by default), and read an ellipse's start point
//  back as 360 instead of 0.
#include <hobbycad/units.h>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace hobbycad;
static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
static bool in360(double a) { return a >= 0.0 && a < 360.0; }
static bool in180(double a) { return a >= -180.0 && a < 180.0; }

int main() {
    std::printf("angle normalization at the range edges\n");
    const double inf = std::numeric_limits<double>::infinity();

    check(normalizeAngle360(-1e-15) == 0.0, "a hair below 0 is 0, not 360");
    check(in360(normalizeAngle360(-1e-17)), "and so is anything smaller");
    check(in360(normalizeAngle360(std::nextafter(0.0, -inf))), "down to the smallest negative double");
    check(in360(normalizeAngle360(std::nextafter(720.0, -inf))), "and just below another whole turn");
    check(normalizeAngle360(360.0) == 0.0 && normalizeAngle360(-360.0) == 0.0,
          "a whole turn either way is 0");
    check(std::fabs(normalizeAngle360(-90.0) - 270.0) < 1e-12, "ordinary negatives still wrap");
    check(std::fabs(normalizeAngle360(725.0) - 5.0) < 1e-12, "and large positives");

    check(in180(normalizeAngle180(std::nextafter(-180.0, -inf))),
          "a hair below -180 stays in [-180, 180)");
    check(normalizeAngle180(180.0) == -180.0, "180 itself is -180, the included end");
    check(std::fabs(normalizeAngle180(270.0) + 90.0) < 1e-12, "ordinary wraps are unchanged");

    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
