// =====================================================================
//  tests/solver/pattern_dof.cpp
//  A pattern instance is driven geometry, like a projection: it must add
//  ZERO degrees of freedom, because it is never registered with the
//  solver. This is also why an instance needs no constraints of its own.
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
#include <hobbycad/sketch/solver.h>
#include <hobbycad/sketch/entity.h>
#include <cstdio>

using namespace hobbycad;
using namespace hobbycad::sketch;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

static Entity line(int id, Point2D a, Point2D b) {
    Entity e; e.id = id; e.type = EntityType::Line; e.points = {a, b}; return e;
}

/// One instance of a pattern whose source is `sourceId`.
static Entity instance(int id, int sourceId, int ix, Point2D a, Point2D b) {
    Entity e = line(id, a, b);
    e.patternSourceId = sourceId;
    e.patternIx = ix;
    return e;
}

int main() {
    std::printf("a pattern adds zero DOF\n");
    // A test that does not run cannot fail, so it must not pass.
    if (!Solver::isAvailable()) { std::printf("  [FAIL] cannot run: solver unavailable\n"); return 1; }

    // One free line: 4 DOF. The baseline every case below is measured against.
    {
        Solver s; std::vector<Entity> ents = { line(1, {0,0}, {10,0}) };
        SolveResult r = s.solve(ents, {});
        check(r.success && r.dof == 4, "lone line = 4 DOF (baseline)");
    }

    // The same line plus three instances of it: still 4 DOF. If instances
    // were ordinary geometry this would be 16.
    {
        Solver s;
        std::vector<Entity> ents = {
            line(1, {0,0}, {10,0}),
            instance(2, 1, 1, {25,0}, {35,0}),
            instance(3, 1, 2, {50,0}, {60,0}),
            instance(4, 1, 3, {75,0}, {85,0}),
        };
        SolveResult r = s.solve(ents, {});
        check(r.success && r.dof == 4, "line + 3 instances = 4 DOF, not 16");
    }

    // Many instances cost nothing either: the count must not enter the
    // system at all.
    {
        Solver s;
        std::vector<Entity> ents = { line(1, {0,0}, {10,0}) };
        for (int i = 1; i <= 40; ++i)
            ents.push_back(instance(i + 1, 1, i, {25.0 * i, 0}, {25.0 * i + 10, 0}));
        SolveResult r = s.solve(ents, {});
        check(r.success && r.dof == 4, "line + 40 instances = still 4 DOF");
    }

    // A second, ordinary line DOES count: otherwise the checks above
    // would pass even if the solver were ignoring every line.
    {
        Solver s;
        std::vector<Entity> ents = { line(1, {0,0}, {10,0}), line(2, {0,5}, {10,5}) };
        SolveResult r = s.solve(ents, {});
        check(r.success && r.dof == 8, "two ordinary lines = 8 DOF (the skip is not blanket)");
    }

    if (failures == 0) std::printf("pattern_dof: ALL PASS\n");
    else               std::printf("pattern_dof: %d FAILURE(S)\n", failures);
    return failures ? 1 : 0;
}
