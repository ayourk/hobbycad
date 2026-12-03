// =====================================================================
//  src/libhobbycad/sketch/pattern_regen.cpp — making and regenerating a
//  pattern group's instances
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "hobbycad/sketch/pattern_regen.h"

#include "hobbycad/geometry/utils.h"
#include "hobbycad/sketch/deform.h"
#include "hobbycad/sketch/edit_session.h"
#include "hobbycad/sketch/operations.h"
#include "hobbycad/sketch/pathwalk.h"
#include "hobbycad/sketch/pattern.h"
#include "hobbycad/strutil.h"
#include "hobbycad/translate.h"
#include "hobbycad/types.h"

#include <algorithm>
#include <cstdlib>
#include <tuple>

namespace hobbycad {
namespace sketch {

namespace {

// The messages keep the context they had when the canvas wrote them, so
// their translations in every catalog stay attached.
const char* const kContext = "hobbycad::SketchCanvas";

const char* const kUnknownMethod = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "This pattern names the deformation method \"%1\", which is not available, so its "
    "instances are placed rigidly.");
const char* const kPathJunction = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "Deformed along the path. Where an instance reaches a junction it follows the "
    "straight-ahead branch only; the material fanning into the other branches is not drawn.");
const char* const kRadialRefused = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "Cannot mirror radially: part of the geometry reaches the center at (%1, %2), which an "
    "inversion sends to infinity. Move the center away from the geometry.");
const char* const kRadialApproximated = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "Mirrored radially: curves with no exact image were approximated to within %1 mm.");
const char* const kCircleRefused = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "Cannot deform: the guide center at (%1, %2) lies inside the geometry, so some of it "
    "would fold through the center. Move the center out, or enlarge the radius.");
const char* const kPatternLocked = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "This pattern is in a locked group; unlock the group to edit it.");
const char* const kNotAPattern = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "That group is not a pattern.");
const char* const kCircleApproximated = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::SketchCanvas",
    "Deformed: some edges map to spirals and were approximated to within %1 mm.");

std::string say(const char* text) { return translate(kContext, text); }

bool isInstanceOf(const Entity& e, const Group& group)
{
    return e.patternSourceId >= 0 && group.containsEntity(e.id);
}

/// Replace the group's instances with `built`. The current instances' ids
/// are handed on to the rebuilt ones in sketch order, because undo records
/// name instances by id: a pattern rebuilt after every solve with fresh ids
/// would leave the record of its own creation naming entities that no
/// longer exist. Nothing happens when the rebuild is what is already there,
/// which is the usual case for a pass that follows every solve.
void replaceInstances(std::vector<Entity>& entities, Group& group, std::vector<Entity>& built,
                      int& nextId, std::vector<UndoCommand>& changes)
{
    std::vector<int> oldIds;
    for (const Entity& e : entities)
        if (isInstanceOf(e, group)) oldIds.push_back(e.id);

    if (built.size() == oldIds.size()) {
        bool same = true;
        for (std::size_t i = 0; i < built.size() && same; ++i) {
            built[i].id = oldIds[i];
            const Entity* was = findEntityById(entities, oldIds[i]);
            same = was && was->patternSuppressed == built[i].patternSuppressed
                   && sameEntity(*was, built[i]);
        }
        if (same) return;
    }
    for (std::size_t i = 0; i < built.size(); ++i)
        built[i].id = (i < oldIds.size()) ? oldIds[i] : nextId++;

    for (std::size_t i = entities.size(); i-- > 0;) {
        if (!isInstanceOf(entities[i], group)) continue;
        changes.push_back(UndoCommand::deleteEntity(entities[i], "Pattern"));
        hobbycad::removeOne(group.entityIds, entities[i].id);
        entities.erase(entities.begin() + static_cast<std::ptrdiff_t>(i));
    }
    for (const Entity& out : built) {
        entities.push_back(out);
        group.entityIds.push_back(out.id);
        changes.push_back(UndoCommand::addEntity(out, "Pattern"));
    }
}

/// Give an owned construction entity the shape `wanted`, or add it when the
/// group owns none yet; `ownedId` is the definition's slot for it.
void syncOwned(std::vector<Entity>& entities, Group& group, int& ownedId, const Entity& wanted,
               int& nextId, std::vector<UndoCommand>& changes, const char* description)
{
    if (Entity* have = findEntityById(entities, ownedId)) {
        const Entity was = *have;
        have->type = wanted.type;
        have->points = wanted.points;
        have->radius = wanted.radius;
        have->startAngle = wanted.startAngle;
        have->sweepAngle = wanted.sweepAngle;
        if (!sameEntity(was, *have))
            changes.push_back(UndoCommand::modifyEntity(was, *have, description));
        return;
    }
    Entity made = wanted;
    made.id = nextId++;
    made.groupId = group.id;
    made.isConstruction = true;
    entities.push_back(made);
    group.entityIds.push_back(made.id);
    ownedId = made.id;
    changes.push_back(UndoCommand::addEntity(made, description));
}

/// Remove an owned entity the definition no longer calls for.
void dropOwned(std::vector<Entity>& entities, Group& group, int& ownedId,
               std::vector<UndoCommand>& changes, const char* description)
{
    if (ownedId < 0) return;
    for (std::size_t i = entities.size(); i-- > 0;) {
        if (entities[i].id != ownedId) continue;
        changes.push_back(UndoCommand::deleteEntity(entities[i], description));
        entities.erase(entities.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
    hobbycad::removeOne(group.entityIds, ownedId);
    ownedId = -1;
}

/// A mirror's axis lines: one per cell edge in use, except an east edge
/// whose axis is an adopted line. Added, moved and removed as the
/// neighbors and the cell change.
void syncMirrorLines(std::vector<Entity>& entities, Group& group, int& nextId,
                     std::vector<UndoCommand>& changes)
{
    MirrorPatternDef& md = group.mirrorPattern;
    const unsigned needed = mirrorOwnedEdges(md);
    for (int e = 0; e < 4; ++e) {
        if (!(needed & (1u << e))) {
            dropOwned(entities, group, md.lineIds[e], changes, "Mirror axis");
            continue;
        }
        Point2D a;
        Point2D b;
        if (!mirrorEdgeLine(md, static_cast<MirrorCellEdge>(e), a, b)) continue;
        Entity line;
        line.type = EntityType::Line;
        line.points.push_back(Point3(a.x, a.y, 0.0));
        line.points.push_back(Point3(b.x, b.y, 0.0));
        syncOwned(entities, group, md.lineIds[e], line, nextId, changes, "Mirror axis");
    }
}

/// A radial mirror's arcs and rays, likewise.
void syncRadialMirrorEdges(std::vector<Entity>& entities, Group& group, int& nextId,
                           std::vector<UndoCommand>& changes)
{
    RadialMirrorPatternDef& rd = group.radialMirrorPattern;
    const unsigned needed = radialMirrorOwnedEdges(rd);
    for (int e = 0; e < 4; ++e) {
        if (!(needed & (1u << e))) {
            dropOwned(entities, group, rd.edgeIds[e], changes, "Radial mirror edge");
            continue;
        }
        Entity shape;
        if (!radialMirrorEdge(rd, static_cast<MirrorCellEdge>(e), shape)) continue;
        syncOwned(entities, group, rd.edgeIds[e], shape, nextId, changes, "Radial mirror edge");
    }
}

/// A circular pattern's guide circle or arc, from the pattern's numbers:
/// editing the radius, the start or the sweep moves the drawn circle.
void syncCircularGuide(std::vector<Entity>& entities, const Group& group,
                       const Point2D& groupPivot, double sourceExtentAcross,
                       std::vector<UndoCommand>& changes)
{
    if (group.patternKind != PatternKind::Circular) return;
    Entity* guide = findEntityById(entities, group.patternGuideId);
    if (!guide) return;
    const Entity was = *guide;
    const CircularGuide wanted =
        circPatternGuide(group.circPattern, groupPivot, sourceExtentAcross);
    guide->points.assign(1, Point3(wanted.center.x, wanted.center.y, 0.0));
    guide->radius = wanted.radius;
    guide->startAngle = wanted.startAngle;
    guide->sweepAngle = wanted.sweep;
    if (!sameEntity(was, *guide))
        changes.push_back(UndoCommand::modifyEntity(was, *guide, "Pattern guide"));
}

/// Place a rigid instance of `source` at `place`: flipped in its own frame
/// first, then reflected (the mirrors) or moved and turned (the rest).
void placeRigid(Entity& instance, const Entity& source, const Group& group,
                const PatternInstance& place, const Point2D& groupPivot, double flipFrame,
                double instanceAngle)
{
    Entity flipped = source;
    flipEntityAbout(flipped, groupPivot, group.instanceFlip(place.ix, place.iy), flipFrame);
    if (group.patternKind == PatternKind::Mirror) {
        updateMirrorInstance(instance, flipped, group.mirrorPattern,
                             mirrorBitForIndex(place.ix));
    } else if (group.patternKind == PatternKind::RadialMirror) {
        updateRadialMirrorInstance(instance, flipped, group.radialMirrorPattern,
                                   mirrorBitForIndex(place.ix));
    } else {
        updatePatternInstance(instance, flipped, place, instanceAngle, groupPivot);
    }
    instance.patternSuppressed = group.isInstanceSuppressed(place.ix, place.iy);
    // A construction source off a path makes REAL geometry on it, so there
    // the flag is not simply inherited; set on every pass, so switching the
    // option reaches the instances already made.
    if (group.patternKind == PatternKind::Path)
        instance.isConstruction = !group.pathPattern.instancesAreReal && source.isConstruction;
}

int countInstances(const std::vector<Entity>& entities, const Group& group)
{
    int n = 0;
    for (const Entity& e : entities)
        if (isInstanceOf(e, group)) ++n;
    return n;
}

}  // namespace

std::vector<int> patternSourceIds(const Group& group, const std::vector<Entity>& entities)
{
    std::vector<int> out;
    for (int id : group.entityIds) {
        if (group.ownsScaffold(id)) continue;
        const Entity* e = findEntityById(entities, id);
        if (e && e->patternSourceId < 0) out.push_back(id);
    }
    return out;
}

PatternRegeneration regeneratePatternGroup(std::vector<Entity>& entities, Group& group,
                                           int& nextEntityId, std::vector<UndoCommand>& changes,
                                           const PatternRegenOptions& options)
{
    PatternRegeneration out;
    if (group.kind != GroupKind::Pattern || !group.hasPattern) return out;

    // Worked on a copy of the group, committed only at the end, so a
    // refusal leaves the definition as it was too. Every refusal below
    // happens before the entities are touched.
    Group g = group;

    // A mirror follows an adopted line, arc or point to wherever it is now.
    if (g.patternKind == PatternKind::Mirror) {
        followMirrorAxis(g.mirrorPattern, findEntityById(entities, g.mirrorPattern.axisLineId));
    } else if (g.patternKind == PatternKind::RadialMirror) {
        followRadialMirrorReferences(
            g.radialMirrorPattern, findEntityById(entities, g.radialMirrorPattern.axisArcId),
            findEntityById(entities, g.radialMirrorPattern.centerPointId));
    }

    const std::vector<int> sourceIds = patternSourceIds(g, entities);
    if (sourceIds.empty()) return out;
    std::vector<Entity> sources;
    for (int id : sourceIds) sources.push_back(*findEntityById(entities, id));

    // A rectangular pattern's spacing follows the source's size, so a
    // resized master keeps its clear space instead of its neighbors closing
    // in. Quiet, like the other follow steps above: the definition is the
    // local copy, committed with the rest.
    if (g.patternKind == PatternKind::Rectangular) followSourceSize(g.pattern, sources);

    // The GROUP pivot is what an instance spins about in place, and is NOT
    // the pattern pivot that placed it. Unset means the sources' center.
    const Point2D groupPivot = g.hasPivot ? g.pivot : patternSourceCenter(sources);

    std::string error;
    std::vector<PatternInstance> places;
    double pathTangent = 0.0;   // the path's direction at the seed: a flip's "forward"
    PathGuide pathGuide;
    double circAcross = 0.0;
    if (g.patternKind == PatternKind::Circular) {
        // Across the guide is the radial direction at the source's seat;
        // that is what Inscribed and Circumscribed measure against.
        circAcross = patternTouchSpacing(sources, g.circPattern.startAngle);
        // The center the pattern actually orbits, written back while it is
        // the derived one, so the panel and the guide never disagree with
        // the instances about where the middle is.
        g.circPattern.center = circPatternCenter(g.circPattern, groupPivot, circAcross);
        places = circPatternInstances(g.circPattern, groupPivot, circAcross, &error);
    } else if (g.patternKind == PatternKind::Path) {
        // The guide is rebuilt from the sketch every time rather than cached,
        // which is what makes editing the path edit the pattern: lengthen a
        // line and instances appear, delete one and its instances go, with no
        // "refresh the path" operation to remember.
        pathGuide = buildPathGuide(entities, g.pathPattern.pathEntityIds,
                                   g.pathPattern.tolerance, g.pathPattern.tessellation);
        if (!pathGuide.ok()) {
            out.problem = pathGuide.problem;
            return out;
        }
        const double touch = patternTouchSpacing(sources, 0.0);
        places = pathPatternInstances(g.pathPattern, pathGuide, groupPivot, touch, &error);
        pathTangent = pathSeedTangentDeg(g.pathPattern, pathGuide, touch);
    } else if (g.patternKind == PatternKind::Mirror
               || g.patternKind == PatternKind::RadialMirror) {
        // The source at (0,0), then one seat per chosen neighbor, numbered
        // 1 to 8 counter-clockwise from east (outward, for a radial mirror).
        // Offset and turn stay zero: neither a reflection nor a half turn is
        // a translate-and-spin, and the mirror functions do the work. What
        // this list carries is the IDENTITY of each instance, which
        // suppression and regeneration key on.
        const unsigned neighbors = (g.patternKind == PatternKind::Mirror)
                                       ? g.mirrorPattern.neighbors
                                       : g.radialMirrorPattern.neighbors;
        places.push_back(PatternInstance{});
        for (unsigned which : mirrorNeighborsOf(neighbors)) {
            PatternInstance one;
            one.ix = mirrorNeighborIndex(which);
            places.push_back(one);
        }
    } else {
        places = patternInstances(g.pattern, &error);
    }
    if (places.empty()) {
        out.problem = error;
        return out;
    }
    const double flipFrame = patternFlipFrameDeg(g, groupPivot, pathTangent);
    const double instanceAngle = (g.patternKind == PatternKind::Circular)
                                     ? g.circPattern.instanceAngle
                                 : (g.patternKind == PatternKind::Path)
                                     ? g.pathPattern.instanceAngle
                                     : g.pattern.instanceAngle;

    // A method nobody registered (a plug-in not loaded) is kept on the
    // definition, and the instances are placed rigidly meanwhile.
    const bool deforming = patternDeforms(g);
    {
        const std::string named = patternDeformationKey(g);
        if (!named.empty() && !deforming) out.notes.push_back(subst(say(kUnknownMethod), named));
    }

    // The sources are the definition either way; whether they are ALSO
    // output is what deformation changes. A radial mirror is the exception:
    // its middle cell is the source itself, unbent, so the source stays real
    // geometry even while every neighbor is deformed.
    const bool flatMasters = deforming && g.patternKind != PatternKind::RadialMirror;
    const auto markMasters = [&]() {
        for (int id : sourceIds) {
            Entity* master = findEntityById(entities, id);
            if (!master || master->patternFlatMaster == flatMasters) continue;
            const Entity was = *master;
            master->patternFlatMaster = flatMasters;
            changes.push_back(UndoCommand::modifyEntity(was, *master, "Pattern"));
        }
    };

    // A deformed pattern is regenerated wholesale rather than nudged: an
    // instance's entity TYPE changes as the geometry moves (a Line becomes
    // an Arc or a Spline), so there is no stable member to move. Each branch
    // builds its whole result before touching anything.
    if (deforming && g.patternKind == PatternKind::Path) {
        const PathDeformResult made =
            pathPatternDeformed(g.pathPattern, pathGuide, sources, groupPivot,
                                patternTouchSpacing(sources, 0.0), g.patternFlips);
        if (!made.problem.empty()) {
            out.problem = made.problem;
            return out;
        }
        std::vector<Entity> built;
        for (std::size_t i = 0; i < made.pieces.size(); ++i) {
            Entity piece = made.pieces[i];
            piece.patternSourceId = made.sourceOf[i];
            piece.patternIx = made.owner[i].first;
            piece.patternIy = made.owner[i].second;
            piece.patternSuppressed = g.isInstanceSuppressed(piece.patternIx, piece.patternIy);
            piece.patternFlatMaster = false;
            piece.groupId = g.id;
            if (g.pathPattern.instancesAreReal) piece.isConstruction = false;
            built.push_back(piece);
        }
        markMasters();
        replaceInstances(entities, g, built, nextEntityId, changes);
        // A junction is genuinely multi-valued: the instance flows along its
        // own branch, and the material that would also fan into the sibling
        // branches is not modeled. Saying so beats letting someone discover
        // it by noticing something missing.
        out.spannedJunction = made.spannedJunction;
        if (made.spannedJunction) out.notes.push_back(say(kPathJunction));
    } else if (deforming && g.patternKind == PatternKind::RadialMirror) {
        // Every neighbor is rebuilt: across an arc a line becomes an arc and
        // a rectangle four pieces, so no instance keeps its type.
        const RadialMirrorPatternDef& rd = g.radialMirrorPattern;
        const RadialMirrorBuild made = radialMirrorInstances(rd, sources, options.deformTolerance,
                                                             g.patternFlips, &groupPivot);
        if (made.refused) {
            out.problem = subst(say(kRadialRefused), numToStringFixed(rd.center.x, 3),
                                numToStringFixed(rd.center.y, 3));
            return out;
        }
        std::vector<Entity> built;
        for (const Entity& piece : made.pieces) {
            const Entity* source = findEntityById(entities, piece.patternSourceId);
            if (!source) continue;
            Entity one = piece;
            one.patternSuppressed = g.isInstanceSuppressed(one.patternIx, one.patternIy);
            one.groupId = g.id;
            one.isConstruction = source->isConstruction;
            one.color = source->color;
            built.push_back(one);
        }
        markMasters();
        replaceInstances(entities, g, built, nextEntityId, changes);
        out.approximated = made.tessellated;
        if (made.tessellated) {
            out.notes.push_back(subst(say(kRadialApproximated),
                                      numToStringFixed(options.deformTolerance, 4)));
        }
    } else if (deforming) {
        const CircularGuide guide = circPatternGuide(g.circPattern, groupPivot);
        const DeformMethod* method = findDeformMethod(g.circPattern.deformation);
        std::vector<Entity> built;
        for (const PatternInstance& place : places) {
            for (int id : sourceIds) {
                const Entity* source = findEntityById(entities, id);
                if (!source) continue;
                Entity flipped = *source;
                flipEntityAbout(flipped, groupPivot, g.instanceFlip(place.ix, place.iy),
                                flipFrame);
                DeformContext ctx;
                ctx.kind = PatternKind::Circular;
                ctx.ix = place.ix;
                ctx.iy = place.iy;
                ctx.flip = g.instanceFlip(place.ix, place.iy);
                ctx.pivot = groupPivot;
                ctx.tolerance = options.deformTolerance;
                ctx.circle = &guide;
                ctx.place = &place;
                std::vector<Entity> pieces;
                const DeformResult r = deformWithMethod(*method, ctx, flipped, pieces);
                if (r == DeformResult::Refused) {
                    out.problem = subst(say(kCircleRefused), numToStringFixed(guide.center.x, 3),
                                        numToStringFixed(guide.center.y, 3));
                    return out;
                }
                if (r == DeformResult::Tessellated) out.approximated = true;
                for (Entity& piece : pieces) {
                    piece.patternSourceId = id;
                    piece.patternIx = place.ix;
                    piece.patternIy = place.iy;
                    piece.patternSuppressed = g.isInstanceSuppressed(place.ix, place.iy);
                    piece.patternFlatMaster = false;
                    piece.groupId = g.id;
                    // The master's own presentation, but never its flat-master
                    // marking: the deformed piece IS geometry.
                    piece.isConstruction = source->isConstruction;
                    piece.color = source->color;
                    built.push_back(piece);
                }
            }
        }
        if (built.empty()) return out;
        markMasters();
        replaceInstances(entities, g, built, nextEntityId, changes);
        // Say when the result is an approximation. A straight edge on a
        // circle converts exactly, so silence here is a real guarantee
        // rather than an absence of checking.
        if (out.approximated) {
            out.notes.push_back(subst(say(kCircleApproximated),
                                      numToStringFixed(options.deformTolerance, 4)));
        }
    } else {
        markMasters();

        // Instances left over from a DEFORMED regeneration are pieces, not
        // copies: a rectangle's neighbor may be four arcs. Moving those in
        // place would pour a rectangle's points into an arc, once per piece,
        // so when any instance no longer matches its source one for one they
        // all go, and the loop further down adds clean copies.
        {
            bool stale = false;
            std::vector<std::tuple<int, int, int>> seen;   // (ix, iy, source id)
            for (const Entity& e : entities) {
                if (!isInstanceOf(e, g)) continue;
                const Entity* source = findEntityById(entities, e.patternSourceId);
                const std::tuple<int, int, int> key{e.patternIx, e.patternIy, e.patternSourceId};
                if (!source || source->type != e.type
                    || std::find(seen.begin(), seen.end(), key) != seen.end()) {
                    stale = true;
                    break;
                }
                seen.push_back(key);
            }
            if (stale) {
                std::vector<Entity> none;
                replaceInstances(entities, g, none, nextEntityId, changes);
            }
        }

        const auto placeOf = [&places](int ix, int iy) -> const PatternInstance* {
            for (const PatternInstance& p : places)
                if (p.ix == ix && p.iy == iy) return &p;
            return nullptr;
        };

        // Move the instances that still belong, and remove the ones whose
        // indices the definition no longer calls for.
        std::vector<std::tuple<int, int, int>> present;
        for (std::size_t i = entities.size(); i-- > 0;) {
            Entity& e = entities[i];
            if (!isInstanceOf(e, g)) continue;
            const PatternInstance* place = placeOf(e.patternIx, e.patternIy);
            if (!place) {
                changes.push_back(UndoCommand::deleteEntity(e, "Pattern"));
                hobbycad::removeOne(g.entityIds, e.id);
                entities.erase(entities.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            const Entity* source = findEntityById(entities, e.patternSourceId);
            if (!source) continue;      // source gone: leave the instance frozen
            const Entity before = e;
            placeRigid(e, *source, g, *place, groupPivot, flipFrame, instanceAngle);
            if (!sameEntity(before, e) || before.patternSuppressed != e.patternSuppressed)
                changes.push_back(UndoCommand::modifyEntity(before, e, "Pattern"));
            present.emplace_back(e.patternIx, e.patternIy, e.patternSourceId);
        }

        // Add the instances that appeared, one per (place, source), the
        // original excluded: it is the source itself.
        for (const PatternInstance& place : places) {
            if (place.ix == 0 && place.iy == 0) continue;
            for (int id : sourceIds) {
                const std::tuple<int, int, int> key{place.ix, place.iy, id};
                if (std::find(present.begin(), present.end(), key) != present.end()) continue;
                const Entity* source = findEntityById(entities, id);
                if (!source) continue;
                Entity copy = *source;
                copy.id = nextEntityId++;
                copy.patternSourceId = id;
                copy.patternIx = place.ix;
                copy.patternIy = place.iy;
                copy.groupId = g.id;
                placeRigid(copy, *source, g, place, groupPivot, flipFrame, instanceAngle);
                entities.push_back(copy);
                g.entityIds.push_back(copy.id);
                changes.push_back(UndoCommand::addEntity(copy, "Pattern"));
            }
        }
    }

    // The scaffolding the pattern owns is its own geometry, so an edit to
    // the cell, the grid angle, the radius, the start or the sweep must move
    // what is drawn, and a neighbor added or dropped adds or drops an edge.
    if (g.patternKind == PatternKind::Mirror)
        syncMirrorLines(entities, g, nextEntityId, changes);
    else if (g.patternKind == PatternKind::RadialMirror)
        syncRadialMirrorEdges(entities, g, nextEntityId, changes);
    syncCircularGuide(entities, g, groupPivot, circAcross, changes);

    group = g;
    out.ok = true;
    out.instances = countInstances(entities, group);
    return out;
}

int regeneratePatterns(std::vector<Entity>& entities, std::vector<Group>& groups,
                       int& nextEntityId, const PatternRegenOptions& options)
{
    int done = 0;
    for (Group& group : groups) {
        if (group.kind != GroupKind::Pattern || !group.hasPattern) continue;
        std::vector<UndoCommand> unrecorded;
        if (regeneratePatternGroup(entities, group, nextEntityId, unrecorded, options).ok) ++done;
    }
    return done;
}

PatternRegeneration createPatternGroup(std::vector<Entity>& entities, Group& group,
                                       int& nextEntityId, std::vector<UndoCommand>& changes,
                                       const PatternRegenOptions& options,
                                       PatternGuideShape guideShape)
{
    // On copies, so a refusal leaves the caller's lists and ids untouched.
    std::vector<Entity> ents = entities;
    Group g = group;
    int nextId = nextEntityId;
    std::vector<UndoCommand> steps;

    g.kind = GroupKind::Pattern;
    g.hasPattern = true;
    if (g.name.empty()) g.name = patternGroupName(g.id);
    g.patternGuideId = -1;
    for (int& id : g.mirrorPattern.lineIds) id = -1;
    for (int& id : g.radialMirrorPattern.edgeIds) id = -1;

    // The sources join the pattern group.
    std::vector<Entity> sources;
    for (int id : g.entityIds) {
        Entity* source = findEntityById(ents, id);
        if (!source) continue;
        const Entity before = *source;
        source->groupId = g.id;
        sources.push_back(*source);
        steps.push_back(UndoCommand::modifyEntity(before, *source, "Pattern"));
    }
    if (sources.empty()) {
        PatternRegeneration refused;
        return refused;
    }

    // A circular pattern's guide: real construction geometry it owns, so it
    // can be dimensioned and snapped to, and stays out of profiles. The
    // other kinds' scaffolding is settled by regeneration.
    if (g.patternKind == PatternKind::Circular) {
        const Point2D groupPivot = g.hasPivot ? g.pivot : patternSourceCenter(sources);
        const CircularGuide guide =
            circPatternGuide(g.circPattern, groupPivot,
                             patternTouchSpacing(sources, g.circPattern.startAngle));
        Entity guideEntity;
        guideEntity.id = nextId++;
        guideEntity.type =
            guideShape == PatternGuideShape::Arc ? EntityType::Arc : EntityType::Circle;
        guideEntity.points.assign(1, Point3(guide.center.x, guide.center.y, 0.0));
        guideEntity.radius = guide.radius;
        guideEntity.startAngle = guide.startAngle;
        guideEntity.sweepAngle = guide.sweep;
        guideEntity.isConstruction = true;
        guideEntity.groupId = g.id;
        ents.push_back(guideEntity);
        g.entityIds.push_back(guideEntity.id);
        g.patternGuideId = guideEntity.id;
        steps.push_back(UndoCommand::addEntity(guideEntity, "Pattern guide"));
    }

    PatternRegeneration out = regeneratePatternGroup(ents, g, nextId, steps, options);
    if (!out.ok) return out;

    steps.push_back(UndoCommand::addGroup(g, "Pattern"));
    entities.swap(ents);
    group = g;
    nextEntityId = nextId;
    changes.insert(changes.end(), steps.begin(), steps.end());
    return out;
}

PatternRegeneration restorePatternInstances(std::vector<Entity>& entities, Group& group,
                                            int& nextEntityId, std::vector<UndoCommand>& changes,
                                            const PatternRegenOptions& options)
{
    PatternRegeneration out;
    if (group.kind != GroupKind::Pattern || !group.hasPattern) {
        out.problem = say(kNotAPattern);
        return out;
    }
    if (group.patternSuppressed.empty()) {
        out.ok = true;
        out.instances = countInstances(entities, group);
        return out;
    }
    const Group before = group;
    Group g = group;
    g.patternSuppressed.clear();
    std::vector<UndoCommand> steps;
    out = regeneratePatternGroup(entities, g, nextEntityId, steps, options);
    if (!out.ok) return out;           // group and entities untouched on refusal
    steps.push_back(UndoCommand::modifyGroup(before, g, "Restore instances"));
    group = g;
    changes.insert(changes.end(), steps.begin(), steps.end());
    return out;
}

PatternExplosion explodePatternGroup(std::vector<Entity>& entities,
                                     std::vector<Constraint>& constraints,
                                     std::vector<Group>& groups, int groupId,
                                     int& nextConstraintId, std::vector<UndoCommand>& changes)
{
    PatternExplosion out;
    auto git = std::find_if(groups.begin(), groups.end(),
                            [groupId](const Group& g) { return g.id == groupId; });
    if (git == groups.end() || git->kind != GroupKind::Pattern || !git->hasPattern) {
        out.problem = say(kNotAPattern);
        return out;
    }
    if (isGroupChainLocked(groupId, groups)) {
        out.problem = say(kPatternLocked);
        return out;
    }
    const Group group = *git;
    std::vector<UndoCommand> steps;

    // Who is what. Scaffolding the pattern owns is neither a source nor an
    // instance; it becomes ordinary construction below.
    std::vector<int> dropped;
    std::vector<int> freed;
    for (const Entity& e : entities) {
        if (!group.containsEntity(e.id) || group.ownsScaffold(e.id)) continue;
        if (e.patternSourceId < 0) continue;
        if (e.patternSuppressed) dropped.push_back(e.id);
        else freed.push_back(e.id);
    }

    // The constraints, planned before anything is cut loose, since they are
    // found through the links about to be erased. One tree per source
    // entity: the cells are the instance indices where that source has an
    // entity (the source itself at (0, 0), unless it is a deformed pattern's
    // flat master, which sits off the guide and was never an instance).
    struct Cell { int ix, iy, id; };
    std::vector<std::pair<int, int>> planned;   // (from id, to id)
    for (int sourceId : patternSourceIds(group, entities)) {
        std::vector<Cell> cells;
        const Entity* source = findEntityById(entities, sourceId);
        if (!source) continue;
        if (!source->patternFlatMaster) cells.push_back({0, 0, sourceId});
        for (const Entity& e : entities) {
            if (e.patternSourceId != sourceId || e.patternSuppressed) continue;
            if (!hobbycad::contains(freed, e.id)) continue;
            const bool taken = std::any_of(cells.begin(), cells.end(), [&e](const Cell& c) {
                return c.ix == e.patternIx && c.iy == e.patternIy;
            });
            // A deformed instance may be several pieces sharing one cell;
            // the first stands for the cell.
            if (!taken) cells.push_back({e.patternIx, e.patternIy, e.id});
        }
        if (cells.size() < 2) continue;

        // Breadth first from the first cell, edge neighbors before corners,
        // so a grid is held along its rows and columns. A cell no neighbor
        // reaches (a lone corner, or across a suppressed gap) is tied to the
        // nearest cell already held.
        std::vector<bool> held(cells.size(), false);
        held[0] = true;
        std::vector<std::size_t> queue{0};
        auto attachFrom = [&](std::size_t from, int reach) {
            for (std::size_t j = 0; j < cells.size(); ++j) {
                if (held[j]) continue;
                const int dx = std::abs(cells[j].ix - cells[from].ix);
                const int dy = std::abs(cells[j].iy - cells[from].iy);
                const bool neighbor = reach == 1 ? (dx + dy == 1) : (dx <= 1 && dy <= 1);
                if (!neighbor) continue;
                held[j] = true;
                planned.push_back({cells[from].id, cells[j].id});
                queue.push_back(j);
            }
        };
        for (int reach : {1, 2}) {
            for (std::size_t q = 0; q < queue.size(); ++q) attachFrom(queue[q], reach);
        }
        for (std::size_t j = 0; j < cells.size(); ++j) {
            if (held[j]) continue;
            std::size_t best = 0;
            long bestD = -1;
            for (std::size_t k = 0; k < cells.size(); ++k) {
                if (!held[k]) continue;
                const long d = std::labs(cells[k].ix - cells[j].ix)
                               + std::labs(cells[k].iy - cells[j].iy);
                if (bestD < 0 || d < bestD) { bestD = d; best = k; }
            }
            held[j] = true;
            planned.push_back({cells[best].id, cells[j].id});
        }
    }

    // Cut every instance loose: no source, no indices, no suppression, no group.
    for (Entity& e : entities) {
        const bool instance = hobbycad::contains(freed, e.id);
        const bool member = e.groupId == group.id;
        if (!instance && !member) continue;
        const Entity was = e;
        if (instance) {
            e.patternSourceId = -1;
            e.patternIx = 0;
            e.patternIy = 0;
            e.patternSuppressed = false;
        }
        e.groupId = -1;
        if (!sameEntity(was, e)) steps.push_back(UndoCommand::modifyEntity(was, e, "Explode pattern"));
    }

    // A suppressed instance was a person saying "not this one", so it goes.
    for (auto it = entities.begin(); it != entities.end();) {
        if (!hobbycad::contains(dropped, it->id)) { ++it; continue; }
        steps.push_back(UndoCommand::deleteEntity(*it, "Explode pattern"));
        it = entities.erase(it);
    }

    // The distances that now hold what the definition used to.
    for (const std::pair<int, int>& edge : planned) {
        const Entity* a = findEntityById(entities, edge.first);
        const Entity* b = findEntityById(entities, edge.second);
        if (!a || !b || a->points.empty() || b->points.empty()) continue;
        Constraint c;
        c.id = nextConstraintId++;
        c.type = ConstraintType::Distance;
        c.entityIds = {a->id, b->id};
        c.pointIndices = {0, 0};
        const Point2D pa(a->points.front());
        const Point2D pb(b->points.front());
        c.value = geometry::length(Point2D(pb.x - pa.x, pb.y - pa.y));
        constraints.push_back(c);
        steps.push_back(UndoCommand::addConstraint(c, "Explode pattern"));
        ++out.constraints;
    }

    // And it stops being a pattern. A group holding it as a child lets go of
    // it first, or it would name a group that no longer exists.
    for (Group& parent : groups) {
        if (!parent.containsGroup(groupId)) continue;
        const Group was = parent;
        parent.childGroupIds.erase(
            std::remove(parent.childGroupIds.begin(), parent.childGroupIds.end(), groupId),
            parent.childGroupIds.end());
        steps.push_back(UndoCommand::modifyGroup(was, parent, "Explode pattern"));
    }
    steps.push_back(UndoCommand::deleteGroup(group, "Explode pattern"));
    groups.erase(std::find_if(groups.begin(), groups.end(),
                              [groupId](const Group& g) { return g.id == groupId; }));

    out.ok = true;
    out.freed = static_cast<int>(freed.size());
    out.dropped = static_cast<int>(dropped.size());
    changes.insert(changes.end(), steps.begin(), steps.end());
    return out;
}

}  // namespace sketch
}  // namespace hobbycad
