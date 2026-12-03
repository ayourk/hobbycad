// =====================================================================
//  src/libhobbycad/hobbycad/sketch/group.h — Entity grouping
// =====================================================================
//
//  Hierarchical entity grouping for sketch organization.
//  Groups can contain entities and other groups (nested).
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_SKETCH_GROUP_H
#define HOBBYCAD_SKETCH_GROUP_H

#include "../core.h"
#include "../types.h"
#include "pattern.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace hobbycad {
namespace sketch {

// =====================================================================
//  Group Data Structure
// =====================================================================

/// A group of entities (can contain nested groups)
/// What a group is FOR. A User group is whatever the person gathered; the
/// other kinds are rigs the program builds and looks up again (the arc
/// sweep-angle dimension: two construction lines and an Angle constraint;
/// a slot with its construction centerline; a pattern with its instances
/// and, for the circular kinds, its guide), and they must keep that
/// identity through a rename.
enum class GroupKind { User, SweepAngle, Slot, Pattern };

struct HOBBYCAD_EXPORT Group {
    int id = 0;                        ///< Unique group ID
    std::string name;                  ///< Display name
    GroupKind kind = GroupKind::User;  ///< What the group is for (see GroupKind)
    std::vector<int> entityIds;        ///< Direct entity members
    std::vector<int> constraintIds;    ///< Direct constraint members
    std::vector<int> childGroupIds;    ///< Nested group IDs
    int parentGroupId = -1;            ///< Parent group ID (-1 if top-level)
    bool locked = false;               ///< Prevent modification of members
    bool hasPivot = false;             ///< A transform pivot has been set; unset means the geometric center
    Point2D pivot;                     ///< Transform pivot (rotate/scale/mirror about it) when hasPivot
    bool expanded = true;              ///< UI expansion state (for tree views)

    /// A pattern's own values, when kind is Pattern. The parameters live
    /// alongside the group id (Aaron, 2026-09-17) because the group is what
    /// a person selects to edit them.
    ///
    /// Note the TWO pivots, which must not be collapsed into one: the
    /// group's `pivot` above is what an instance spins about in place,
    /// while `pattern.pivot` (relative to it) is the origin the array
    /// is laid out from. Different centers, different jobs.
    bool hasPattern = false;
    PatternKind patternKind = PatternKind::Rectangular;
    RectPatternDef pattern;       ///< when patternKind is Rectangular
    CircPatternDef circPattern;   ///< when patternKind is Circular

    /// The construction circle or arc a circular pattern OWNS and draws
    /// through, -1 when there is none. Owned, not referenced: it is created
    /// with the pattern and goes with it, unlike a path guide, which is
    /// geometry the person drew.
    int patternGuideId = -1;

    /// The path definition, when `patternKind` is Path. The guide it names
    /// is REFERENCED rather than owned, which is the difference that decides
    /// two behaviors at once: deleting this pattern leaves the path alone,
    /// and deleting the path removes the pattern rather than the person's
    /// own geometry.
    PathPatternDef pathPattern;

    /// The mirror definition, when `patternKind` is Mirror. Like the
    /// circular guide and unlike the path, its axis lines (one per cell
    /// edge in use, up to four) are OWNED: the pattern drew them, so they
    /// are members, the cell they bound scales with the pattern, and they go
    /// when the pattern goes.
    MirrorPatternDef mirrorPattern;

    /// The radial mirror definition, when `patternKind` is RadialMirror. Its
    /// two arcs and two rays are owned for the same reasons a mirror's axis
    /// lines are.
    RadialMirrorPatternDef radialMirrorPattern;

    /// Instances the person has suppressed, by INDEX rather than by entity
    /// id: an id is remade on every regeneration, an index is not. One list
    /// for every pattern kind, because the index scheme is shared: (column,
    /// row) for a grid, (position, 0) around a guide, (branch, position) on a
    /// tree.
    ///
    /// Entries outside the current counts are KEPT rather than pruned, so
    /// shrinking a pattern and growing it again is lossless.
    std::vector<std::pair<int, int>> patternSuppressed;

    /// Instances flipped in their own frame, by index, kept like suppression
    /// (entries outside the current counts are kept, not pruned).
    std::vector<PatternInstanceFlip> patternFlips;

    /// The flip of the instance at these indices.
    unsigned instanceFlip(int ix, int iy) const { return patternFlipAt(patternFlips, ix, iy); }

    /// Set it; PatternFlipNone removes the entry.
    void setInstanceFlip(int ix, int iy, unsigned flip) {
        for (std::size_t i = 0; i < patternFlips.size(); ++i) {
            if (patternFlips[i].ix != ix || patternFlips[i].iy != iy) continue;
            if (flip == PatternFlipNone)
                patternFlips.erase(patternFlips.begin() + static_cast<std::ptrdiff_t>(i));
            else
                patternFlips[i].flip = flip;
            return;
        }
        if (flip != PatternFlipNone) patternFlips.push_back({ix, iy, flip});
    }

    /// True when the instance at these indices is suppressed.
    bool isInstanceSuppressed(int ix, int iy) const {
        for (const std::pair<int, int>& s : patternSuppressed)
            if (s.first == ix && s.second == iy) return true;
        return false;
    }

    /// True when `entityId` is scaffolding this pattern OWNS: the guide
    /// circle of a circular pattern, one of a mirror's axis lines, or one of
    /// a radial mirror's arcs and rays. Such a
    /// member is neither geometry being patterned nor an instance, and every
    /// operation that walks a pattern's members has to skip it.
    ///
    /// One test, here, because there used to be three copies of it in the
    /// canvas (regeneration, scaling and explode) and only the first knew
    /// that a mirror owns up to four lines rather than one guide. The other
    /// two treated the axis lines as geometry to scale and to chain with
    /// constraints. A path's guide is not a member at all (it is referenced,
    /// not owned), so it never reaches this test.
    bool ownsScaffold(int entityId) const {
        if (entityId < 0) return false;
        if (entityId == patternGuideId) return true;
        if (patternKind == PatternKind::Mirror) return mirrorPattern.ownsLine(entityId);
        if (patternKind == PatternKind::RadialMirror)
            return radialMirrorPattern.ownsEdge(entityId);
        return false;
    }

    /// Check if this group directly contains an entity
    bool containsEntity(int entityId) const {
        return hobbycad::contains(entityIds, entityId);
    }

    /// Check if this group directly contains a constraint
    bool containsConstraint(int constraintId) const {
        return hobbycad::contains(constraintIds, constraintId);
    }

    /// Check if this group directly contains a child group
    bool containsGroup(int groupId) const {
        return hobbycad::contains(childGroupIds, groupId);
    }

    /// Check if this group is empty (no entities, constraints, or child groups)
    bool isEmpty() const {
        return entityIds.empty() && constraintIds.empty() && childGroupIds.empty();
    }
};

// =====================================================================
//  Group Utility Functions
// =====================================================================

/// True if `groupId`, or any of its ancestors, is locked, i.e. its members
/// must not be modified. Walks the parent chain in `groups`. A negative or
/// unknown groupId (an entity in no group) is not locked.
HOBBYCAD_EXPORT bool isGroupChainLocked(int groupId, const std::vector<Group>& groups);

/// Highest group id in the container plus one (1 when empty).
HOBBYCAD_EXPORT int nextFreeGroupId(const std::vector<Group>& groups);

/// Group lookups. By id, by exact name, or by a reference as typed at a
/// prompt: "id=<n>" (prefix case-insensitive) or the name.
HOBBYCAD_EXPORT const Group* findGroupById(const std::vector<Group>& groups, int id);
HOBBYCAD_EXPORT Group* findGroupById(std::vector<Group>& groups, int id);
HOBBYCAD_EXPORT const Group* findGroupByName(const std::vector<Group>& groups, const std::string& name);
HOBBYCAD_EXPORT const Group* findGroupByRef(const std::vector<Group>& groups, const std::string& ref);

// ---- Group kinds ----------------------------------------------------

/// The name prefix that marked sweep-angle rigs before `kind` existed. A
/// group read from an older file or script that has this prefix and no
/// kind is taken as a SweepAngle (inferLegacyGroupKind); new records carry
/// the kind explicitly, so a rename no longer breaks the rig.
constexpr const char* kSweepAngleGroupPrefix = "Sweep Angle";

/// Stored token for a kind ("sweep_angle"); "" for User, which is never
/// written. parseGroupKindToken also accepts the script's short "sweep".
HOBBYCAD_EXPORT const char* groupKindToken(GroupKind kind);
HOBBYCAD_EXPORT bool parseGroupKindToken(const std::string& token, GroupKind& out);
HOBBYCAD_EXPORT GroupKind inferLegacyGroupKind(const std::string& name);

HOBBYCAD_EXPORT bool isSweepAngleGroup(const Group& g);
/// The sweep-angle rig that holds `arcId`, or null.
HOBBYCAD_EXPORT const Group* sweepAngleGroupForArc(const std::vector<Group>& groups, int arcId);
/// Display name for the n-th sweep-angle rig ("Sweep Angle 3").
HOBBYCAD_EXPORT std::string sweepAngleGroupName(int ordinal);

/// Display name for the n-th pattern ("Pattern 3"), the same shape as the
/// slot and sweep-angle rigs so the CLI and script exporter recognize it.
HOBBYCAD_EXPORT std::string patternGroupName(int ordinal);

/// The group that ties a slot to its centerline path(s): kind Slot, named
/// slotGroupName(slotId) ("Slot 7", by the SLOT's id, so the script
/// exporter and the CLI recognize it), members the path ids then the slot.
/// A group id of 0 lets addGroup() assign one.
HOBBYCAD_EXPORT std::string slotGroupName(int slotId);
HOBBYCAD_EXPORT Group makeSlotGroup(int groupId, int slotId, const std::vector<int>& pathIds);

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_GROUP_H
