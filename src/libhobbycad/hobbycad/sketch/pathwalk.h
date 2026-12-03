// =====================================================================
//  src/libhobbycad/hobbycad/sketch/pathwalk.h — the ordered outward walk
// =====================================================================
//
//  A pattern along a path needs something nothing here provided: an
//  ORDERED walk outward from a seed, with a deterministic branch identity.
//  What already existed gets close and then stops short:
//
//    * findConnectedChain() returns an unordered SET of connected ids. Its
//      own header says it "is a plain BFS and returns the three arms of a Y
//      as readily as a polyline", so it answers "what is joined" and not
//      "in what order".
//    * analyzeSlotPath() classifies the shape (open, closed, branching)
//      and reports every vertex with its degree. It answers "what kind of
//      thing is this".
//
//  Neither produces the sequence that instance placement needs, nor the
//  stable per-branch index that suppression is keyed on. This file does,
//  and it is deliberately separate from pattern.h so it can be tested on
//  its own, with no pattern definition in sight.
//
//  Aaron's rules, which this implements rather than interprets:
//
//    * "Where you place the grouped pattern, the instances scatter in
//      directions away from the group."  The walk goes OUTWARD from the
//      seed, not from an arbitrary end of the path.
//    * "In the case of the fork, the vehicle splits and goes down both
//      paths of the road at the same time."  A fork spawns a branch; there
//      is no per-fork steering to choose or to store.
//    * "For loops, priority is given to going straight ahead vs turning
//      left/right", and for an instance landing exactly on a junction,
//      "again, straight ahead wins".  One rule covers both: the outgoing
//      edge that best continues the incoming tangent IS the continuation
//      of the current branch, and is also the tangent an instance sitting
//      on that joint uses.
//    * "Instances where the group pivot won't fit on the path are
//      instances that can't exist."  A branch ends when the next pivot
//      would fall past its tip. There is no count to stop it instead.
//    * "Cycle/loop would follow similar rules as the circle and no overlap
//      rule."  A cycle ends when the next instance would land on one
//      already placed.
//    * "A pattern path could always be a tree."  A plain chain is a tree
//      with no forks, so there is ONE traversal here and no chain-versus-
//      tree special case anywhere.
//
//  Part of libhobbycad. Qt-free, like everything at this tier.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_SKETCH_PATHWALK_H
#define HOBBYCAD_SKETCH_PATHWALK_H

#include "../core.h"
#include "../types.h"
#include "entity.h"
#include "pattern.h"

#include <string>
#include <vector>

namespace hobbycad {
namespace sketch {

// =====================================================================
//  The guide graph
// =====================================================================

/// One guide entity, as a directed polyline between two graph vertices.
///
/// Tessellated rather than evaluated exactly, which is a deliberate choice
/// and not a shortcut: deformation along a path needs a tessellation
/// anyway (a deformed line is no longer a line), so carrying one
/// representation is better than carrying two that can disagree. The
/// tolerance is therefore a parameter everywhere it matters.
struct PathGuideEdge {
    int entityId = -1;
    std::vector<Point2D> poly;   ///< from vertex `va` to vertex `vb`
    int    va = -1;
    int    vb = -1;
    double length = 0.0;
};

/// The guide, as a graph of edges meeting at welded vertices.
struct HOBBYCAD_EXPORT PathGuide {
    std::vector<Point2D>      vertices;
    std::vector<PathGuideEdge> edges;
    /// Empty when the guide is usable; otherwise why it is not, in words
    /// meant for a person.
    std::string problem;

    bool ok() const { return problem.empty() && !edges.empty(); }

    /// Every (edge, atStart) pair meeting at `vertex`. `atStart` is true
    /// when the edge LEAVES the vertex by its own `va` end.
    std::vector<std::pair<int, bool>> leaving(int vertex) const;
};

/// Build the graph from a set of guide entities.
///
/// Connectivity is by COINCIDENT ENDPOINTS within `tolerance`, never by
/// intersection. That distinction matters: a construction line that merely
/// crosses the guide must not silently join it, or any stray line drawn
/// across a pattern would extend it.
///
/// Entities with no endpoints (a full circle) cannot take part yet and
/// are reported rather than ignored. Splitting a closed curve at the point
/// a branch touches it is what turns a circular pattern into a path
/// pattern, and it is the next thing this file should learn; refusing
/// loudly beats half doing it.
HOBBYCAD_EXPORT PathGuide buildPathGuide(const std::vector<Entity>& all,
                                         const std::vector<int>& guideIds,
                                         double tolerance = 1e-6,
                                         double tessellation = 0.05);

// =====================================================================
//  The walk
// =====================================================================

/// One place an instance sits, and which branch it belongs to.
struct PathSeat {
    /// The branch, which becomes `patternIx`. Branch 0 holds the seed.
    int branch = 0;
    /// The position along that branch, which becomes `patternIy`. The seed
    /// itself is (0, 0).
    int index = 0;
    Point2D position;
    /// The guide's tangent here, in degrees. At a plain corner this is the
    /// OUTGOING tangent, not the incoming one and not an average of the
    /// two, which is the obvious wrong guess.
    double tangentDeg = 0.0;
    /// The guide entity it sits on, so deleting that entity can take this
    /// instance with it.
    int onEntityId = -1;
    /// Arc length from the seed, following the branch. Signed: negative on
    /// the branch that runs the other way out of the seed.
    double alongFromSeed = 0.0;
};

struct PathWalkParams {
    /// Where the group sits on the path. The walk starts here, so this is
    /// not incidental: it decides which forks lie downstream, and so the
    /// whole result.
    Point2D seed;

    /// Arc length between pivots. May be zero or negative only in the
    /// rigid case, where overlap is a person's choice; a caller that has
    /// deformation on must refuse a spacing below the touch distance
    /// before calling, because folded material has no defined answer.
    double spacing = 20.0;

    /// Which way the walk leaves the SEED. After that the tree's shape
    /// decides everything, because a fork always splits.
    PatternDirection direction = PatternDirection::Symmetric;

    /// The instance's own extent along the tangent, used only for the
    /// no-overlap rule that terminates a cycle. Zero disables that rule,
    /// which is correct for a point-like source.
    double instanceExtentAlong = 0.0;

    double tolerance = 1e-6;

    /// A GUARD, not a rule. Termination is geometric (a branch ends at
    /// its tip, a cycle ends on overlap) so this should never be reached.
    /// It exists because a bug in either rule is an infinite loop rather
    /// than a wrong picture, and a frozen sketch is the one outcome worth
    /// spending a constant to prevent.
    int maxSeats = 4096;
};

/// Lay instances along the guide, outward from the seed.
///
/// The seed itself is always the first seat, at branch 0 index 0, so a
/// pattern always contains its own source position. `problem` is filled
/// and the result is empty when the guide cannot carry a walk at all.
///
/// Note what is NOT here: a count. The path's extent decides how many
/// instances there are, so a short branch simply gets fewer, and adding
/// path adds instances with no parameter to change.
/// One branch's geometry, as the walk laid it out.
///
/// The walk already follows straight-ahead priority through every junction,
/// so a branch is a single continuous polyline even where it crosses one.
/// That is what makes deformation ALONG a path possible without solving the
/// junction: a deformed instance is flowed along its own branch, and the
/// branch is one curve.
struct PathBranch {
    int branch = 0;
    std::vector<Point2D> poly;
    /// Arc length from the SEED of this polyline's own zero point. Negative
    /// on the branch that holds the seed, because the edge starts behind it.
    double originAlong = 0.0;
};

HOBBYCAD_EXPORT std::vector<PathSeat> walkPathGuide(const PathGuide& guide,
                                                    const PathWalkParams& params,
                                                    std::string* problem = nullptr,
                                                    std::vector<PathBranch>* branchesOut = nullptr);

/// Every instance a path definition calls for, the original included and
/// first, as the same `PatternInstance` the other kinds produce.
///
/// This is the seam that keeps the canvas and the command line on ONE code
/// path: both ask for instances and place them, and neither works out a
/// walk of its own. `instanceExtentAlong` is the source's extent along the
/// tangent, which is what terminates a cycle.
HOBBYCAD_EXPORT std::vector<PatternInstance> pathPatternInstances(
    const PathPatternDef& def, const PathGuide& guide, const Point2D& groupPivot,
    double instanceExtentAlong, std::string* error = nullptr);

// =====================================================================
//  When the guide changes under it
// =====================================================================

/// What becomes of a path pattern when guide geometry is removed.
enum class PathPatternSurvival {
    /// None of the removed entities was part of this guide.
    Unaffected,
    /// The guide lost a piece. The instances that sat on it go; the rest of
    /// the pattern lives on (Aaron: "Path or part of the path goes away,
    /// those instances of the pattern go away too").
    Shrunk,
    /// The pattern has no origin left to re-derive from, so the DEFINITION
    /// goes. Never the person's geometry: the guide is referenced, not
    /// owned, so the source group stays exactly where it was and can seed a
    /// new pattern at once (Aaron: "Deleting the path doesn't delete the
    /// group").
    Dead,
};

/// Update `def` for the loss of `removedIds`, and say what that means.
///
/// The removed ids are taken out of the guide list, and the pattern is
/// declared Dead when nothing is left to walk, or when the SEED's own
/// segment is gone: the seed is the anchor the whole walk starts from, so
/// losing it leaves the pattern with no origin (Aaron: "Deleting the part of
/// the path that the group resides on deletes the pattern"). A caller that
/// gets Dead must remove the definition and its instances in ONE undoable
/// command, so a single undo puts all of it back rather than leaving a half
/// dismantled pattern.
HOBBYCAD_EXPORT PathPatternSurvival pathPatternAfterGuideLoss(
    PathPatternDef& def, const std::vector<int>& removedIds,
    const std::vector<Entity>& remaining);

// =====================================================================
//  Deformation along a path
// =====================================================================
//
//  The same idea as deformation around a circle, with the one thing a
//  circle did not have: a curve whose arc length has no closed form. Every
//  point of the source is placed through a frame taken at that point's OWN
//  position along the branch, so the copy bends with the path.
//
//  Three things are genuinely harder here than on a circle, and only two of
//  them are solved:
//
//   1. **Arc length has to be inverted numerically.** On a circle it was
//      exactly r*theta. Here the branch is a polyline, so the inversion is a
//      walk along it: cheap, but it is why the guide is tessellated rather
//      than evaluated exactly.
//   2. **Nothing converts exactly.** On a circle a straight edge at constant
//      radius became a true Arc and a radial one stayed a Line. Along a
//      general path a straight edge becomes a general curve, so EVERYTHING
//      is approximated as a spline. There is no exact case to special-case.
//   3. **A junction is multi-valued, and that part is NOT solved.** Aaron:
//      "Deformation at/near a junction has multiple deformations going on at
//      once", and the model is tissue rather than duplication: a leaf's
//      cells are one continuous sheet that fans through the fork, the stem
//      region shared rather than copied. What this does instead is flow each
//      instance along its OWN branch, which the walk has already made a
//      single continuous curve through every junction by straight-ahead
//      priority. So the answer is right along the continuation and simply
//      absent in the sibling branches, and the caller is told when an
//      instance's extent reaches a junction rather than left to guess.
//
//  Point 3 is a warning rather than a refusal, per the house rule: warn for
//  intent, refuse only for undefined. Flowing along the continuation is a
//  defined answer that is merely incomplete; folding material through a
//  curve's center of curvature is not defined at all, and that IS refused.

/// Deform one source entity along a branch of the guide.
///
/// `seatAlong` is where the instance sits, as arc length from the seed along
/// `branch`. Appends to `out`, and leaves it untouched on `Refused`.
///
/// Returns `Refused` when a point would fall on the wrong side of a curve's
/// center of curvature: the inner offset inverts there, folding the
/// geometry through itself, which has no more of an answer than a
/// deformation center inside the source had on a circle.
///
/// Sets `*spansJunction` when the instance's extent reaches past a vertex
/// where three or more edges meet, so a caller can say that the fan into the
/// sibling branches is not modeled.
/// Flow one point along a branch: the point map behind the "flow" method.
/// False when it falls off the branch's ends.
HOBBYCAD_EXPORT bool flowPointAlongPath(const Point2D& p, const Point2D& sourcePivot,
                                        const PathBranch& branch, double seatAlong,
                                        double seatTurnDeg, Point2D& out);

HOBBYCAD_EXPORT DeformResult deformEntityOnPath(const Entity& source,
                                                const Point2D& sourcePivot,
                                                const PathBranch& branch,
                                                double seatAlong, double seatTurnDeg,
                                                double tolerance,
                                                std::vector<Entity>& out,
                                                bool* spansJunction = nullptr);

/// Everything a DEFORMED path pattern produces, in one call.
///
/// The seam that keeps the canvas and the command line on one code path,
/// the way `pathPatternInstances` does for the rigid case. It is a separate
/// call rather than a flag on that one because the outputs are different
/// shapes: rigid patterning yields one PLACEMENT per instance and the caller
/// copies the source, while deformation yields finished GEOMETRY, possibly
/// more of it than there were source entities.
struct PathDeformResult {
    std::vector<Entity> pieces;
    /// (branch, index) for each piece, parallel to `pieces`, so suppression
    /// and regeneration have the identity they key on.
    std::vector<std::pair<int, int>> owner;
    /// The source entity each piece came from, parallel to `pieces`.
    std::vector<int> sourceOf;
    /// True when any edge had to be approximated, which on a general path is
    /// always: said out loud rather than assumed.
    bool approximated = false;
    /// True when some instance reached past a branch end into a junction, so
    /// the caller can say the fan into the sibling branches is not modeled.
    bool spannedJunction = false;
    /// Non-empty when nothing was produced, and why.
    std::string problem;
};

/// The path's direction at the seed, in degrees: "forward" in the frame an
/// instance's flip is measured in (0 when the walk places nothing).
HOBBYCAD_EXPORT double pathSeedTangentDeg(const PathPatternDef& def, const PathGuide& guide,
                                          double instanceExtentAlong);

/// `flips` flips an instance's source in its own frame, about the group
/// pivot, before it is deformed; see PatternFlip.
HOBBYCAD_EXPORT PathDeformResult pathPatternDeformed(
    const PathPatternDef& def, const PathGuide& guide, const std::vector<Entity>& sources,
    const Point2D& groupPivot, double instanceExtentAlong,
    const std::vector<PatternInstanceFlip>& flips = {});

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_PATHWALK_H
