// =====================================================================
//  src/libhobbycad/hobbycad/sketch/pattern_regen.h — making and
//  regenerating a pattern group's instances
// =====================================================================
//
//  One backend for every front end (Aaron, 2026-09-21: "go ahead, move
//  regeneration into the library"). A pattern group's instances are
//  worked out from its definition and its sources here, for every kind:
//  rigid copies moved in place, deformed pieces rebuilt, the scaffolding
//  the pattern owns (a guide circle, mirror axis lines, a radial mirror's
//  arcs and rays) kept in step, adopted references followed, flips and
//  suppression applied. The canvas, the command line and any later front
//  end call the same functions, so a pattern one of them can edit the
//  others can edit too.
//
//  Everything that changes is reported as undo sub-commands, in the order
//  it was applied, so a front end records it and applies it to its own
//  lists (applyUndoCommand with EditDirection::Redo) without re-deriving
//  anything. The group is edited in place; its own before and after
//  records are the caller's to take, since a front end usually changed
//  the definition first and wants one record covering both.
//
//  A refusal changes nothing, neither the entities nor the group.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_SKETCH_PATTERN_REGEN_H
#define HOBBYCAD_SKETCH_PATTERN_REGEN_H

#include "../core.h"
#include "entity.h"
#include "group.h"
#include "undo.h"

#include <string>
#include <vector>

namespace hobbycad {
namespace sketch {

/// How a regeneration is carried out.
struct PatternRegenOptions {
    double deformTolerance = 0.01;   ///< how far a sampled deformed piece may stray, in mm
};

/// What a regeneration did, or why it did nothing.
struct PatternRegeneration {
    bool ok = false;                  ///< false: nothing changed, `problem` says why
    std::string problem;              ///< translated, for the person
    std::vector<std::string> notes;   ///< translated advisories: it worked, but read this
    int instances = 0;                ///< instance entities in the group afterwards
    bool approximated = false;        ///< some deformed piece was sampled to the tolerance
    bool spannedJunction = false;     ///< a path instance reached past its branch
};

/// The sources of a pattern group, in membership order: the members that
/// are neither instances nor scaffolding the pattern owns.
HOBBYCAD_EXPORT std::vector<int> patternSourceIds(const Group& group,
                                                  const std::vector<Entity>& entities);

/// Bring a pattern group's instances and owned scaffolding in line with its
/// definition and its sources' current geometry. New entities take ids from
/// `nextEntityId`, which is advanced. Instances that already match are left
/// alone and record nothing, so running this after every solve is cheap and
/// quiet. `changes` receives the entity edits made; the group's own edits
/// (members, owned ids, a followed reference) are made in place.
HOBBYCAD_EXPORT PatternRegeneration regeneratePatternGroup(std::vector<Entity>& entities,
                                                           Group& group, int& nextEntityId,
                                                           std::vector<UndoCommand>& changes,
                                                           const PatternRegenOptions& options = {});

/// Regenerate every pattern group in `groups`, unrecorded: the pass that
/// follows a solve or an edit, the way offsets and slots follow theirs.
/// Returns how many groups regenerated; a group that refuses is left as it
/// was.
HOBBYCAD_EXPORT int regeneratePatterns(std::vector<Entity>& entities, std::vector<Group>& groups,
                                       int& nextEntityId, const PatternRegenOptions& options = {});

/// What a circular pattern's owned guide is drawn as.
enum class PatternGuideShape {
    Circle,
    Arc,
};

/// Make a pattern group. `group` arrives with its id, pattern kind and
/// definition set and its members being exactly the sources; the kind, the
/// flag and (if empty) the name are filled in here. The sources join the
/// group, a circular pattern gets its construction guide, and regeneration
/// adds the instances and any other owned scaffolding. On success `changes`
/// ends with the group's own addition, so applying them in order to a front
/// end's lists makes the whole pattern, and they are one undo step.
HOBBYCAD_EXPORT PatternRegeneration createPatternGroup(
    std::vector<Entity>& entities, Group& group, int& nextEntityId,
    std::vector<UndoCommand>& changes, const PatternRegenOptions& options = {},
    PatternGuideShape guideShape = PatternGuideShape::Circle);

/// Bring back every suppressed instance of a pattern group: the suppression
/// list is cleared and the group regenerated. `changes` receives the entity
/// edits and, last, the group's own modification, so the whole thing is one
/// undo step. Nothing changes, and `ok` is true, when nothing was suppressed.
HOBBYCAD_EXPORT PatternRegeneration restorePatternInstances(std::vector<Entity>& entities,
                                                            Group& group, int& nextEntityId,
                                                            std::vector<UndoCommand>& changes,
                                                            const PatternRegenOptions& options = {});

/// What exploding a pattern did, or why it did nothing.
struct PatternExplosion {
    bool ok = false;         ///< false: nothing changed, `problem` says why
    std::string problem;     ///< translated, for the person
    int freed = 0;           ///< instances that are now ordinary geometry
    int dropped = 0;         ///< suppressed instances, deleted rather than freed
    int constraints = 0;     ///< distances added to hold the spacing
};

/// Turn a pattern into ordinary geometry, one way (one undo step): every
/// instance loses its link to its source, suppressed instances are deleted
/// (a person said "not this one"), owned scaffolding such as the guide
/// circle stays as ordinary construction, and the group goes.
///
/// What held the layout is replaced by the LEAST that keeps it: for each
/// source entity separately, a Distance from point 0 of one instance to
/// point 0 of a neighboring one, along a tree over the instance indices
/// rooted at the source. A tree so nothing is over-constrained; per source
/// entity so a multi-entity source never ties unrelated entities together;
/// neighbors by index, so a grid is held along its rows and one column
/// instead of the end of one row being tied to the start of the next.
/// Distances leave rotation free: under-constraining is friendlier than
/// over-constraining, and the solver reports what is still free.
///
/// Refused when the group or a group above it is locked.
HOBBYCAD_EXPORT PatternExplosion explodePatternGroup(std::vector<Entity>& entities,
                                                     std::vector<Constraint>& constraints,
                                                     std::vector<Group>& groups, int groupId,
                                                     int& nextConstraintId,
                                                     std::vector<UndoCommand>& changes);

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_PATTERN_REGEN_H
