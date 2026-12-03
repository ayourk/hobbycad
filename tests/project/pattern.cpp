// =====================================================================
//  tests/project/pattern.cpp — the rectangular pattern's arithmetic
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  Every rule the pattern's placement rests on, pinned here because they
//  were decided rather than derived and a future edit would not know
//  which way round they go:
//    Symmetric counts PER SIDE, so an axis gives 2n+1;
//    Extent divides the span and refuses fewer than two instances;
//    Spacing may go negative, because overlap is a person's choice;
//    placement and in-place rotation use DIFFERENT centers.
#include <hobbycad/sketch/deform.h>
#include <hobbycad/sketch/group.h>
#include <hobbycad/sketch/pattern.h>
#include <hobbycad/sketch/properties.h>
#include <hobbycad/sketch/property_schema.h>
#include <hobbycad/units.h>
#include <hobbycad/sketch/entity.h>
#include <hobbycad/sketch/operations.h>
#include <hobbycad/sketch/edit_session.h>
#include <hobbycad/sketch/pattern_regen.h>
#include <cmath>
#include <cstdlib>
#include <map>
#include <cstdio>
using namespace hobbycad;
using namespace hobbycad::sketch;

static int fails = 0;
static void ck(bool ok, const char* w) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", w);
    if (!ok) ++fails;
}
static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

/// The instance with these indices, or null.
static const PatternInstance* at(const std::vector<PatternInstance>& v, int ix, int iy) {
    for (const PatternInstance& i : v) {
        if (i.ix == ix && i.iy == iy) return &i;
    }
    return nullptr;
}

int main() {
    std::printf("pattern: axis counts\n");
    ck(patternAxisCount(4, PatternDirection::Positive) == 4, "Positive count 4 -> 4 instances");
    ck(patternAxisCount(4, PatternDirection::Negative) == 4, "Negative count 4 -> 4 instances");
    // The decision that is easiest to get backwards: per side, not total.
    ck(patternAxisCount(2, PatternDirection::Symmetric) == 5, "Symmetric count 2 -> 5 (2n+1)");
    ck(patternAxisCount(1, PatternDirection::Symmetric) == 3, "Symmetric count 1 -> 3");
    ck(patternAxisCount(0, PatternDirection::Positive) == 1, "count 0 -> the original alone");

    // A new pattern must not land on top of itself, whatever the source's
    // size, so the default spacing is the source's own extent plus a 10 mm
    // gap rather than a fixed figure.
    std::printf("pattern: the default spacing clears the source\n");
    {
        const std::vector<Entity> wide{createRectangle(1, Point2D(0, 0), Point2D(60, 25))};
        const RectPatternDef def = defaultRectPattern(wide);
        ck(std::fabs(def.distanceX - 70.0) < 1e-9 && std::fabs(def.distanceY - 35.0) < 1e-9,
           "a 60 x 25 source is spaced 70 across and 35 down");
        ck(def.distanceX > patternTouchSpacing(wide, def.angle) + 9.999
               && def.distanceY > patternTouchSpacing(wide, def.angle + 90.0) + 9.999,
           "which clears the extent at which instances would touch, by the gap");
        // Something tiny still gets the gap, so the instances are apart.
        const std::vector<Entity> dot{createCircle(2, Point2D(0, 0), 0.5)};
        const RectPatternDef small = defaultRectPattern(dot);
        ck(small.distanceX >= 10.0 && small.distanceY >= 10.0,
           "a tiny source is spaced by the gap alone, never less");
        ck(std::fabs(defaultRectPattern(wide, 4.0).distanceX - 64.0) < 1e-9,
           "another gap is honored");
    }

    // Resizing the master keeps the spacing: the gap between instances is
    // what a person set, and growing the source must not eat it.
    std::printf("pattern: the spacing follows the source's size\n");
    {
        std::vector<Entity> src{createRectangle(1, Point2D(0, 0), Point2D(30, 10))};
        RectPatternDef def = defaultRectPattern(src);       // 40 across, 20 down
        ck(!followSourceSize(def, src), "an unchanged source moves nothing");
        // The source grows 20 wider and 5 taller.
        src[0] = createRectangle(1, Point2D(0, 0), Point2D(50, 15));
        ck(followSourceSize(def, src), "a resized source moves the spacing");
        ck(std::fabs(def.distanceX - 60.0) < 1e-9 && std::fabs(def.distanceY - 25.0) < 1e-9,
           "each spacing grew by the growth, so the 10 mm gap is kept");
        ck(!followSourceSize(def, src), "and it is carried once, not every pass");
        // Shrinking takes it back.
        src[0] = createRectangle(1, Point2D(0, 0), Point2D(30, 10));
        followSourceSize(def, src);
        ck(std::fabs(def.distanceX - 40.0) < 1e-9, "shrinking the source gives the spacing back");
        // Switched off, the typed spacing is pinned; switching it back on
        // starts from the source's size now, rather than jumping.
        def.keepSpacingOnResize = false;
        src[0] = createRectangle(1, Point2D(0, 0), Point2D(90, 10));
        ck(!followSourceSize(def, src), "off, a resize moves nothing");
        ck(std::fabs(def.distanceX - 40.0) < 1e-9, "the spacing stays as typed");
        def.keepSpacingOnResize = true;
        src[0] = createRectangle(1, Point2D(0, 0), Point2D(100, 10));
        followSourceSize(def, src);
        ck(std::fabs(def.distanceX - 50.0) < 1e-9,
           "switched back on, it carries only what changed since");
        // A definition that never measured (an old file) starts where it is.
        RectPatternDef old;
        old.distanceX = 25.0;
        ck(!followSourceSize(old, src) && std::fabs(old.distanceX - 25.0) < 1e-9,
           "a definition with no measured size keeps its spacing on the first pass");
    }

    // Explode replaces the definition with the LEAST that holds the layout:
    // per source entity, a tree of distances over the instance indices. The
    // canvas version it replaces chained every entity in (row, column)
    // order, tying the end of one row to the start of the next and, with a
    // two-entity source, a line to an unrelated circle.
    std::printf("pattern: explode holds the layout with a tree per source\n");
    {
        std::vector<Entity> ents{createLine(1, Point2D(0, 0), Point2D(4, 0)),
                                 createCircle(2, Point2D(2, 3), 1.0)};
        Group g;
        g.id = 5;
        g.patternKind = PatternKind::Rectangular;
        g.pattern.countX = 3;
        g.pattern.countY = 3;
        g.pattern.distanceX = 10.0;
        g.pattern.distanceY = 10.0;
        g.entityIds = {1, 2};
        int nextId = 3;
        std::vector<UndoCommand> changes;
        ck(createPatternGroup(ents, g, nextId, changes).ok, "a 3 x 3 pattern of a line and a circle");
        // Index of every instance, before they are cut loose.
        std::map<int, std::pair<int, int>> cell;
        std::map<int, int> sourceOf;
        for (const Entity& e : ents) {
            if (e.patternSourceId >= 0) {
                cell[e.id] = {e.patternIx, e.patternIy};
                sourceOf[e.id] = e.patternSourceId;
            } else {
                cell[e.id] = {0, 0};
                sourceOf[e.id] = e.id;
            }
        }
        std::vector<Constraint> cons;
        std::vector<Group> groups{g};
        int nextC = 1;
        changes.clear();
        const PatternExplosion done = explodePatternGroup(ents, cons, groups, g.id, nextC, changes);
        ck(done.ok && done.freed == 16, "it explodes, freeing all sixteen copies");
        ck(groups.empty(), "and the group is gone");
        bool stillDriven = false;
        for (const Entity& e : ents) if (e.patternSourceId >= 0 || e.groupId >= 0) stillDriven = true;
        ck(!stillDriven, "nothing is an instance or a member any more");
        ck(cons.size() == 16 && done.constraints == 16,
           "two trees of eight distances: nine cells each, one per source entity");
        bool neighbors = true;
        bool sameSource = true;
        for (const Constraint& c : cons) {
            const auto a = cell[c.entityIds[0]];
            const auto b = cell[c.entityIds[1]];
            if (std::abs(a.first - b.first) + std::abs(a.second - b.second) != 1) neighbors = false;
            if (sourceOf[c.entityIds[0]] != sourceOf[c.entityIds[1]]) sameSource = false;
        }
        ck(neighbors, "every distance joins index neighbors: no row end tied to the next row's start");
        ck(sameSource, "and never a line to a circle: each source entity has its own tree");
        bool measured = true;
        for (const Constraint& c : cons) {
            const Entity* a = findEntityById(ents, c.entityIds[0]);
            const Entity* b = findEntityById(ents, c.entityIds[1]);
            if (!a || !b || !near(c.value, 10.0, 1e-9)) measured = false;
        }
        ck(measured, "each holds the spacing the pattern had");
        ck(!changes.empty() && changes.back().type == CommandType::DeleteGroup,
           "recorded as one set of changes ending with the group's removal");
    }
    {
        // Suppressed copies go; owned scaffolding stays as construction; a
        // parent group lets go of the pattern; a locked one refuses.
        std::vector<Entity> ents{createCircle(1, Point2D(40, 0), 2.0)};
        Group g;
        g.id = 7;
        g.patternKind = PatternKind::Circular;
        g.circPattern.count = 4;
        g.circPattern.radius = 40.0;
        g.circPattern.center = Point2D(0, 0);
        g.circPattern.hasCenter = true;
        g.entityIds = {1};
        g.patternSuppressed = {{2, 0}};
        g.parentGroupId = 9;
        int nextId = 2;
        std::vector<UndoCommand> changes;
        ck(createPatternGroup(ents, g, nextId, changes).ok, "a bolt circle of four, one suppressed");
        const int guideId = g.patternGuideId;
        Group parent;
        parent.id = 9;
        parent.childGroupIds = {7};
        std::vector<Group> groups{parent, g};
        std::vector<Constraint> cons;
        int nextC = 1;

        groups[0].locked = true;
        changes.clear();
        std::vector<Entity> untouched = ents;
        const PatternExplosion refused = explodePatternGroup(ents, cons, groups, 7, nextC, changes);
        ck(!refused.ok && !refused.problem.empty() && changes.empty() && ents.size() == untouched.size()
               && groups.size() == 2,
           "inside a locked group it is refused, and nothing changes");
        groups[0].locked = false;

        const PatternExplosion done = explodePatternGroup(ents, cons, groups, 7, nextC, changes);
        ck(done.ok && done.freed == 2 && done.dropped == 1, "two copies freed, the suppressed one dropped");
        int circles = 0;
        for (const Entity& e : ents)
            if (e.type == EntityType::Circle && !e.isConstruction) ++circles;
        ck(circles == 3, "the source and two copies remain; the suppressed seat stays empty");
        const Entity* guide = findEntityById(ents, guideId);
        ck(guide && guide->isConstruction && guide->groupId < 0,
           "the guide stays, as ordinary construction");
        ck(groups.size() == 1 && groups[0].childGroupIds.empty(),
           "the parent group no longer names a group that is gone");
        ck(cons.size() == 2, "the three left joined by two distances, across the empty seat");
    }

    std::printf("pattern: restore brings every suppressed instance back\n");
    {
        std::vector<Entity> ents{createLine(1, Point2D(0, 0), Point2D(4, 0))};
        Group g;
        g.id = 4;
        g.patternKind = PatternKind::Rectangular;
        g.pattern.countX = 4;
        g.pattern.distanceX = 10.0;
        g.entityIds = {1};
        g.patternSuppressed = {{1, 0}, {3, 0}};
        int nextId = 2;
        std::vector<UndoCommand> changes;
        ck(createPatternGroup(ents, g, nextId, changes).ok, "four in a row, two suppressed");
        auto suppressedCount = [&]() {
            int n = 0;
            for (const Entity& e : ents) if (e.patternSuppressed) ++n;
            return n;
        };
        ck(suppressedCount() == 2, "two are suppressed placeholders");
        changes.clear();
        const PatternRegeneration back = restorePatternInstances(ents, g, nextId, changes);
        ck(back.ok && g.patternSuppressed.empty() && suppressedCount() == 0,
           "restore clears the list and every placeholder is an instance again");
        ck(!changes.empty() && changes.back().type == CommandType::ModifyGroup,
           "one undo step, ending with the group's own change");
        changes.clear();
        ck(restorePatternInstances(ents, g, nextId, changes).ok && changes.empty(),
           "with nothing suppressed it succeeds and records nothing");
    }

    std::printf("pattern: index ranges put the original at 0\n");
    int lo = 0, hi = 0;
    patternAxisRange(4, PatternDirection::Positive, lo, hi);
    ck(lo == 0 && hi == 3, "Positive 4 -> [0, 3]");
    patternAxisRange(4, PatternDirection::Negative, lo, hi);
    ck(lo == -3 && hi == 0, "Negative 4 -> [-3, 0]");
    patternAxisRange(2, PatternDirection::Symmetric, lo, hi);
    ck(lo == -2 && hi == 2, "Symmetric 2 -> [-2, 2]");

    std::printf("pattern: spacing vs extent\n");
    double step = 0.0;
    std::string err;
    ck(patternAxisStep(4, 25.0, PatternDistance::Spacing, PatternDirection::Positive, step, err)
           && near(step, 25.0),
       "Spacing 25 -> step 25 (the gap as given)");
    ck(patternAxisStep(4, 75.0, PatternDistance::Extent, PatternDirection::Positive, step, err)
           && near(step, 25.0),
       "Extent 75 over 4 -> step 25 (span / (n-1))");
    // Overlap is advisory for rigid instances, so a negative gap is not clamped.
    ck(patternAxisStep(3, -10.0, PatternDistance::Spacing, PatternDirection::Positive, step, err)
           && near(step, -10.0),
       "negative Spacing is allowed, not clamped");
    err.clear();
    ck(!patternAxisStep(1, 50.0, PatternDistance::Extent, PatternDirection::Positive, step, err)
           && !err.empty(),
       "Extent with one instance is refused, with a reason");
    ck(patternAxisStep(1, 50.0, PatternDistance::Extent, PatternDirection::Symmetric, step, err),
       "Extent with Symmetric 1 is fine: that axis has 3 instances");

    std::printf("pattern: the grid\n");
    RectPatternDef def;
    def.countX = 4; def.distanceX = 25.0;
    def.countY = 3; def.distanceY = 10.0;
    std::vector<PatternInstance> grid = patternInstances(def);
    ck(grid.size() == 12, "4 x 3 -> 12 instances, the original included");
    ck(grid.front().ix == 0 && grid.front().iy == 0, "the original is first in the list");
    const PatternInstance* corner = at(grid, 3, 2);
    ck(corner && near(corner->offset.x, 75.0) && near(corner->offset.y, 20.0),
       "(3,2) sits at (75, 20)");
    const PatternInstance* origin = at(grid, 0, 0);
    ck(origin && near(origin->offset.x, 0.0) && near(origin->offset.y, 0.0),
       "the original is not displaced");

    std::printf("pattern: angle turns the whole grid\n");
    RectPatternDef turned;
    turned.countX = 2; turned.distanceX = 10.0; turned.countY = 1;
    turned.angle = 90.0;
    std::vector<PatternInstance> up = patternInstances(turned);
    const PatternInstance* second = at(up, 1, 0);
    ck(second && near(second->offset.x, 0.0) && near(second->offset.y, 10.0),
       "at 90 degrees, direction 1 runs up +Y");

    std::printf("pattern: symmetric straddles the original\n");
    RectPatternDef sym;
    sym.countX = 2; sym.distanceX = 20.0; sym.directionX = PatternDirection::Symmetric;
    sym.countY = 1;
    std::vector<PatternInstance> both = patternInstances(sym);
    ck(both.size() == 5, "Symmetric 2 -> 5 instances");
    const PatternInstance* left = at(both, -2, 0);
    const PatternInstance* right = at(both, 2, 0);
    ck(left && right && near(left->offset.x, -40.0) && near(right->offset.x, 40.0),
       "the ends sit at -40 and +40, evenly about the original");

    std::printf("pattern: an extent axis that cannot be realized yields nothing\n");
    RectPatternDef bad;
    bad.countX = 1; bad.distanceTypeX = PatternDistance::Extent;
    std::string why;
    std::vector<PatternInstance> none = patternInstances(bad, &why);
    ck(none.empty() && !why.empty(), "refused as a whole, with a reason");

    std::printf("pattern: one instance re-derived from its source\n");
    Entity source;
    source.type = EntityType::Line;
    source.points = {Point3(0.0, 0.0, 0.0), Point3(10.0, 0.0, 0.0)};
    PatternInstance moved{1, 0, Point2D(25.0, 0.0)};
    Entity copy = source;
    updatePatternInstance(copy, source, moved, 0.0, Point2D(0.0, 0.0));
    ck(near(copy.points[0].x, 25.0) && near(copy.points[1].x, 35.0),
       "translated by the instance offset");
    ck(near(copy.points[0].y, 0.0) && near(copy.points[1].y, 0.0), "and not otherwise moved");

    // An off-plane component must survive: a 2D pattern does not flatten z.
    Entity lifted;
    lifted.type = EntityType::Line;
    lifted.points = {Point3(0.0, 0.0, 4.0), Point3(10.0, 0.0, 4.0)};
    Entity liftedCopy = lifted;
    updatePatternInstance(liftedCopy, lifted, moved, 0.0, Point2D(0.0, 0.0));
    ck(near(liftedCopy.points[0].z, 4.0) && near(liftedCopy.points[1].z, 4.0),
       "the off-plane component is preserved");

    std::printf("pattern: placement and spin use different centers\n");
    // The instance is placed 25 along, then turned 90 about the GROUP pivot
    // carried there, not about the pattern pivot that placed it. So the
    // copy turns on the spot and does NOT orbit back toward the origin.
    Entity spun = source;
    updatePatternInstance(spun, source, moved, 90.0, Point2D(0.0, 0.0));
    ck(near(spun.points[0].x, 25.0) && near(spun.points[0].y, 0.0),
       "the instance's own origin stays where it was placed");
    ck(near(spun.points[1].x, 25.0) && near(spun.points[1].y, 10.0),
       "and the far end swings 90 degrees about that point, not about the pattern pivot");

    std::printf("pattern: the touch spacing follows the source's extent\n");
    std::vector<Entity> one{source};
    ck(near(patternTouchSpacing(one, 0.0), 10.0), "a 10-long line along +X needs 10");
    ck(near(patternTouchSpacing(one, 90.0), 0.0, 1e-9),
       "measured across itself, the same line needs nothing");

    std::printf("pattern: instances are DRIVEN by their source\n");
    {
        // A pattern group holding one source and two instances of it.
        Entity src;
        src.id = 1; src.type = EntityType::Line;
        src.points = {Point3(0.0, 0.0, 0.0), Point3(10.0, 0.0, 0.0)};
        src.groupId = 7;

        std::vector<Entity> ents{src};
        for (int i = 1; i <= 2; ++i) {
            Entity inst = src;
            inst.id = 1 + i;
            inst.patternSourceId = 1;
            inst.patternIx = i;
            inst.groupId = 7;
            ents.push_back(inst);
        }

        Group g;
        g.id = 7;
        g.kind = GroupKind::Pattern;
        g.hasPattern = true;
        g.pattern.countX = 3; g.pattern.distanceX = 25.0;
        g.pattern.countY = 1;
        g.entityIds = {1, 2, 3};
        std::vector<Group> groups{g};

        int nextId = 4;
        std::vector<UndoCommand> changes;
        PatternRegeneration made = regeneratePatternGroup(ents, groups[0], nextId, changes);
        ck(made.ok && made.instances == 2, "both instances regenerated");
        ck(near(ents[1].points[0].x, 25.0) && near(ents[2].points[0].x, 50.0),
           "they land at 25 and 50");

        // Now MOVE the source. Regenerating must carry the instances with
        // it: that is the whole point of a driven copy.
        ents[0].points[0] = Point3(0.0, 8.0, 0.0);
        ents[0].points[1] = Point3(10.0, 8.0, 0.0);
        regeneratePatterns(ents, groups, nextId);
        ck(near(ents[1].points[0].y, 8.0) && near(ents[2].points[0].y, 8.0),
           "moving the source moves every instance");
        ck(near(ents[1].points[0].x, 25.0) && near(ents[2].points[0].x, 50.0),
           "and their spacing is unchanged");

        // Changing a parameter moves them in place, without touching ids.
        groups[0].pattern.distanceX = 40.0;
        changes.clear();
        regeneratePatternGroup(ents, groups[0], nextId, changes);
        ck(near(ents[1].points[0].x, 40.0) && near(ents[2].points[0].x, 80.0),
           "a spacing change moves the instances in place");
        ck(ents[1].id == 2 && ents[2].id == 3, "and does not churn their ids");
        ck(changes.size() == 2 && changes[0].type == CommandType::ModifyEntity,
           "reporting one modification per instance moved");

        // Nothing changed, nothing recorded: the pass after every solve.
        changes.clear();
        regeneratePatternGroup(ents, groups[0], nextId, changes);
        ck(changes.empty(), "a regeneration that changes nothing records nothing");

        // A count change adds and removes members, and the group lists them.
        groups[0].pattern.countX = 5;
        changes.clear();
        made = regeneratePatternGroup(ents, groups[0], nextId, changes);
        ck(made.instances == 4 && groups[0].entityIds.size() == 5,
           "growing the count adds instances, and the group lists them");
        groups[0].pattern.countX = 2;
        made = regeneratePatternGroup(ents, groups[0], nextId, changes);
        ck(made.instances == 1 && ents.size() == 2 && groups[0].entityIds.size() == 2,
           "shrinking it removes them from the sketch and the group");

        // A group that is not a pattern must be left entirely alone.
        groups[0].kind = GroupKind::User;
        ents[0].points[0] = Point3(0.0, 99.0, 0.0);
        ck(regeneratePatterns(ents, groups, nextId) == 0, "a non-pattern group is skipped");
    }

    std::printf("pattern: regeneration is one backend for every kind\n");
    {
        // A square source, patterned around a circle it sits outside of.
        Entity sq;
        sq.id = 1; sq.type = EntityType::Rectangle;
        sq.points = {Point3(40.0, -2.0, 0.0), Point3(44.0, 2.0, 0.0)};
        std::vector<Entity> ents{sq};

        Group g;
        g.id = 3;
        g.patternKind = PatternKind::Circular;
        g.circPattern.count = 4;
        g.circPattern.radius = 42.0;
        g.circPattern.center = Point2D(0.0, 0.0);   // the square rides the guide
        g.circPattern.hasCenter = true;
        g.entityIds = {1};
        int nextId = 2;
        std::vector<UndoCommand> changes;
        PatternRegeneration made = createPatternGroup(ents, g, nextId, changes);
        ck(made.ok && g.kind == GroupKind::Pattern && g.hasPattern,
           "createPatternGroup makes a pattern group");
        const Entity* guide = findEntityById(ents, g.patternGuideId);
        ck(guide && guide->type == EntityType::Circle && guide->isConstruction,
           "a circular pattern owns a construction guide circle");
        ck(made.instances == 3, "and three copies beside the source");
        ck(!changes.empty() && changes.back().type == CommandType::AddGroup,
           "the changes end with the group's own addition, so they are one undo step");

        // Replaying the changes on an untouched copy reaches the same state:
        // what a front end with its own lists does.
        std::vector<Entity> replay{sq};
        std::vector<Constraint> noConstraints;
        std::vector<Group> replayGroups;
        for (const UndoCommand& c : changes)
            applyUndoCommand(c, EditDirection::Redo, replay, noConstraints, replayGroups);
        bool same = replay.size() == ents.size() && replayGroups.size() == 1;
        for (std::size_t i = 0; same && i < ents.size(); ++i)
            same = sameEntity(replay[i], ents[i]);
        ck(same, "and replaying them on the original lists gives the same sketch");

        // Deformed: the refusal is atomic. A center inside the source folds
        // it, so nothing may change at all.
        const std::vector<Entity> beforeEnts = ents;
        const Group beforeGroup = g;
        g.circPattern.deformation = "bend";
        g.circPattern.center = Point2D(42.0, 0.0);   // the center ON the source,
        g.circPattern.hasCenter = true;
        g.circPattern.radius = 1.0;                  // inside its own extent
        changes.clear();
        made = regeneratePatternGroup(ents, g, nextId, changes);
        ck(!made.ok && made.problem.find("fold") != std::string::npos,
           "a fold is refused, and says why");
        bool untouched = changes.empty() && ents.size() == beforeEnts.size()
                         && g.entityIds == beforeGroup.entityIds;
        for (std::size_t i = 0; untouched && i < ents.size(); ++i)
            untouched = sameEntity(ents[i], beforeEnts[i])
                        && ents[i].patternFlatMaster == beforeEnts[i].patternFlatMaster;
        ck(untouched, "leaving the entities and the group exactly as they were");

        // Deformed for real: the source becomes the flat master and the
        // pieces keep their ids across a rebuild that changes nothing.
        g = beforeGroup;
        g.circPattern.deformation = "bend";
        changes.clear();
        made = regeneratePatternGroup(ents, g, nextId, changes);
        ck(made.ok && findEntityById(ents, 1)->patternFlatMaster,
           "deformed, the source becomes the flat master");
        std::vector<int> ids;
        for (const Entity& e : ents) if (e.patternSourceId >= 0) ids.push_back(e.id);
        changes.clear();
        regeneratePatternGroup(ents, g, nextId, changes);
        std::vector<int> again;
        for (const Entity& e : ents) if (e.patternSourceId >= 0) again.push_back(e.id);
        ck(changes.empty() && ids == again, "and an unchanged rebuild keeps every piece's id");
    }

    {
        // A mirror's axis lines follow its neighbors: one for east alone,
        // added and dropped as directions are ticked.
        Entity ln;
        ln.id = 1; ln.type = EntityType::Line;
        ln.points = {Point3(0.0, 0.0, 0.0), Point3(10.0, 5.0, 0.0)};
        std::vector<Entity> ents{ln};
        Group g;
        g.id = 1;
        g.patternKind = PatternKind::Mirror;
        g.mirrorPattern.neighbors = MirrorE;
        fitMirrorCell(g.mirrorPattern, ents);
        g.entityIds = {1};
        int nextId = 2;
        std::vector<UndoCommand> changes;
        createPatternGroup(ents, g, nextId, changes);
        auto owned = [&g]() {
            int n = 0;
            for (int id : g.mirrorPattern.lineIds) if (id >= 0) ++n;
            return n;
        };
        ck(owned() == 1, "a plain mirror owns one axis line");
        g.mirrorPattern.neighbors = MirrorAll;
        const PatternRegeneration all = regeneratePatternGroup(ents, g, nextId, changes);
        ck(owned() == 4 && all.instances == 8, "all eight neighbors: four lines, eight copies");
        g.mirrorPattern.neighbors = MirrorN;
        regeneratePatternGroup(ents, g, nextId, changes);
        int lines = 0;
        for (const Entity& e : ents) if (e.type == EntityType::Line && e.id != 1) {
            if (e.patternSourceId < 0) ++lines;
        }
        ck(owned() == 1 && lines == 1, "back to one: the unused lines leave the sketch");
    }


    std::printf("pattern: the circular guide is evaluated by arc length\n");
    {
        CircularGuide g;
        g.center = Point2D(0.0, 0.0); g.radius = 10.0; g.startAngle = 0.0; g.sweep = 360.0;
        ck(g.closed(), "a 360 sweep is a closed guide");
        ck(near(g.length(), 2.0 * 3.14159265358979323846 * 10.0, 1e-6),
           "its length is the circumference");
        GuideFrame f = g.at(0.0);
        ck(near(f.position.x, 10.0) && near(f.position.y, 0.0), "s=0 is the start point");
        ck(near(f.tangent.x, 0.0, 1e-9) && near(f.tangent.y, 1.0, 1e-9),
           "the tangent there runs counter-clockwise");
        // A quarter of the way round is a quarter turn, exactly: s = r*theta.
        GuideFrame q = g.at(g.length() * 0.25);
        ck(near(q.position.x, 0.0, 1e-6) && near(q.position.y, 10.0, 1e-6),
           "a quarter of the arc length is a quarter turn");

        CircularGuide arc = g;
        arc.sweep = 90.0;
        ck(!arc.closed(), "a 90 sweep is a guide with ends");
        ck(near(arc.length(), 2.0 * 3.14159265358979323846 * 10.0 * 0.25, 1e-6),
           "and its length is a quarter of the way round");
    }

    std::printf("pattern: circular placement\n");
    {
        CircPatternDef cd;
        cd.count = 4; cd.totalAngle = 360.0; cd.radius = 10.0;
        std::vector<PatternInstance> ring = circPatternInstances(cd, Point2D(0.0, 0.0), 0.0);
        ck(ring.size() == 4, "a full circle of 4 gives 4 instances, no seam duplicate");
        ck(ring.front().ix == 0, "the original is first");
        // With no center given the guide is placed around the SOURCE, so
        // the source itself takes the seat at the start angle and does not
        // move: a bolt circle of 4 is the drawn hole plus three copies.
        const PatternInstance* east = at(ring, 0, 0);
        ck(east && near(east->offset.x, 0.0, 1e-9) && near(east->offset.y, 0.0, 1e-9),
           "the source takes the first seat and stays where it was drawn");
        ck(near(circPatternCenter(cd, Point2D(0.0, 0.0), 0.0).x, -10.0, 1e-9),
           "so the center sits a radius away from it");
        const PatternInstance* north = at(ring, 1, 0);
        ck(north && near(north->offset.x, -10.0, 1e-9) && near(north->offset.y, 10.0, 1e-9),
           "and the next seat is a quarter turn round that center");
        ck(north && near(north->turn, 90.0), "and Tangent turns it with the guide");

        cd.orientation = PatternInstanceOrientation::Parallel;
        std::vector<PatternInstance> flat = circPatternInstances(cd, Point2D(0.0, 0.0), 0.0);
        const PatternInstance* n2 = at(flat, 1, 0);
        ck(n2 && near(n2->turn, 0.0) && near(n2->offset.y, 10.0, 1e-9),
           "Parallel moves it without turning it (the ferris wheel)");

        cd.orientation = PatternInstanceOrientation::Normal;
        std::vector<PatternInstance> rad = circPatternInstances(cd, Point2D(0.0, 0.0), 0.0);
        const PatternInstance* n3 = at(rad, 1, 0);
        ck(n3 && near(n3->turn, 180.0), "Normal is Tangent plus 90");
    }

    std::printf("pattern: fit decides what the radius means\n");
    {
        // The instances play the polygon's part and the guide the circle's,
        // the way the sketcher's own polygon modes use the words.
        CircPatternDef cd;
        cd.count = 4; cd.radius = 10.0;
        const double across = 4.0;      // the source reaches 2 either side

        // Measured from a center given outright, so the fit is what moves
        // the seats rather than the placement of the guide.
        cd.hasCenter = true;
        cd.center = Point2D(0.0, 0.0);

        cd.fit = CircPatternFit::Centerline;
        std::vector<PatternInstance> mid = circPatternInstances(cd, Point2D(0.0, 0.0), across);
        ck(near(at(mid, 0, 0)->offset.x, 10.0), "Centerline rides the circle itself");

        cd.fit = CircPatternFit::Inscribed;
        std::vector<PatternInstance> in = circPatternInstances(cd, Point2D(0.0, 0.0), across);
        ck(near(at(in, 0, 0)->offset.x, 8.0), "Inscribed sits inside it");

        cd.fit = CircPatternFit::Circumscribed;
        std::vector<PatternInstance> out2 = circPatternInstances(cd, Point2D(0.0, 0.0), across);
        ck(near(at(out2, 0, 0)->offset.x, 12.0), "Circumscribed sits outside it");

        // Unpinned, each fit places the GUIDE so the source keeps its own
        // seat: the guide's center moves by half the source's reach instead.
        cd.hasCenter = false;
        for (CircPatternFit fit : {CircPatternFit::Centerline, CircPatternFit::Inscribed,
                                   CircPatternFit::Circumscribed}) {
            cd.fit = fit;
            const std::vector<PatternInstance> seats =
                circPatternInstances(cd, Point2D(0.0, 0.0), across);
            const double orbit = circPatternOrbitRadius(cd, across);
            ck(near(at(seats, 0, 0)->offset.x, 0.0, 1e-9)
                   && near(circPatternCenter(cd, Point2D(0.0, 0.0), across).x, -orbit, 1e-9),
               "every fit leaves the source where it was drawn");
        }
        cd.fit = CircPatternFit::Centerline;

        cd.fit = CircPatternFit::Inscribed;
        std::string why;
        std::vector<PatternInstance> none =
            circPatternInstances(cd, Point2D(0.0, 0.0), 40.0, &why);
        ck(none.empty() && !why.empty(), "wider than the circle is refused, with a reason");
    }

    std::printf("pattern: an arc guide bounds its own instances\n");
    {
        CircPatternDef cd;
        cd.count = 3; cd.totalAngle = 90.0; cd.radius = 10.0;
        std::vector<PatternInstance> arc = circPatternInstances(cd, Point2D(0.0, 0.0), 0.0);
        ck(arc.size() == 3, "3 across a 90 degree arc fits");
        ck(near(at(arc, 2, 0)->turn, 90.0), "the last sits at the far end of the sweep");

        // Symmetric would run off both ends; the pivot-fits rule culls those,
        // so count is an upper bound on an arc rather than a promise.
        cd.direction = PatternDirection::Symmetric;
        std::vector<PatternInstance> culled = circPatternInstances(cd, Point2D(0.0, 0.0), 0.0);
        ck(culled.size() < 7, "symmetric off the end of an arc yields fewer than asked");
        bool inside = true;
        for (const PatternInstance& i : culled)
            if (i.turn < -1e-9 || i.turn > 90.0 + 1e-9) inside = false;
        ck(inside, "and every instance that exists is inside the sweep");
    }

    std::printf("pattern: the opening count never overlaps\n");
    {
        CircPatternDef cd;
        cd.radius = 10.0; cd.totalAngle = 360.0;
        // The circumference is about 62.8, so an instance 20 long leaves
        // room for three before they touch.
        ck(circPatternNonOverlappingCount(cd, 20.0, 6) == 3,
           "a wanted 6 is cut to what fits at this radius");
        ck(circPatternNonOverlappingCount(cd, 1.0, 6) == 6,
           "and left alone when it already fits");
        ck(circPatternNonOverlappingCount(cd, 1000.0, 6) == 2,
           "never below two, which is the least a pattern can mean");
    }


    std::printf("pattern: span with margin, and the spacing lock\n");
    {
        // Fill 200 with 4 instances and 10 clear at each end: 180 usable,
        // shared among three gaps.
        double st = 0.0;
        std::string e;
        ck(patternAxisStep(4, 200.0, PatternDistance::SpanWithMargin,
                           PatternDirection::Positive, st, e, 10.0)
               && near(st, 60.0),
           "span 200 with margin 10 over 4 -> spacing 60");
        ck(patternAxisStep(4, 200.0, PatternDistance::SpanWithMargin,
                           PatternDirection::Positive, st, e, 0.0)
               && near(st, 200.0 / 3.0),
           "no margin makes it the same as an extent");
        e.clear();
        ck(!patternAxisStep(1, 200.0, PatternDistance::SpanWithMargin,
                            PatternDirection::Positive, st, e, 10.0)
               && !e.empty(),
           "a span with one instance is refused, with a reason");
        // Margins wider than the span are overlap, which is allowed.
        ck(patternAxisStep(3, 10.0, PatternDistance::SpanWithMargin,
                           PatternDirection::Positive, st, e, 20.0)
               && st < 0.0,
           "margins wider than the span give a negative gap, not a refusal");

        RectPatternDef sp;
        sp.countX = 4; sp.distanceX = 200.0; sp.marginX = 10.0;
        sp.distanceTypeX = PatternDistance::SpanWithMargin;
        sp.countY = 1;
        std::vector<PatternInstance> row = patternInstances(sp);
        ck(row.size() == 4 && near(at(row, 3, 0)->offset.x, 180.0),
           "and the last instance sits 180 along, leaving the far margin");
    }


    // =================================================================
    //  Deformation, on a circle
    // =================================================================
    //  Aaron's worked example is the acceptance test, so it is checked
    //  edge by edge rather than by a summary: "A cube is the group;
    //  deformation around a circle would essentially make spokes of a
    //  wheel." In a sketch that source is a square, and a square deformed
    //  around a circle must come out as an ANNULAR SECTOR: two
    //  concentric arcs and two straight radial lines, the outer arc
    //  longer than the inner.
    std::printf("pattern: deformation, the point map\n");
    {
        Point2D out;
        // At the seat the map is the identity: nothing moves, which is what
        // makes the deformed and rigid instances agree exactly there.
        ck(deformPointOnCircle(0.0, 0.0, Point2D(0.0, 0.0), 100.0, 0.0, out)
               && near(out.x, 100.0) && near(out.y, 0.0),
           "the seat itself maps to the seat");
        // across becomes a radius.
        ck(deformPointOnCircle(0.0, 10.0, Point2D(0.0, 0.0), 100.0, 0.0, out)
               && near(out.x, 110.0) && near(out.y, 0.0),
           "across 10 becomes radius 110");
        ck(deformPointOnCircle(0.0, -10.0, Point2D(0.0, 0.0), 100.0, 0.0, out)
               && near(out.x, 90.0) && near(out.y, 0.0),
           "across -10 becomes radius 90");
        // along becomes an angle: a quarter of the circle's circumference
        // turns a quarter turn.
        const double quarter = 100.0 * 3.14159265358979323846 / 2.0;
        ck(deformPointOnCircle(quarter, 0.0, Point2D(0.0, 0.0), 100.0, 0.0, out)
               && near(out.x, 0.0, 1e-9) && near(out.y, 100.0, 1e-9),
           "along a quarter circumference turns a quarter turn");
        // Through the center has no answer and is refused, not drawn.
        ck(!deformPointOnCircle(0.0, -100.0, Point2D(0.0, 0.0), 100.0, 0.0, out),
           "a point landing ON the center is refused");
        ck(!deformPointOnCircle(0.0, -150.0, Point2D(0.0, 0.0), 100.0, 0.0, out),
           "a point landing THROUGH the center is refused");
    }

    std::printf("pattern: deformation, a square becomes an annular sector\n");
    {
        // The guide, and a 20-wide square seated on it at angle 0. Seated
        // there the radial direction is +x and the tangential is +y, so the
        // square's vertical edges are at constant radius and its horizontal
        // edges lie along a radius.
        CircularGuide guide;
        guide.center = Point2D(0.0, 0.0);
        guide.radius = 100.0;
        const Point2D pivot(100.0, 0.0);

        // Deliberately NOT a square. A square is symmetric under a swap of
        // the along and across axes, so it cannot tell them apart: this
        // suite passed with the two crossed until the shape was changed.
        // 20 across the guide (radius 90 to 110) by 40 along it.
        Entity square;
        square.id = 7;
        square.type = EntityType::Rectangle;
        square.points = {Point3(90.0, -20.0, 0.0), Point3(110.0, -20.0, 0.0),
                         Point3(110.0, 20.0, 0.0), Point3(90.0, 20.0, 0.0)};

        PatternInstance seat;   // offset zero: the square sits at its own seat
        std::vector<Entity> out;
        const DeformResult r = deformEntityOnCircle(square, pivot, seat, guide, 0.01, out);

        ck(r == DeformResult::Exact,
           "a rectilinear source on a circle deforms EXACTLY, with no tessellation");
        ck(out.size() == 4,
           "one Rectangle becomes FOUR entities: no single entity can hold the sector");

        int arcs = 0;
        int lines = 0;
        double innerR = 0.0;
        double outerR = 0.0;
        for (const Entity& e : out) {
            if (e.type == EntityType::Arc) {
                ++arcs;
                if (outerR == 0.0 || e.radius > outerR) outerR = e.radius;
                if (innerR == 0.0 || e.radius < innerR) innerR = e.radius;
            } else if (e.type == EntityType::Line) {
                ++lines;
            }
        }
        ck(arcs == 2, "two of the four edges are true Arcs");
        ck(lines == 2, "and two are straight radial Lines");
        ck(near(innerR, 90.0) && near(outerR, 110.0),
           "the arcs are concentric about the GUIDE center, at radius 90 and 110");

        // Both arcs subtend the same angle, so arc length r*theta makes the
        // outer edge longer than the inner. That asymmetry IS the deformation.
        double innerLen = 0.0;
        double outerLen = 0.0;
        for (const Entity& e : out) {
            if (e.type != EntityType::Arc) continue;
            const double len = std::fabs(e.radius) * std::fabs(e.sweepAngle)
                               * 3.14159265358979323846 / 180.0;
            if (near(e.radius, 110.0)) outerLen = len;
            if (near(e.radius, 90.0))  innerLen = len;
        }
        ck(outerLen > innerLen, "the outer arc is LONGER than the inner one");
        // The exact figures, and this is the pair that pins WHICH axis is
        // which: the seat's own circumference is preserved, so the 40-long
        // edge subtends 40/100 radian and the arcs measure 110*0.4 = 44 and
        // 90*0.4 = 36. Cross the axes and these come out 24 and 16 instead.
        ck(near(outerLen, 44.0, 1e-6), "the outer arc measures 44 (110 * 40/100)");
        ck(near(innerLen, 36.0, 1e-6), "the inner arc measures 36 (90 * 40/100)");

        // Said directly, so the reason the oblong is not a square is on the
        // record next to the thing it proves: the arcs sweep the ALONG
        // extent, and they sit at the ACROSS extent.
        for (const Entity& e : out) {
            if (e.type != EntityType::Arc) continue;
            ck(near(std::fabs(e.sweepAngle), 40.0 / 100.0 * 180.0
                                                 / 3.14159265358979323846, 1e-6),
               "each arc sweeps the ALONG extent, not the across one");
        }

        // The two radial lines really are radial: each endpoint pair lies on
        // one ray, so the line extended passes through the guide center.
        int radial = 0;
        for (const Entity& e : out) {
            if (e.type != EntityType::Line || e.points.size() < 2) continue;
            const Point2D a = e.points[0].xy();
            const Point2D b = e.points[1].xy();
            // Collinear with the center: the cross product of the two radii
            // vanishes.
            if (near(a.x * b.y - a.y * b.x, 0.0, 1e-6)) ++radial;
        }
        ck(radial == 2, "both Lines point straight at the guide center");
    }

    std::printf("pattern: deformation, the center is the severity control\n");
    {
        // theta = along / r, so the distance to the center governs the fan.
        // Near the center the same square fans hard; far away it converges
        // on the rigid copy. Both are asserted, because a claim about a
        // limit is worth nothing without the other end of it.
        const auto sectorSpread = [](double seatRadius) {
            CircularGuide g;
            g.center = Point2D(0.0, 0.0);
            g.radius = seatRadius;
            const Point2D pivot(seatRadius, 0.0);
            // An oblong, not a square, for the reason given above.
            Entity sq;
            sq.id = 1;
            sq.type = EntityType::Rectangle;
            sq.points = {Point3(seatRadius - 10.0, -20.0, 0.0),
                         Point3(seatRadius + 10.0, -20.0, 0.0),
                         Point3(seatRadius + 10.0, 20.0, 0.0),
                         Point3(seatRadius - 10.0, 20.0, 0.0)};
            PatternInstance seat;
            std::vector<Entity> out;
            deformEntityOnCircle(sq, pivot, seat, g, 0.01, out);
            double lo = 0.0;
            double hi = 0.0;
            for (const Entity& e : out) {
                if (e.type != EntityType::Arc) continue;
                const double len = std::fabs(e.radius) * std::fabs(e.sweepAngle)
                                   * 3.14159265358979323846 / 180.0;
                if (hi == 0.0 || len > hi) hi = len;
                if (lo == 0.0 || len < lo) lo = len;
            }
            return hi - lo;   // 0 means indistinguishable from rigid
        };

        // The prediction is exact, not a trend: the outer arc measures
        // (r+10)*40/r and the inner (r-10)*40/r, so they differ by 800/r.
        ck(near(sectorSpread(20.0), 40.0, 1e-6),
           "seated at radius 20 the oblong fans hard: outer 60 against inner 20");
        ck(near(sectorSpread(100.0), 8.0, 1e-6),
           "seated at radius 100 the spread is 8 (44 against 36)");
        ck(near(sectorSpread(10000.0), 0.08, 1e-6),
           "and at radius 10000 it is 0.08, converging on the rigid copy");
        ck(sectorSpread(20.0) > sectorSpread(100.0)
               && sectorSpread(100.0) > sectorSpread(10000.0),
           "the fan falls away monotonically as the center recedes");
    }

    std::printf("pattern: deformation refuses to fold geometry\n");
    {
        // The center inside the source: some point maps to r + across <= 0,
        // which would turn the geometry inside out through the center.
        CircularGuide guide;
        guide.center = Point2D(0.0, 0.0);
        guide.radius = 5.0;
        const Point2D pivot(5.0, 0.0);

        Entity square;
        square.id = 3;
        square.type = EntityType::Rectangle;
        square.points = {Point3(-5.0, -10.0, 0.0), Point3(15.0, -10.0, 0.0),
                         Point3(15.0, 10.0, 0.0), Point3(-5.0, 10.0, 0.0)};

        PatternInstance seat;
        std::vector<Entity> out;
        // A sentinel, to prove a refusal leaves the caller's vector alone.
        out.push_back(createPoint(99, Point2D(1.0, 2.0)));
        const DeformResult r = deformEntityOnCircle(square, pivot, seat, guide, 0.01, out);
        ck(r == DeformResult::Refused, "a center inside the source is refused");
        ck(out.size() == 1 && out.front().id == 99,
           "and the refusal leaves the caller's entities exactly as they were");
    }

    std::printf("pattern: deformation tessellates only what it must\n");
    {
        // An edge that is neither at constant radius nor along a radius maps
        // to a spiral, which has no exact form here. A diamond (the same
        // square turned 45 degrees in the seat frame) has four such edges.
        CircularGuide guide;
        guide.center = Point2D(0.0, 0.0);
        guide.radius = 100.0;
        const Point2D pivot(100.0, 0.0);

        Entity diamond;
        diamond.id = 5;
        diamond.type = EntityType::Rectangle;
        // Longer along the guide than across it, so this shape too can tell
        // the two axes apart.
        diamond.points = {Point3(90.0, 0.0, 0.0), Point3(100.0, -20.0, 0.0),
                          Point3(110.0, 0.0, 0.0), Point3(100.0, 20.0, 0.0)};

        PatternInstance seat;
        std::vector<Entity> out;
        const DeformResult r = deformEntityOnCircle(diamond, pivot, seat, guide, 0.01, out);
        ck(r == DeformResult::Tessellated,
           "a spiral edge is reported as approximated, not silently passed off as exact");
        ck(out.size() == 4, "the diamond still yields four edges");
        int splines = 0;
        for (const Entity& e : out) if (e.type == EntityType::Spline) ++splines;
        ck(splines == 4, "and every one of them is a Spline");

        // A finer tolerance must buy more segments, or the tolerance is a lie.
        std::vector<Entity> fine;
        deformEntityOnCircle(diamond, pivot, seat, guide, 0.0001, fine);
        ck(fine.size() == 4 && fine.front().points.size() > out.front().points.size(),
           "a ten-times finer tolerance uses more points");
    }

    std::printf("pattern: segment count for a tolerance\n");
    {
        ck(segmentsForArc(100.0, 0.0, 0.1) == 1, "no turn needs one segment");
        const int coarse = segmentsForArc(100.0, 1.5707963, 0.1);
        const int fine   = segmentsForArc(100.0, 1.5707963, 0.001);
        ck(coarse > 1 && coarse <= 512, "a quarter turn at 0.1 needs a sane count");
        ck(fine > coarse, "a finer tolerance needs more segments");
        ck(segmentsForArc(100.0, 6.2831853, 1e-12) <= 512,
           "an absurd tolerance is clamped rather than hanging");
        ck(segmentsForArc(0.0, 1.0, 0.1) > 0, "a degenerate radius still answers");
    }


    // =================================================================
    //  Mirror: the King's eight neighbors
    // =================================================================
    //  Aaron, 2026-09-18: "Think the King in Chess." The source sits in the
    //  middle cell and each neighbor is a REFLECTION, so their edges meet
    //  instead of repeating. The distinction that earns its own code: an
    //  EDGE neighbor is one reflection, a CORNER is two, and two
    //  reflections in perpendicular lines compose to a HALF TURN, which
    //  matters because a reflection reverses an arc's sweep and a rotation
    //  does not.
    std::printf("pattern: mirror, the eight neighbors\n");
    {
        // A 2-by-2 cell centered on the origin, so the edges sit at +/-2 and
        // the corners at (+/-2, +/-2). Deliberately NOT square in the
        // numbers below where it would hide an axis mix-up.
        MirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.halfWidth = 3.0;
        def.halfHeight = 2.0;
        def.neighbors = MirrorAll;

        ck(mirrorNeighborsOf(def).size() == 8, "all eight neighbors are offered");
        ck(mirrorNeighborIndex(MirrorE) == 1 && mirrorNeighborIndex(MirrorSE) == 8,
           "they are numbered 1 to 8 counter-clockwise from east");
        ck(mirrorBitForIndex(1) == MirrorE && mirrorBitForIndex(8) == MirrorSE,
           "and an index converts back to the direction it meant");
        ck(mirrorBitForIndex(0) == MirrorNone && mirrorBitForIndex(9) == MirrorNone,
           "an index outside 1..8 names no direction");

        // The four EDGE neighbors are single reflections in the cell edges.
        MirrorPlacement place;
        ck(mirrorPlacementFor(def, MirrorE, place) && !place.halfTurn
               && near(place.at.x, 3.0),
           "E is a reflection in the RIGHT edge at x = halfWidth");
        ck(mirrorPlacementFor(def, MirrorW, place) && !place.halfTurn
               && near(place.at.x, -3.0),
           "W is a reflection in the left edge");
        ck(mirrorPlacementFor(def, MirrorN, place) && !place.halfTurn
               && near(place.at.y, 2.0),
           "N is a reflection in the TOP edge at y = halfHeight");
        ck(mirrorPlacementFor(def, MirrorS, place) && !place.halfTurn
               && near(place.at.y, -2.0),
           "S is a reflection in the bottom edge");

        // The four CORNER neighbors are half turns about the corners.
        ck(mirrorPlacementFor(def, MirrorNE, place) && place.halfTurn
               && near(place.at.x, 3.0) && near(place.at.y, 2.0),
           "NE is a HALF TURN about the top-right corner, not a reflection");
        ck(mirrorPlacementFor(def, MirrorSW, place) && place.halfTurn
               && near(place.at.x, -3.0) && near(place.at.y, -2.0),
           "and SW about the bottom-left one");

        // Which cell edges each choice needs. This is what decides how many
        // construction lines the pattern owns.
        ck(mirrorEdgesNeeded(MirrorE) == (1u << MirrorEdgeRight),
           "a plain mirror east needs ONE edge, so it owns one line");
        ck(mirrorEdgesNeeded(MirrorNE)
               == ((1u << MirrorEdgeRight) | (1u << MirrorEdgeTop)),
           "a corner needs the TWO edges that meet there");
        unsigned all = mirrorEdgesNeeded(MirrorAll);
        ck(all == 0x0Fu, "the whole King's move set needs all four");
        ck(mirrorEdgesNeeded(MirrorNone) == 0u, "and no neighbors need none");
    }

    std::printf("pattern: a corner on its own\n");
    {
        // Aaron, 2026-09-18: "I could see the case where only a corner
        // reflection is wanted." It needs nothing special, and this pins why:
        // the DIRECTIONS decide instances while the EDGES only decide which
        // axis lines exist. A corner needs two edges to say where it sits and
        // produces no edge instances, so there is nothing to suppress.
        MirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.halfWidth = 3.0;
        def.halfHeight = 2.0;
        def.neighbors = MirrorNE;

        ck(mirrorNeighborsOf(def).size() == 1,
           "a corner alone gives exactly ONE instance");
        ck(mirrorNeighborsOf(def).front() == MirrorNE, "and it is the corner asked for");

        unsigned edges = mirrorEdgesNeeded(def.neighbors);
        int lines = 0;
        for (int e = 0; e < 4; ++e) if (edges & (1u << e)) ++lines;
        ck(lines == 2,
           "with two axis lines, which SAY where the corner is without "
           "putting an instance on either edge");
        ck((def.neighbors & MirrorE) == 0 && (def.neighbors & MirrorN) == 0,
           "and the two edge directions stay untouched: needing an edge is "
           "not the same as filling it");
    }

    std::printf("pattern: mirror places geometry where it says\n");
    {
        MirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.halfWidth = 3.0;
        def.halfHeight = 2.0;

        // A point at the origin: E sends it to x = 6, N to y = 4, and NE to
        // both at once, because a half turn about (3, 2) is the two
        // reflections one after the other.
        MirrorPlacement place;
        mirrorPlacementFor(def, MirrorE, place);
        Point2D got = mirrorPointThrough(Point2D(0.0, 0.0), place);
        ck(near(got.x, 6.0) && near(got.y, 0.0), "E carries the origin to x = 2*halfWidth");

        mirrorPlacementFor(def, MirrorN, place);
        got = mirrorPointThrough(Point2D(0.0, 0.0), place);
        ck(near(got.x, 0.0) && near(got.y, 4.0), "N carries it to y = 2*halfHeight");

        mirrorPlacementFor(def, MirrorNE, place);
        got = mirrorPointThrough(Point2D(0.0, 0.0), place);
        ck(near(got.x, 6.0) && near(got.y, 4.0),
           "and NE to both, which is the two reflections composed");

        // The composition really is the same thing, checked rather than
        // asserted: reflect in the right edge, then in the top edge.
        MirrorPlacement east;
        MirrorPlacement north;
        mirrorPlacementFor(def, MirrorE, east);
        mirrorPlacementFor(def, MirrorN, north);
        const Point2D twoSteps =
            mirrorPointThrough(mirrorPointThrough(Point2D(1.0, 0.5), east), north);
        mirrorPlacementFor(def, MirrorNE, place);
        const Point2D oneStep = mirrorPointThrough(Point2D(1.0, 0.5), place);
        ck(near(twoSteps.x, oneStep.x, 1e-9) && near(twoSteps.y, oneStep.y, 1e-9),
           "a corner IS a double reflection, for any point");

        // A point on an edge does not move when reflected in that edge.
        mirrorPlacementFor(def, MirrorE, place);
        got = mirrorPointThrough(Point2D(3.0, 1.0), place);
        ck(near(got.x, 3.0) && near(got.y, 1.0), "a point ON the axis stays put");
    }

    std::printf("pattern: mirror and the arc sweep\n");
    {
        // The reason edge and corner are separate code: a reflection reverses
        // the direction a sweep runs and a half turn does not. On a
        // symmetric arc the difference is invisible, so the arc here is
        // deliberately lopsided.
        MirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.halfWidth = 10.0;
        def.halfHeight = 10.0;

        Entity arc = createArc(3, Point2D(0.0, 0.0), 5.0, 30.0, 60.0);

        Entity edge = arc;
        updateMirrorInstance(edge, arc, def, MirrorE);
        // A vertical mirror is at 90 degrees: 2*90 - 30 - 60 = 90.
        ck(near(edge.sweepAngle, 60.0), "an EDGE mirror keeps the sweep's size");
        ck(near(edge.startAngle, 90.0),
           "and moves the start to where the end was: 2*theta - start - sweep");

        Entity corner = arc;
        updateMirrorInstance(corner, arc, def, MirrorNE);
        ck(near(corner.sweepAngle, 60.0), "a CORNER keeps the sweep's size too");
        ck(near(corner.startAngle, 210.0),
           "but only turns the start by 180, because a half turn is a ROTATION "
           "and does not reverse a sweep");
        ck(!near(corner.startAngle, edge.startAngle),
           "so the two kinds of neighbor really do differ, which is the "
           "whole reason they are separate cases");
    }

    std::printf("pattern: mirror keeps its promises about geometry\n");
    {
        MirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.halfWidth = 5.0;
        def.halfHeight = 5.0;

        Entity line = createLine(1, Point2D(0.0, 0.0), Point2D(2.0, 1.0));
        Entity copy = line;
        updateMirrorInstance(copy, line, def, MirrorE);
        ck(copy.points.size() == 2 && near(copy.points[0].x, 10.0)
               && near(copy.points[1].x, 8.0) && near(copy.points[1].y, 1.0),
           "a mirrored line has both ends reflected");

        // Reflecting twice in the same edge is the identity, which is also
        // why a mirror has no count: a second instance would BE the original.
        MirrorPlacement place;
        mirrorPlacementFor(def, MirrorE, place);
        const Point2D there = mirrorPointThrough(Point2D(3.0, 7.0), place);
        const Point2D back = mirrorPointThrough(there, place);
        ck(near(back.x, 3.0) && near(back.y, 7.0), "reflecting twice is the identity");

        // A degenerate cell has no edges to reflect in, and says so rather
        // than dividing by nothing.
        MirrorPatternDef flat;
        flat.halfWidth = 0.0;
        flat.halfHeight = 5.0;
        ck(!mirrorPlacementFor(flat, MirrorE, place),
           "a cell with no width cannot place a neighbor");
        Point2D a;
        Point2D b;
        ck(!mirrorEdgeLine(flat, MirrorEdgeRight, a, b),
           "and has no axis line to draw");
    }

    std::printf("pattern: the mirror grid can be turned\n");
    {
        // With the grid at 90 degrees the cell's own x runs up the page, so
        // the EAST neighbor lands above rather than beside. That is the one
        // thing a single grid angle has to get right.
        MirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.halfWidth = 3.0;
        def.halfHeight = 2.0;
        def.angle = 90.0;

        MirrorPlacement place;
        ck(mirrorPlacementFor(def, MirrorE, place) && !place.halfTurn
               && near(place.at.x, 0.0, 1e-9) && near(place.at.y, 3.0, 1e-9),
           "turned a quarter, the right edge is above the cell");
        const Point2D got = mirrorPointThrough(Point2D(0.0, 0.0), place);
        ck(near(got.x, 0.0, 1e-9) && near(got.y, 6.0, 1e-9),
           "so E carries the origin UP by 2*halfWidth, not across");
    }


    // =================================================================
    //  Spacing on the scroll wheel
    // =================================================================
    //  Aaron, 2026-09-18: "Same for spacing": the Scale tool's Ctrl/Alt/
    //  Shift scheme. The rules pinned here are the ones that differ from
    //  scale: the step is ADDITIVE, and the spacing lock must not be applied
    //  twice when both axes move.
    std::printf("pattern: spacing on the wheel\n");
    {
        // A notch is a fixed share of the spacing the gesture started from.
        ck(near(patternSpacingStep(20.0, false), 1.0), "a coarse notch is 5 percent");
        ck(near(patternSpacingStep(20.0, true), 0.2), "a fine one is 1 percent");
        ck(near(patternSpacingStep(-20.0, false), 1.0),
           "a negative spacing steps by its size, not its sign");
        ck(near(patternSpacingStep(0.0, false), 0.05),
           "and a zero one still moves, stepping from a floor of 1 mm");

        // Unlinked: each axis on its own.
        RectPatternDef d;
        d.distanceX = 20.0;
        d.distanceY = 10.0;
        ck(stepPatternSpacing(d, true, false, 1.0, 0.5).problem == PropertyProblem::None
               && near(d.distanceX, 21.0) && near(d.distanceY, 10.0),
           "Ctrl moves ACROSS only");
        ck(stepPatternSpacing(d, false, true, 1.0, 0.5).problem == PropertyProblem::None
               && near(d.distanceX, 21.0) && near(d.distanceY, 10.5),
           "Alt moves DOWN only");
        ck(stepPatternSpacing(d, true, true, 1.0, 0.5).problem == PropertyProblem::None
               && near(d.distanceX, 22.0) && near(d.distanceY, 11.0),
           "no key moves both, each by its own step");
        ck(stepPatternSpacing(d, false, false, 1.0, 1.0).problem != PropertyProblem::None,
           "and no axis at all is refused rather than a silent no-op");
    }
    {
        // Linked: the lock carries the other axis. Stepping both one after
        // the other would move each twice: the bug this guards.
        RectPatternDef d;
        d.distanceX = 20.0;
        d.distanceY = 10.0;
        d.linkSpacing = true;
        d.spacingRatio = 0.5;
        stepPatternSpacing(d, true, true, 2.0, 1.0);
        ck(near(d.distanceX, 22.0) && near(d.distanceY, 11.0),
           "linked, both axes move ONCE, keeping the ratio");
        stepPatternSpacing(d, false, true, 2.0, 1.0);
        ck(near(d.distanceY, 12.0) && near(d.distanceX, 24.0),
           "and Alt alone moves the whole grid, because that is what the lock is for");
    }
    {
        // Up and back down returns exactly, because the step is fixed at the
        // gesture's start.
        RectPatternDef d;
        d.distanceX = 13.7;
        const double step = patternSpacingStep(13.7, false);
        for (int i = 0; i < 9; ++i) stepPatternSpacing(d, true, false, step, 0.0);
        for (int i = 0; i < 9; ++i) stepPatternSpacing(d, true, false, -step, 0.0);
        ck(near(d.distanceX, 13.7, 1e-9), "nine notches up and nine down returns to the start");

        // And it crosses zero cleanly into overlap, which is a person's call.
        RectPatternDef z;
        z.distanceX = 1.0;
        for (int i = 0; i < 3; ++i) stepPatternSpacing(z, true, false, -0.5, 0.0);
        ck(near(z.distanceX, -0.5), "stepping down crosses zero into overlap instead of sticking");
    }

    std::printf("pattern: radial mirror, deformed (inversion in the arcs)\n");
    {
        RadialMirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.innerRadius = 10.0;
        def.outerRadius = 20.0;
        def.startAngle = 0.0;
        def.sweep = 30.0;
        Point2D q;
        ck(radialMirrorPoint(def, MirrorE, Point2D(15.0, 0.0), q) && near(q.x, 400.0 / 15.0)
               && near(q.y, 0.0),
           "outward inverts in the outer arc: r 15 -> 20^2/15");
        ck(radialMirrorPoint(def, MirrorW, Point2D(15.0, 0.0), q) && near(q.x, 100.0 / 15.0),
           "inward inverts in the inner arc: r 15 -> 10^2/15");
        const double t = degreesToRadians(10.0);
        const Point2D onArc(20.0 * std::cos(t), 20.0 * std::sin(t));
        ck(radialMirrorPoint(def, MirrorE, onArc, q) && near(q.x, onArc.x) && near(q.y, onArc.y),
           "a point ON the outer arc stays put, so the neighbor meets the cell along it");
        const double t60 = degreesToRadians(60.0);
        ck(radialMirrorPoint(def, MirrorN, Point2D(15.0, 0.0), q)
               && near(q.x, 15.0 * std::cos(t60)) && near(q.y, 15.0 * std::sin(t60)),
           "counter-clockwise reflects in the ray at start + sweep");

        // A corner is both, and with rays through the center the two commute.
        Point2D a;
        Point2D b;
        const Point2D p(14.0, 3.0);
        radialMirrorPoint(def, MirrorNE, p, q);
        radialMirrorPoint(def, MirrorE, p, a);
        radialMirrorPoint(def, MirrorN, a, a);
        radialMirrorPoint(def, MirrorN, p, b);
        const double r2 = b.x * b.x + b.y * b.y;
        b = Point2D(400.0 * b.x / r2, 400.0 * b.y / r2);
        ck(near(q.x, a.x) && near(q.y, a.y) && near(q.x, b.x) && near(q.y, b.y),
           "a deformed corner is the same whichever edge is crossed first");

        // A line not through the center becomes an arc of a circle THROUGH it.
        std::vector<Entity> out;
        const Entity line = createLine(7, Point2D(12.0, 2.0), Point2D(18.0, 2.0));
        ck(radialMirrorDeformed(line, def, MirrorE, 0.01, out) == DeformResult::Exact
               && out.size() == 1 && out[0].type == EntityType::Arc,
           "a line off the center inverts EXACTLY to one arc");
        if (out.size() == 1 && out[0].type == EntityType::Arc) {
            const Point2D c = out[0].points.front().xy();
            ck(near(std::hypot(c.x, c.y), out[0].radius, 1e-6),
               "and that arc's circle passes through the center");
            radialMirrorPoint(def, MirrorE, Point2D(12.0, 2.0), q);
            ck(near(std::hypot(q.x - c.x, q.y - c.y), out[0].radius, 1e-6),
               "and through the image of the line's end");
            ck(out[0].sweepAngle > 0.0, "with its sweep stored positive, as sketch arcs are");
        }

        // A line along a ray stays a line.
        out.clear();
        const double t15 = degreesToRadians(15.0);
        const Entity radialLine = createLine(8, Point2D(12.0 * std::cos(t15), 12.0 * std::sin(t15)),
                                             Point2D(18.0 * std::cos(t15), 18.0 * std::sin(t15)));
        ck(radialMirrorDeformed(radialLine, def, MirrorE, 0.01, out) == DeformResult::Exact
               && out.size() == 1 && out[0].type == EntityType::Line,
           "a line along a ray inverts to a line");

        out.clear();
        const Entity circle = createCircle(9, Point2D(15.0, 4.0), 1.0);
        ck(radialMirrorDeformed(circle, def, MirrorE, 0.01, out) == DeformResult::Exact
               && out.size() == 1 && out[0].type == EntityType::Circle,
           "a circle inverts EXACTLY to a circle");
        if (out.size() == 1) {
            radialMirrorPoint(def, MirrorE, Point2D(16.0, 4.0), q);
            const Point2D c = out[0].points.front().xy();
            ck(near(std::hypot(q.x - c.x, q.y - c.y), out[0].radius, 1e-6),
               "and a point of the source lands on the image circle");
        }

        out.clear();
        const Entity rect = createRectangle(10, Point2D(12.0, 1.0), Point2D(18.0, 4.0));
        ck(radialMirrorDeformed(rect, def, MirrorE, 0.01, out) == DeformResult::Exact
               && out.size() == 4,
           "a rectangle inverts to four exact pieces, one per edge");

        out.clear();
        const Entity spline = createSpline(11, {Point2D(12.0, 1.0), Point2D(15.0, 4.0),
                                               Point2D(18.0, 1.0)});
        ck(radialMirrorDeformed(spline, def, MirrorE, 0.01, out) == DeformResult::Tessellated,
           "a spline has no exact image and says so");

        out.clear();
        ck(radialMirrorDeformed(line, def, MirrorN, 0.01, out) == DeformResult::Exact
               && out.size() == 1 && out[0].type == EntityType::Line,
           "across a ray alone nothing bends: the line stays a line");

        out.clear();
        const Entity atCenter = createPoint(12, Point2D(0.0, 0.0));
        ck(radialMirrorDeformed(atCenter, def, MirrorE, 0.01, out) == DeformResult::Refused
               && out.empty(),
           "geometry at the center is refused and nothing is written");
    }

    std::printf("pattern: radial mirror, rigid (reflection in the tangent)\n");
    {
        RadialMirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        def.innerRadius = 10.0;
        def.outerRadius = 20.0;
        def.startAngle = 0.0;
        def.sweep = 30.0;
        def.deformation.clear();
        const double t15 = degreesToRadians(15.0);
        Point2D q;
        ck(radialMirrorPoint(def, MirrorE, Point2D(15.0 * std::cos(t15), 15.0 * std::sin(t15)), q)
               && near(std::hypot(q.x, q.y), 25.0),
           "outward reflects in the tangent at mid-wedge: r 15 -> 25 on that ray");
        const Entity arc = createArc(3, Point2D(15.0, 3.0), 2.0, 10.0, 70.0);
        Entity copy = arc;
        updateRadialMirrorInstance(copy, arc, def, MirrorE);
        ck(copy.type == EntityType::Arc && near(copy.radius, 2.0) && near(copy.sweepAngle, 70.0),
           "a rigid neighbor is congruent: same radius, same positive sweep");
        const Entity line = createLine(4, Point2D(12.0, 2.0), Point2D(18.0, 3.0));
        Entity lc = line;
        updateRadialMirrorInstance(lc, line, def, MirrorNE);
        ck(near(std::hypot(lc.points[1].x - lc.points[0].x, lc.points[1].y - lc.points[0].y),
                std::hypot(6.0, 1.0)),
           "a rigid corner keeps lengths");
        Point2D viaCorner;
        Point2D stepwise;
        radialMirrorPoint(def, MirrorNE, Point2D(12.0, 2.0), viaCorner);
        radialMirrorPoint(def, MirrorE, Point2D(12.0, 2.0), stepwise);
        stepwise = mirrorPointInLine(stepwise, def.center, 30.0);
        ck(near(viaCorner.x, stepwise.x) && near(viaCorner.y, stepwise.y),
           "a rigid corner is the tangent reflection, then the ray");
    }

    std::printf("pattern: radial mirror cell and edges\n");
    {
        RadialMirrorPatternDef def;
        def.center = Point2D(0.0, 0.0);
        std::vector<Entity> src{createRectangle(1, Point2D(12.0, 1.0), Point2D(18.0, 4.0))};
        std::string problem;
        ck(fitRadialMirrorCell(def, src, &problem), "fits a cell around geometry off the center");
        ck(def.innerRadius > 0.0 && def.innerRadius < std::hypot(12.0, 1.0)
               && def.outerRadius > std::hypot(18.0, 4.0),
           "with air inside and outside the geometry's reach");
        const double lo = radiansToDegrees(std::atan2(1.0, 18.0));
        const double hi = radiansToDegrees(std::atan2(4.0, 12.0));
        ck(def.startAngle < lo && def.startAngle + def.sweep > hi,
           "and a wedge covering every angle it reaches");

        RadialMirrorPatternDef inside;
        inside.center = Point2D(15.0, 2.0);
        ck(!fitRadialMirrorCell(inside, src, &problem) && !problem.empty(),
           "a center inside the geometry is refused, with a reason");

        def.innerRadius = 10.0;
        def.outerRadius = 20.0;
        def.startAngle = 0.0;
        def.sweep = 30.0;
        Entity edge;
        ck(radialMirrorEdge(def, MirrorEdgeRight, edge) && edge.type == EntityType::Arc
               && near(edge.radius, 20.0) && edge.isConstruction,
           "the outer edge is a construction arc on the outer radius");
        ck(radialMirrorEdge(def, MirrorEdgeTop, edge) && edge.type == EntityType::Line
               && near(std::hypot(edge.points[0].x, edge.points[0].y), 5.0)
               && near(std::hypot(edge.points[1].x, edge.points[1].y), 40.0),
           "a ray spans r1^2/r2 to r2^2/r1, the deformed neighbors' reach");
        ck(radialMirrorBitForKey("outwardCounterclockwise") == MirrorNE
               && radialMirrorBitForKey("inward") == MirrorW
               && radialMirrorBitForKey("east") == MirrorNone,
           "the polar keys name the mirror's bits; the compass ones do not");
    }

    std::printf("pattern: adopted axes\n");
    {
        MirrorPatternDef md;
        md.center = Point2D(5.0, 0.0);
        md.halfHeight = 3.0;
        const Entity axis = createLine(9, Point2D(20.0, -10.0), Point2D(20.0, 10.0));
        ck(mirrorAxisFromLine(md, axis) && near(md.halfWidth, 15.0) && near(md.angle, 0.0),
           "a line puts the east edge on itself: half width = its distance, grid faces it");
        MirrorPlacement place;
        mirrorPlacementFor(md, MirrorE, place);
        const Point2D m = mirrorPointThrough(Point2D(0.0, 2.0), place);
        ck(near(m.x, 40.0) && near(m.y, 2.0), "so the east neighbor reflects in that line");
        md.axisLineId = 9;
        ck(mirrorOwnedEdges(md) == 0u, "and the pattern owns no line for that edge");
        followMirrorAxis(md, nullptr);
        ck(md.axisLineId == -1 && near(md.halfWidth, 15.0),
           "a deleted line leaves the cell where it was, now the pattern's own");
        const Entity slanted = createLine(9, Point2D(0.0, 10.0), Point2D(10.0, 0.0));
        MirrorPatternDef sd;
        sd.center = Point2D(0.0, 0.0);
        sd.halfHeight = 1.0;
        ck(mirrorAxisFromLine(sd, slanted) && near(sd.angle, 45.0)
               && near(sd.halfWidth, std::sqrt(50.0)),
           "a slanted line turns the grid to face it");
        ck(!mirrorAxisFromLine(sd, createCircle(4, Point2D(0, 0), 3.0)),
           "only a line can be the axis");

        std::vector<Entity> src{createRectangle(1, Point2D(12.0, 1.0), Point2D(18.0, 4.0))};
        RadialMirrorPatternDef rd;
        std::string problem;
        ck(radialMirrorFromArc(rd, createCircle(2, Point2D(0, 0), 25.0), src, &problem)
               && rd.axisArcId == 2 && rd.axisEdge == MirrorEdgeRight && near(rd.outerRadius, 25.0)
               && rd.innerRadius < std::hypot(12.0, 1.0) && rd.neighbors == MirrorE,
           "a circle around the geometry is the outer edge, and the neighbor is across it");
        RadialMirrorPatternDef rin;
        ck(radialMirrorFromArc(rin, createCircle(3, Point2D(0, 0), 10.0), src, &problem)
               && rin.axisEdge == MirrorEdgeLeft && near(rin.innerRadius, 10.0)
               && rin.neighbors == MirrorW,
           "one inside it is the inner edge, mirrored inward");
        RadialMirrorPatternDef rcut;
        ck(!radialMirrorFromArc(rcut, createCircle(4, Point2D(0, 0), 15.0), src, &problem)
               && !problem.empty(),
           "one through it is refused, with a reason");

        const Entity moved = createCircle(2, Point2D(1.0, -1.0), 30.0);
        followRadialMirrorReferences(rd, &moved, nullptr);
        ck(near(rd.center.x, 1.0) && near(rd.center.y, -1.0) && near(rd.outerRadius, 30.0),
           "the adopted circle moving moves the cell's center and its edge");
        const double ratio = rd.innerRadius / rd.outerRadius;
        const Entity shrunk = createCircle(2, Point2D(1.0, -1.0), 0.5 * rd.innerRadius);
        followRadialMirrorReferences(rd, &shrunk, nullptr);
        ck(rd.innerRadius < rd.outerRadius && near(rd.innerRadius / rd.outerRadius, ratio),
           "shrunk past the inner edge, it takes the inner along at the same ratio");

        const std::vector<Entity> all{createCircle(5, Point2D(0, 0), 25.0),
                                      createArc(6, Point2D(50, 0), 10.0, 0.0, 90.0)};
        ck(arcCoincidentWithPoint(Point2D(0, 0), all, 1e-6) == 5, "a point on a circle's center");
        ck(arcCoincidentWithPoint(Point2D(25, 0), all, 1e-6) == 5, "a point on a circle");
        ck(arcCoincidentWithPoint(Point2D(50, 10), all, 1e-6) == 6, "a point on an arc's sweep");
        ck(arcCoincidentWithPoint(Point2D(50, -10), all, 1e-6) == -1,
           "but not on the part of its circle the arc does not cover");
    }

    std::printf("pattern: per-instance flip\n");
    {
        Entity line = createLine(1, Point2D(1.0, 2.0), Point2D(4.0, 2.0));
        Entity h = line;
        flipEntityAbout(h, Point2D(0.0, 0.0), PatternFlipHorizontal);
        ck(near(h.points[0].x, -1.0) && near(h.points[1].x, -4.0) && near(h.points[0].y, 2.0),
           "horizontal swaps left and right about the pivot");
        Entity v = line;
        flipEntityAbout(v, Point2D(0.0, 0.0), PatternFlipVertical);
        ck(near(v.points[0].y, -2.0) && near(v.points[0].x, 1.0), "vertical swaps top and bottom");
        Entity b = line;
        flipEntityAbout(b, Point2D(0.0, 0.0), PatternFlipBoth);
        ck(near(b.points[0].x, -1.0) && near(b.points[0].y, -2.0), "both is the two together");

        const Entity arc = createArc(2, Point2D(5.0, 0.0), 2.0, 10.0, 70.0);
        Entity ah = arc;
        flipEntityAbout(ah, Point2D(0.0, 0.0), PatternFlipHorizontal);
        ck(near(ah.sweepAngle, 70.0) && near(ah.startAngle, 100.0),
           "a flipped arc keeps a positive sweep and starts where it used to end");
        Entity ab = arc;
        flipEntityAbout(ab, Point2D(0.0, 0.0), PatternFlipBoth);
        ck(near(ab.sweepAngle, 70.0) && near(ab.startAngle, 190.0),
           "flipped both ways it is a half turn: the sweep runs the same way");

        // In a turned frame the axes turn with it: a frame at 90 degrees has
        // its "right" pointing up, so horizontal swaps up and down.
        Entity turned = line;
        flipEntityAbout(turned, Point2D(0.0, 0.0), PatternFlipHorizontal, 90.0);
        ck(near(turned.points[0].x, 1.0) && near(turned.points[0].y, -2.0),
           "flips are measured in the pattern's frame, not the sketch's");

        // Aaron's car: driving along a path, left and right are horizontal,
        // forward and back are vertical.
        Group road;
        road.kind = GroupKind::Pattern;
        road.hasPattern = true;
        road.patternKind = PatternKind::Path;
        const double roadFrame = patternFlipFrameDeg(road, Point2D(0.0, 0.0), 0.0);
        Entity car = line;                              // pointing along +x, the way it drives
        flipEntityAbout(car, Point2D(0.0, 0.0), PatternFlipHorizontal, roadFrame);
        ck(near(car.points[0].x, 1.0) && near(car.points[0].y, -2.0),
           "on a path heading +x, horizontal swaps the car's left and right");
        car = line;
        flipEntityAbout(car, Point2D(0.0, 0.0), PatternFlipVertical, roadFrame);
        ck(near(car.points[0].x, -1.0) && near(car.points[0].y, 2.0),
           "and vertical swaps its front and back");

        Group ring;
        ring.kind = GroupKind::Pattern;
        ring.hasPattern = true;
        ring.patternKind = PatternKind::Circular;
        ring.circPattern.radius = 10.0;
        const Point2D ringPivot(10.0, 0.0);
        const Point2D center = circPatternGuide(ring.circPattern, ringPivot).center;
        const double outward = std::atan2(ringPivot.y - center.y, ringPivot.x - center.x);
        const Point2D out(std::cos(outward), std::sin(outward));
        // A segment from 1 inside the pivot to 3 outside it, along the radius.
        Entity spoke = createLine(7, Point2D(ringPivot.x - out.x, ringPivot.y - out.y),
                                  Point2D(ringPivot.x + 3.0 * out.x, ringPivot.y + 3.0 * out.y));
        flipEntityAbout(spoke, ringPivot, PatternFlipHorizontal,
                        patternFlipFrameDeg(ring, ringPivot));
        ck(near(spoke.points[0].x, ringPivot.x + out.x, 1e-9)
               && near(spoke.points[0].y, ringPivot.y + out.y, 1e-9)
               && near(spoke.points[1].x, ringPivot.x - 3.0 * out.x, 1e-9),
           "on a circle, horizontal is across the direction of travel: inside and outside swap");

        const std::vector<PropertyField> rows = patternInstanceFields();
        ck(rows.size() == 3 && rows[0].key == "index" && !rows[0].editable
               && rows[1].key == "flip" && rows[1].kind == FieldKind::Choice
               && rows[2].key == "suppressed" && choiceLabels("flip").size() == 4,
           "an instance shows its index (read-only), its flip (four choices) and suppression");

        std::vector<PatternInstanceFlip> flips{{3, 0, PatternFlipVertical}};
        ck(patternFlipAt(flips, 3, 0) == PatternFlipVertical && patternFlipAt(flips, 2, 0) == 0u,
           "a flip is found by its instance's indices");

        // Flip happens BEFORE deform (Aaron, 2026-09-21).
        RadialMirrorPatternDef rd;
        rd.center = Point2D(0.0, 0.0);
        rd.innerRadius = 10.0;
        rd.outerRadius = 20.0;
        rd.startAngle = 0.0;
        rd.sweep = 30.0;
        rd.neighbors = MirrorE;
        const std::vector<Entity> src{createLine(1, Point2D(12.0, 1.0), Point2D(17.0, 4.0))};
        const Point2D pivot = patternSourceCenter(src);
        const std::vector<PatternInstanceFlip> east{{mirrorNeighborIndex(MirrorE), 0,
                                                     PatternFlipHorizontal}};
        const RadialMirrorBuild made = radialMirrorInstances(rd, src, 0.01, east, &pivot);
        // Radial Mirror's frame: forward is counter-clockwise round the
        // center, so its "right" axis points outward through the pivot.
        const double frame = radiansToDegrees(std::atan2(pivot.y, pivot.x));
        Entity flippedFirst = src[0];
        flipEntityAbout(flippedFirst, pivot, PatternFlipHorizontal, frame);
        std::vector<Entity> byHand;
        radialMirrorDeformed(flippedFirst, rd, MirrorE, 0.01, byHand);
        ck(made.pieces.size() == 1 && byHand.size() == 1
               && near(made.pieces[0].points[0].x, byHand[0].points[0].x)
               && near(made.pieces[0].points[0].y, byHand[0].points[0].y)
               && near(made.pieces[0].radius, byHand[0].radius),
           "the source is flipped first, then deformed");
    }

    std::printf("pattern: deformation methods are registered callbacks\n");
    {
        const DeformMethod* bend = findDeformMethod("bend");
        const DeformMethod* flow = findDeformMethod("flow");
        const DeformMethod* invert = findDeformMethod("invert");
        ck(bend && bend->supports(PatternKind::Circular) && flow
               && flow->supports(PatternKind::Path) && invert
               && invert->supports(PatternKind::RadialMirror),
           "the three built-ins are there, each for its own kind");
        ck(builtInDeformMethod(PatternKind::Circular) == "bend"
               && builtInDeformMethod(PatternKind::Rectangular).empty(),
           "each guide kind has a built-in; a grid has none");

        // A plug-in's method: a plain shift, point map only.
        DeformMethod shift;
        shift.key = "test.shift";
        shift.label = "Shift";
        shift.kinds = {PatternKind::Circular, PatternKind::RadialMirror};
        shift.pointMap = [](const DeformContext&, const Point2D& in, Point2D& out) {
            out = Point2D(in.x + 5.0, in.y);
            return true;
        };
        ck(registerDeformMethod(shift), "a new method can be registered");
        ck(!registerDeformMethod(shift), "but not twice under one key");
        DeformMethod blank;
        blank.key = "test.blank";
        blank.kinds = {PatternKind::Circular};
        ck(!registerDeformMethod(blank), "nor without a point map");

        const std::vector<std::string> keys = choiceKeys("deformation", PatternKind::Circular);
        ck(keys.size() == 3 && keys[0].empty() && keys[1] == "bend" && keys[2] == "test.shift"
               && choiceLabels("deformation", PatternKind::Circular).size() == 3,
           "the panel's choice lists None, the built-in, then the new method");

        std::vector<Entity> out;
        DeformContext ctx;
        ctx.tolerance = 0.01;
        const Entity seg = createLine(4, Point2D(0.0, 0.0), Point2D(10.0, 0.0));
        ck(deformWithMethod(*findDeformMethod("test.shift"), ctx, seg, out)
               == DeformResult::Tessellated
               && out.size() == 1 && out[0].id == 4 && near(out[0].points.front().x, 5.0),
           "with only a point map, the library samples the entity through it");

        // An exact converter that declines hands over to the point map.
        DeformMethod picky = shift;
        picky.key = "test.picky";
        picky.exact = [](const DeformContext&, const Entity&, std::vector<Entity>&,
                         DeformResult&) { return false; };
        registerDeformMethod(picky);
        out.clear();
        ck(deformWithMethod(*findDeformMethod("test.picky"), ctx, seg, out)
               == DeformResult::Tessellated && out.size() == 1,
           "an exact converter that declines falls back to the point map");

        // The registry reaches the pattern: a radial mirror built with it.
        RadialMirrorPatternDef rd;
        rd.center = Point2D(0.0, 0.0);
        rd.innerRadius = 10.0;
        rd.outerRadius = 20.0;
        rd.sweep = 30.0;
        rd.neighbors = MirrorE;
        rd.deformation = "test.shift";
        const std::vector<Entity> src{createPoint(1, Point2D(15.0, 2.0))};
        RadialMirrorBuild made = radialMirrorInstances(rd, src, 0.01);
        ck(made.pieces.size() == 1 && near(made.pieces[0].points.front().x, 20.0),
           "a pattern naming the new method is built with it");

        rd.deformation = "not.loaded";
        made = radialMirrorInstances(rd, src, 0.01);
        ck(made.unknownMethod && made.pieces.size() == 1 && rd.deformation == "not.loaded"
               && !deformsWith(rd.deformation),
           "an unknown method is kept, and the instances placed rigidly meanwhile");
    }

    if (fails == 0) std::printf("pattern: ALL PASS\n");
    else            std::printf("pattern: %d FAILURE(S)\n", fails);
    return fails ? 1 : 0;
}
