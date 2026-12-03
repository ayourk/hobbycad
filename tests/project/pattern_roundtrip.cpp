// =====================================================================
//  tests/project/pattern_roundtrip.cpp — pattern definitions survive a save
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  A pattern's instances are DRIVEN: they are regenerated from the
//  definition rather than stored as independent geometry. So the definition
//  is the only thing a saved file really has to keep, and losing one field
//  of it means a reloaded sketch quietly regenerates a different pattern.
//
//  This covers the fields added after the first pattern phase, which is
//  where the risk is: serialization lives in FOUR places (a Qt writer and
//  reader, and an nlohmann writer and reader), deliberately duplicated per
//  the house rule, so a field is easy to add to three of them.
#include <hobbycad/project.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace hobbycad;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

int main(int argc, char** argv) {
    const std::string base = argc > 1 ? argv[1] : "/tmp/hobbycad_pattern_roundtrip";
    fs::remove_all(base);
    fs::create_directories(base);
    std::printf("pattern definitions round trip\n");

    const std::string dir = base + "/proj";
    {
        Project p;
        SketchData s;
        s.name = "patterns";

        // A source, and a construction line for a path pattern to follow.
        SketchEntityData src;
        src.type = sketch::EntityType::Circle;
        src.points = { {0.0, 0.0} };
        src.radius = 2.0;
        s.entities.push_back(src);

        SketchEntityData path;
        path.type = sketch::EntityType::Line;
        path.points = { {0.0, 0.0}, {100.0, 0.0} };
        path.isConstruction = true;
        s.entities.push_back(path);

        // The flat master of a deformed pattern: still there, still
        // editable, but out of profiles and drawn dashed. A field of its
        // own, so it must be written separately from patternSuppressed.
        SketchEntityData master;
        master.type = sketch::EntityType::Rectangle;
        master.points = { {0.0, 0.0}, {10.0, 10.0} };
        master.patternFlatMaster = true;
        s.entities.push_back(master);

        SketchEntityData suppressed;
        suppressed.type = sketch::EntityType::Circle;
        suppressed.points = { {50.0, 0.0} };
        suppressed.radius = 2.0;
        suppressed.patternSourceId = 1;
        suppressed.patternIx = 2;
        suppressed.patternIy = 3;
        suppressed.patternSuppressed = true;
        s.entities.push_back(suppressed);

        // A circular pattern with deformation on.
        sketch::Group circ;
        circ.id = 1;
        circ.name = "Circular";
        circ.kind = sketch::GroupKind::Pattern;
        circ.hasPattern = true;
        circ.patternKind = sketch::PatternKind::Circular;
        circ.circPattern.count = 7;
        circ.circPattern.radius = 42.5;
        circ.circPattern.totalAngle = 270.0;
        circ.circPattern.startAngle = 15.0;
        circ.circPattern.fit = sketch::CircPatternFit::Circumscribed;
        circ.circPattern.orientation = sketch::PatternInstanceOrientation::Tangent;
        circ.circPattern.instanceAngle = 12.5;
        circ.circPattern.deformation = "bend";
        circ.patternSuppressed = { {2, 3}, {5, 0} };
        s.groups.push_back(circ);

        // A path pattern. Its guide is REFERENCED, so it is deliberately
        // not a member and patternGuideId stays unset; the round trip has
        // to preserve that distinction too.
        sketch::Group onPath;
        onPath.id = 2;
        onPath.name = "Along a path";
        onPath.kind = sketch::GroupKind::Pattern;
        onPath.hasPattern = true;
        onPath.patternKind = sketch::PatternKind::Path;
        onPath.pathPattern.pathEntityIds = { 2 };
        onPath.pathPattern.seed = { 7.5, 0.0 };
        onPath.pathPattern.spacing = 17.25;
        onPath.pathPattern.direction = sketch::PatternDirection::Negative;
        onPath.pathPattern.orientation = sketch::PatternInstanceOrientation::Normal;
        onPath.pathPattern.instanceAngle = -30.0;
        onPath.pathPattern.deformation = "flow";
        onPath.pathPattern.instancesAreReal = false;
        onPath.pathPattern.tessellation = 0.02;
        onPath.pathPattern.tolerance = 1e-4;
        s.groups.push_back(onPath);

        // A rectangular pattern, for the fields its own phases added.
        sketch::Group rect;
        rect.id = 3;
        rect.name = "Grid";
        rect.kind = sketch::GroupKind::Pattern;
        rect.hasPattern = true;
        rect.patternKind = sketch::PatternKind::Rectangular;
        rect.pattern.countX = 4;
        rect.pattern.countY = 3;
        rect.pattern.distanceX = 25.0;
        rect.pattern.distanceY = 15.0;
        rect.pattern.distanceTypeX = sketch::PatternDistance::SpanWithMargin;
        rect.pattern.marginX = 5.0;
        rect.pattern.directionY = sketch::PatternDirection::Symmetric;
        rect.pattern.linkSpacing = true;
        rect.pattern.spacingRatio = 0.6;
        rect.pattern.instanceAngle = 7.0;
        s.groups.push_back(rect);

        // A mirror: a pattern of exactly one, whose line it OWNS.
        sketch::Group mirror;
        mirror.id = 4;
        mirror.name = "Mirror";
        mirror.kind = sketch::GroupKind::Pattern;
        mirror.hasPattern = true;
        mirror.patternKind = sketch::PatternKind::Mirror;
        mirror.mirrorPattern.center = { 33.5, -12.25 };
        mirror.mirrorPattern.halfWidth = 7.25;
        mirror.mirrorPattern.halfHeight = 4.5;
        mirror.mirrorPattern.angle = 37.5;
        // Three of the King's directions, deliberately not all eight and not
        // the default, so a lost field shows up.
        mirror.mirrorPattern.neighbors =
            sketch::MirrorN | sketch::MirrorE | sketch::MirrorSE;
        mirror.mirrorPattern.lineIds[sketch::MirrorEdgeRight] = 2;
        mirror.mirrorPattern.lineIds[sketch::MirrorEdgeTop] = 3;
        mirror.mirrorPattern.lineIds[sketch::MirrorEdgeBottom] = 4;
        // A mirror may own four lines, so the single-guide field is unused.
        mirror.patternGuideId = -1;
        mirror.mirrorPattern.axisLineId = 11;
        s.groups.push_back(mirror);

        // A radial mirror: the same neighbor bits, read in polar terms, and
        // arcs and rays it owns. Rigid, so the flag's non-default survives too.
        sketch::Group radial;
        radial.id = 5;
        radial.name = "Radial";
        radial.kind = sketch::GroupKind::Pattern;
        radial.hasPattern = true;
        radial.patternKind = sketch::PatternKind::RadialMirror;
        radial.radialMirrorPattern.center = { -4.5, 6.25 };
        radial.radialMirrorPattern.innerRadius = 11.5;
        radial.radialMirrorPattern.outerRadius = 23.75;
        radial.radialMirrorPattern.startAngle = 17.5;
        radial.radialMirrorPattern.sweep = 32.25;
        radial.radialMirrorPattern.neighbors = sketch::MirrorE | sketch::MirrorNW;
        radial.radialMirrorPattern.deformation.clear();
        radial.radialMirrorPattern.edgeIds[sketch::MirrorEdgeRight] = 6;
        radial.radialMirrorPattern.edgeIds[sketch::MirrorEdgeLeft] = 7;
        radial.radialMirrorPattern.edgeIds[sketch::MirrorEdgeTop] = 8;
        radial.patternGuideId = -1;
        radial.radialMirrorPattern.axisArcId = 12;
        radial.radialMirrorPattern.axisEdge = sketch::MirrorEdgeLeft;
        radial.radialMirrorPattern.centerPointId = 13;
        radial.setInstanceFlip(1, 0, sketch::PatternFlipBoth);
        radial.setInstanceFlip(3, 0, sketch::PatternFlipVertical);
        s.groups.push_back(radial);

        p.addSketch(s);
        std::string err;
        check(p.save(dir, &err), "save succeeds");
    }

    {
        Project p;
        std::string err;
        check(p.load(dir, &err), "load succeeds");
        check(p.sketches().size() == 1, "the sketch loads");
        if (p.sketches().empty()) {
            std::printf("\nFAILURES (%d failure(s))\n", ++failures);
            return 1;
        }
        const SketchData& s = p.sketches()[0];

        // ---- per-entity marks ----------------------------------------
        const SketchEntityData* master = nullptr;
        const SketchEntityData* suppressed = nullptr;
        for (const SketchEntityData& e : s.entities) {
            if (e.patternFlatMaster) master = &e;
            if (e.patternSuppressed) suppressed = &e;
        }
        check(master != nullptr, "the flat master's mark survives the round trip");
        check(suppressed != nullptr, "and a suppressed instance's mark does too");
        check(master != suppressed,
              "they are DIFFERENT entities: a master is not suppressed");
        if (suppressed) {
            check(suppressed->patternSourceId == 1 && suppressed->patternIx == 2
                      && suppressed->patternIy == 3,
                  "an instance keeps the source and indices it is keyed on");
        }

        // ---- the circular definition ---------------------------------
        const sketch::Group* circ = nullptr;
        const sketch::Group* onPath = nullptr;
        const sketch::Group* rect = nullptr;
        const sketch::Group* mirror = nullptr;
        const sketch::Group* radial = nullptr;
        for (const sketch::Group& g : s.groups) {
            if (!g.hasPattern) continue;
            if (g.patternKind == sketch::PatternKind::Circular) circ = &g;
            if (g.patternKind == sketch::PatternKind::Path) onPath = &g;
            if (g.patternKind == sketch::PatternKind::Rectangular) rect = &g;
            if (g.patternKind == sketch::PatternKind::Mirror) mirror = &g;
            if (g.patternKind == sketch::PatternKind::RadialMirror) radial = &g;
        }
        check(circ && onPath && rect && mirror && radial,
              "all five pattern kinds load, each as its own kind");

        if (radial) {
            const sketch::RadialMirrorPatternDef& rd = radial->radialMirrorPattern;
            check(rd.center.x == -4.5 && rd.center.y == 6.25, "the radial center survives");
            check(rd.innerRadius == 11.5 && rd.outerRadius == 23.75,
                  "and both radii, which decide where the arcs are");
            check(rd.startAngle == 17.5 && rd.sweep == 32.25, "and the wedge");
            check(rd.neighbors == static_cast<unsigned>(sketch::MirrorE | sketch::MirrorNW),
                  "and which neighbors were chosen");
            check(rd.deformation.empty(),
                  "and a switched-off deformation, which defaults on and must not come back");
            check(rd.edgeIds[sketch::MirrorEdgeRight] == 6 && rd.edgeIds[sketch::MirrorEdgeLeft] == 7
                      && rd.edgeIds[sketch::MirrorEdgeTop] == 8
                      && rd.edgeIds[sketch::MirrorEdgeBottom] == -1,
                  "and the ids of the arcs and rays it owns, per edge");
            check(radial->ownsScaffold(7) && !radial->ownsScaffold(9),
                  "so the pattern can tell its own edges from geometry");
            check(rd.axisArcId == 12 && rd.axisEdge == sketch::MirrorEdgeLeft
                      && rd.centerPointId == 13,
                  "and the arc and point it adopted, by reference");
            check(radial->instanceFlip(1, 0) == sketch::PatternFlipBoth
                      && radial->instanceFlip(3, 0) == sketch::PatternFlipVertical
                      && radial->instanceFlip(2, 0) == sketch::PatternFlipNone,
                  "and each instance's flip, by index");
        }

        if (mirror) {
            check(mirror->mirrorPattern.center.x == 33.5
                      && mirror->mirrorPattern.center.y == -12.25,
                  "the mirror cell's center survives");
            check(mirror->mirrorPattern.halfWidth == 7.25
                      && mirror->mirrorPattern.halfHeight == 4.5,
                  "and the cell's half-extents, which decide where neighbors land");
            check(mirror->mirrorPattern.angle == 37.5, "and the grid angle");
            check(mirror->mirrorPattern.neighbors
                      == static_cast<unsigned>(sketch::MirrorN | sketch::MirrorE
                                               | sketch::MirrorSE),
                  "and WHICH of the King's eight directions were chosen");
            check(mirror->mirrorPattern.lineIds[sketch::MirrorEdgeRight] == 2
                      && mirror->mirrorPattern.lineIds[sketch::MirrorEdgeTop] == 3
                      && mirror->mirrorPattern.lineIds[sketch::MirrorEdgeBottom] == 4,
                  "and the ids of the axis lines it owns, per edge");
            check(mirror->mirrorPattern.lineIds[sketch::MirrorEdgeLeft] == -1,
                  "with the unused edge still unused, not defaulted to something");
            check(mirror->mirrorPattern.ownsLine(3)
                      && !mirror->mirrorPattern.ownsLine(9),
                  "so the pattern can tell its own scaffolding from geometry");
            check(mirror->mirrorPattern.axisLineId == 11 && !mirror->mirrorPattern.ownsLine(11),
                  "and the line it adopted as its axis, referenced, not owned");
        }

        if (circ) {
            check(circ->circPattern.count == 7 && circ->circPattern.radius == 42.5
                      && circ->circPattern.totalAngle == 270.0
                      && circ->circPattern.startAngle == 15.0,
                  "the circular numbers survive");
            check(circ->circPattern.fit == sketch::CircPatternFit::Circumscribed,
                  "and the fit, which decides what the radius MEANS");
            check(circ->circPattern.instanceAngle == 12.5, "and the instance angle");
            check(circ->circPattern.deformation == "bend",
                  "and the deformation flag, or a reload would draw rigid copies");
            check(circ->patternSuppressed.size() == 2
                      && circ->patternSuppressed[0] == std::pair<int, int>{2, 3}
                      && circ->patternSuppressed[1] == std::pair<int, int>{5, 0},
                  "the suppressed list survives, INDICES and all");
        }

        if (onPath) {
            check(onPath->pathPattern.pathEntityIds == std::vector<int>{2},
                  "the path definition remembers which guide it follows");
            check(onPath->pathPattern.seed.x == 7.5 && onPath->pathPattern.seed.y == 0.0,
                  "and the seed, which decides which forks lie downstream");
            check(onPath->pathPattern.spacing == 17.25, "and the spacing");
            check(onPath->pathPattern.direction == sketch::PatternDirection::Negative,
                  "and which way it leaves the seed");
            check(onPath->pathPattern.orientation
                      == sketch::PatternInstanceOrientation::Normal,
                  "and the orientation");
            check(onPath->pathPattern.instanceAngle == -30.0, "and the instance angle");
            check(onPath->pathPattern.deformation == "flow", "and the deformation method");
            check(!onPath->pathPattern.instancesAreReal,
                  "and instancesAreReal, which is FALSE here and so cannot pass by default");
            check(onPath->pathPattern.tessellation == 0.02
                      && onPath->pathPattern.tolerance == 1e-4,
                  "and the two tolerances, which change the result rather than decorate it");
            check(!onPath->containsEntity(2),
                  "the guide is still NOT a member: referenced, not owned");
            check(onPath->patternGuideId < 0, "and still not an owned guide");
        }

        if (rect) {
            check(rect->pattern.countX == 4 && rect->pattern.countY == 3
                      && rect->pattern.distanceX == 25.0 && rect->pattern.distanceY == 15.0,
                  "the rectangular numbers survive");
            check(rect->pattern.distanceTypeX == sketch::PatternDistance::SpanWithMargin
                      && rect->pattern.marginX == 5.0,
                  "and a span with its margin, which is meaningless without both");
            check(rect->pattern.directionY == sketch::PatternDirection::Symmetric,
                  "and a symmetric axis, which counts PER SIDE");
            check(rect->pattern.linkSpacing && rect->pattern.spacingRatio == 0.6,
                  "and the spacing lock with the ratio it captured");
            check(rect->pattern.instanceAngle == 7.0, "and the instance angle");
        }
    }

    // A file from before deformation methods existed says only whether a
    // pattern deforms. Rewrite the circular pattern's method back into that
    // form and reload: it must come back as the kind's built-in method.
    {
        int rewritten = 0;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
            if (entry.path().extension() != ".json") continue;
            std::ifstream in(entry.path());
            std::stringstream text;
            text << in.rdbuf();
            std::string body = text.str();
            const std::string modern = "\"deform_method\": \"bend\"";
            const std::size_t at = body.find(modern);
            if (at == std::string::npos) continue;
            body.replace(at, modern.size(), "\"allow_deformation\": true");
            in.close();
            std::ofstream(entry.path(), std::ios::trunc) << body;
            ++rewritten;
        }
        check(rewritten == 1, "an older file's form can be written back for the test");
        Project p;
        std::string err;
        const sketch::Group* circ = nullptr;
        if (p.load(dir, &err) && !p.sketches().empty())
            for (const sketch::Group& g : p.sketches()[0].groups)
                if (g.hasPattern && g.patternKind == sketch::PatternKind::Circular) circ = &g;
        check(circ && circ->circPattern.deformation == "bend",
              "an older file's \"allow deformation\" loads as the built-in method");
    }

    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
