// =====================================================================
//  tests/project/pathwalk.cpp — the ordered outward walk
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  The walk is the one genuinely new algorithm in the pattern work, and
//  every rule in it was decided rather than derived, so each is pinned
//  here by name:
//
//    the seed is always an instance, and the walk goes OUTWARD from it;
//    a fork splits and takes every branch;
//    straight ahead wins, which is also what makes branch numbers stable;
//    a branch ends where the next pivot would fall past its tip;
//    a cycle ends rather than lapping for ever;
//    the spacing does not restart at a corner.
//
//  The last two matter most: a bug in either termination rule is an
//  infinite loop rather than a wrong picture, so both are tested on a
//  shape that would hang if the rule were missing.
#include <hobbycad/sketch/pathwalk.h>
#include <hobbycad/sketch/entity.h>
#include <hobbycad/geometry/algorithms.h>
#include <cmath>
#include <cstdio>
using namespace hobbycad;
using namespace hobbycad::sketch;

static int fails = 0;
static void ck(bool ok, const char* w) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", w);
    if (!ok) ++fails;
}
static bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }

/// A construction line, which is what a guide must be made of.
static Entity guideLine(int id, double x1, double y1, double x2, double y2) {
    Entity e = createLine(id, Point2D(x1, y1), Point2D(x2, y2));
    e.isConstruction = true;
    return e;
}

/// How many seats belong to a branch.
static int onBranch(const std::vector<PathSeat>& seats, int branch) {
    int n = 0;
    for (const PathSeat& s : seats) if (s.branch == branch) ++n;
    return n;
}

/// The highest branch number used.
static int branchCount(const std::vector<PathSeat>& seats) {
    int top = 0;
    for (const PathSeat& s : seats) if (s.branch > top) top = s.branch;
    return top + 1;
}

int main() {
    // -----------------------------------------------------------------
    std::printf("pathwalk: the guide must be joined construction geometry\n");
    {
        std::vector<Entity> all{guideLine(1, 0, 0, 100, 0)};
        ck(buildPathGuide(all, {1}).ok(), "one construction line is a usable guide");

        Entity real = createLine(2, Point2D(0, 0), Point2D(100, 0));   // not construction
        std::vector<Entity> mixed{real};
        const PathGuide g = buildPathGuide(mixed, {2});
        ck(!g.ok() && g.problem.find("CONSTRUCTION") != std::string::npos,
           "ordinary geometry is refused, and the reason says construction");

        // Two lines that do not touch are two guides, not one.
        std::vector<Entity> apart{guideLine(1, 0, 0, 10, 0), guideLine(2, 50, 0, 60, 0)};
        const PathGuide split = buildPathGuide(apart, {1, 2});
        ck(!split.ok() && split.problem.find("more than one piece") != std::string::npos,
           "a guide in two pieces is refused, naming the trap");

        // The usability trap: near-but-not-coincident. 0.5 apart is joined at
        // a tolerance of 1 and separate at the default, which is the whole
        // point of the tolerance being a parameter.
        std::vector<Entity> nearly{guideLine(1, 0, 0, 10, 0), guideLine(2, 10.5, 0, 20, 0)};
        ck(!buildPathGuide(nearly, {1, 2}).ok(),
           "endpoints half a millimeter apart are NOT joined by default");
        ck(buildPathGuide(nearly, {1, 2}, 1.0).ok(),
           "and are joined when the tolerance says so");

        // A closed curve has no endpoints to weld, so it is refused rather
        // than silently dropped from the guide.
        Entity circle = createCircle(3, Point2D(0, 0), 50.0);
        circle.isConstruction = true;
        std::vector<Entity> closed{circle};
        const PathGuide cg = buildPathGuide(closed, {3});
        ck(!cg.ok() && cg.problem.find("closed curve") != std::string::npos,
           "a closed guide is refused in words, not ignored");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: a straight chain, outward from the seed\n");
    {
        // 0 --- 100 along x, seeded in the middle.
        std::vector<Entity> all{guideLine(1, 0, 0, 100, 0)};
        const PathGuide g = buildPathGuide(all, {1});
        PathWalkParams p;
        p.seed = Point2D(50, 0);
        p.spacing = 10.0;
        std::string problem;
        const std::vector<PathSeat> seats = walkPathGuide(g, p, &problem);

        ck(problem.empty(), "a plain chain walks without complaint");
        // The seed, plus 5 each way at 10 apart: 50 to 100 and 50 to 0.
        ck(seats.size() == 11, "the seed plus five each way makes eleven");
        ck(seats.front().branch == 0 && seats.front().index == 0
               && near(seats.front().position.x, 50.0),
           "the seed itself is the first instance, at branch 0 index 0");

        // Nothing past either tip: the pivot-fits rule.
        bool inside = true;
        for (const PathSeat& s : seats)
            if (s.position.x < -1e-6 || s.position.x > 100.0 + 1e-6) inside = false;
        ck(inside, "no instance lands past a tip: the pivot must FIT");

        // Symmetric by default, so both ways out of the seed are walked.
        ck(branchCount(seats) == 2, "both ways out of the seed are taken");

        // And they really are ten apart.
        bool spaced = true;
        for (const PathSeat& s : seats) {
            const double d = std::fabs(s.position.x - 50.0);
            if (std::fabs(std::fmod(d + 1e-9, 10.0)) > 1e-5) spaced = false;
        }
        ck(spaced, "every instance sits a whole number of spacings from the seed");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: direction only steers at the seed\n");
    {
        std::vector<Entity> all{guideLine(1, 0, 0, 100, 0)};
        const PathGuide g = buildPathGuide(all, {1});
        PathWalkParams p;
        p.seed = Point2D(50, 0);
        p.spacing = 10.0;

        p.direction = PatternDirection::Positive;
        const std::vector<PathSeat> fwd = walkPathGuide(g, p);
        ck(fwd.size() == 6 && branchCount(fwd) == 1,
           "Positive walks one way: the seed and five ahead");

        p.direction = PatternDirection::Negative;
        const std::vector<PathSeat> back = walkPathGuide(g, p);
        ck(back.size() == 6 && branchCount(back) == 1, "Negative walks the other way");

        bool behind = true;
        for (const PathSeat& s : back) if (s.position.x > 50.0 + 1e-6) behind = false;
        ck(behind, "and everything it placed is behind the seed");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: the spacing does not restart at a corner\n");
    {
        // Two legs of 10 meeting at a right angle, seeded at the far end of
        // the first. A spacing of 4 gives pivots at 4 and 8 along the first
        // leg, then 2 into the second, NOT 4 into it, which is what
        // restarting at the corner would give.
        std::vector<Entity> all{guideLine(1, 0, 0, 10, 0), guideLine(2, 10, 0, 10, 10)};
        const PathGuide g = buildPathGuide(all, {1, 2});
        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 4.0;
        p.direction = PatternDirection::Positive;
        const std::vector<PathSeat> seats = walkPathGuide(g, p);

        // Seed at (0,0); then (4,0), (8,0); corner at (10,0); then (10,2),
        // (10,6), (10,10).
        ck(seats.size() == 6, "six instances across the corner");
        bool found2 = false;
        for (const PathSeat& s : seats)
            if (near(s.position.x, 10.0, 1e-5) && near(s.position.y, 2.0, 1e-5)) found2 = true;
        ck(found2, "the first instance past the corner is 2 in, carrying the leftover");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: a fork splits and straight ahead wins\n");
    {
        // A Y: the stem runs along x, then one arm carries straight on and
        // the other turns up. Aaron: "the vehicle splits and goes down both
        // paths of the road at the same time", and "straight ahead wins".
        std::vector<Entity> all{
            guideLine(1, 0, 0, 40, 0),      // stem
            guideLine(2, 40, 0, 80, 0),     // straight on
            guideLine(3, 40, 0, 40, 40),    // turning up
        };
        const PathGuide g = buildPathGuide(all, {1, 2, 3});
        ck(g.ok(), "a Y is a usable guide");

        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 10.0;
        p.direction = PatternDirection::Positive;
        std::string problem;
        const std::vector<PathSeat> seats = walkPathGuide(g, p, &problem);
        ck(problem.empty(), "and it walks");

        // Both arms are taken, so there are two branches from one seed
        // direction.
        ck(branchCount(seats) == 2, "the fork split: both arms were walked");

        // Straight ahead CONTINUES branch 0, so the instance at (50,0) is on
        // branch 0 while the one at (40,10) is on the new branch. This is
        // the assertion that makes branch identity deterministic, which is
        // what keeps a suppressed instance suppressed.
        int straightBranch = -1;
        int turnBranch = -1;
        for (const PathSeat& s : seats) {
            if (near(s.position.x, 50.0, 1e-5) && near(s.position.y, 0.0, 1e-5))
                straightBranch = s.branch;
            if (near(s.position.x, 40.0, 1e-5) && near(s.position.y, 10.0, 1e-5))
                turnBranch = s.branch;
        }
        ck(straightBranch == 0, "the arm that goes straight on KEEPS the branch");
        ck(turnBranch > 0, "the arm that turns starts a new one");

        // Walking it again gives the same numbering, or suppression by index
        // would not survive a regeneration.
        const std::vector<PathSeat> again = walkPathGuide(g, p);
        bool stable = again.size() == seats.size();
        for (std::size_t i = 0; stable && i < seats.size(); ++i) {
            if (again[i].branch != seats[i].branch || again[i].index != seats[i].index)
                stable = false;
        }
        ck(stable, "a second walk numbers everything identically");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: a short branch simply gets fewer\n");
    {
        // The turning arm is only 5 long, so at a spacing of 10 no pivot
        // fits on it at all. There is no count to cap the run: the geometry
        // decides, at both ends.
        std::vector<Entity> all{
            guideLine(1, 0, 0, 40, 0),
            guideLine(2, 40, 0, 80, 0),
            guideLine(3, 40, 0, 40, 5),
        };
        const PathGuide g = buildPathGuide(all, {1, 2, 3});
        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 10.0;
        p.direction = PatternDirection::Positive;
        const std::vector<PathSeat> seats = walkPathGuide(g, p);

        bool onStub = false;
        for (const PathSeat& s : seats)
            if (s.onEntityId == 3) onStub = true;
        ck(!onStub, "a branch too short for even one pivot gets none");
        // The long arm still gets its share, so the stub did not poison it.
        ck(onBranch(seats, 0) > 4, "and the arm that does fit is unaffected");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: a cycle terminates\n");
    {
        // A closed square, 40 a side. Without a termination rule this laps
        // for ever, so this is the test that would HANG rather than fail.
        std::vector<Entity> all{
            guideLine(1, 0, 0, 40, 0),
            guideLine(2, 40, 0, 40, 40),
            guideLine(3, 40, 40, 0, 40),
            guideLine(4, 0, 40, 0, 0),
        };
        const PathGuide g = buildPathGuide(all, {1, 2, 3, 4});
        ck(g.ok(), "a closed loop is a usable guide");

        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 10.0;
        p.direction = PatternDirection::Positive;
        std::string problem;
        const std::vector<PathSeat> seats = walkPathGuide(g, p, &problem);

        // The guard reports itself as a bug, so its absence from `problem`
        // is the real assertion here: termination was geometric.
        ck(problem.empty(), "it terminated by a RULE, not by hitting the guard");
        // 160 round at 10 apart is 16, and the seed is one of them.
        ck(seats.size() <= 17, "one lap and no more");
        ck(seats.size() >= 16, "and a full lap, not a short one");
    }

    {
        // The same loop with an instance that has an extent: the no-overlap
        // rule now bites first, which is Aaron's own rule for cycles.
        std::vector<Entity> all{
            guideLine(1, 0, 0, 40, 0),
            guideLine(2, 40, 0, 40, 40),
            guideLine(3, 40, 40, 0, 40),
            guideLine(4, 0, 40, 0, 0),
        };
        const PathGuide g = buildPathGuide(all, {1, 2, 3, 4});
        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 10.0;
        p.instanceExtentAlong = 9.0;
        p.direction = PatternDirection::Positive;
        std::string problem;
        const std::vector<PathSeat> seats = walkPathGuide(g, p, &problem);
        ck(problem.empty(), "the no-overlap rule terminates it too, without the guard");
        ck(seats.size() <= 17, "and it still stops within one lap");
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: what it refuses\n");
    {
        std::vector<Entity> all{guideLine(1, 0, 0, 100, 0)};
        const PathGuide g = buildPathGuide(all, {1});
        PathWalkParams p;
        p.seed = Point2D(50, 0);
        p.spacing = 0.0;
        std::string problem;
        ck(walkPathGuide(g, p, &problem).empty() && !problem.empty(),
           "a spacing of zero is refused, with a reason");

        // A negative spacing is the same run mirrored, not an error: overlap
        // is a person's choice everywhere else in this feature.
        p.spacing = -10.0;
        problem.clear();
        ck(!walkPathGuide(g, p, &problem).empty() && problem.empty(),
           "a negative spacing is accepted, like every other spacing here");
    }


    // -----------------------------------------------------------------
    std::printf("pathwalk: when the guide changes under it\n");
    {
        // Three legs in a row. The seed sits on the middle one, which is the
        // anchor the whole walk starts from.
        std::vector<Entity> all{
            guideLine(1, 0, 0, 40, 0),
            guideLine(2, 40, 0, 80, 0),
            guideLine(3, 80, 0, 120, 0),
        };
        PathPatternDef def;
        def.pathEntityIds = {1, 2, 3};
        def.seed = Point2D(60, 0);          // on leg 2

        // Removing something that was never part of the guide changes nothing.
        {
            PathPatternDef d = def;
            ck(pathPatternAfterGuideLoss(d, {99}, all) == PathPatternSurvival::Unaffected,
               "removing unrelated geometry leaves the pattern alone");
            ck(d.pathEntityIds.size() == 3, "and the guide list is untouched");
        }

        // Losing a leg the seed is NOT on shrinks the pattern: the instances
        // that sat there go, the rest lives on.
        {
            PathPatternDef d = def;
            std::vector<Entity> left{all[0], all[1]};     // 3 deleted
            ck(pathPatternAfterGuideLoss(d, {3}, left) == PathPatternSurvival::Shrunk,
               "losing a far leg SHRINKS the pattern rather than killing it");
            ck(d.pathEntityIds.size() == 2 && d.pathEntityIds[0] == 1
                   && d.pathEntityIds[1] == 2,
               "and the deleted leg is out of the guide list");
        }

        // Losing the leg the SEED sits on leaves no origin to re-derive from,
        // so the DEFINITION dies. Aaron's rule, and the reason the seed is
        // not incidental.
        {
            PathPatternDef d = def;
            std::vector<Entity> left{all[0], all[2]};     // 2 deleted, the seed's leg
            ck(pathPatternAfterGuideLoss(d, {2}, left) == PathPatternSurvival::Dead,
               "losing the SEED's own leg kills the pattern");
        }

        // The whole guide going is the same answer for the same reason.
        {
            PathPatternDef d = def;
            std::vector<Entity> none;
            ck(pathPatternAfterGuideLoss(d, {1, 2, 3}, none) == PathPatternSurvival::Dead,
               "losing the whole guide kills it too");
            ck(d.pathEntityIds.empty(), "and leaves no guide behind to walk");
        }

        // A seed sitting exactly on a joint survives the loss of ONE side of
        // it, because the joint itself is still there on the other leg.
        {
            PathPatternDef d = def;
            d.seed = Point2D(80, 0);                      // the joint of 2 and 3
            std::vector<Entity> left{all[0], all[1]};     // 3 deleted
            ck(pathPatternAfterGuideLoss(d, {3}, left) == PathPatternSurvival::Shrunk,
               "a seed on a joint survives losing one side of it");
        }
    }


    // -----------------------------------------------------------------
    std::printf("pathwalk: the branch geometry the walk lays out\n");
    {
        // Two legs at a right angle. The branch that crosses the corner must
        // come back as ONE continuous polyline, because that is what makes
        // deformation along a path possible without solving the junction.
        std::vector<Entity> all{guideLine(1, 0, 0, 10, 0), guideLine(2, 10, 0, 10, 10)};
        const PathGuide g = buildPathGuide(all, {1, 2});
        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 4.0;
        p.direction = PatternDirection::Positive;
        std::vector<PathBranch> branches;
        const std::vector<PathSeat> seats = walkPathGuide(g, p, nullptr, &branches);

        ck(!seats.empty(), "the walk still works with branches asked for");
        ck(branches.size() == 1, "one branch, because straight-ahead carried it round");
        if (!branches.empty()) {
            ck(branches[0].poly.size() >= 3,
               "and its polyline spans BOTH legs, not just the one it started on");
            // 10 along and 10 up.
            const double len = geometry::pathLength(branches[0].poly);
            ck(near(len, 20.0, 1e-6), "so the branch measures the full 20");
            ck(near(branches[0].originAlong, 0.0),
               "and its origin is the seed, which sits at the branch start here");
        }
    }

    // -----------------------------------------------------------------
    std::printf("pathwalk: deformation along a path\n");
    {
        // A straight branch first: deforming along a STRAIGHT line must give
        // back the same shape, moved. If that is wrong, nothing curved will
        // be right either, and the error would be much harder to see.
        std::vector<Entity> all{guideLine(1, 0, 0, 100, 0)};
        const PathGuide g = buildPathGuide(all, {1});
        PathWalkParams p;
        p.seed = Point2D(50, 0);
        p.spacing = 10.0;
        p.direction = PatternDirection::Positive;
        std::vector<PathBranch> branches;
        walkPathGuide(g, p, nullptr, &branches);
        ck(!branches.empty(), "a straight guide gives a branch");

        if (!branches.empty()) {
            Entity box;
            box.id = 5;
            box.type = EntityType::Rectangle;
            box.points = {Point3(-4, -2, 0), Point3(4, -2, 0),
                          Point3(4, 2, 0), Point3(-4, 2, 0)};

            std::vector<Entity> out;
            bool spans = false;
            // seatAlong is from the SEED, so the seed's own seat is 0.
            const DeformResult r = deformEntityOnPath(box, Point2D(0, 0), branches[0],
                                                      0.0, 0.0, 0.05, out, &spans);
            ck(r == DeformResult::Tessellated,
               "along a general path NOTHING converts exactly, and it says so");
            ck(out.size() == 1, "the whole entity comes back as one spline");
            ck(!spans, "an instance clear of the ends does not report spanning one");

            // On a straight branch the flow is a pure translation, so every
            // point keeps its offset from the seat.
            bool moved = true;
            for (const Point3& v : out.front().points) {
                if (v.x < 45.0 || v.x > 55.0 || v.y < -2.1 || v.y > 2.1) moved = false;
            }
            ck(moved, "and on a STRAIGHT branch the result is the source, translated");
        }
    }

    {
        // Now a curve. A box flowed round a right-angled corner must bend:
        // its outline can no longer sit inside the straight box's bounds.
        std::vector<Entity> all{guideLine(1, 0, 0, 20, 0), guideLine(2, 20, 0, 20, 20)};
        const PathGuide g = buildPathGuide(all, {1, 2});
        PathWalkParams p;
        p.seed = Point2D(0, 0);
        p.spacing = 8.0;
        p.direction = PatternDirection::Positive;
        std::vector<PathBranch> branches;
        walkPathGuide(g, p, nullptr, &branches);
        ck(!branches.empty(), "a cornered guide gives a branch");

        if (!branches.empty()) {
            Entity box;
            box.id = 6;
            box.type = EntityType::Rectangle;
            box.points = {Point3(-6, -2, 0), Point3(6, -2, 0),
                          Point3(6, 2, 0), Point3(-6, 2, 0)};
            std::vector<Entity> out;
            // Seated AT the corner, so the instance straddles it.
            const DeformResult r = deformEntityOnPath(box, Point2D(0, 0), branches[0],
                                                      20.0, 0.0, 0.05, out, nullptr);
            ck(r == DeformResult::Tessellated, "a box straddling a corner deforms");
            bool bent = false;
            for (const Point3& v : out.front().points) {
                // A rigid copy at the corner would span x in [14, 26] at
                // y in [-2, 2]. Bending carries material UP the second leg.
                if (v.y > 4.0) bent = true;
            }
            ck(bent, "and it BENDS round the corner rather than sticking out straight");
        }
    }

    {
        // Overhanging a tip: the frame clamps to the end rather than flying
        // off, so the instance flattens out instead of producing nonsense.
        std::vector<Entity> all{guideLine(1, 0, 0, 20, 0)};
        const PathGuide g = buildPathGuide(all, {1});
        PathWalkParams p;
        p.seed = Point2D(19, 0);
        p.spacing = 10.0;
        p.direction = PatternDirection::Positive;
        std::vector<PathBranch> branches;
        walkPathGuide(g, p, nullptr, &branches);
        ck(!branches.empty(), "a seed near the tip still gives a branch");

        if (!branches.empty()) {
            Entity box;
            box.id = 7;
            box.type = EntityType::Rectangle;
            box.points = {Point3(-5, -1, 0), Point3(5, -1, 0),
                          Point3(5, 1, 0), Point3(-5, 1, 0)};
            std::vector<Entity> out;
            bool spans = false;
            const DeformResult r = deformEntityOnPath(box, Point2D(0, 0), branches[0],
                                                      0.0, 0.0, 0.05, out, &spans);
            ck(r == DeformResult::Tessellated, "an instance overhanging a tip still deforms");
            ck(spans, "and it reports reaching past the end, rather than staying quiet");
        }
    }

    if (fails == 0) std::printf("pathwalk: ALL PASS\n");
    else            std::printf("pathwalk: %d FAILURE(S)\n", fails);
    return fails ? 1 : 0;
}
