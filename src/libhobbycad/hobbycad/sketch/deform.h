// =====================================================================
//  src/libhobbycad/hobbycad/sketch/deform.h — deformation methods as
//  registered callbacks
// =====================================================================
//
//  A deformed pattern instance is not a congruent copy: each of its points
//  is carried through a map that depends on where the instance sits (on a
//  circle, along a path, across a radial mirror's arc). HOW that map works
//  is a METHOD, and methods are callbacks registered here by name (Aaron,
//  2026-09-21: "Can the deformation method be a callback?"), so a new
//  algorithm is added without the pattern kinds, the file format, the panel
//  or the command line changing shape.
//
//  A pattern definition stores the method's KEY, never a function, because
//  a key survives being saved and a function does not. A key nobody has
//  registered (a plug-in not loaded) is kept as it is and the instances are
//  placed rigidly meanwhile, so re-saving does not lose it.
//
//  Two levels of callback, so a method is cheap to write:
//    point map    required: one point in, one point out, given the context.
//                 The library does the rest, sampling each entity through the
//                 map to the tolerance and returning the pieces.
//    exact        optional: an entity converter for a method with exact
//                 images (inversion takes a line to a true arc). Tried first;
//                 when it declines, the point map is used.
//
//  The context carries each kind's frame IN FULL, the whole path guide and
//  every branch included, not only the instance's own branch. A method that
//  looks past one branch (the leaf or "tissue" model, where an instance
//  spanning a fork fans into the sibling branches) needs the tree, and
//  having it here from the start means adding that method changes nothing
//  else.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_SKETCH_DEFORM_H
#define HOBBYCAD_SKETCH_DEFORM_H

#include "../core.h"
#include "../types.h"
#include "entity.h"
#include "pathwalk.h"
#include "pattern.h"

#include <functional>
#include <string>
#include <vector>

namespace hobbycad {
namespace sketch {

/// Everything a method may need about the one instance being deformed.
/// Only the frame of the instance's own kind is filled; the rest stay null.
struct DeformContext {
    PatternKind kind = PatternKind::Rectangular;
    int ix = 0;                         ///< the instance's indices
    int iy = 0;
    unsigned flip = PatternFlipNone;    ///< already applied to the source given
    Point2D pivot;                      ///< the group pivot
    double tolerance = 0.01;            ///< how far a sampled result may stray, in mm

    // Circle or arc.
    const CircularGuide* circle = nullptr;
    const PatternInstance* place = nullptr;   ///< the instance's seat on it

    // Path: the WHOLE guide and all of its branches, then the instance's own.
    const PathGuide* pathGuide = nullptr;
    const std::vector<PathBranch>* branches = nullptr;
    const PathBranch* branch = nullptr;
    double along = 0.0;                 ///< the seat, as arc length from the seed
    double turnDeg = 0.0;               ///< how far the source turns into the seat's frame
    /// Set by a method when the instance reached past its branch into a
    /// junction, so the front end can say the fan is not modeled.
    bool* spansJunction = nullptr;

    // Radial mirror.
    const RadialMirrorPatternDef* radial = nullptr;
    unsigned neighbor = MirrorNone;     ///< which of the eight cells
};

/// Map one point. False when the point has no image (it would fold through
/// a center, or reach one an inversion sends to infinity).
using DeformPointMap =
    std::function<bool(const DeformContext& ctx, const Point2D& in, Point2D& out)>;

/// Convert a whole entity exactly. Return false to DECLINE, and the point map
/// is used instead; return true having set `result` (Exact, Tessellated or
/// Refused) and appended the pieces to `out`.
using DeformEntityConverter = std::function<bool(const DeformContext& ctx, const Entity& source,
                                                 std::vector<Entity>& out, DeformResult& result)>;

/// One registered method.
struct HOBBYCAD_EXPORT DeformMethod {
    std::string key;                    ///< stable, stored in files ("bend", "myco.wave")
    std::string label;                  ///< shown in the panel; the built-ins are translated
    std::vector<PatternKind> kinds;     ///< the pattern kinds it works on
    DeformPointMap pointMap;            ///< required
    DeformEntityConverter exact;        ///< optional

    bool supports(PatternKind kind) const;
};

/// Register a method. False, changing nothing, when its key is empty or
/// taken, or it has no point map or no kind.
HOBBYCAD_EXPORT bool registerDeformMethod(const DeformMethod& method);

/// The method registered under `key`, or null. The built-ins ("bend" for a
/// circle or arc, "flow" for a path, "invert" for a radial mirror) are
/// always there.
HOBBYCAD_EXPORT const DeformMethod* findDeformMethod(const std::string& key);

/// Every method that works on `kind`, built-ins first, in registration order.
HOBBYCAD_EXPORT std::vector<const DeformMethod*> deformMethodsFor(PatternKind kind);

/// The built-in method of a kind: what "deform" means with nothing more
/// said, and what an older file's "allow deformation" becomes. Empty for a
/// kind with none.
HOBBYCAD_EXPORT std::string builtInDeformMethod(PatternKind kind);

/// True when `key` names a registered method, so a definition holding it
/// actually deforms. An unknown key is kept on the definition but placed
/// rigidly until a method of that name is registered.
HOBBYCAD_EXPORT bool deformsWith(const std::string& key);

/// Deform one source entity with `method`: its exact converter when it has
/// one that accepts the entity, otherwise the point map, sampling the entity
/// to `ctx.tolerance`. The pieces are appended to `out`, each carrying the
/// source's id and construction flag; on refusal nothing is appended.
HOBBYCAD_EXPORT DeformResult deformWithMethod(const DeformMethod& method,
                                              const DeformContext& ctx, const Entity& source,
                                              std::vector<Entity>& out);

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_DEFORM_H
