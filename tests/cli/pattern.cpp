// =====================================================================
//  tests/cli/pattern.cpp — the `pattern` command builds a DRIVEN pattern
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  The headless path for the feature, so a pattern can be made and checked
//  without clicking anything. What matters here is not that entities
//  appear, but that they appear LINKED: every instance names its source and
//  its index, and sits in a Pattern group that carries the parameters.
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>
#include <hobbycad/sketch/operations.h>
#include "cliengine.h"
#include "clihistory.h"
#include "headlesshost.h"

using namespace hobbycad;
static int fails = 0;
static void ck(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++fails;
}

namespace {
struct Fixture {
    CliHistory history;
    HeadlessDocumentHost host;
    CliEngine engine{history};
    Fixture() { engine.setDocumentHost(&host); engine.setUndoHost(&host); }
    CliResult run(const char* l) { return engine.execute(l); }
};

/// Every entity of the open sketch, via a finished sketch in the project.
/// The checks that read it sit inside `if (sk)`, so a sketch that never
/// reached the project would skip them all and the suite would still pass;
/// its absence is therefore a failure of its own, recorded here.
const hobbycad::SketchData* onlySketch(const HeadlessDocumentHost& host) {
    const Project* p = host.hostProject();
    const bool found = p && !p->sketches().empty();
    ck(found, "the finished sketch reached the project");
    return found ? &p->sketches().front() : nullptr;
}

/// The deformation method the finished sketch's pattern group records,
/// whatever its kind; empty when there is no such group or it is rigid.
std::string recordedDeformation(const HeadlessDocumentHost& host) {
    if (const hobbycad::SketchData* sk = onlySketch(host))
        for (const sketch::Group& gr : sk->groups)
            if (gr.hasPattern) return sketch::patternDeformationKey(gr);
    return std::string();
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

/// Where a rectangular pattern's copies start, made by `make` on a line
/// from 0,0 to 10,0 and then edited by each `pattern set <group> <edit>`.
/// `ok` is false when any command was refused.
struct Spread {
    bool ok = true;
    int count = 0;
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
};
Spread spread(const char* make, const std::vector<std::string>& edits)
{
    Spread s;
    Fixture f;
    f.run("create sketch XY S");
    f.run("line from 0,0 to 10,0");
    const CliResult made = f.run(make);
    s.ok = made.exitCode == 0;
    int gid = -1;
    std::sscanf(made.output.c_str(), "Pattern %d:", &gid);
    for (const std::string& edit : edits) {
        const std::string line = "pattern set " + std::to_string(gid) + " " + edit;
        if (f.run(line.c_str()).exitCode != 0) s.ok = false;
    }
    f.run("finish");
    if (const hobbycad::SketchData* sk = onlySketch(f.host)) {
        for (const sketch::Entity& e : sk->entities) {
            if (e.patternSourceId < 0) continue;
            ++s.count;
            s.x0 = std::min(s.x0, e.points[0].x); s.x1 = std::max(s.x1, e.points[0].x);
            s.y0 = std::min(s.y0, e.points[0].y); s.y1 = std::max(s.y1, e.points[0].y);
        }
    }
    return s;
}
}  // namespace

int main() {
    std::printf("pattern command\n");
    Fixture f;
    ck(f.run("create sketch XY P").exitCode == 0, "create a sketch");
    ck(f.run("line from 0,0 to 10,0").exitCode == 0, "a line to pattern (entity 1)");

    ck(f.run("pattern").exitCode != 0, "bare 'pattern' is refused with usage");
    ck(f.run("pattern rect 99 countx 3 spacingx 25").exitCode != 0,
       "an entity that does not exist is refused");
    ck(f.run("pattern rect 1 countx 3 spacingx notanumber").exitCode != 0,
       "a non-numeric spacing is refused");
    ck(f.run("pattern rect 1 countx 0 spacingx 25").exitCode != 0,
       "a count below one is refused");

    // With no spacing given, the pattern is spaced by the source's own
    // extent plus the gap, so it never appears on top of itself. A 30 wide
    // source, deliberately wider than the fixed 20 this used to be: at 20
    // the copy would overlap it.
    {
        Fixture d;
        d.run("create sketch XY P");
        d.run("rectangle from 0,0 to 30,10");
        ck(d.run("pattern rect 1 countx 2").exitCode == 0, "a pattern with no spacing given");
        d.run("finish");
        double at = -1.0;
        if (const hobbycad::SketchData* dsk = onlySketch(d.host))
            for (const sketch::Entity& e : dsk->entities)
                if (e.patternSourceId == 1 && !e.points.empty()) at = e.points[0].x;
        ck(std::fabs(at - 40.0) < 1e-6, "sits 40 across: the source's 30 plus the 10 mm gap");
    }

    ck(f.run("pattern rect 1 countx 3 spacingx 25").exitCode == 0, "a 3-wide pattern is made");
    ck(f.run("finish").exitCode == 0, "finish the sketch");

    const hobbycad::SketchData* sk = onlySketch(f.host);
    ck(sk != nullptr, "the sketch persisted");
    if (sk) {
        int instances = 0;
        int linked = 0;
        for (const sketch::Entity& e : sk->entities) {
            if (e.patternSourceId < 0) continue;
            ++instances;
            if (e.patternSourceId == 1 && e.patternIy == 0) ++linked;
        }
        ck(instances == 2, "two instances beside the original");
        ck(linked == instances, "each names its source and carries its index");

        const sketch::Group* g = nullptr;
        for (const sketch::Group& candidate : sk->groups)
            if (candidate.kind == sketch::GroupKind::Pattern) { g = &candidate; break; }
        ck(g != nullptr, "a Pattern group was made");
        if (g) {
            ck(g->hasPattern && g->pattern.countX == 3 && g->pattern.distanceX == 25.0,
               "and it carries the parameters that built it");
            ck(g->entityIds.size() == 3, "source and instances are all members");
        }

        // A driven instance must not be registered with the solver, so the
        // geometry is placed where the definition says.
        bool placed = false;
        for (const sketch::Entity& e : sk->entities)
            if (e.patternSourceId == 1 && e.patternIx == 2)
                placed = e.points.size() == 2 && e.points[0].x > 49.9 && e.points[0].x < 50.1;
        ck(placed, "the second instance sits at 50 along");
    }

    // Overlap is a person's choice: a negative spacing is accepted, not clamped.
    Fixture g;
    g.run("create sketch XY Q");
    g.run("line from 0,0 to 10,0");
    ck(g.run("pattern rect 1 countx 2 spacingx -5").exitCode == 0,
       "a negative spacing is allowed (overlap is advisory, not forbidden)");
    g.run("finish");
    if (const hobbycad::SketchData* sk2 = onlySketch(g.host)) {
        bool negative = false;
        for (const sketch::Entity& e : sk2->entities)
            if (e.patternSourceId == 1 && e.patternIx == 1)
                negative = e.points.size() == 2 && std::fabs(e.points[0].x + 5.0) < 1e-6;
        ck(negative, "and the instance really sits at -5, not clamped");
    }

    // Symmetric counts per side, so 1 gives three instances in all.
    Fixture h;
    h.run("create sketch XY R");
    h.run("line from 0,0 to 10,0");
    ck(h.run("pattern rect 1 countx 1 spacingx 20 symmetricx").exitCode == 0,
       "symmetricx is accepted");
    h.run("finish");
    if (const hobbycad::SketchData* sk3 = onlySketch(h.host)) {
        int n = 0;
        for (const sketch::Entity& e : sk3->entities) if (e.patternSourceId >= 0) ++n;
        ck(n == 2, "symmetric count 1 -> 2 instances either side of the original");
    }

    // Each axis has its own direction, so a grid can be centered
    // horizontally, vertically or both; and `pattern set` takes the words
    // the properties panel lists.
    std::printf("pattern command: directions per axis\n");
    {
        const char* make =
            "pattern rect 1 countx 1 spacingx 20 county 1 spacingy 30 symmetricx symmetricy";
        Spread s = spread(make, {});
        ck(s.ok, "symmetricx and symmetricy together are accepted");
        ck(s.count == 8, "centered both ways: a 3x3 grid, 8 copies around the original");
        ck(near(s.x0, -20) && near(s.x1, 20) && near(s.y0, -30) && near(s.y1, 30),
           "centered horizontally AND vertically on the source");

        s = spread(make, {"directionX left", "directionY down", "countX 3", "countY 2"});
        ck(s.ok, "pattern set takes directionX left and directionY down by word");
        ck(s.count == 5 && near(s.x0, -40) && near(s.x1, 0) && near(s.y0, -30) && near(s.y1, 0),
           "left and down run the grid from the source toward -x and -y");

        s = spread(make, {"directionX left", "countX 3", "countY 2"});
        ck(s.ok && near(s.x1, 0) && near(s.y0, -60) && near(s.y1, 60),
           "centered vertically alone, while still running left");

        ck(!spread(make, {"directionX sideways"}).ok, "a word the list does not hold is refused");
        ck(!spread(make, {"directionX 3"}).ok, "and so is a number past the list");
        ck(spread(make, {"directionX 1"}).ok, "a choice's number in the list is taken too");

        // A span with margins: 100 across less 10 clear at each end, so
        // three instances (the original among them) are 40 apart.
        s = spread("pattern rect 1 countx 3 spacingx 100 spanx marginx 10", {});
        ck(s.ok && s.count == 2 && near(s.x1 - s.x0, 40),
           "spanx with marginx takes the margins off the span");
    }


    // ---- circular and arc ------------------------------------------
    std::printf("pattern command: circular\n");
    Fixture c;
    c.run("create sketch XY C");
    c.run("circle at 0,0 radius 2");
    ck(c.run("pattern circ 1 count 6 radius 30").exitCode == 0, "a 6-around pattern is made");
    ck(c.run("pattern circ 1 radius 0").exitCode != 0, "a radius of zero is refused");
    c.run("finish");
    if (const hobbycad::SketchData* sk = onlySketch(c.host)) {
        int instances = 0;
        int guides = 0;
        for (const sketch::Entity& e : sk->entities) {
            if (e.patternSourceId >= 0) ++instances;
            if (e.isConstruction && e.type == sketch::EntityType::Circle) ++guides;
        }
        ck(instances == 5, "five instances beside the original");
        ck(guides == 1, "and ONE construction circle, the guide the pattern owns");

        const sketch::Group* g = nullptr;
        for (const sketch::Group& cand : sk->groups)
            if (cand.kind == sketch::GroupKind::Pattern) g = &cand;
        ck(g && g->patternKind == sketch::PatternKind::Circular, "the group knows its kind");
        ck(g && g->patternGuideId >= 0, "and names the guide it owns");
        ck(g && g->circPattern.count == 6 && g->circPattern.radius == 30.0,
           "carrying the numbers that built it");
    }

    std::printf("pattern command: arc\n");
    Fixture a2;
    a2.run("create sketch XY A2");
    a2.run("circle at 0,0 radius 2");
    ck(a2.run("pattern arc 1 count 3 radius 20 sweep 90").exitCode == 0, "an arc pattern is made");
    a2.run("finish");
    if (const hobbycad::SketchData* sk = onlySketch(a2.host)) {
        int arcs = 0;
        for (const sketch::Entity& e : sk->entities)
            if (e.isConstruction && e.type == sketch::EntityType::Arc) ++arcs;
        ck(arcs == 1, "the guide is an ARC, not a circle");
    }


    // ---- deformation, on a circle -----------------------------------
    //  Aaron's worked example, through the headless path: a rectangle bent
    //  round a circle becomes an annular sector, and six of them are the
    //  spokes of a wheel.
    std::printf("pattern command: deformation\n");
    {
        Fixture d;
        d.run("create sketch XY D1");
        // 20 across the guide by 40 along it. Deliberately not a square: a
        // square is symmetric under a swap of the two axes and so cannot
        // show one up.
        d.run("rectangle from -10,-20 to 10,20");
        ck(d.run("pattern circ 1 count 6 radius 100 deform").exitCode == 0,
           "a deformed circular pattern is made");
        d.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(d.host)) {
            int arcs = 0;
            int lines = 0;
            int masters = 0;
            int guides = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.patternFlatMaster) { ++masters; continue; }
                if (e.isConstruction) { ++guides; continue; }
                if (e.type == sketch::EntityType::Arc) ++arcs;
                if (e.type == sketch::EntityType::Line) ++lines;
            }
            ck(masters == 1,
               "the source became the FLAT MASTER: kept, but no longer instance zero");
            ck(guides == 1, "the guide circle is still there");
            // Six instances, each an annular sector of two arcs and two
            // radial lines.
            ck(arcs == 12, "six sectors contribute twelve concentric arcs");
            ck(lines == 12, "and twelve straight radial lines");
            // Every piece is linked to the source and carries its index, or
            // suppression and regeneration would have nothing to key on.
            int linked = 0;
            for (const sketch::Entity& e : sk->entities)
                if (e.patternSourceId == 1) ++linked;
            ck(linked == 24, "every one of the 24 pieces names its source");
        }
        const sketch::Group* g = nullptr;
        if (const hobbycad::SketchData* sk = onlySketch(d.host)) {
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
        }
        ck(g && g->circPattern.deformation == "bend",
           "and the group records that it is deformed, so a reload rebuilds it the same way");
    }

    {
        // Deformation follows the guide, so it contradicts the two
        // orientations that do not.
        Fixture d2;
        d2.run("create sketch XY D2");
        d2.run("rectangle from -10,-20 to 10,20");
        ck(d2.run("pattern circ 1 count 6 radius 100 parallel deform").exitCode != 0,
           "deform is refused alongside parallel, rather than silently ignored");
        ck(d2.run("pattern circ 1 count 6 radius 100 normal deform").exitCode != 0,
           "and alongside normal");
        ck(d2.run("pattern circ 1 count 6 radius 100 deform").exitCode == 0,
           "but accepted on its own, where the copies do follow the guide");
        d2.run("finish");
        ck(recordedDeformation(d2.host) == "bend", "and the copies are deformed");
    }

    {
        // A center inside the geometry would fold it through itself, which
        // has no answer, so it is refused rather than drawn wrong.
        Fixture d3;
        d3.run("create sketch XY D3");
        d3.run("rectangle from -10,-20 to 10,20");
        const CliResult r = d3.run("pattern circ 1 count 6 radius 4 deform");
        ck(r.exitCode != 0, "a radius that puts the center inside the source is refused");
        ck(r.error.find("fold") != std::string::npos,
           "and the refusal says why, naming the fold");
    }


    // ---- along a path -----------------------------------------------
    //  The guide is REFERENCED, never owned, which is the difference that
    //  decides two behaviors: deleting the pattern leaves the path alone,
    //  and deleting the path removes the pattern rather than the person's
    //  own geometry. So the assertions below check what the group does NOT
    //  contain as carefully as what it does.
    std::printf("pattern command: along a path\n");
    {
        Fixture t;
        t.run("create sketch XY P1");
        t.run("circle at 0,0 radius 1");                       // entity 1, the source
        t.run("line from 0,0 to 100,0 construction");          // entity 2, the guide
        const CliResult made =
            t.run("pattern path 1 guide 2 seed 0,0 spacing 20 forward");
        ck(made.exitCode == 0, "a path pattern is made");
        ck(made.output.find("referenced") != std::string::npos,
           "and it says the guide is referenced, not owned");
        t.run("finish");

        if (const hobbycad::SketchData* sk = onlySketch(t.host)) {
            int copies = 0;
            for (const sketch::Entity& e : sk->entities)
                if (e.patternSourceId == 1) ++copies;
            // The seed is the source itself, so 100 at 20 apart gives five
            // copies beyond it.
            ck(copies == 5, "five copies beyond the seed along a 100 long guide");

            const sketch::Group* g = nullptr;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            ck(g && g->patternKind == sketch::PatternKind::Path,
               "the group records that it is a PATH pattern");
            ck(g && !g->containsEntity(2),
               "the guide is NOT a group member: it is referenced, not owned");
            ck(g && g->patternGuideId < 0,
               "and it is not the owned guide either, which a circular pattern would set");
            ck(g && g->pathPattern.pathEntityIds.size() == 1
                   && g->pathPattern.pathEntityIds.front() == 2,
               "the definition names the guide it follows");
            ck(g && g->pathPattern.spacing == 20.0, "and the spacing it was given");
        }
    }

    {
        // The guide must be construction geometry. The pattern walks what is
        // there; it converts nothing on anyone's behalf.
        Fixture t2;
        t2.run("create sketch XY P2");
        t2.run("circle at 0,0 radius 1");
        t2.run("line from 0,0 to 100,0");       // left as ordinary geometry
        const CliResult r = t2.run("pattern path 1 guide 2 seed 0,0 spacing 20");
        ck(r.exitCode != 0, "an ordinary-geometry guide is refused");
        ck(r.error.find("CONSTRUCTION") != std::string::npos,
           "and the refusal says construction");
    }

    {
        // The seed decides which forks lie downstream, so it is required
        // rather than guessed.
        Fixture t3;
        t3.run("create sketch XY P3");
        t3.run("circle at 0,0 radius 1");
        t3.run("line from 0,0 to 100,0 construction");
        const CliResult r = t3.run("pattern path 1 guide 2 spacing 20");
        ck(r.exitCode != 0, "a path pattern with no seed is refused");
        ck(r.error.find("seed") != std::string::npos, "and the reason names the seed");

        // Following itself is not a pattern.
        const CliResult self = t3.run("pattern path 2 guide 2 seed 0,0");
        ck(self.exitCode != 0, "an entity cannot be both source and guide");
    }

    {
        // A fork: the walk splits and takes every arm, so one seed yields
        // more than one branch and `patternIx` tells them apart.
        Fixture t4;
        t4.run("create sketch XY P4");
        t4.run("circle at 0,0 radius 1");            // 1, source
        t4.run("line from 0,0 to 40,0 construction");     // 2, stem
        t4.run("line from 40,0 to 80,0 construction");   // 3, straight on
        t4.run("line from 40,0 to 40,40 construction");  // 4, turning up
        ck(t4.run("pattern path 1 guide 2,3,4 seed 0,0 spacing 10 forward").exitCode == 0,
           "a forked guide takes a pattern");
        t4.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(t4.host)) {
            int branches = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.patternSourceId != 1) continue;
                if (e.patternIx + 1 > branches) branches = e.patternIx + 1;
            }
            ck(branches >= 2, "the fork produced more than one branch");
        }
    }

    {
        // A guide in two pieces is two guides. Saying so beats silently
        // patterning along only one of them.
        Fixture t5;
        t5.run("create sketch XY P5");
        t5.run("circle at 0,0 radius 1");
        t5.run("line from 0,0 to 10,0 construction");
        t5.run("line from 50,0 to 60,0 construction");
        const CliResult r = t5.run("pattern path 1 guide 2,3 seed 0,0 spacing 4");
        ck(r.exitCode != 0, "a guide in two pieces is refused");
        ck(r.error.find("more than one piece") != std::string::npos,
           "and the refusal names the trap");
    }


    // ---- mirror: the King's eight neighbors ------------------------
    std::printf("pattern command: mirror\n");
    {
        Fixture m;
        m.run("create sketch XY M1");
        m.run("line from -2,-1 to 2,1");                // entity 1
        ck(m.run("pattern mirror 1 e").exitCode == 0, "a single mirror east is made");
        m.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m.host)) {
            int copies = 0;
            int axes = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.patternSourceId == 1) ++copies;
                else if (e.isConstruction) ++axes;
            }
            ck(copies == 1, "one reflection");
            ck(axes == 1, "and ONE owned axis line, as the plain mirror always had");

            const sketch::Group* g = nullptr;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            ck(g && g->patternKind == sketch::PatternKind::Mirror, "the group is a MIRROR");
            ck(g && g->mirrorPattern.neighbors == sketch::MirrorE, "filling the east cell");
            ck(g && g->mirrorPattern.lineIds[sketch::MirrorEdgeRight] >= 0
                   && g->mirrorPattern.lineIds[sketch::MirrorEdgeTop] < 0,
               "owning the right edge's line and no other");
            ck(g && g->patternGuideId < 0,
               "and patternGuideId stays unset, because a mirror may own four lines");
        }
    }

    {
        // The whole King: eight neighbors, four owned axis lines.
        Fixture m2;
        m2.run("create sketch XY M2");
        m2.run("line from -2,-1 to 2,1");
        ck(m2.run("pattern mirror 1 all").exitCode == 0, "the whole King's move set is made");
        m2.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m2.host)) {
            int copies = 0;
            int axes = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.patternSourceId == 1) ++copies;
                else if (e.isConstruction) ++axes;
            }
            ck(copies == 8, "eight reflections, one per neighboring cell");
            ck(axes == 4, "and FOUR owned axis lines, one per cell edge");

            bool seen[9] = {false, false, false, false, false, false, false, false, false};
            for (const sketch::Entity& e : sk->entities)
                if (e.patternSourceId == 1 && e.patternIx >= 1 && e.patternIx <= 8)
                    seen[e.patternIx] = true;
            bool allEight = true;
            for (int i = 1; i <= 8; ++i) if (!seen[i]) allEight = false;
            ck(allEight, "numbered 1 to 8, so any cell can be suppressed by index");
        }
    }

    {
        // A subset: the King need not go all eight ways.
        Fixture m3;
        m3.run("create sketch XY M3");
        m3.run("line from -2,-1 to 2,1");
        ck(m3.run("pattern mirror 1 n e se").exitCode == 0, "three directions are accepted");
        m3.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m3.host)) {
            int copies = 0;
            int axes = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.patternSourceId == 1) ++copies;
                else if (e.isConstruction) ++axes;
            }
            ck(copies == 3, "three reflections");
            // N needs the top, E the right, SE the right and the bottom: so
            // three edges, not four. The lines follow the choice.
            ck(axes == 3, "and only the three edges those three directions need");
        }
    }

    {
        Fixture m4;
        m4.run("create sketch XY M4");
        m4.run("line from -2,-1 to 2,1");
        ck(m4.run("pattern mirror 1 edges").exitCode == 0, "'edges' is accepted");
        m4.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m4.host)) {
            int copies = 0;
            for (const sketch::Entity& e : sk->entities)
                if (e.patternSourceId == 1) ++copies;
            ck(copies == 4, "and gives the four edge neighbors");
        }
    }

    {
        // Naming no direction falls back to the plain single mirror rather
        // than doing nothing at all.
        Fixture m5;
        m5.run("create sketch XY M5");
        m5.run("line from -2,-1 to 2,1");
        ck(m5.run("pattern mirror 1").exitCode == 0, "naming no direction still works");
        m5.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m5.host)) {
            int copies = 0;
            for (const sketch::Entity& e : sk->entities)
                if (e.patternSourceId == 1) ++copies;
            ck(copies == 1, "falling back to the single mirror east");
        }
    }

    {
        // The default cell sits CLEAR of the geometry: an axis through it
        // would reflect it onto itself, which is a copy nobody can see.
        Fixture m6;
        m6.run("create sketch XY M6");
        m6.run("line from -5,0 to 5,0");
        ck(m6.run("pattern mirror 1 e").exitCode == 0, "a mirror with no cell given works");
        m6.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m6.host)) {
            const sketch::Group* g = nullptr;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            ck(g && g->mirrorPattern.halfWidth > 5.0,
               "and its cell clears the geometry rather than cutting through it");
        }
    }

    // ---- radial mirror ----------------------------------------------
    std::printf("pattern command: radial mirror\n");
    {
        Fixture m;
        m.run("create sketch XY R1");
        m.run("rectangle from 12,1 to 18,4");                  // entity 1
        const CliResult made = m.run("pattern radial-mirror 1 at 0,0 outward");
        ck(made.exitCode == 0, "a radial mirror outward is made");
        ck(made.output.find("deformed exactly") != std::string::npos,
           "deformed by default, and exactly, for a rectangle");
        m.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m.host)) {
            const sketch::Group* g = nullptr;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            ck(g && g->patternKind == sketch::PatternKind::RadialMirror, "as a radial mirror");
            int pieces = 0;
            int arcs = 0;
            for (const hobbycad::SketchEntityData& e : sk->entities) {
                if (e.patternSourceId == 1) ++pieces;
                if (g && g->ownsScaffold(e.id) && e.type == sketch::EntityType::Arc) ++arcs;
            }
            ck(pieces == 4, "the rectangle's neighbor is four exact pieces");
            ck(arcs == 1 && g && g->radialMirrorPattern.edgeIds[sketch::MirrorEdgeRight] >= 0,
               "and it owns ONE arc, the outer edge it was mirrored across");
        }

        Fixture rigid;
        rigid.run("create sketch XY R2");
        rigid.run("line from 12,2 to 18,3");
        const CliResult r2 = rigid.run("pattern radial-mirror 1 at 0,0 all rigid");
        ck(r2.exitCode == 0 && r2.output.find("rigid") != std::string::npos,
           "the whole set, rigid, is made");
        rigid.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(rigid.host)) {
            int copies = 0;
            for (const hobbycad::SketchEntityData& e : sk->entities)
                if (e.patternSourceId == 1 && e.type == sketch::EntityType::Line) ++copies;
            ck(copies == 8, "eight congruent copies, one per neighbor");
        }

        Fixture plain;
        plain.run("create sketch XY R5");
        plain.run("line from 12,2 to 18,3");
        ck(plain.run("pattern radial-mirror 1 at 0,0").exitCode == 0,
           "naming no neighbor still works");
        plain.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(plain.host)) {
            const sketch::Group* g = nullptr;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            ck(g && g->radialMirrorPattern.neighbors == static_cast<unsigned>(sketch::MirrorN)
                   && g->radialMirrorPattern.edgeIds[sketch::MirrorEdgeTop] >= 0
                   && g->radialMirrorPattern.edgeIds[sketch::MirrorEdgeRight] < 0,
               "and fills the counter-clockwise cell, owning its ray and no arc");
        }

        Fixture adopt;
        adopt.run("create sketch XY R6");
        adopt.run("rectangle from 12,1 to 18,4");            // 1
        adopt.run("circle at 0,0 radius 25");            // 2
        const CliResult ra = adopt.run("pattern radial-mirror 1 arc 2");
        ck(ra.exitCode == 0, "'arc' adopts an existing circle");
        adopt.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(adopt.host)) {
            const sketch::Group* g = nullptr;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            ck(g && g->radialMirrorPattern.axisArcId == 2
                   && g->radialMirrorPattern.edgeIds[sketch::MirrorEdgeRight] < 0
                   && g->radialMirrorPattern.neighbors == static_cast<unsigned>(sketch::MirrorE),
               "as the outer edge, mirrored across, with no arc of its own");
        }

        Fixture inside;
        inside.run("create sketch XY R3");
        inside.run("rectangle from -5,-5 to 5,5");
        ck(inside.run("pattern radial-mirror 1 at 0,0").exitCode != 0,
           "a center inside the geometry is refused");
        Fixture noCenter;
        noCenter.run("create sketch XY R4");
        noCenter.run("line from 12,2 to 18,3");
        const CliResult r4 = noCenter.run("pattern radial-mirror 1 outward");
        ck(r4.exitCode != 0 && r4.error.find("at <x>,<y>") != std::string::npos,
           "and one with no center says how to give it");
    }

    // ---- choosing a deformation method by key -----------------------
    std::printf("pattern command: deformation method\n");
    {
        Fixture f;
        f.run("create sketch XY DM");
        f.run("rectangle from 38,-2 to 42,2");
        ck(f.run("pattern circ 1 count 3 radius 40 method bend").exitCode == 0,
           "'method bend' names the built-in by key");
        f.run("finish");
        ck(recordedDeformation(f.host) == "bend", "and the group stores that method");
        Fixture bad;
        bad.run("create sketch XY DN");
        bad.run("rectangle from 38,-2 to 42,2");
        const CliResult r = bad.run("pattern circ 1 count 3 radius 40 method nope");
        ck(r.exitCode != 0 && r.error.find("bend") != std::string::npos,
           "an unknown key is refused, naming the methods there are");
        Fixture wrong;
        wrong.run("create sketch XY DW");
        wrong.run("rectangle from 38,-2 to 42,2");
        ck(wrong.run("pattern circ 1 count 3 radius 40 method flow").exitCode != 0,
           "and one for another kind of pattern is refused too");
    }

    // ---- one instance's flip and suppression ------------------------
    std::printf("pattern command: instance flip and suppress\n");
    {
        Fixture f;
        f.run("create sketch XY PI");
        f.run("line from 0,0 to 4,2");                        // 1
        const CliResult row = f.run("pattern rect 1 countx 3 spacingx 20");
        ck(row.exitCode == 0, "a row of three");
        // "Pattern <id>: ..." names the group the command made.
        const int gid = std::atoi(row.output.c_str() + row.output.find("Pattern ") + 8);
        const std::string base = "pattern instance " + std::to_string(gid) + " 1 ";
        ck(f.run((base + "flip horizontal").c_str()).exitCode == 0, "an instance can be flipped");
        ck(f.run((base + "suppress").c_str()).exitCode == 0, "and suppressed");
        const std::string source = "pattern instance " + std::to_string(gid) + " 0 flip both";
        ck(f.run(source.c_str()).exitCode != 0, "the source itself is not an instance");
        f.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(f.host)) {
            const hobbycad::SketchEntityData* second = nullptr;
            for (const hobbycad::SketchEntityData& e : sk->entities)
                if (e.patternSourceId == 1 && e.patternIx == 1) second = &e;
            ck(second && std::fabs(second->points[0].x - 24.0) < 1e-9
                   && std::fabs(second->points[0].y) < 1e-9,
               "the flipped instance swaps left and right about its own pivot");
            ck(second && second->patternSuppressed, "and carries its suppression");
        }
    }

    // ---- mirror across an adopted line --------------------------------
    std::printf("pattern command: mirror axis\n");
    {
        Fixture m;
        m.run("create sketch XY MA");
        m.run("line from 0,0 to 10,0");                 // 1
        m.run("line from 20,-10 to 20,10 construction"); // 2
        ck(m.run("pattern mirror 1 axis 2").exitCode == 0, "'axis' adopts an existing line");
        m.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m.host)) {
            const sketch::Group* g = nullptr;
            double copyX = -999.0;
            for (const sketch::Group& gr : sk->groups)
                if (gr.hasPattern) { g = &gr; break; }
            for (const hobbycad::SketchEntityData& e : sk->entities)
                if (e.patternSourceId == 1) copyX = e.points[0].x;
            ck(g && g->mirrorPattern.axisLineId == 2
                   && g->mirrorPattern.lineIds[sketch::MirrorEdgeRight] < 0,
               "referenced as the east axis, with no line of the pattern's own");
            ck(std::fabs(copyX - 40.0) < 1e-6, "and the copy lies across it");
        }
        Fixture bad;
        bad.run("create sketch XY MB");
        bad.run("line from 0,0 to 10,0");
        bad.run("circle at 30,0 radius 2");
        ck(bad.run("pattern mirror 1 axis 2").exitCode != 0, "a circle cannot be the axis");
    }

    // ---- deformation along a path -----------------------------------
    std::printf("pattern command: deformation along a path\n");
    {
        Fixture d;
        d.run("create sketch XY D5");
        d.run("rectangle from -4,-2 to 4,2");                    // 1, the source
        d.run("line from 0,0 to 60,0 construction");             // 2, straight
        d.run("line from 60,0 to 60,60 construction");           // 3, turning up
        const CliResult made =
            d.run("pattern path 1 guide 2,3 seed 0,0 spacing 12 forward deform");
        ck(made.exitCode == 0, "a deformed path pattern is made");
        d.run("finish");

        if (const hobbycad::SketchData* sk = onlySketch(d.host)) {
            int masters = 0;
            int splines = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.patternFlatMaster) { ++masters; continue; }
                if (e.type == sketch::EntityType::Spline) ++splines;
            }
            ck(masters == 1,
               "the source became the FLAT MASTER, as it does on a circle");
            // Nothing converts exactly along a general path, so every piece
            // is a spline: there is no exact case to special-case here.
            ck(splines > 0, "and the pieces are splines, because nothing converts exactly");

            // The pieces really did bend: some of them carry material up the
            // second leg, which a rigid copy at the corner could not.
            bool bent = false;
            for (const sketch::Entity& e : sk->entities) {
                if (e.type != sketch::EntityType::Spline) continue;
                for (const Point3& v : e.points) if (v.y > 6.0) bent = true;
            }
            ck(bent, "and they bend round the corner rather than staying straight");
        }
    }

    {
        // Deforming to the path IS following the path, so the two
        // orientations that do not follow it are refused rather than ignored.
        Fixture d2;
        d2.run("create sketch XY D6");
        d2.run("rectangle from -4,-2 to 4,2");
        d2.run("line from 0,0 to 60,0 construction");
        ck(d2.run("pattern path 1 guide 2 seed 0,0 spacing 12 parallel deform").exitCode != 0,
           "deform is refused alongside parallel on a path too");
        ck(d2.run("pattern path 1 guide 2 seed 0,0 spacing 12 deform").exitCode == 0,
           "but accepted on its own");
        d2.run("finish");
        ck(recordedDeformation(d2.host) == "flow", "and the copies are deformed along the path");
    }

    // ---- regeneration is the library's: the CLI can do what the GUI does
    std::printf("pattern command: instances follow, and patterns can be edited\n");
    {
        Fixture f;
        f.run("create sketch XY RG");
        f.run("line from 0,0 to 10,0");                          // 1
        f.run("pattern rect 1 countx 3 spacingx 20");

        // Editing the source moves every instance: the pass the canvas runs
        // after each solve runs here after each edit.
        ck(f.run("set 1 point0 0,8").exitCode == 0, "the source's first point moves");
        f.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(f.host)) {
            int instances = 0;
            bool followed = true;
            for (const hobbycad::SketchEntityData& e : sk->entities) {
                if (e.patternSourceId != 1) continue;
                ++instances;
                if (std::fabs(e.points[0].y - 8.0) > 1e-9) followed = false;
            }
            ck(instances == 2 && followed, "and every copy followed the moved source");
        }
    }
    {
        Fixture f;
        f.run("create sketch XY RS");
        f.run("line from 0,0 to 10,0");                          // 1
        const CliResult row = f.run("pattern rect 1 countx 3 spacingx 20");
        const std::string g = std::to_string(
            std::atoi(row.output.c_str() + row.output.find("Pattern ") + 8));
        ck(f.run(("pattern set " + g + " countX 4").c_str()).exitCode == 0,
           "'pattern set' edits a field of the definition");
        ck(f.run(("pattern set " + g + " countX 0").c_str()).exitCode != 0,
           "and refuses a value the panel would refuse");
        ck(f.run(("pattern set " + g + " nosuchfield 3").c_str()).exitCode != 0,
           "and a field the pattern does not have");
        f.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(f.host)) {
            int instances = 0;
            for (const hobbycad::SketchEntityData& e : sk->entities)
                if (e.patternSourceId == 1) ++instances;
            ck(instances == 3, "a count of four makes three copies");
        }
    }
    {
        // A deformed pattern's instance can be flipped here now: its pieces
        // are rebuilt by the same code the canvas uses.
        Fixture d;
        d.run("create sketch XY RD");
        d.run("rectangle from -4,-2 to 4,2");
        const CliResult made = d.run("pattern circ 1 count 4 radius 40 deform");
        const int gid = std::atoi(made.output.c_str() + made.output.find("Pattern ") + 8);
        const std::string base = "pattern instance " + std::to_string(gid) + " 1 ";
        ck(d.run((base + "flip vertical").c_str()).exitCode == 0,
           "an instance of a DEFORMED pattern can be flipped");
        ck(d.run((base + "suppress").c_str()).exitCode == 0, "and suppressed");
        ck(d.run(("pattern set " + std::to_string(gid) + " method rigid").c_str()).exitCode == 0,
           "and the pattern switched to rigid");
        d.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(d.host)) {
            int masters = 0;
            int copies = 0;
            for (const hobbycad::SketchEntityData& e : sk->entities) {
                if (e.patternFlatMaster) ++masters;
                if (e.patternSourceId == 1) ++copies;
            }
            ck(masters == 0 && copies == 3,
               "rigid again: the source is real geometry and there are three copies");
        }
    }
    {
        // Making a pattern is one step of the sketch's history.
        Fixture u;
        u.run("create sketch XY RU");
        u.run("line from 0,0 to 10,0");
        u.run("pattern rect 1 countx 3 spacingx 20");
        ck(u.run("undo").exitCode == 0, "the pattern command can be undone");
        u.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(u.host)) {
            ck(sk->entities.size() == 1 && sk->groups.empty(),
               "and undoing it removes the copies and the group");
        }
    }

    // ---- a bolt circle: the case the feature is named for ------------------------
    //
    //  Six holes on a 40 mm circle. The hole that was drawn is one of the
    //  six: before the center was settable, the source sat at the hub and
    //  the seat at the start angle was left empty.
    {
        Fixture b;
        b.run("create sketch XY Bolts");
        b.run("circle at 40,0 radius 3");                                  // 1
        ck(b.run("pattern circ 1 count 6 radius 40 center 0,0").exitCode == 0,
           "six holes on a 40 mm circle about the origin");
        b.run("finish");
        const hobbycad::SketchData* sk = onlySketch(b.host);
        int onCircle = 0;
        int guides = 0;
        bool sourceMoved = true;
        if (sk) {
            for (const sketch::Entity& e : sk->entities) {
                if (e.isConstruction) { ++guides; continue; }
                if (e.type != sketch::EntityType::Circle || e.points.empty()) continue;
                const double r = std::hypot(e.points[0].x, e.points[0].y);
                if (std::fabs(r - 40.0) < 1e-6) ++onCircle;
                if (e.id == 1)
                    sourceMoved = std::fabs(e.points[0].x - 40.0) > 1e-9
                                  || std::fabs(e.points[0].y) > 1e-9;
            }
        }
        ck(onCircle == 6, "all six holes sit on the circle, the drawn one included");
        ck(!sourceMoved, "and the hole that was drawn did not move");
        ck(guides == 1, "with one construction guide");
    }

    // ---- the center, left to itself, puts the source on the guide ----------------
    {
        Fixture c;
        c.run("create sketch XY Ring");
        c.run("circle at 0,0 radius 2");                                   // 1
        ck(c.run("pattern circ 1 count 4 radius 30").exitCode == 0,
           "a circular pattern with no center given");
        c.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(c.host)) {
            const sketch::Entity* guide = nullptr;
            for (const sketch::Entity& e : sk->entities)
                if (e.isConstruction && e.type == sketch::EntityType::Circle) guide = &e;
            ck(guide && !guide->points.empty()
                   && std::fabs(guide->points[0].x + 30.0) < 1e-6
                   && std::fabs(guide->points[0].y) < 1e-6,
               "the guide is placed a radius away, so the source rides it");
            int seats = 0;
            for (const sketch::Entity& e : sk->entities) {
                if (e.isConstruction || e.type != sketch::EntityType::Circle || e.points.empty())
                    continue;
                if (std::fabs(std::hypot(e.points[0].x + 30.0, e.points[0].y) - 30.0) < 1e-6)
                    ++seats;
            }
            ck(seats == 4, "and all four seats are taken, none left empty");
        }
    }

    // ---- the center is editable afterwards, and stays where it is put ------------
    {
        Fixture m;
        m.run("create sketch XY Move");
        m.run("circle at 20,0 radius 2");                                  // 1
        const CliResult made = m.run("pattern circ 1 count 4 radius 20 center 0,0");
        ck(made.exitCode == 0, "a pattern about 0,0");
        const std::string sg = std::to_string(
            std::atoi(made.output.c_str() + made.output.find("Pattern ") + 8));
        ck(m.run(("pattern set " + sg + " centerY 10").c_str()).exitCode == 0, "its center can be moved");
        m.run("set 1 point0 20,5");      // the source moves; the center must not
        m.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(m.host)) {
            for (const sketch::Group& g : sk->groups)
                if (g.hasPattern)
                    ck(g.circPattern.hasCenter && std::fabs(g.circPattern.center.y - 10.0) < 1e-9,
                       "a center set by hand is kept, and the source moving does not drag it");
        }
    }

    // ---- restore and explode, from the prompt ------------------------------------
    {
        Fixture x;
        x.run("create sketch XY Whole");
        x.run("line from 0,0 to 10,0");                                    // 1
        const CliResult made = x.run("pattern rect 1 countx 3 spacingx 20");
        const std::string g = std::to_string(
            std::atoi(made.output.c_str() + made.output.find("Pattern ") + 8));
        ck(x.run(("pattern instance " + g + " 1 suppress").c_str()).exitCode == 0,
           "an instance is suppressed");
        const CliResult back = x.run(("pattern restore " + g).c_str());
        ck(back.exitCode == 0 && back.output.find("1 instance(s) restored") != std::string::npos,
           "'pattern restore' brings every suppressed instance back, and says how many");
        const CliResult none = x.run(("pattern restore " + g).c_str());
        ck(none.exitCode == 0 && none.output.find("no suppressed") != std::string::npos,
           "and with nothing suppressed it says so");
        ck(x.run("pattern explode 99").exitCode != 0, "exploding a group that is not there is refused");
        const CliResult boom = x.run(("pattern explode " + g).c_str());
        ck(boom.exitCode == 0 && boom.output.find("2 copies") != std::string::npos,
           "'pattern explode' frees the copies and reports them");
        ck(x.run("undo").exitCode == 0, "exploding is one undo step");
        const CliResult again = x.run(("pattern explode " + g).c_str());
        ck(again.exitCode == 0, "so the pattern is there to explode again");
        x.run("finish");
        if (const hobbycad::SketchData* sk = onlySketch(x.host)) {
            int driven = 0;
            for (const sketch::Entity& e : sk->entities) if (e.patternSourceId >= 0) ++driven;
            ck(driven == 0 && sk->groups.empty(), "afterwards nothing is driven and no group is left");
            ck(sk->constraints.size() == 2 && sk->entities.size() == 3,
               "three lines held by two distances, neighbor to neighbor");
        }
    }

    if (fails == 0) std::printf("pattern: ALL PASS\n");
    else            std::printf("pattern: %d FAILURE(S)\n", fails);
    return fails ? 1 : 0;
}
