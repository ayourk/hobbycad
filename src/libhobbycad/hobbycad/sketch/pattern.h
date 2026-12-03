// =====================================================================
//  src/libhobbycad/hobbycad/sketch/pattern.h — a sketch pattern as
//  driven geometry
// =====================================================================
//
//  Capability tier of the front-end support layer. What a pattern IS: the
//  values that define it, where each instance lands, and how one instance
//  is re-derived from the source. A front end binds a form to the values
//  and asks the sketch to regenerate; it works out no geometry itself.
//
//  A pattern instance is the same animal as a projected entity (Aaron,
//  2026-09-17: "patterns being a same sketch projection on the same
//  plane"): a child driven by its source, re-derived at solve, adding no
//  degrees of freedom, refusing direct edits. The only difference is the
//  transform in the middle (a translation here rather than a change of
//  plane) so an instance carries NO constraints of its own: its shape
//  follows the source's solved shape every solve.
//
//  Two pivots, never collapsed into one:
//    pattern pivot   governs PLACEMENT (where an instance goes)
//    group pivot     governs ORIENTATION (what it spins about in place)
//  They are different centers, so `instanceAngle` has a well-defined
//  thing to turn about.
//
//  This header knows nothing of Group, so group.h can include it.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_SKETCH_PATTERN_H
#define HOBBYCAD_SKETCH_PATTERN_H

#include "../core.h"
#include "../types.h"
#include "entity.h"

#include <string>
#include <vector>

namespace hobbycad {
namespace sketch {

// =====================================================================
//  Shared vocabulary
// =====================================================================

/// Which way an axis runs from the pattern pivot.
///
/// Symmetric counts PER SIDE, so an axis with count n yields 2n+1
/// instances: n each way plus the original. Positive and Negative count
/// TOTAL, the original included.
enum class PatternDirection {
    Positive,    ///< indices 0 .. count-1
    Negative,    ///< indices -(count-1) .. 0
    Symmetric    ///< indices -count .. +count, so 2*count+1 in all
};

/// What the distance value on an axis measures.
enum class PatternDistance {
    Spacing,        ///< the gap between adjacent instances
    Extent,         ///< the whole span, divided among them
    SpanWithMargin  ///< an overall distance to fill, less a margin at each end
};

/// How an instance is turned on a guide curve. Named for a guide, not for
/// a circle, so a path pattern reuses it unchanged: on a circle `Normal`
/// is the radial direction, on a path it is the perpendicular. A
/// rectangular pattern has no guide and is always `Parallel` in these
/// terms, which is why it needs no such field.
enum class PatternInstanceOrientation {
    Tangent,     ///< aligned to the guide's tangent where the instance sits
    Normal,      ///< perpendicular to the guide (radial, on a circle)
    Parallel     ///< the ferris wheel: every instance keeps the source's angle
};

// =====================================================================
//  Rectangular
// =====================================================================

/// A rectangular pattern. Direction 1 runs at `angle` from the pattern
/// pivot; direction 2 is perpendicular to it.
struct HOBBYCAD_EXPORT RectPatternDef {
    int    countX = 3;                 ///< PER SIDE when directionX is Symmetric
    int    countY = 1;                 ///< PER SIDE when directionY is Symmetric
    double distanceX = 20.0;
    double distanceY = 20.0;
    PatternDistance  distanceTypeX = PatternDistance::Spacing;
    PatternDistance  distanceTypeY = PatternDistance::Spacing;
    PatternDirection directionX = PatternDirection::Positive;
    PatternDirection directionY = PatternDirection::Positive;
    double angle = 0.0;                ///< direction 1, degrees counter-clockwise

    /// The PATTERN pivot, relative to the GROUP pivot. Unset means "the
    /// group pivot itself". This is the origin the array is laid out from,
    /// and `angle` is measured here, which is what lets a pattern run at
    /// 45 degrees to the group without the group being rotated.
    bool    hasPivot = false;
    Point2D pivot;

    /// An in-place turn applied to every instance, about the GROUP pivot
    /// carried to that instance's position. Placement is unaffected.
    double instanceAngle = 0.0;        ///< degrees counter-clockwise

    /// The two spacings are INDEPENDENT by default (Aaron, 2026-09-18), and
    /// this locks them to each other at the ratio they had when it was
    /// switched on: "locking them to same aspect ratio". Changing either
    /// one then moves the other, so a grid keeps its proportions while it is
    /// resized.
    ///
    /// The ratio is captured at the moment of locking rather than forced to
    /// 1, so turning the lock on never moves anything: a 25 x 15 grid stays
    /// 25 x 15 and only its FUTURE edits are tied together.
    bool   linkSpacing = false;
    double spacingRatio = 1.0;         ///< distanceY / distanceX while linked

    /// The margin left at each end when the axis measures a SpanWithMargin
    /// (Aaron, 2026-09-18: "the spacing auto calculated if you want the
    /// pattern plus margin to span a distance"). Per axis, so the two stay
    /// independent. Ignored by the other two distance types.
    double marginX = 0.0;
    double marginY = 0.0;

    /// Spacing follows the source's SIZE (Aaron, 2026-09-22: "resizing the
    /// template keeps spacing"). Resize the master and each spacing moves
    /// with its extent, so the clear space between instances stays what it
    /// was instead of the neighbors closing in until they overlap. On by
    /// default; off pins the spacing to the number typed.
    bool   keepSpacingOnResize = true;

    /// The source's extent each spacing was last measured against, so the
    /// change can be carried; negative means "not measured yet", which is
    /// what an old file and a hand-built definition start as. Bookkeeping,
    /// not a setting: nothing shows it and it is not compared.
    double sizedExtentX = -1.0;
    double sizedExtentY = -1.0;
};

/// Where one instance sits, and how it is turned. (0, 0) is the original.
struct HOBBYCAD_EXPORT PatternInstance {
    int     ix = 0;       ///< index along direction 1
    int     iy = 0;       ///< index along direction 2 (0 for one-dimensional kinds)
    Point2D offset;       ///< translation from the source's own position
    /// How far this instance is turned, in degrees, about its OWN placed
    /// pivot. A rectangular pattern leaves it at zero; a circular one on a
    /// Tangent or Normal orientation sets it, because following a guide
    /// means turning with it. Added to the definition's `instanceAngle`.
    double  turn = 0.0;
};

// ---- Per-instance flip ------------------------------------------------

/// How one instance is flipped, in its own frame (Aaron, 2026-09-21: "Each
/// instance properties: Allow for a horizontal or vertical flip
/// (effectively mirror)"). A flip mirrors the SOURCE about the group pivot
/// before the instance is placed or deformed, so it is carried and turned
/// with the instance.
///
/// Horizontal and vertical are measured in the pattern's own frame, not the
/// sketch's (Aaron: "A car driving straight, left to right is horizontal,
/// forward and back are vertical"). Along a guide, forward is the direction
/// of travel: horizontal swaps left and right of it, vertical swaps front
/// and back. A grid's frame is its direction 1 and 2, a mirror's its cell.
/// Both is the two together, a half turn: an arc keeps the way it sweeps.
enum PatternFlip : unsigned {
    PatternFlipNone       = 0u,
    PatternFlipHorizontal = 1u,
    PatternFlipVertical   = 2u,
    PatternFlipBoth       = 3u,
};

/// One instance's flip, keyed by index like suppression, so it survives
/// regeneration and a count shrinking and growing again.
struct PatternInstanceFlip {
    int ix = 0;
    int iy = 0;
    unsigned flip = PatternFlipNone;
};

/// The flip stored for these indices, or PatternFlipNone.
HOBBYCAD_EXPORT unsigned patternFlipAt(const std::vector<PatternInstanceFlip>& flips, int ix,
                                       int iy);

/// Flip an entity in place about `pivot`, in a frame whose horizontal
/// ("right") axis runs at `frameDeg` in the sketch: horizontal reflects in
/// the frame's vertical axis, vertical in its horizontal one.
HOBBYCAD_EXPORT void flipEntityAbout(Entity& e, const Point2D& pivot, unsigned flip,
                                     double frameDeg = 0.0);

// ---- Axis arithmetic (the single place the rules live) ---------------

/// How many instances an axis yields, the original included.
/// Symmetric gives 2*count+1; the others give count. A count below 1 is
/// treated as 1 (the original alone).
HOBBYCAD_EXPORT int patternAxisCount(int count, PatternDirection direction);

/// The inclusive index range for an axis, where 0 is the original.
HOBBYCAD_EXPORT void patternAxisRange(int count, PatternDirection direction,
                                      int& lowOut, int& highOut);

/// The step between adjacent instances on an axis.
///
/// Spacing is the gap as given. Extent is the whole span divided among the
/// instances, and SpanWithMargin is the same once `margin` has been taken
/// off each end; both need at least two instances, and with fewer this
/// fails and sets `error`. Negative steps are allowed (overlap is a
/// person's choice to make, and margins wider than the span are one way of
/// asking for it) and are not clamped here.
HOBBYCAD_EXPORT bool patternAxisStep(int count, double distance, PatternDistance type,
                                     PatternDirection direction,
                                     double& stepOut, std::string& error,
                                     double margin = 0.0);

/// Every instance the definition calls for, the original (0, 0) included
/// and always first. Empty with `error` set when the definition cannot be
/// realized (an Extent axis with fewer than two instances).
HOBBYCAD_EXPORT std::vector<PatternInstance> patternInstances(const RectPatternDef& def,
                                                              std::string* error = nullptr);

/// The smallest spacing at which adjacent instances touch without
/// overlapping, measured along `angleDeg` across the source's extent.
/// Advisory for rigid instances (a person may go below it, and may go
/// negative) but a hard floor once deformation is on, where overlapping
/// instances would fold material through itself.
HOBBYCAD_EXPORT double patternTouchSpacing(const std::vector<Entity>& sourceEntities,
                                           double angleDeg);

/// The clear space a new pattern leaves between neighboring instances, in
/// millimeters.
constexpr double kDefaultPatternGap = 10.0;

/// A rectangular pattern for these sources that does not overlap itself: on
/// each axis the spacing is the source's own extent plus `gap`, so a new
/// pattern appears with that much clear space between instances however big
/// the source is. A fixed spacing cannot do that, being an overlap for
/// anything wider than itself.
HOBBYCAD_EXPORT RectPatternDef defaultRectPattern(const std::vector<Entity>& sourceEntities,
                                                  double gap = kDefaultPatternGap);

/// Carry a rectangular pattern's spacing across a resize of its source: each
/// spacing moves by the change in the source's extent along that axis, so the
/// clear space between instances is kept. True when a spacing moved. With
/// keepSpacingOnResize off it only records the new size, so switching the
/// setting on later starts from where the source is now rather than jumping.
HOBBYCAD_EXPORT bool followSourceSize(RectPatternDef& def,
                                      const std::vector<Entity>& sourceEntities);

// =====================================================================
//  Guides
// =====================================================================

/// A guide curve at one place along it: where it is, which way it runs,
/// and which way is across it.
struct HOBBYCAD_EXPORT GuideFrame {
    Point2D position;
    Point2D tangent;      ///< unit, in the direction of increasing arc length
    Point2D normal;       ///< unit, 90 degrees counter-clockwise from tangent
};

/// A circle or arc serving as a pattern's guide.
///
/// Evaluated by ARC LENGTH rather than by angle, on purpose: a path guide
/// will later offer the same two questions (how long are you, and what is
/// the frame at distance s) so the placement code written against this is
/// the placement code a path reuses. A circle is simply the case where that
/// evaluation is closed form (s = r * theta) instead of a numerical
/// inversion.
struct HOBBYCAD_EXPORT CircularGuide {
    Point2D center;
    double  radius = 50.0;
    double  startAngle = 0.0;    ///< degrees, counter-clockwise from +X
    double  sweep = 360.0;       ///< degrees; 360 or more is a full circle

    /// True when the guide has no ends, so nothing bounds a walk along it
    /// but the pattern's own count.
    bool closed() const;
    /// Arc length from end to end.
    double length() const;
    /// The frame at `arcLength` from the start. Values outside [0, length()]
    /// are evaluated anyway; it is the caller that decides what fits.
    GuideFrame at(double arcLength) const;
};

// =====================================================================
//  Circular and arc
// =====================================================================

/// Which kind of pattern a group holds. One feature seeded several ways,
/// so the kinds share a group, a re-derive and a suppression scheme, and
/// differ only in the numbers that place the instances.
enum class PatternKind {
    Rectangular,
    Circular,     ///< a circle or an arc; the guide entity says which
    Path,         ///< a tree of construction geometry the pattern FOLLOWS
    Mirror,       ///< one reflected instance; a pattern of exactly one
    RadialMirror  ///< the mirror's King's-move grid bent around a center
};

/// Where the instances sit relative to the guide circle.
///
/// The words mean here what they already mean for a polygon elsewhere in
/// the sketcher (commands.h: PolygonInscribed is "inscribed IN circle"),
/// with the instances playing the polygon's part:
enum class CircPatternFit {
    Centerline,     ///< each instance's pivot sits ON the circle
    Inscribed,      ///< instances sit INSIDE it, their outer extent tangent
    Circumscribed   ///< instances sit OUTSIDE it, their inner extent tangent
};

/// A circular or arc pattern. The guide is a real construction circle or
/// arc owned by the pattern, not a ghost; these are its numbers.
struct HOBBYCAD_EXPORT CircPatternDef {
    int    count = 6;              ///< PER SIDE when direction is Symmetric
    double totalAngle = 360.0;     ///< the sweep the instances occupy
    double startAngle = 0.0;       ///< where that sweep begins
    double radius = 50.0;          ///< the guide's radius

    /// Centerline by default, for one reason above the others: a path
    /// pattern is ALWAYS centerline, so starting here means "the pivot
    /// rides the guide" is what a pattern does everywhere. A bolt circle,
    /// the canonical case, wants it too.
    CircPatternFit fit = CircPatternFit::Centerline;

    PatternDirection direction = PatternDirection::Positive;

    /// Instances turn with the guide by default. Parallel is the ferris
    /// wheel: the guide decides only where they sit.
    PatternInstanceOrientation orientation = PatternInstanceOrientation::Tangent;

    /// An in-place turn on top of `orientation`, about the group pivot
    /// carried to the instance's position.
    double instanceAngle = 0.0;

    /// The orbit center: where the guide circle is centered, in sketch
    /// coordinates. Unset (the default) places it so the SOURCE ITSELF
    /// rides the guide at `startAngle`, which is what Centerline means and
    /// what a bolt circle is: six holes on the circle, one of them the hole
    /// that was drawn. Centering the guide on the source instead would put
    /// the source at the hub and leave its own seat on the circle empty.
    ///
    /// Set, the pattern orbits that point and stays there when the source
    /// moves. Regeneration writes the derived center back here while it is
    /// unset, so the panel always shows where the guide actually is.
    bool    hasCenter = false;
    Point2D center;

    /// How each instance is deformed to the guide: the key of a registered
    /// method (deform.h; the built-in is "bend"), or empty to move it rigidly.
    ///
    /// Only means something alongside `Tangent`: deforming TO the guide is
    /// following the guide, so with Normal or Parallel the two instructions
    /// contradict each other and this is refused rather than ignored. Note
    /// that it changes what the SOURCE is: a deformed instance is not
    /// congruent with its source, so the source stops being instance (0,0)
    /// and becomes the flat master.
    std::string deformation;

    bool deforms() const { return !deformation.empty(); }
};

// =====================================================================
//  Along a path
// =====================================================================

/// A pattern that follows a tree of construction geometry.
///
/// What is NOT here is as deliberate as what is:
///
///  * **No count.** The path's extent decides how many instances exist, so
///    a short branch simply gets fewer, and drawing more path adds
///    instances with no parameter to change. A count would cap the run and
///    stop the path from growing the pattern (Aaron: "I'm not sure count
///    can effectively be used on a pattern path").
///  * **No fit.** Inscribed and circumscribed need a closed curve with an
///    inside and an outside, which an arbitrary path has not got, so a path
///    pattern is ALWAYS centerline. Not a fit field pinned to one value:
///    no field at all (Aaron: "I can see only 1 option: centerline").
///  * **No PatternDistance.** With no count, "spread N across the length"
///    has nothing to spread, so there is a spacing and nothing else.
///
/// Three circular concepts, three different fates: orientation generalizes
/// verbatim, fit does not generalize at all, and distance type has nothing
/// left to say.
struct PathPatternDef {
    /// The guide, in the order it was picked. REFERENCED, never owned: a
    /// person drew it for their own reasons, so deleting the pattern leaves
    /// it alone, and deleting IT removes the pattern rather than their
    /// geometry.
    std::vector<int> pathEntityIds;

    /// Where the group sits on the path, and where the walk starts. Not
    /// incidental: it decides which forks lie downstream, and so the whole
    /// result.
    Point2D seed;

    /// Arc length between pivots, never a curve parameter. Equal-parameter
    /// spacing is easy to implement and visually wrong, bunching instances
    /// wherever the parameterization happens to be dense.
    double spacing = 20.0;

    /// Which way the walk leaves the SEED, and only there: after that a
    /// fork always splits, so the tree's shape decides the rest.
    PatternDirection direction = PatternDirection::Symmetric;

    /// Named against a guide CURVE, so it carries over from the circular
    /// kind unchanged: Tangent follows the path, Normal faces across it,
    /// Parallel keeps every instance at the source's own orientation.
    PatternInstanceOrientation orientation = PatternInstanceOrientation::Tangent;

    /// The same fixed in-place turn for every instance, on top of whichever
    /// orientation is chosen, about the group pivot carried to its position.
    double instanceAngle = 0.0;

    /// How each instance is deformed to follow the path: the key of a
    /// registered method (deform.h; the built-in is "flow"), or empty to copy
    /// it rigidly.
    std::string deformation;

    bool deforms() const { return !deformation.empty(); }

    /// A construction source off to the side generates REAL geometry on the
    /// path, so an instance's construction flag is not simply inherited from
    /// its source.
    bool instancesAreReal = true;

    /// How finely the guide is sampled, in mm. Tessellation rather than
    /// exact evaluation is deliberate: deformation along a path needs a
    /// tessellation anyway, and one representation cannot disagree with
    /// itself.
    double tessellation = 0.05;

    /// How close two endpoints must be to count as joined. Geometry that
    /// only LOOKS joined is the usability trap here, so this is a knob
    /// rather than a buried constant.
    double tolerance = 1e-6;
};

// =====================================================================
//  Mirror
// =====================================================================

/// A mirror, which is a pattern of exactly ONE instance.
///
/// Worth saying why this is a pattern rather than a transform, because
/// HobbyCAD has both and they look alike from the outside. The Mirror in
/// `transform.h` STAMPS a copy that then goes its own way; this one is
/// DRIVEN, so the copy follows its source, adds no degrees of freedom and
/// is re-derived every solve. That is what a person means by mirroring a
/// shape they are still working on (Aaron, 2026-09-18: the mirror tool is
/// "effectively the pattern with only 1 instance").
///
/// What is NOT here:
///
///  * **No count.** It is one by definition. A count of two would not mean
///    anything: reflecting a reflection is the original.
///  * **No spacing.** The line decides where the instance goes; there is no
///    second instance for a spacing to separate it from.
///  * **No instanceAngle.** Every other kind offers an in-place turn on top
///    of the placement, but a reflection fixes the instance's orientation
///    completely. A turn here would fight the definition rather than add to
///    it.
///  * **No orientation enum.** That is defined against a guide CURVE, and a
///    mirror line is not one.
/// Which of the eight neighboring cells a mirror fills.
///
/// Aaron, 2026-09-18: "Think the King in Chess." A king moves one square in
/// any of eight directions and need not move at all, so a mirror reaches
/// one cell in any of eight directions and need not reach all eight. The
/// source sits in the middle cell and each neighbor is a REFLECTION, so
/// their edges meet instead of repeating, which is the difference between
/// this and a rectangular pattern, and what makes it tile.
///
/// Counter-clockwise from east, so the numbering follows the angle.
enum MirrorNeighbor : unsigned {
    MirrorNone = 0u,
    MirrorE    = 1u << 0,
    MirrorNE   = 1u << 1,
    MirrorN    = 1u << 2,
    MirrorNW   = 1u << 3,
    MirrorW    = 1u << 4,
    MirrorSW   = 1u << 5,
    MirrorS    = 1u << 6,
    MirrorSE   = 1u << 7,
    /// The whole King's move set: the source plus all eight around it.
    MirrorAll  = 0xFFu,
    /// The four that share an EDGE with the middle cell. Single reflections.
    MirrorEdges = MirrorE | MirrorN | MirrorW | MirrorS,
    /// The four that meet it only at a CORNER. Each is a double reflection,
    /// which is a half turn.
    MirrorCorners = MirrorNE | MirrorNW | MirrorSW | MirrorSE,
};

/// Which cell edge a mirror axis is. Indexes `MirrorPatternDef::lineIds`.
enum MirrorCellEdge { MirrorEdgeRight = 0, MirrorEdgeTop, MirrorEdgeLeft, MirrorEdgeBottom };

struct MirrorPatternDef {
    /// The middle cell's center: where the source sits.
    Point2D center;

    /// Half the cell's width and height. The neighbors are reflections in
    /// the cell's edges, so these two numbers decide where they land. Zero
    /// means "fit the source", resolved when the pattern is made and stored
    /// here, so a saved definition is always concrete.
    double halfWidth = 0.0;
    double halfHeight = 0.0;

    /// The whole grid's rotation in degrees; 0 is an upright cell. One angle
    /// rather than an angle per line, because the cell stays a rectangle:
    /// two independent angles would let it become a parallelogram, and
    /// reflections in a non-perpendicular pair do not tile.
    double angle = 0.0;

    /// Which neighbors to fill. The default is the single mirror to the
    /// east, which is what "mirror" means when nobody says otherwise.
    unsigned neighbors = MirrorE;

    /// The construction lines the pattern OWNS, one per cell edge, indexed
    /// by MirrorCellEdge, and -1 where that edge is not in use.
    ///
    /// Real geometry rather than four numbers (Aaron, 2026-09-18: "there
    /// could be 4 construction lines that are the mirror pivot"), so a
    /// mirror axis can be dimensioned, snapped to and dragged like any other
    /// line. Only the edges actually needed exist, which is why the plain
    /// single mirror to the east still owns exactly ONE line, as it always
    /// did.
    int lineIds[4] = {-1, -1, -1, -1};

    /// An existing straight line adopted as the axis of the EAST edge, or -1
    /// when the pattern draws its own. REFERENCED, not owned (Aaron,
    /// 2026-09-21: pick the axis as an explicit second step): the person drew
    /// it, so moving it moves the mirror, and deleting the pattern leaves it.
    /// The east edge then owns no line of its own.
    int axisLineId = -1;

    /// True when `id` is one of the lines this pattern owns. Source
    /// collection has to skip them: they are the pattern's own scaffolding,
    /// not geometry being mirrored.
    bool ownsLine(int id) const {
        if (id < 0) return false;
        for (int one : lineIds) if (one == id) return true;
        return false;
    }
};

/// Fit the cell to the geometry it will mirror, leaving a little air.
///
/// Sets `center`, and any of `halfWidth`/`halfHeight` still at zero. Lives
/// here rather than in each front end because the canvas and the command line
/// both need it and two copies of a fitting rule drift apart, which they
/// briefly did, before this existed.
///
/// The air matters: a cell tight to the geometry puts each mirror line ON an
/// edge, so the reflection sits flush against it with nothing between and the
/// line cannot be grabbed. A circle's extent is its RADIUS, which its single
/// stored point does not show, so that is taken into account too.
HOBBYCAD_EXPORT void fitMirrorCell(MirrorPatternDef& def, const std::vector<Entity>& sources);

/// Which cell edges the chosen neighbors need. An edge neighbor needs its
/// own edge; a corner needs the two that meet there.
HOBBYCAD_EXPORT unsigned mirrorEdgesNeeded(unsigned neighbors);

/// The edges the pattern draws lines for: those needed, less the east edge
/// when an adopted line is its axis.
HOBBYCAD_EXPORT unsigned mirrorOwnedEdges(const MirrorPatternDef& def);

/// Put the cell's east edge on an existing line: turn the grid so that edge
/// runs along it and set the half width to the line's distance from the
/// cell's center. Re-run whenever the line moves. False when `line` is not a
/// line of some length.
HOBBYCAD_EXPORT bool mirrorAxisFromLine(MirrorPatternDef& def, const Entity& line);

/// How one neighbor is reached from the source.
///
/// An EDGE neighbor is a single reflection in that edge. A CORNER neighbor
/// is a double reflection, which is the same as a half turn about the
/// corner, and the distinction is not cosmetic: a reflection reverses the
/// direction an arc sweeps and a rotation does not, so an arc carried into a
/// corner cell must NOT be flipped.
struct MirrorPlacement {
    /// True for a corner: a half turn about `at` rather than a reflection.
    bool    halfTurn = false;
    /// A point on the mirror line, or the corner to turn about.
    Point2D at;
    /// The mirror line's angle in degrees. Unused for a half turn.
    double  angleDeg = 0.0;
};

/// The placement for one neighbor bit, or false when `which` names none.
HOBBYCAD_EXPORT bool mirrorPlacementFor(const MirrorPatternDef& def, unsigned which,
                                        MirrorPlacement& out);

/// The two ends of one cell edge, long enough to read as an axis across the
/// geometry it mirrors. False when that edge is degenerate.
HOBBYCAD_EXPORT bool mirrorEdgeLine(const MirrorPatternDef& def, MirrorCellEdge axis,
                                    Point2D& a, Point2D& b);

/// The instance index a neighbor bit carries, 1 to 8 counter-clockwise from
/// east. The source is 0, so suppression can name any of the nine cells.
HOBBYCAD_EXPORT int mirrorNeighborIndex(unsigned which);

/// The neighbor bit an instance index names: the inverse of
/// mirrorNeighborIndex, for going from a stored `patternIx` back to the
/// direction it meant.
HOBBYCAD_EXPORT unsigned mirrorBitForIndex(int index);

/// The neighbor bit a property key names ("east", "northWest", ...), or
/// MirrorNone. One place for the spelling, so the panel and the command line
/// cannot disagree about which cell a name means.
HOBBYCAD_EXPORT unsigned mirrorBitForKey(const std::string& key);

/// The neighbor bits set in `def`, in index order, so a caller iterates
/// them without knowing the bit layout.
HOBBYCAD_EXPORT std::vector<unsigned> mirrorNeighborsOf(const MirrorPatternDef& def);

/// The same for bare neighbor bits, which the radial mirror shares.
HOBBYCAD_EXPORT std::vector<unsigned> mirrorNeighborsOf(unsigned neighbors);

/// Re-derive a mirrored instance from its source, into neighbor `which`.
///
/// A reflection is NOT a translation and a rotation, so it cannot be folded
/// into `PatternInstance`'s offset and turn the way every other kind's
/// placement is; it gets its own function rather than a flag bolted onto
/// the congruent-copy path.
///
/// Arcs need a fixup beyond moving their points, and the two kinds of
/// neighbor need DIFFERENT fixups: reflecting into an edge cell reverses
/// the direction a sweep runs, so the start becomes `2*theta - start -
/// sweep`, while a half turn into a corner cell leaves the sweep alone and
/// only moves the start by 180. Same reflection formula the group Mirror
/// transform uses, so the two cannot disagree about what a mirrored arc is.
HOBBYCAD_EXPORT void updateMirrorInstance(Entity& copy, const Entity& source,
                                          const MirrorPatternDef& def, unsigned which);

/// Reflect one point in a line given by a point on it and an angle.
HOBBYCAD_EXPORT Point2D mirrorPointInLine(const Point2D& p, const Point2D& linePoint,
                                          double lineAngleDeg);

/// Put one point through a neighbor's placement, whichever kind it is.
HOBBYCAD_EXPORT Point2D mirrorPointThrough(const Point2D& p, const MirrorPlacement& place);

/// Reflect a whole entity in a line, in place: its points, and the fixup an
/// arc or ellipse needs because a reflection reverses the way a sweep runs.
/// One implementation for every reflection in this file, so the mirror and
/// the radial mirror cannot disagree about what a reflected arc is.
HOBBYCAD_EXPORT void reflectEntityInLine(Entity& e, const Point2D& linePoint,
                                         double lineAngleDeg);

/// Every instance a circular or arc definition calls for, the original
/// included and first.
///
/// `sourcePivot` is where the source sits now and `sourceExtentAcross` is
/// how far it reaches across the guide, which is what Inscribed and
/// Circumscribed measure against. On an ARC, an instance whose pivot would
/// fall outside the swept range does not exist (a guide with ends bounds
/// its own instances) so `count` is an upper bound there rather than a
/// promise.
HOBBYCAD_EXPORT std::vector<PatternInstance> circPatternInstances(
    const CircPatternDef& def, const Point2D& sourcePivot, double sourceExtentAcross,
    std::string* error = nullptr);

/// The radius the instances' own pivots ride, which is the guide's radius
/// for Centerline and half the source's reach across the guide inside or
/// outside it for the other two fits.
HOBBYCAD_EXPORT double circPatternOrbitRadius(const CircPatternDef& def,
                                              double sourceExtentAcross);

/// Where the guide is centered: the definition's center when it is set,
/// otherwise the point that puts the SOURCE on the guide at `startAngle`,
/// so its own seat is taken rather than left empty.
HOBBYCAD_EXPORT Point2D circPatternCenter(const CircPatternDef& def, const Point2D& sourcePivot,
                                          double sourceExtentAcross);

/// The guide the definition describes, given where the source sits and how
/// far it reaches across the guide.
HOBBYCAD_EXPORT CircularGuide circPatternGuide(const CircPatternDef& def,
                                               const Point2D& sourcePivot,
                                               double sourceExtentAcross = 0.0);

/// How many instances fit around the guide before adjacent ones overlap.
/// The initial count a fresh circular pattern opens with is the usual
/// default reduced to this, so the first ghost never looks broken.
HOBBYCAD_EXPORT int circPatternNonOverlappingCount(const CircPatternDef& def,
                                                   double sourceExtentAlong,
                                                   int wanted);

// ---- Re-deriving one instance ---------------------------------------

/// Re-derive `copy` from `source` for one instance: translate by the
/// instance's offset, then turn by `instanceAngleDeg` about the group
/// pivot carried to that position.
///
/// The counterpart of updateProjectionFromSource, and called from the same
/// place at solve time. `copy` keeps its own id, group and link fields;
/// only its geometry is rewritten.
HOBBYCAD_EXPORT void updatePatternInstance(Entity& copy, const Entity& source,
                                           const PatternInstance& instance,
                                           double instanceAngleDeg,
                                           const Point2D& groupPivot);

/// The geometric center of a set of entities: what the group pivot means
/// when none has been set.
HOBBYCAD_EXPORT Point2D patternSourceCenter(const std::vector<Entity>& sourceEntities);

// =====================================================================
//  Deformation
// =====================================================================
//
//  A rigid instance is a congruent copy: moved and turned, never bent, so
//  a tight run around a curve visibly pulls away from the guide. A
//  DEFORMED instance is flowed along it: every point is placed through a
//  frame taken at that point's OWN position along the curve, so the copy
//  bends with the guide.
//
//  It is the same lift-and-drop as a projection, with a MOVING basis.
//  Aaron's worked example is the acceptance test: a square deformed around
//  a circle becomes an annular sector (two concentric arcs and two
//  radial lines, the outer edge longer than the inner) and that run
//  round the circle gives the spokes of a wheel.
//
//  Circular is the proving ground, deliberately: a circle has no
//  junctions so the map is single valued, its arc length is exactly
//  r*theta so the inversion is free, and a rectilinear source converts
//  EXACTLY, needing no tessellation at all.

/// What a deformation did, so a caller can say so rather than quietly
/// approximating.
enum class DeformResult {
    Exact,        ///< converted with no loss: a straight edge on a circle
    Tessellated,  ///< approximated within the tolerance asked for
    Refused,      ///< would fold through the center; nothing was written
};

/// Map one point through a circular guide, polar fashion.
///
/// `along` and `across` are the point's position in the frame at the
/// instance's seat: along the guide, and across it with outward positive.
/// They are separate named arguments rather than a packed `Point2D`
/// because which component is which is the one thing here that is easy to
/// get backwards, and a compiler cannot catch it.
///
/// `along` becomes an angle (theta = along / baseRadius) and `across`
/// becomes a radius (baseRadius + across). So baseRadius is the severity
/// control: the smaller it is, the more a given length wraps.
///
/// Returns false when the point would land at or through the center.
/// `baseRadius + across <= 0` has no defined answer and would fold the
/// geometry through itself, which is refused rather than drawn wrong.
HOBBYCAD_EXPORT bool deformPointOnCircle(double along, double across, const Point2D& center,
                                         double baseRadius, double seatAngleDeg, Point2D& out);

/// Segments needed for a chord approximation of an arc of radius `r` swept
/// by `turn` radians to stay within `tolerance` of the true curve.
///
/// One segment's sagitta is r * (1 - cos(turn / 2n)); this inverts that for
/// n, and clamps, so a coarse tolerance cannot ask for one segment across
/// a half turn nor a fine one ask for millions.
HOBBYCAD_EXPORT int segmentsForArc(double r, double turn, double tolerance);

/// Deform one source entity around a circular guide.
///
/// Appends to `out`, and may append MORE THAN ONE entity: deformation does
/// not preserve entity type, and a single `Rectangle` becomes four edges
/// (two arcs and two lines) which no one entity can hold. That is exactly
/// the annular sector of the worked example above, so it is the feature
/// working rather than a shortcoming. It also means a source that was one
/// closed profile may come out as several entities, which anything
/// downstream expecting profiles has to cope with.
///
/// Straight edges convert exactly: an edge at constant radius becomes an
/// `Arc` about the guide center, and an edge along a radius stays a `Line`
/// because both of its ends lie on one ray. Anything else (a curve, or a
/// straight edge that is neither radial nor circumferential and so maps to
/// a spiral) is tessellated to `tolerance` as a `Spline`.
///
/// `out` is left exactly as it was found when the answer is `Refused`, so
/// a caller need not unwind a partial result.
/// Bend one point of an instance around the guide: the point map behind the
/// "bend" method, the same map deformEntityOnCircle uses per point.
HOBBYCAD_EXPORT bool bendPointForInstance(const Point2D& p, const Point2D& sourcePivot,
                                          const PatternInstance& instance,
                                          const CircularGuide& guide, Point2D& out);

HOBBYCAD_EXPORT DeformResult deformEntityOnCircle(const Entity& source,
                                                  const Point2D& sourcePivot,
                                                  const PatternInstance& instance,
                                                  const CircularGuide& guide,
                                                  double tolerance,
                                                  std::vector<Entity>& out);

// =====================================================================
//  Radial mirror
// =====================================================================

/// The mirror's King's-move grid, bent around a center.
///
/// Aaron, 2026-09-21: "do Radial mirror like the kings move situation". The
/// middle cell is an annular sector (two rays from the center, an inner and
/// an outer arc) and each of the eight neighbors lies across one of its
/// edges or corners. The mirror's own neighbor bits are reused, read in
/// polar terms:
///
///   MirrorE = outward (across the outer arc)   MirrorN = counter-clockwise
///   MirrorW = inward  (across the inner arc)   MirrorS = clockwise
///
/// and the corners combine them (MirrorNE is outward and counter-clockwise).
/// That is not a naming convenience. In log-polar coordinates (ln r, theta)
/// an inversion in a circle about the center IS a reflection in a straight
/// line, and so is a reflection in a ray, so this grid is the rectangular
/// one seen through a change of coordinates, and the same bits, indices and
/// suppression scheme carry over unchanged.
///
/// Two ways to cross a curved edge, chosen by `deformation`:
///
///  * **Deformed** (the default, method "invert"): an inversion in the arc, which maps every
///    line and circle to a line or a circle, so lines and arcs come out
///    EXACT and the neighbor meets the middle cell along the whole arc. It
///    preserves angles, not sizes: the outward neighbor is larger than the
///    middle cell and the inward one smaller.
///  * **Rigid**: a reflection in the line tangent to the arc at the middle
///    of the wedge. Congruent copies, meeting the arc at one point only.
///
/// A ray is a straight line either way, so crossing one is a plain
/// reflection in both modes.
struct RadialMirrorPatternDef {
    /// Where the rays meet: the pattern pivot. Picked by the person, since
    /// nothing about the geometry says where a radial mirror is centered.
    Point2D center;

    /// The middle cell's radii. Zero means "fit the source".
    double innerRadius = 0.0;
    double outerRadius = 0.0;

    /// The middle cell's wedge, counter-clockwise from `startAngle`, in
    /// degrees. Zero sweep means "fit the source". Above 120 the two angular
    /// neighbors overlap each other, since three wedges then exceed a turn.
    double startAngle = 0.0;
    double sweep = 0.0;

    /// Which neighbors to fill, in the polar reading above. The default is
    /// the one counter-clockwise (Aaron, 2026-09-21: "Default neighbor should
    /// be cw or ccw"): two wedges side by side, nothing bent, with the angle
    /// running the way the wedge's own start and sweep are measured. Every
    /// fallback reads this value rather than naming a bit of its own.
    unsigned neighbors = MirrorN;

    /// How a curved edge is crossed: the key of a registered method (deform.h;
    /// the built-in, and the default, is "invert"), or empty to reflect
    /// rigidly in the arc's tangent.
    std::string deformation = "invert";

    bool deforms() const { return !deformation.empty(); }

    /// The construction geometry the pattern OWNS, indexed by MirrorCellEdge
    /// read in polar terms: MirrorEdgeRight is the outer ARC, MirrorEdgeLeft
    /// the inner ARC, MirrorEdgeTop the counter-clockwise RAY and
    /// MirrorEdgeBottom the clockwise one. -1 where that edge is not in use.
    int edgeIds[4] = {-1, -1, -1, -1};

    /// An existing arc or circle adopted as one of the two curved edges, or
    /// -1. REFERENCED, like the plain mirror's adopted line: moving it moves
    /// the cell, and that edge owns no arc of its own. `axisEdge` says which
    /// edge it is, MirrorEdgeRight (outer) or MirrorEdgeLeft (inner).
    int axisArcId = -1;
    int axisEdge = MirrorEdgeRight;

    /// An existing point adopted as the center, or -1. REFERENCED.
    int centerPointId = -1;

    bool ownsEdge(int id) const {
        if (id < 0) return false;
        for (int one : edgeIds) if (one == id) return true;
        return false;
    }
};

/// Fit the middle cell to the geometry around `def.center`, leaving a little
/// air, filling any of the radii and the wedge still at zero.
///
/// False, with `problem` set, when the center is on or inside the geometry:
/// then no wedge contains it, and an inversion through the center has no
/// answer.
HOBBYCAD_EXPORT bool fitRadialMirrorCell(RadialMirrorPatternDef& def,
                                         const std::vector<Entity>& sources,
                                         std::string* problem = nullptr);

/// Adopt an existing arc or circle as the edge to mirror across: its center
/// becomes the cell's, its radius the outer edge when the geometry lies
/// inside it and the inner edge when outside, the rest is fitted, and the
/// neighbors are set to the one across it. False, with `problem` set, when
/// `arc` is not an arc or circle, or passes through the geometry (then it
/// is neither edge).
HOBBYCAD_EXPORT bool radialMirrorFromArc(RadialMirrorPatternDef& def, const Entity& arc,
                                         const std::vector<Entity>& sources,
                                         std::string* problem = nullptr);

/// Re-read the adopted references after they moved: the arc's center and
/// radius, the point's position. A reference given as null is gone, and its
/// id is cleared, so the cell stays where it last was and is its own from
/// then on. The two radii keep their order: an adopted edge moved past the
/// other one takes the other along, keeping their ratio.
HOBBYCAD_EXPORT void followRadialMirrorReferences(RadialMirrorPatternDef& def,
                                                  const Entity* arc, const Entity* point);

/// The same for the plain mirror's adopted line.
HOBBYCAD_EXPORT void followMirrorAxis(MirrorPatternDef& def, const Entity* line);

/// The edges a radial mirror draws: those needed, less the adopted arc's.
HOBBYCAD_EXPORT unsigned radialMirrorOwnedEdges(const RadialMirrorPatternDef& def);

/// The arc or circle in `all` that a point is coincident with (on its
/// center or on its curve, within `tolerance`), or -1. A point picked as a
/// radial mirror's center that sits on an arc means that arc.
HOBBYCAD_EXPORT int arcCoincidentWithPoint(const Point2D& p, const std::vector<Entity>& all,
                                           double tolerance);

/// The owned construction entity for one cell edge: an arc for the inner or
/// outer edge, a line along a ray for the other two. Each spans the
/// neighbors it serves, so it reads as the edge those cells meet across.
/// False when the definition is degenerate.
HOBBYCAD_EXPORT bool radialMirrorEdge(const RadialMirrorPatternDef& def, MirrorCellEdge edge,
                                      Entity& out);

/// Map one point from the middle cell into neighbor `which`: inversion or
/// tangent reflection across an arc, reflection across a ray, both for a
/// corner. False when `which` names no neighbor, or the point is the center.
HOBBYCAD_EXPORT bool radialMirrorPoint(const RadialMirrorPatternDef& def, unsigned which,
                                       const Point2D& p, Point2D& out);

/// The inversion map alone, whatever the definition's method says: the point
/// map behind the "invert" method.
HOBBYCAD_EXPORT bool radialMirrorInvertPoint(const RadialMirrorPatternDef& def, unsigned which,
                                             const Point2D& p, Point2D& out);

/// Re-derive a RIGID instance: every neighbor is one or two reflections, so
/// the copy keeps its type and is moved in place, as a mirror instance is.
HOBBYCAD_EXPORT void updateRadialMirrorInstance(Entity& copy, const Entity& source,
                                                const RadialMirrorPatternDef& def,
                                                unsigned which);

/// A DEFORMED instance, as finished geometry. Lines, arcs, circles and the
/// straight-edged shapes come out exact (an inversion maps lines and circles
/// to lines and circles); ellipses, splines, slots and text are tessellated
/// into a spline and the result says so. Refused when some of the source
/// reaches the center, which an inversion sends to infinity.
HOBBYCAD_EXPORT DeformResult radialMirrorDeformed(const Entity& source,
                                                  const RadialMirrorPatternDef& def,
                                                  unsigned which, double tolerance,
                                                  std::vector<Entity>& out);

/// Every neighbor instance of a radial mirror, built.
struct RadialMirrorBuild {
    /// Finished geometry, one entity per piece. Each carries
    /// `patternSourceId` (the source's id) and `patternIx` (the neighbor's
    /// index, 1 to 8); its own `id` is the caller's to assign.
    std::vector<Entity> pieces;
    bool tessellated = false;   ///< some curve had no exact image
    bool refused = false;       ///< geometry reaches the center; pieces is empty
    /// The definition names a method nobody registered, so the neighbors
    /// were placed rigidly and the key kept.
    bool unknownMethod = false;
};

/// Build every chosen neighbor of every source: congruent copies when the
/// definition is rigid, deformed pieces when it is not. One implementation
/// for every front end, so the canvas and the command line cannot disagree
/// about what a radial mirror makes.
///
/// `flips` flips an instance's source in its own frame, about `pivot` (the
/// sources' center when null), before it is mirrored; see PatternFlip.
HOBBYCAD_EXPORT RadialMirrorBuild radialMirrorInstances(
    const RadialMirrorPatternDef& def, const std::vector<Entity>& sources, double tolerance,
    const std::vector<PatternInstanceFlip>& flips = {}, const Point2D* pivot = nullptr);

/// The neighbor bit a radial property key names ("outward",
/// "outwardCounterclockwise", ...), or MirrorNone. The polar spelling of
/// mirrorBitForKey, kept beside it so the two cannot drift.
HOBBYCAD_EXPORT unsigned radialMirrorBitForKey(const std::string& key);

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_PATTERN_H
