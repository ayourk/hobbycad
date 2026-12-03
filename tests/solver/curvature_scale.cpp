// =====================================================================
//  tests/solver/curvature_scale.cpp
//  Curvature constraints judged by TRUE curvature, at every size.
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//
//  Three things, each measured from the solved control points with the
//  real Bezier derivatives, never with the solver's own formula:
//
//   (1) G2 (Curvature) between two Bezier splines holds from 1 mm to 100 m.
//       Its equation used to be a fifth power of length: it converged on a
//       quarter of 100 mm cases and on none from 1 m up.
//   (2) A Radius of Curvature dimension R gives a true radius R. The fork's
//       SLVS_C_CURVATURE used 1.5 times the true curvature, so R gave 1.5 R.
//   (3) G2 between a spline and an arc, at either end of the arc, gives the
//       spline the arc's 1/r. The spline side used the same 1.5 factor (2/3
//       of it), and at the arc's start the arc was taken backward (-1/r).
//
//  (2) and (3) need SLVS_HAS_TRUE_CURVATURE; against an older libslvshc
//  they are reported as skipped, not passed.
//
#include <hobbycad/sketch/entity.h>
#include <hobbycad/sketch/constraint.h>
#include <hobbycad/sketch/solver.h>
#if defined(__has_include)
#  if __has_include(<slvs.h>)
#    include <slvs.h>   // the SLVS_HAS_* feature macros
#  endif
#endif
#include <cmath>
#include <cstdio>
#include <vector>

using namespace hobbycad;
using namespace hobbycad::sketch;

static int fails = 0;
static void ck(bool ok, const char* w) { std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", w); if (!ok) ++fails; }

// True signed curvature at one end of a Bezier spline's points:
// (C' x C'') / |C'|^3 with C' = 3 (P1 - P0), C'' = 6 (P0 - 2 P1 + P2) at the
// start, and the mirror at the finish, both in the forward direction.
template <typename Points>
static double trueCurvature(const Points& p, bool finish)
{
    double d1x, d1y, d2x, d2y;
    if (finish) {
        const std::size_t n = p.size();
        d1x = 3 * (p[n-1].x - p[n-2].x);               d1y = 3 * (p[n-1].y - p[n-2].y);
        d2x = 6 * (p[n-1].x - 2 * p[n-2].x + p[n-3].x); d2y = 6 * (p[n-1].y - 2 * p[n-2].y + p[n-3].y);
    } else {
        d1x = 3 * (p[1].x - p[0].x);                   d1y = 3 * (p[1].y - p[0].y);
        d2x = 6 * (p[0].x - 2 * p[1].x + p[2].x);       d2y = 6 * (p[0].y - 2 * p[1].y + p[2].y);
    }
    const double len = std::hypot(d1x, d1y);
    return (d1x * d2y - d1y * d2x) / (len * len * len);
}

static Constraint fixed(int id, int entity, int point)
{
    Constraint c; c.id = id; c.type = ConstraintType::FixedPoint;
    c.entityIds = {entity}; c.pointIndices = {point}; c.enabled = true; c.isDriving = true;
    return c;
}

static Constraint coincident(int id, int a, int pa, int b, int pb)
{
    Constraint c; c.id = id; c.type = ConstraintType::Coincident;
    c.entityIds = {a, b}; c.pointIndices = {pa, pb}; c.enabled = true; c.isDriving = true;
    return c;
}

static Constraint g2(int id, int a, int endA, int b, int endB)
{
    Constraint c; c.id = id; c.type = ConstraintType::Curvature;
    c.entityIds = {a, b}; c.pointIndices = {endA, endB}; c.enabled = true; c.isDriving = true;
    return c;
}

int main()
{
    installSolverFatalHandler();
    std::printf("curvature constraints by true curvature, at every size\n");
    if (!Solver::isAvailable()) { std::printf("  [FAIL] cannot run: solver unavailable\n"); return 1; }
#if !defined(SLVS_HAS_CURVATURE)
    std::printf("  [FAIL] cannot run: the linked solver has no curvature constraints\n");
    return 1;
#else
#if defined(SLVS_HAS_SCALE_INVARIANT_SOLVE)
    const std::vector<double> scales = {1.0, 10.0, 100.0, 1000.0, 10000.0, 100000.0};
#else
    // An older libslvshc converges G2 only on small curves (from about 100 mm
    // it fails, or reports success with an S-bend), so only these are checked.
    const std::vector<double> scales = {1.0, 10.0};
    std::printf("  [note] SLVS_HAS_SCALE_INVARIANT_SOLVE absent: (1) checked at 1 and 10 only\n");
#endif

    std::printf("-- (1) G2 between two splines, A fixed --\n");
    for (double s : scales) {
        Entity a = createBezierSpline(1, {{0, 0}, {s, s}, {2 * s, s}, {3 * s, 0}});
        Entity b = createBezierSpline(2, {{3 * s, 0}, {4 * s, -s}, {5 * s, -s}, {6 * s, 0}});
        std::vector<Entity> ents = {a, b};
        std::vector<Constraint> cons;
        for (int i = 0; i < 4; ++i) cons.push_back(fixed(10 + i, 1, i));
        cons.push_back(coincident(1, 1, 3, 2, 0));
        cons.push_back(g2(2, 1, 1, 2, 0));
        Solver solver;
        const SolveResult r = solver.solve(ents, cons);
        const double kA = trueCurvature(ents[0].points, true);
        const double kB = trueCurvature(ents[1].points, false);
        char what[160];
        std::snprintf(what, sizeof what, "scale %-6g: solved, and the junction curvatures agree (%.3e vs %.3e)",
                      s, kA, kB);
        ck(r.success && std::fabs(kA - kB) <= 1e-6 * std::fabs(kA) && std::fabs(kA) > 0.1 / s, what);
    }

#if defined(SLVS_HAS_TRUE_CURVATURE)
    std::printf("-- (2) Radius of Curvature dimension: true radius --\n");
    for (double s : {1.0, 100.0, 10000.0}) {
        std::vector<Entity> ents = {createBezierSpline(1, {{0, 0}, {s, s}, {2 * s, s}, {3 * s, 0}})};
        const double r0 = 1.0 / std::fabs(trueCurvature(ents[0].points, true));
        const double R = 1.3 * r0;
        Constraint dim; dim.id = 3; dim.type = ConstraintType::CurvatureDimension;
        dim.entityIds = {1}; dim.pointIndices = {1}; dim.value = R; dim.enabled = true; dim.isDriving = true;
        std::vector<Constraint> cons = {fixed(10, 1, 0), fixed(11, 1, 1), dim};
        Solver solver;
        const SolveResult r = solver.solve(ents, cons);
        const double got = 1.0 / std::fabs(trueCurvature(ents[0].points, true));
        char what[160];
        std::snprintf(what, sizeof what, "scale %-6g: radius %.6g asked, %.6g solved", s, R, got);
        ck(r.success && std::fabs(got / R - 1) <= 1e-6, what);
    }

    std::printf("-- (3) G2 between a spline and a fixed arc, at both arc ends: the spline takes 1/r --\n");
    for (double s : {1.0, 100.0, 10000.0}) {
        // Arc of radius s about (0, s), counterclockwise from (0, 0): a left
        // turn of curvature +1/s. The spline arrives at (0, 0) heading +x.
        const double h = std::sqrt(0.5) * s;
        Entity arc = createArcFromThreePoints(2, {0, 0}, {h, s - h}, {s, s});
        Entity spl = createBezierSpline(1, {{-3 * s, -0.4 * s}, {-2 * s, -0.1 * s}, {-s, 0}, {0, 0}});
        std::vector<Entity> ents = {spl, arc};
        std::vector<Constraint> cons = {fixed(10, 2, 0), fixed(11, 2, 1), fixed(12, 2, 2),
                                        fixed(13, 1, 0), fixed(14, 1, 2),
                                        coincident(1, 1, 3, 2, 1), g2(2, 1, 1, 2, 0)};
        Solver solver;
        const SolveResult r = solver.solve(ents, cons);
        const double k = trueCurvature(ents[0].points, true);
        char what[160];
        std::snprintf(what, sizeof what, "scale %-6g: into the arc's start, spline end curvature %.6g, arc 1/r %.6g",
                      s, k, 1.0 / s);
        ck(r.success && std::fabs(k * s - 1) <= 1e-6, what);

        // And out of the arc's finish at (s, s), where it heads +y: a spline
        // leaving there must start with the same left turn.
        Entity out = createBezierSpline(3, {{s, s}, {s, 2 * s}, {0.9 * s, 3 * s}, {0.6 * s, 4 * s}});
        std::vector<Entity> ents2 = {arc, out};
        std::vector<Constraint> cons2 = {fixed(10, 2, 0), fixed(11, 2, 1), fixed(12, 2, 2),
                                         fixed(13, 3, 1), fixed(14, 3, 3),
                                         coincident(1, 3, 0, 2, 2), g2(2, 2, 1, 3, 0)};
        Solver solver2;
        const SolveResult r2 = solver2.solve(ents2, cons2);
        const double k2 = trueCurvature(ents2[1].points, false);
        std::snprintf(what, sizeof what, "scale %-6g: out of the arc's finish, spline start curvature %.6g, arc 1/r %.6g",
                      s, k2, 1.0 / s);
        ck(r2.success && std::fabs(k2 * s - 1) <= 1e-6, what);
    }
#else
    std::printf("  [note] SLVS_HAS_TRUE_CURVATURE absent: (2) and (3) not checked\n");
    if (!fails) { std::printf("\nSKIPPED (true-curvature checks need a newer libslvshc)\n"); return 0; }
#endif
    std::printf("%s\n", fails ? "FAILED" : "OK");
    return fails ? 1 : 0;
#endif
}
