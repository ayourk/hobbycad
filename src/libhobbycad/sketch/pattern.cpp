// =====================================================================
//  src/libhobbycad/sketch/pattern.cpp — a sketch pattern as driven
//  geometry
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "hobbycad/sketch/pattern.h"
#include "hobbycad/sketch/deform.h"

#include "hobbycad/geometry/utils.h"
#include "hobbycad/sketch/queries.h"
#include "hobbycad/units.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace hobbycad {
namespace sketch {

namespace {

/// A count below one still yields the original, and nothing else.
int sanitizedCount(int count)
{
    return count < 1 ? 1 : count;
}

}  // namespace

// =====================================================================
//  Axis arithmetic
// =====================================================================

int patternAxisCount(int count, PatternDirection direction)
{
    const int n = sanitizedCount(count);
    return direction == PatternDirection::Symmetric ? 2 * n + 1 : n;
}

void patternAxisRange(int count, PatternDirection direction, int& lowOut, int& highOut)
{
    const int n = sanitizedCount(count);
    switch (direction) {
    case PatternDirection::Positive:
        lowOut = 0;
        highOut = n - 1;
        break;
    case PatternDirection::Negative:
        lowOut = -(n - 1);
        highOut = 0;
        break;
    case PatternDirection::Symmetric:
        lowOut = -n;
        highOut = n;
        break;
    }
}

bool patternAxisStep(int count, double distance, PatternDistance type,
                     PatternDirection direction, double& stepOut, std::string& error,
                     double margin)
{
    const int instances = patternAxisCount(count, direction);

    if (type == PatternDistance::Spacing) {
        // The gap as given. A negative value is allowed: overlap is a
        // person's choice, advisory rather than forbidden.
        stepOut = distance;
        return true;
    }

    // Extent and SpanWithMargin both share a span out among the instances.
    // One instance has no span to divide, so there is nothing either can
    // mean.
    if (instances < 2) {
        error = (type == PatternDistance::SpanWithMargin)
                    ? "a span needs at least two instances on that axis"
                    : "an extent needs at least two instances on that axis";
        stepOut = 0.0;
        return false;
    }

    // A margin at EACH end, so the pattern plus its margins fills exactly
    // the distance asked for. Margins wider than the span leave a negative
    // gap, which is overlap: allowed, like any other negative spacing.
    const double usable = (type == PatternDistance::SpanWithMargin)
                              ? distance - 2.0 * margin
                              : distance;
    stepOut = usable / static_cast<double>(instances - 1);
    return true;
}

std::vector<PatternInstance> patternInstances(const RectPatternDef& def, std::string* error)
{
    std::vector<PatternInstance> out;

    double stepX = 0.0;
    double stepY = 0.0;
    std::string message;
    if (!patternAxisStep(def.countX, def.distanceX, def.distanceTypeX, def.directionX,
                         stepX, message, def.marginX)
        || !patternAxisStep(def.countY, def.distanceY, def.distanceTypeY, def.directionY,
                            stepY, message, def.marginY)) {
        if (error) {
            *error = message;
        }
        return out;
    }

    // Direction 1 runs at `angle`; direction 2 is perpendicular to it.
    const double radians = degreesToRadians(def.angle);
    const Point2D axis1(std::cos(radians), std::sin(radians));
    const Point2D axis2(-std::sin(radians), std::cos(radians));

    int lowX = 0;
    int highX = 0;
    int lowY = 0;
    int highY = 0;
    patternAxisRange(def.countX, def.directionX, lowX, highX);
    patternAxisRange(def.countY, def.directionY, lowY, highY);

    // The original first, so a caller that maps instances onto existing
    // members keeps the source at the head of the list.
    out.reserve(static_cast<std::size_t>((highX - lowX + 1) * (highY - lowY + 1)));
    out.push_back(PatternInstance{0, 0, Point2D(0.0, 0.0)});

    for (int iy = lowY; iy <= highY; ++iy) {
        for (int ix = lowX; ix <= highX; ++ix) {
            if (ix == 0 && iy == 0) {
                continue;  // already placed, and it is the source itself
            }
            const double alongX = static_cast<double>(ix) * stepX;
            const double alongY = static_cast<double>(iy) * stepY;
            const Point2D offset(axis1.x * alongX + axis2.x * alongY,
                                 axis1.y * alongX + axis2.y * alongY);
            out.push_back(PatternInstance{ix, iy, offset});
        }
    }
    return out;
}

double patternTouchSpacing(const std::vector<Entity>& sourceEntities, double angleDeg)
{
    // The source's extent measured along the axis: rotate the world so the
    // axis is horizontal, then take the width of what is left.
    bool any = false;
    double minAlong = 0.0;
    double maxAlong = 0.0;

    for (const Entity& entity : sourceEntities) {
        const geometry::BoundingBox box = entity.boundingBox();
        if (!box.valid) {
            continue;
        }
        const Point2D corners[4] = {Point2D(box.minX, box.minY), Point2D(box.maxX, box.minY),
                                    Point2D(box.maxX, box.maxY), Point2D(box.minX, box.maxY)};
        for (const Point2D& corner : corners) {
            const Point2D turned = geometry::rotatePoint(corner, -angleDeg);
            if (!any) {
                minAlong = maxAlong = turned.x;
                any = true;
            } else {
                minAlong = std::min(minAlong, turned.x);
                maxAlong = std::max(maxAlong, turned.x);
            }
        }
    }
    return any ? (maxAlong - minAlong) : 0.0;
}

RectPatternDef defaultRectPattern(const std::vector<Entity>& sourceEntities, double gap)
{
    RectPatternDef def;
    // The extent the instances would touch at, plus the gap, on each axis:
    // a new pattern is then never an overlap, whatever the source's size.
    def.distanceX = patternTouchSpacing(sourceEntities, def.angle) + gap;
    def.distanceY = patternTouchSpacing(sourceEntities, def.angle + 90.0) + gap;
    def.sizedExtentX = def.distanceX - gap;
    def.sizedExtentY = def.distanceY - gap;
    return def;
}

bool followSourceSize(RectPatternDef& def, const std::vector<Entity>& sourceEntities)
{
    bool moved = false;
    const auto follow = [&def, &moved](double& distance, double& sized, double now) {
        if (sized < 0.0) {
            sized = now;      // first measurement: nothing to carry yet
            return;
        }
        if (std::fabs(now - sized) < 1e-9) return;
        if (def.keepSpacingOnResize) {
            distance += now - sized;
            moved = true;
        }
        sized = now;
    };
    follow(def.distanceX, def.sizedExtentX, patternTouchSpacing(sourceEntities, def.angle));
    follow(def.distanceY, def.sizedExtentY, patternTouchSpacing(sourceEntities, def.angle + 90.0));
    return moved;
}

Point2D patternSourceCenter(const std::vector<Entity>& sourceEntities)
{
    geometry::BoundingBox box;
    for (const Entity& entity : sourceEntities) {
        const geometry::BoundingBox b = entity.boundingBox();
        if (!b.valid) {
            continue;
        }
        box.include(Point2D(b.minX, b.minY));
        box.include(Point2D(b.maxX, b.maxY));
    }
    if (!box.valid) {
        return Point2D(0.0, 0.0);
    }
    return Point2D((box.minX + box.maxX) * 0.5, (box.minY + box.maxY) * 0.5);
}

// =====================================================================
//  Re-deriving one instance
// =====================================================================

void updatePatternInstance(Entity& copy, const Entity& source, const PatternInstance& instance,
                           double instanceAngleDeg, const Point2D& groupPivot)
{
    // Geometry only: the copy keeps its own id, group and link fields, the
    // way updateProjectionFromSource leaves a projected entity's identity
    // alone and rewrites just its points.
    copy.points = source.points;
    copy.radius = source.radius;
    copy.startAngle = source.startAngle;
    copy.sweepAngle = source.sweepAngle;
    copy.ellipseRotation = source.ellipseRotation;

    const double totalTurn = instance.turn + instanceAngleDeg;
    const bool turns = !geometry::isZeroAngleDeg(totalTurn);
    // The instance spins about the GROUP pivot carried to its position:
    // a different center from the pattern pivot that placed it.
    const Point2D spinCenter(groupPivot.x + instance.offset.x,
                             groupPivot.y + instance.offset.y);

    for (Point3& point : copy.points) {
        Point2D moved(point.x + instance.offset.x, point.y + instance.offset.y);
        if (turns) {
            moved = geometry::rotatePointAround(moved, spinCenter, totalTurn);
        }
        // Keep the off-plane component: a 2D pattern must not flatten a
        // point that carries one.
        point = Point3(moved.x, moved.y, point.z);
    }

    if (turns) {
        // A sweep is relative, so it is untouched; what turns is where the
        // arc starts and which way an ellipse's major axis points.
        copy.startAngle = source.startAngle + totalTurn;
        copy.ellipseRotation = source.ellipseRotation + totalTurn;
    }
}


// =====================================================================
//  Guides
// =====================================================================

bool CircularGuide::closed() const
{
    return std::fabs(sweep) >= 360.0 - geometry::kAngleEpsDeg;
}

double CircularGuide::length() const
{
    const double turnDeg = closed() ? 360.0 : std::fabs(sweep);
    return std::fabs(radius) * degreesToRadians(turnDeg);
}

GuideFrame CircularGuide::at(double arcLength) const
{
    GuideFrame frame;
    const double r = (std::fabs(radius) < 1e-12) ? 1e-12 : radius;
    // s = r * theta, exactly, which is why a circle is the cheap place to
    // prove the frame machinery a path guide will need numerically.
    const double sign = (sweep < 0.0) ? -1.0 : 1.0;
    const double theta = degreesToRadians(startAngle) + sign * (arcLength / r);
    frame.position = Point2D(center.x + r * std::cos(theta), center.y + r * std::sin(theta));
    // Counter-clockwise: the tangent leads the radius by 90 degrees.
    frame.tangent = Point2D(-std::sin(theta) * sign, std::cos(theta) * sign);
    frame.normal = Point2D(-frame.tangent.y, frame.tangent.x);
    return frame;
}

// =====================================================================
//  Circular and arc
// =====================================================================

double circPatternOrbitRadius(const CircPatternDef& def, double sourceExtentAcross)
{
    const double half = 0.5 * (sourceExtentAcross < 0.0 ? 0.0 : sourceExtentAcross);
    if (def.fit == CircPatternFit::Inscribed) return def.radius - half;
    if (def.fit == CircPatternFit::Circumscribed) return def.radius + half;
    return def.radius;
}

Point2D circPatternCenter(const CircPatternDef& def, const Point2D& sourcePivot,
                          double sourceExtentAcross)
{
    if (def.hasCenter) return def.center;
    // Unset: put the center where the source's own seat is the one at
    // `startAngle`. The source never moves for a pattern, so it is the guide
    // that is placed around it.
    const double orbit = circPatternOrbitRadius(def, sourceExtentAcross);
    const double theta = degreesToRadians(def.startAngle);
    return Point2D(sourcePivot.x - orbit * std::cos(theta),
                   sourcePivot.y - orbit * std::sin(theta));
}

CircularGuide circPatternGuide(const CircPatternDef& def, const Point2D& sourcePivot,
                               double sourceExtentAcross)
{
    CircularGuide guide;
    guide.center = circPatternCenter(def, sourcePivot, sourceExtentAcross);
    guide.radius = def.radius;
    guide.startAngle = def.startAngle;
    guide.sweep = def.totalAngle;
    return guide;
}

int circPatternNonOverlappingCount(const CircPatternDef& def, double sourceExtentAlong,
                                   int wanted)
{
    if (wanted < 2) return wanted < 1 ? 1 : wanted;
    if (sourceExtentAlong <= 0.0) return wanted;
    const CircularGuide guide = circPatternGuide(def, Point2D(0.0, 0.0));
    const double span = guide.length();
    if (span <= 0.0) return 1;
    // How many instances fit before adjacent ones touch. Closed guides wrap,
    // so the last gap counts; an open one has count-1 gaps.
    const int fits = static_cast<int>(span / sourceExtentAlong);
    const int limit = guide.closed() ? fits : fits + 1;
    if (limit < 2) return 2;   // two is the least a pattern can mean
    return wanted < limit ? wanted : limit;
}

std::vector<PatternInstance> circPatternInstances(const CircPatternDef& def,
                                                  const Point2D& sourcePivot,
                                                  double sourceExtentAcross,
                                                  std::string* error)
{
    std::vector<PatternInstance> out;

    const int instances = patternAxisCount(def.count, def.direction);
    if (instances < 1) {
        if (error) *error = "a pattern needs at least one instance";
        return out;
    }

    // The guide, and the radius the PIVOTS actually ride. Centerline puts
    // them on the circle; the other two hold the instances' near or far
    // extent tangent to it instead, which moves the pivots by half the
    // source's reach across the guide.
    const CircularGuide guide = circPatternGuide(def, sourcePivot, sourceExtentAcross);
    const Point2D orbitCenter = guide.center;
    const double orbitRadius = circPatternOrbitRadius(def, sourceExtentAcross);
    if (orbitRadius <= 0.0) {
        if (error) {
            *error = "the instances are wider than the circle they would sit inside";
        }
        return out;
    }

    // The angular step. A closed guide wraps, so the instances share the
    // whole turn and nothing is duplicated at the seam; an arc spans its
    // sweep end to end, which needs two instances to divide.
    double stepDeg = 0.0;
    if (guide.closed()) {
        stepDeg = def.totalAngle / static_cast<double>(instances);
    } else if (instances >= 2) {
        stepDeg = def.totalAngle / static_cast<double>(instances - 1);
    } else {
        stepDeg = 0.0;
    }

    int low = 0;
    int high = 0;
    patternAxisRange(def.count, def.direction, low, high);

    const double sweepLow = std::min(0.0, def.totalAngle);
    const double sweepHigh = std::max(0.0, def.totalAngle);

    out.reserve(static_cast<std::size_t>(high - low + 1));
    for (int i = low; i <= high; ++i) {
        const double angleDeg = static_cast<double>(i) * stepDeg;

        // A guide with ends bounds its own instances: one whose pivot would
        // fall outside the swept range does not exist, so `count` is an
        // upper bound on an arc rather than a promise.
        if (!guide.closed() && instances >= 2) {
            const double eps = 1e-9;
            if (angleDeg < sweepLow - eps || angleDeg > sweepHigh + eps) continue;
        }

        const double theta = degreesToRadians(def.startAngle + angleDeg);
        const Point2D seat(orbitCenter.x + orbitRadius * std::cos(theta),
                           orbitCenter.y + orbitRadius * std::sin(theta));

        PatternInstance instance;
        instance.ix = i;
        instance.iy = 0;
        instance.offset = Point2D(seat.x - sourcePivot.x, seat.y - sourcePivot.y);
        switch (def.orientation) {
        case PatternInstanceOrientation::Tangent:
            instance.turn = angleDeg;
            break;
        case PatternInstanceOrientation::Normal:
            instance.turn = angleDeg + 90.0;
            break;
        case PatternInstanceOrientation::Parallel:
            instance.turn = 0.0;     // the ferris wheel: position only
            break;
        }
        out.push_back(instance);
    }

    // The original first, the way the rectangular list does it.
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i].ix == 0 && out[i].iy == 0) {
            std::swap(out[0], out[i]);
            break;
        }
    }
    return out;
}


// =====================================================================
//  Deformation
// =====================================================================

namespace {

/// Where an instance's pivot lands on the guide, as an angle and a radius.
///
/// Deformation is expressed about the SEAT's own radius rather than the
/// guide's. That matters for the fits that sit an instance off the guide:
/// inscribed and circumscribed. Using the seat's radius means the
/// instance's own centerline keeps its length, and the deformed and rigid
/// instances agree exactly AT the seat, which is what makes "a large
/// radius converges on the rigid result" exactly true rather than roughly
/// true. Using the guide's radius instead would stretch an off-guide
/// instance in proportion to how far off the guide it sat, which nobody
/// asked for.
struct SeatFrame {
    Point2D center;
    double  angleDeg = 0.0;   ///< where the seat sits on the guide
    double  radius = 0.0;
    /// The instance's own in-place turn, which must be applied BEFORE the
    /// source is read in the seat's frame. Leave it out and only the
    /// instance at the start angle lines up with its frame: every other one
    /// arrives rotated, its straight edges map to spirals, and an exact
    /// conversion silently degrades into a ring of tessellated splines.
    double  turnDeg = 0.0;
};

SeatFrame seatFrameFor(const PatternInstance& instance, const CircularGuide& guide,
                       const Point2D& sourcePivot)
{
    SeatFrame f;
    f.center = guide.center;
    const Point2D seat(sourcePivot.x + instance.offset.x, sourcePivot.y + instance.offset.y);
    const Point2D rel(seat.x - guide.center.x, seat.y - guide.center.y);
    f.angleDeg = radiansToDegrees(std::atan2(rel.y, rel.x));
    f.radius = std::sqrt(rel.x * rel.x + rel.y * rel.y);
    f.turnDeg = instance.turn;
    return f;
}

/// A source point in the seat's frame.
///
/// `rotatePoint(rel, -angle)` puts the RADIAL component in x and the
/// TANGENTIAL component in y. That is not an arbitrary choice: radial-then-
/// tangential is a right-handed basis, and the tangential-then-radial
/// alternative is a reflection, which would silently mirror every deformed
/// instance. So across comes from x and along from y, and the +y tangent
/// points the way theta increases.
void localAtSeat(double px, double py, const Point2D& sourcePivot, const SeatFrame& seat,
                 double& along, double& across)
{
    const Point2D rel(px - sourcePivot.x, py - sourcePivot.y);
    // Turn the source the way this instance is turned, then read it in the
    // frame at the seat. With Tangent the two cancel to the guide's start
    // angle, which is why a tangential ring of rectangles converts exactly
    // instead of one member converting exactly and the rest approximately.
    const Point2D local = geometry::rotatePoint(rel, seat.turnDeg - seat.angleDeg);
    across = local.x;
    along  = local.y;
}

/// One straight source edge, deformed. Exact in the two cases a circle
/// makes exact, tessellated in the third.
DeformResult deformStraightEdge(int id, bool construction, double z,
                                double alongA, double acrossA,
                                double alongB, double acrossB,
                                const SeatFrame& seat, double tolerance,
                                std::vector<Entity>& out)
{
    Point2D pa;
    Point2D pb;
    if (!deformPointOnCircle(alongA, acrossA, seat.center, seat.radius, seat.angleDeg, pa) ||
        !deformPointOnCircle(alongB, acrossB, seat.center, seat.radius, seat.angleDeg, pb)) {
        return DeformResult::Refused;
    }

    // The tolerance is a length and so are these differences, so comparing
    // them directly is the right test: two ends within the tolerance of one
    // radius ARE at one radius, as far as anyone can draw.
    const double eps = (tolerance > 0.0) ? tolerance : 1e-9;
    const double denom = (seat.radius < 1e-12) ? 1e-12 : seat.radius;

    // Constant radius: the image is a true arc about the guide center.
    if (std::fabs(acrossA - acrossB) <= eps) {
        const double sweepDeg = radiansToDegrees((alongB - alongA) / denom);
        // A zero-length edge has no image worth adding; say Exact, since
        // nothing was approximated.
        if (std::fabs(sweepDeg) < 1e-9) return DeformResult::Exact;
        const double startDeg = seat.angleDeg + radiansToDegrees(alongA / denom);
        Entity arc = createArc(id, seat.center, seat.radius + acrossA, startDeg, sweepDeg);
        arc.isConstruction = construction;
        for (Point3& q : arc.points) q.z = z;
        out.push_back(arc);
        return DeformResult::Exact;
    }

    // Along a radius: both ends lie on one ray from the center, so the
    // straight line between them IS the image. Nothing to approximate.
    if (std::fabs(alongA - alongB) <= eps) {
        Entity line = createLine(id, pa, pb);
        line.isConstruction = construction;
        for (Point3& q : line.points) q.z = z;
        out.push_back(line);
        return DeformResult::Exact;
    }

    // Neither radial nor circumferential, so the image is a spiral and has
    // to be approximated.
    const int segments = segmentsForArc(seat.radius + std::max(acrossA, acrossB),
                                        (alongB - alongA) / denom, tolerance);
    std::vector<Point2D> pts;
    pts.reserve(static_cast<std::size_t>(segments) + 1);
    for (int i = 0; i <= segments; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(segments);
        Point2D q;
        if (!deformPointOnCircle(alongA + (alongB - alongA) * t,
                                 acrossA + (acrossB - acrossA) * t,
                                 seat.center, seat.radius, seat.angleDeg, q)) {
            return DeformResult::Refused;
        }
        pts.push_back(q);
    }
    Entity spline = createSpline(id, pts);
    spline.isConstruction = construction;
    for (Point3& q : spline.points) q.z = z;
    out.push_back(spline);
    return DeformResult::Tessellated;
}

/// True for the types made only of straight edges, whose deformation is
/// therefore exact on a circle.
bool isStraightEdged(EntityType type)
{
    switch (type) {
    case EntityType::Line:
    case EntityType::Rectangle:
    case EntityType::Parallelogram:
    case EntityType::Polygon:
        return true;
    default:
        return false;
    }
}

}  // namespace

bool deformPointOnCircle(double along, double across, const Point2D& center, double baseRadius,
                         double seatAngleDeg, Point2D& out)
{
    const double r = baseRadius + across;
    // At or through the center there is no answer: the geometry would fold
    // back on itself.
    if (r <= 0.0) return false;

    const double denom = (std::fabs(baseRadius) < 1e-12) ? 1e-12 : baseRadius;
    const double theta = degreesToRadians(seatAngleDeg) + along / denom;
    out = Point2D(center.x + r * std::cos(theta), center.y + r * std::sin(theta));
    return true;
}

int segmentsForArc(double r, double turn, double tolerance)
{
    turn = std::fabs(turn);
    if (turn < 1e-12) return 1;
    if (r <= 0.0 || tolerance <= 0.0) return 64;

    const double ratio = tolerance / r;
    // A tolerance as coarse as the circle itself: one chord is within it.
    if (ratio >= 2.0) return 1;

    const double half = std::acos(1.0 - ratio);
    if (half < 1e-12) return 512;
    const double n = std::ceil(turn / (2.0 * half));
    if (n < 1.0) return 1;
    if (n > 512.0) return 512;
    return static_cast<int>(n);
}

bool bendPointForInstance(const Point2D& p, const Point2D& sourcePivot,
                          const PatternInstance& instance, const CircularGuide& guide,
                          Point2D& out)
{
    const SeatFrame seat = seatFrameFor(instance, guide, sourcePivot);
    if (seat.radius <= 0.0) return false;
    double along = 0.0;
    double across = 0.0;
    localAtSeat(p.x, p.y, sourcePivot, seat, along, across);
    return deformPointOnCircle(along, across, seat.center, seat.radius, seat.angleDeg, out);
}

DeformResult deformEntityOnCircle(const Entity& source, const Point2D& sourcePivot,
                                  const PatternInstance& instance, const CircularGuide& guide,
                                  double tolerance, std::vector<Entity>& out)
{
    const SeatFrame seat = seatFrameFor(instance, guide, sourcePivot);
    // Seated at the center there is no frame at all: no tangent, no radius
    // to divide by.
    if (seat.radius <= 0.0) return DeformResult::Refused;

    const std::size_t before = out.size();
    const double z = source.points.empty() ? 0.0 : source.points.front().z;
    DeformResult worst = DeformResult::Exact;
    bool refused = false;

    const auto note = [&worst](DeformResult r) {
        if (r == DeformResult::Tessellated && worst == DeformResult::Exact) {
            worst = DeformResult::Tessellated;
        }
    };

    const auto edge = [&](const Point2D& a, const Point2D& b) {
        double alongA = 0.0;
        double acrossA = 0.0;
        double alongB = 0.0;
        double acrossB = 0.0;
        localAtSeat(a.x, a.y, sourcePivot, seat, alongA, acrossA);
        localAtSeat(b.x, b.y, sourcePivot, seat, alongB, acrossB);
        const DeformResult r = deformStraightEdge(source.id, source.isConstruction, z,
                                                  alongA, acrossA, alongB, acrossB,
                                                  seat, tolerance, out);
        if (r == DeformResult::Refused) refused = true;
        else note(r);
        return !refused;
    };

    if (source.type == EntityType::Point) {
        if (source.points.empty()) return DeformResult::Refused;
        double along = 0.0;
        double across = 0.0;
        localAtSeat(source.points.front().x, source.points.front().y, sourcePivot, seat,
                    along, across);
        Point2D q;
        if (!deformPointOnCircle(along, across, seat.center, seat.radius, seat.angleDeg, q)) {
            return DeformResult::Refused;
        }
        Entity pt = createPoint(source.id, q);
        pt.isConstruction = source.isConstruction;
        for (Point3& v : pt.points) v.z = z;
        out.push_back(pt);
        // A point has no extent, so nothing was approximated.
        return DeformResult::Exact;
    }

    if (isStraightEdged(source.type)) {
        // Every edge converts exactly, which is the whole reason a circle is
        // the right guide to prove deformation on.
        std::vector<Point2D> loop;
        if (source.type == EntityType::Line) {
            if (source.points.size() < 2) return DeformResult::Refused;
            loop.push_back(source.points[0].xy());
            loop.push_back(source.points[1].xy());
            if (!edge(loop[0], loop[1])) { out.resize(before); return DeformResult::Refused; }
            return worst;
        }

        Point2D quad[4];
        if (quadCorners(source, quad)) {
            loop.assign(quad, quad + 4);
        } else {
            // A Polygon: its tessellation is its vertex loop, so the edges
            // stay straight and the conversion stays exact.
            loop = tessellate(source, tolerance);
            if (loop.size() > 1 && geometry::length(Point2D(loop.front().x - loop.back().x,
                                                            loop.front().y - loop.back().y))
                                       < 1e-9) {
                loop.pop_back();
            }
        }
        if (loop.size() < 2) return DeformResult::Refused;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            if (!edge(loop[i], loop[(i + 1) % loop.size()])) {
                out.resize(before);
                return DeformResult::Refused;
            }
        }
        return worst;
    }

    // Curves: a circle, arc, ellipse, slot or spline has no exact image
    // under this map, so the whole entity becomes one tessellated spline.
    // The points are Catmull-Rom CONTROL points and that spline interpolates
    // them, so the result passes through every mapped point rather than
    // cutting the corners: closer than the chords the tolerance was
    // measured on, not looser.
    const std::vector<Point2D> poly = tessellate(source, tolerance);
    if (poly.size() < 2) return DeformResult::Refused;

    std::vector<Point2D> mapped;
    mapped.reserve(poly.size());
    for (const Point2D& q : poly) {
        double along = 0.0;
        double across = 0.0;
        localAtSeat(q.x, q.y, sourcePivot, seat, along, across);
        Point2D moved;
        if (!deformPointOnCircle(along, across, seat.center, seat.radius, seat.angleDeg, moved)) {
            out.resize(before);
            return DeformResult::Refused;
        }
        mapped.push_back(moved);
    }
    Entity spline = createSpline(source.id, mapped);
    spline.isConstruction = source.isConstruction;
    for (Point3& v : spline.points) v.z = z;
    out.push_back(spline);
    return DeformResult::Tessellated;
}


// =====================================================================
//  Mirror
// =====================================================================

namespace {

/// The four cell edges each neighbor needs. An edge neighbor needs its
/// own; a corner needs the two that meet there.
unsigned axesFor(unsigned which)
{
    switch (which) {
    case MirrorE:  return 1u << MirrorEdgeRight;
    case MirrorN:  return 1u << MirrorEdgeTop;
    case MirrorW:  return 1u << MirrorEdgeLeft;
    case MirrorS:  return 1u << MirrorEdgeBottom;
    case MirrorNE: return (1u << MirrorEdgeRight) | (1u << MirrorEdgeTop);
    case MirrorNW: return (1u << MirrorEdgeLeft) | (1u << MirrorEdgeTop);
    case MirrorSW: return (1u << MirrorEdgeLeft) | (1u << MirrorEdgeBottom);
    case MirrorSE: return (1u << MirrorEdgeRight) | (1u << MirrorEdgeBottom);
    default:       return 0u;
    }
}

/// The eight bits in index order, counter-clockwise from east.
const unsigned kNeighborOrder[8] = {
    MirrorE, MirrorNE, MirrorN, MirrorNW, MirrorW, MirrorSW, MirrorS, MirrorSE,
};

/// A cell-frame offset turned into a world point, honoring the grid angle.
Point2D cellPoint(const MirrorPatternDef& def, double dx, double dy)
{
    const Point2D turned = geometry::rotatePoint(Point2D(dx, dy), def.angle);
    return Point2D(def.center.x + turned.x, def.center.y + turned.y);
}

}  // namespace

void fitMirrorCell(MirrorPatternDef& def, const std::vector<Entity>& sources)
{
    def.center = patternSourceCenter(sources);
    if (def.halfWidth > 0.0 && def.halfHeight > 0.0) return;

    double halfW = 0.0;
    double halfH = 0.0;
    for (const Entity& e : sources) {
        for (const Point3& p : e.points) {
            halfW = std::max(halfW, std::fabs(p.x - def.center.x));
            halfH = std::max(halfH, std::fabs(p.y - def.center.y));
        }
        // A circle or arc reaches its radius in every direction, which its
        // single stored center point does not show.
        halfW = std::max(halfW, std::fabs(e.radius));
        halfH = std::max(halfH, std::fabs(e.radius));
        halfW = std::max(halfW, std::fabs(e.majorRadius));
        halfH = std::max(halfH, std::fabs(e.majorRadius));
    }
    // A tenth over, so the axis line clears the geometry and can be grabbed.
    if (def.halfWidth <= 0.0) def.halfWidth = std::max(halfW, 1.0) * 1.1;
    if (def.halfHeight <= 0.0) def.halfHeight = std::max(halfH, 1.0) * 1.1;
}

unsigned mirrorEdgesNeeded(unsigned neighbors)
{
    unsigned axes = 0u;
    for (unsigned bit : kNeighborOrder)
        if (neighbors & bit) axes |= axesFor(bit);
    return axes;
}

unsigned mirrorOwnedEdges(const MirrorPatternDef& def)
{
    unsigned edges = mirrorEdgesNeeded(def.neighbors);
    if (def.axisLineId >= 0) edges &= ~(1u << MirrorEdgeRight);
    return edges;
}

bool mirrorAxisFromLine(MirrorPatternDef& def, const Entity& line)
{
    if (line.type != EntityType::Line || line.points.size() < 2) return false;
    const Point2D a = line.points[0].xy();
    const Point2D u(line.points[1].x - a.x, line.points[1].y - a.y);
    const double len = geometry::length(u);
    if (len < 1e-9) return false;
    // The foot of the perpendicular from the center: where the east edge's
    // middle goes, so the cell turns to face the line.
    const double t = ((def.center.x - a.x) * u.x + (def.center.y - a.y) * u.y) / (len * len);
    const Point2D toLine(a.x + t * u.x - def.center.x, a.y + t * u.y - def.center.y);
    const double d = geometry::length(toLine);
    // A line through the center still has a side to face: its left normal.
    const Point2D n = (d > 1e-9) ? Point2D(toLine.x / d, toLine.y / d)
                                 : Point2D(-u.y / len, u.x / len);
    def.angle = radiansToDegrees(std::atan2(n.y, n.x));
    def.halfWidth = std::max(d, 1e-9);
    return true;
}

void followMirrorAxis(MirrorPatternDef& def, const Entity* line)
{
    if (def.axisLineId < 0) return;
    if (!line || !mirrorAxisFromLine(def, *line)) def.axisLineId = -1;
}

int mirrorNeighborIndex(unsigned which)
{
    for (int i = 0; i < 8; ++i)
        if (kNeighborOrder[i] == which) return i + 1;
    return 0;
}

unsigned mirrorBitForIndex(int index)
{
    if (index < 1 || index > 8) return MirrorNone;
    return kNeighborOrder[index - 1];
}

unsigned mirrorBitForKey(const std::string& key)
{
    if (key == "east")      return MirrorE;
    if (key == "northEast") return MirrorNE;
    if (key == "north")     return MirrorN;
    if (key == "northWest") return MirrorNW;
    if (key == "west")      return MirrorW;
    if (key == "southWest") return MirrorSW;
    if (key == "south")     return MirrorS;
    if (key == "southEast") return MirrorSE;
    return MirrorNone;
}

std::vector<unsigned> mirrorNeighborsOf(const MirrorPatternDef& def)
{
    return mirrorNeighborsOf(def.neighbors);
}

std::vector<unsigned> mirrorNeighborsOf(unsigned neighbors)
{
    std::vector<unsigned> out;
    for (unsigned bit : kNeighborOrder)
        if (neighbors & bit) out.push_back(bit);
    return out;
}

bool mirrorEdgeLine(const MirrorPatternDef& def, MirrorCellEdge axis, Point2D& a, Point2D& b)
{
    const double hw = def.halfWidth;
    const double hh = def.halfHeight;
    if (hw <= 0.0 || hh <= 0.0) return false;

    // Each edge runs the full length of the cell side, then half again past
    // each end, so it reads as an axis across the geometry rather than a
    // stub nobody can grab.
    switch (axis) {
    case MirrorEdgeRight:
        a = cellPoint(def, hw, -hh * 1.5);
        b = cellPoint(def, hw, hh * 1.5);
        return true;
    case MirrorEdgeLeft:
        a = cellPoint(def, -hw, -hh * 1.5);
        b = cellPoint(def, -hw, hh * 1.5);
        return true;
    case MirrorEdgeTop:
        a = cellPoint(def, -hw * 1.5, hh);
        b = cellPoint(def, hw * 1.5, hh);
        return true;
    case MirrorEdgeBottom:
        a = cellPoint(def, -hw * 1.5, -hh);
        b = cellPoint(def, hw * 1.5, -hh);
        return true;
    }
    return false;
}

bool mirrorPlacementFor(const MirrorPatternDef& def, unsigned which, MirrorPlacement& out)
{
    const double hw = def.halfWidth;
    const double hh = def.halfHeight;
    if (hw <= 0.0 || hh <= 0.0) return false;

    switch (which) {
    // The four EDGE neighbors: one reflection each, in the edge they touch.
    case MirrorE: out.halfTurn = false; out.at = cellPoint(def, hw, 0.0);
                  out.angleDeg = def.angle + 90.0; return true;
    case MirrorW: out.halfTurn = false; out.at = cellPoint(def, -hw, 0.0);
                  out.angleDeg = def.angle + 90.0; return true;
    case MirrorN: out.halfTurn = false; out.at = cellPoint(def, 0.0, hh);
                  out.angleDeg = def.angle; return true;
    case MirrorS: out.halfTurn = false; out.at = cellPoint(def, 0.0, -hh);
                  out.angleDeg = def.angle; return true;

    // The four CORNER neighbors: a reflection in each of the two edges that
    // meet there, one after the other. Two reflections in perpendicular
    // lines compose to a HALF TURN about their crossing point, so that is
    // what is stored: simpler to apply, and it makes the arc rule fall out
    // correctly, since a rotation does not reverse a sweep and a reflection
    // does.
    case MirrorNE: out.halfTurn = true; out.at = cellPoint(def, hw, hh); return true;
    case MirrorNW: out.halfTurn = true; out.at = cellPoint(def, -hw, hh); return true;
    case MirrorSW: out.halfTurn = true; out.at = cellPoint(def, -hw, -hh); return true;
    case MirrorSE: out.halfTurn = true; out.at = cellPoint(def, hw, -hh); return true;
    default: return false;
    }
}

Point2D mirrorPointInLine(const Point2D& p, const Point2D& linePoint, double lineAngleDeg)
{
    const double theta = degreesToRadians(lineAngleDeg);
    const double ux = std::cos(theta);
    const double uy = std::sin(theta);
    const Point2D v(p.x - linePoint.x, p.y - linePoint.y);
    const double along = v.x * ux + v.y * uy;
    return Point2D(linePoint.x + 2.0 * along * ux - v.x,
                   linePoint.y + 2.0 * along * uy - v.y);
}

Point2D mirrorPointThrough(const Point2D& p, const MirrorPlacement& place)
{
    if (!place.halfTurn) return mirrorPointInLine(p, place.at, place.angleDeg);
    // A half turn: the point through the corner and out the other side.
    return Point2D(2.0 * place.at.x - p.x, 2.0 * place.at.y - p.y);
}

void updateMirrorInstance(Entity& copy, const Entity& source, const MirrorPatternDef& def,
                          unsigned which)
{
    MirrorPlacement place;
    if (!mirrorPlacementFor(def, which, place)) return;

    copy.points.assign(source.points.begin(), source.points.end());
    copy.radius = source.radius;
    copy.majorRadius = source.majorRadius;
    copy.minorRadius = source.minorRadius;
    copy.sweepAngle = source.sweepAngle;
    copy.startAngle = source.startAngle;
    copy.ellipseRotation = source.ellipseRotation;

    // An edge neighbor is one reflection, done the way every reflection here
    // is done.
    if (!place.halfTurn) {
        reflectEntityInLine(copy, place.at, place.angleDeg);
        return;
    }

    // A corner: a rotation. The sweep keeps its direction; only where it
    // starts moves. Getting this wrong is invisible on a symmetric arc and
    // obvious on any other, which is why the two cases are separate.
    for (Point3& p : copy.points) {
        const Point2D m = mirrorPointThrough(Point2D(p.x, p.y), place);
        p.x = m.x;
        p.y = m.y;
    }
    if (source.type == EntityType::Arc) {
        copy.startAngle = hobbycad::normalizeAngle360(source.startAngle + 180.0);
    }
    if (source.type == EntityType::Ellipse) {
        copy.ellipseRotation = hobbycad::normalizeAngle360(source.ellipseRotation + 180.0);
    }
}

unsigned patternFlipAt(const std::vector<PatternInstanceFlip>& flips, int ix, int iy)
{
    for (const PatternInstanceFlip& f : flips)
        if (f.ix == ix && f.iy == iy) return f.flip;
    return PatternFlipNone;
}

void flipEntityAbout(Entity& e, const Point2D& pivot, unsigned flip, double frameDeg)
{
    // Each flip is a reflection, so both together are two, and the arc and
    // ellipse fixups compose on their own into the half turn.
    if (flip & PatternFlipHorizontal) reflectEntityInLine(e, pivot, frameDeg + 90.0);
    if (flip & PatternFlipVertical) reflectEntityInLine(e, pivot, frameDeg);
}

void reflectEntityInLine(Entity& e, const Point2D& linePoint, double lineAngleDeg)
{
    for (Point3& p : e.points) {
        const Point2D m = mirrorPointInLine(Point2D(p.x, p.y), linePoint, lineAngleDeg);
        p.x = m.x;
        p.y = m.y;
    }
    // A reflection reverses the direction a sweep runs, so the start moves
    // to where the end was. Same formula the group Mirror transform uses.
    if (e.type == EntityType::Arc) {
        e.startAngle = hobbycad::normalizeAngle360(
            2.0 * lineAngleDeg - e.startAngle - e.sweepAngle);
    }
    if (e.type == EntityType::Ellipse) {
        e.ellipseRotation = hobbycad::normalizeAngle360(2.0 * lineAngleDeg - e.ellipseRotation);
    }
}

// =====================================================================
//  Radial mirror
// =====================================================================

namespace {

/// The polar reading of a neighbor bit: which arc it crosses (+1 outer,
/// -1 inner, 0 none) and which ray (+1 the counter-clockwise one, -1 the
/// clockwise one, 0 none).
void radialParts(unsigned which, int& radial, int& angular)
{
    radial = 0;
    angular = 0;
    switch (which) {
    case MirrorE:  radial = +1; break;
    case MirrorW:  radial = -1; break;
    case MirrorN:  angular = +1; break;
    case MirrorS:  angular = -1; break;
    case MirrorNE: radial = +1; angular = +1; break;
    case MirrorNW: radial = -1; angular = +1; break;
    case MirrorSW: radial = -1; angular = -1; break;
    case MirrorSE: radial = +1; angular = -1; break;
    default: break;
    }
}

bool radialDefUsable(const RadialMirrorPatternDef& def)
{
    return def.innerRadius > 0.0 && def.outerRadius > def.innerRadius && def.sweep > 0.0;
}

/// The arc a radial neighbor crosses.
double radialArcRadius(const RadialMirrorPatternDef& def, int radial)
{
    return radial > 0 ? def.outerRadius : def.innerRadius;
}

/// The ray an angular neighbor crosses, as an angle in degrees.
double radialRayAngle(const RadialMirrorPatternDef& def, int angular)
{
    return angular > 0 ? def.startAngle + def.sweep : def.startAngle;
}

/// The rigid stand-in for crossing an arc: the line tangent to it at the
/// middle of the wedge.
void radialTangentLine(const RadialMirrorPatternDef& def, int radial, Point2D& at,
                       double& angleDeg)
{
    const double mid = def.startAngle + def.sweep / 2.0;
    const double r = radialArcRadius(def, radial);
    const double t = degreesToRadians(mid);
    at = Point2D(def.center.x + r * std::cos(t), def.center.y + r * std::sin(t));
    angleDeg = mid + 90.0;
}

/// Inversion in the circle of radius `r` about `c`. False at the center,
/// which it sends to infinity.
bool invertPoint(const Point2D& p, const Point2D& c, double r, Point2D& out)
{
    const double dx = p.x - c.x;
    const double dy = p.y - c.y;
    const double d2 = dx * dx + dy * dy;
    if (d2 < 1e-18) return false;
    const double k = (r * r) / d2;
    out = Point2D(c.x + k * dx, c.y + k * dy);
    return true;
}

/// An arc through three mapped points, with the sweep made positive the way
/// sketch arcs store it, or a line when the three are collinear. An
/// inversion reverses orientation, so the mapped arc often runs clockwise.
Entity arcOrLineThrough(int id, const Point2D& a, const Point2D& m, const Point2D& b)
{
    const std::optional<geometry::Arc> arc = geometry::arcFromThreePoints(a, m, b);
    if (!arc) return createLine(id, a, b);
    double start = arc->startAngle;
    double sweep = arc->sweepAngle;
    if (sweep < 0.0) {
        start += sweep;
        sweep = -sweep;
    }
    return createArc(id, arc->center, arc->radius, hobbycad::normalizeAngle360(start), sweep);
}

}  // namespace

namespace {

/// Sample every source densely enough that its reach from `center`, and the
/// angles it covers, are both seen: a circle's single stored point shows
/// neither. False, with `problem` set, when there is nothing to sample or
/// the center lies on the geometry.
bool sampleAround(const Point2D& center, const std::vector<Entity>& sources, double& minR,
                  double& maxR, std::vector<double>* angles, std::string* problem)
{
    bool any = false;
    for (const Entity& e : sources) {
        std::vector<Point2D> pts = tessellate(e, 64);
        for (const Point3& p : e.points) pts.push_back(Point2D(p.x, p.y));
        for (const Point2D& p : pts) {
            const double dx = p.x - center.x;
            const double dy = p.y - center.y;
            const double r = std::sqrt(dx * dx + dy * dy);
            if (r < 1e-9) {
                if (problem) *problem = "The center lies on the geometry being mirrored.";
                return false;
            }
            minR = any ? std::min(minR, r) : r;
            maxR = any ? std::max(maxR, r) : r;
            any = true;
            if (angles) {
                angles->push_back(
                    hobbycad::normalizeAngle360(radiansToDegrees(std::atan2(dy, dx))));
            }
        }
    }
    if (!any && problem) *problem = "There is no geometry to mirror.";
    return any;
}

}  // namespace

bool fitRadialMirrorCell(RadialMirrorPatternDef& def, const std::vector<Entity>& sources,
                         std::string* problem)
{
    const auto fail = [problem](const char* why) {
        if (problem) *problem = why;
        return false;
    };

    double minR = 0.0;
    double maxR = 0.0;
    std::vector<double> angles;
    if (!sampleAround(def.center, sources, minR, maxR, &angles, problem)) return false;

    // The smallest wedge covering every angle is the complement of the
    // largest gap between neighboring angles.
    std::sort(angles.begin(), angles.end());
    double gap = angles.front() + 360.0 - angles.back();
    double after = angles.front();
    for (std::size_t i = 1; i < angles.size(); ++i) {
        const double g = angles[i] - angles[i - 1];
        if (g > gap) {
            gap = g;
            after = angles[i];
        }
    }
    const double cover = 360.0 - gap;
    if (cover >= 180.0) {
        return fail("The center lies inside the geometry being mirrored; pick a center "
                    "outside it.");
    }

    // A little air on every side, so no owned edge sits ON the geometry,
    // where it could not be grabbed.
    const double depth = maxR - minR;
    const double pad = 0.05 * std::max(depth, 0.1 * minR);
    const double turnPad = std::max(1.0, 0.05 * cover);
    if (def.innerRadius <= 0.0) def.innerRadius = std::max(minR - pad, 0.5 * minR);
    if (def.outerRadius <= 0.0) def.outerRadius = maxR + pad;
    if (def.sweep <= 0.0) {
        def.startAngle = hobbycad::normalizeAngle360(after - turnPad);
        def.sweep = cover + 2.0 * turnPad;
    }
    if (problem) problem->clear();
    return true;
}

bool radialMirrorFromArc(RadialMirrorPatternDef& def, const Entity& arc,
                         const std::vector<Entity>& sources, std::string* problem)
{
    if ((arc.type != EntityType::Arc && arc.type != EntityType::Circle) || arc.points.empty()
        || arc.radius <= 0.0) {
        if (problem) *problem = "Only an arc or a circle can be a radial mirror's edge.";
        return false;
    }
    const double r = arc.radius;
    def.center = arc.points.front().xy();
    def.innerRadius = 0.0;
    def.outerRadius = 0.0;
    def.sweep = 0.0;
    if (!fitRadialMirrorCell(def, sources, problem)) return false;

    double minR = 0.0;
    double maxR = 0.0;
    sampleAround(def.center, sources, minR, maxR, nullptr, nullptr);
    if (maxR <= r + 1e-9) {
        // The geometry is inside the arc: it is the OUTER edge.
        def.axisEdge = MirrorEdgeRight;
        def.outerRadius = r;
        if (def.innerRadius >= r) def.innerRadius = 0.5 * r;
        def.neighbors = MirrorE;
    } else if (minR >= r - 1e-9) {
        // Outside it: the INNER edge.
        def.axisEdge = MirrorEdgeLeft;
        def.innerRadius = r;
        if (def.outerRadius <= r) def.outerRadius = 2.0 * r;
        def.neighbors = MirrorW;
    } else {
        if (problem)
            *problem = "The arc passes through the geometry, so it is neither edge of the "
                       "cell; pick one clear of it.";
        return false;
    }
    def.axisArcId = arc.id;
    if (problem) problem->clear();
    return true;
}

void followRadialMirrorReferences(RadialMirrorPatternDef& def, const Entity* arc,
                                  const Entity* point)
{
    if (def.axisArcId >= 0) {
        if (!arc || (arc->type != EntityType::Arc && arc->type != EntityType::Circle)
            || arc->points.empty() || arc->radius <= 0.0) {
            def.axisArcId = -1;
        } else {
            def.center = arc->points.front().xy();
            const double r = arc->radius;
            if (def.axisEdge == MirrorEdgeLeft) {
                const double ratio =
                    (def.innerRadius > 0.0) ? def.outerRadius / def.innerRadius : 2.0;
                def.innerRadius = r;
                if (def.outerRadius <= r) def.outerRadius = r * (ratio > 1.0 ? ratio : 2.0);
            } else {
                const double ratio =
                    (def.outerRadius > 0.0) ? def.innerRadius / def.outerRadius : 0.5;
                def.outerRadius = r;
                if (def.innerRadius >= r)
                    def.innerRadius = r * (ratio > 0.0 && ratio < 1.0 ? ratio : 0.5);
            }
        }
    }
    if (def.centerPointId >= 0) {
        if (!point || point->type != EntityType::Point || point->points.empty())
            def.centerPointId = -1;
        else
            def.center = point->points.front().xy();
    }
}

unsigned radialMirrorOwnedEdges(const RadialMirrorPatternDef& def)
{
    unsigned edges = mirrorEdgesNeeded(def.neighbors);
    if (def.axisArcId >= 0) edges &= ~(1u << def.axisEdge);
    return edges;
}

int arcCoincidentWithPoint(const Point2D& p, const std::vector<Entity>& all, double tolerance)
{
    for (const Entity& e : all) {
        if ((e.type != EntityType::Arc && e.type != EntityType::Circle) || e.points.empty())
            continue;
        const Point2D c = e.points.front().xy();
        const double d = std::hypot(p.x - c.x, p.y - c.y);
        if (d <= tolerance) return e.id;                        // on its center
        if (std::fabs(d - e.radius) > tolerance) continue;
        if (e.type == EntityType::Circle) return e.id;          // on the circle
        const double at = hobbycad::normalizeAngle360(
            radiansToDegrees(std::atan2(p.y - c.y, p.x - c.x)) - e.startAngle);
        if (at <= e.sweepAngle + 1e-9) return e.id;             // on the arc's sweep
    }
    return -1;
}

bool radialMirrorEdge(const RadialMirrorPatternDef& def, MirrorCellEdge edge, Entity& out)
{
    if (!radialDefUsable(def)) return false;

    // How far each edge reaches: across the neighbors that can lie on it.
    // A ray runs from the inward neighbor's inner reach to the outward
    // neighbor's outer reach, which an inversion puts at r1^2/r2 and
    // r2^2/r1, and a rigid reflection at the arc's mirror distance.
    const double r1 = def.innerRadius;
    const double r2 = def.outerRadius;
    const bool bends = deformsWith(def.deformation);
    const double inReach = bends ? r1 * r1 / r2 : std::max(0.0, 2.0 * r1 - r2);
    const double outReach = bends ? r2 * r2 / r1 : 2.0 * r2 - r1;

    switch (edge) {
    case MirrorEdgeRight:
    case MirrorEdgeLeft: {
        // The arc spans the wedge and the two beside it, as far as a turn.
        const double span = std::min(3.0 * def.sweep, 360.0);
        const double start = (span >= 360.0) ? 0.0 : def.startAngle - def.sweep;
        out = createArc(-1, def.center, edge == MirrorEdgeRight ? r2 : r1,
                        hobbycad::normalizeAngle360(start), span);
        break;
    }
    case MirrorEdgeTop:
    case MirrorEdgeBottom: {
        const double a = degreesToRadians(edge == MirrorEdgeTop ? def.startAngle + def.sweep
                                                                : def.startAngle);
        const Point2D u(std::cos(a), std::sin(a));
        out = createLine(-1,
                         Point2D(def.center.x + inReach * u.x, def.center.y + inReach * u.y),
                         Point2D(def.center.x + outReach * u.x, def.center.y + outReach * u.y));
        break;
    }
    }
    out.isConstruction = true;
    return true;
}

namespace {

bool radialMirrorPointWith(const RadialMirrorPatternDef& def, unsigned which, const Point2D& p,
                           Point2D& out, bool invert)
{
    if (!radialDefUsable(def)) return false;
    int radial = 0;
    int angular = 0;
    radialParts(which, radial, angular);
    if (radial == 0 && angular == 0) return false;

    Point2D q = p;
    if (radial != 0) {
        if (invert) {
            if (!invertPoint(q, def.center, radialArcRadius(def, radial), q)) return false;
        } else {
            Point2D at;
            double angleDeg = 0.0;
            radialTangentLine(def, radial, at, angleDeg);
            q = mirrorPointInLine(q, at, angleDeg);
        }
    }
    // The ray last. Rays pass through the center, so reflecting in one
    // commutes with an inversion about that center, and a deformed corner
    // is the same whichever edge is crossed first. The rigid corner is the
    // tangent reflection followed by the ray, which is the angular
    // neighbor's own tangent reflection applied to the angular neighbor.
    if (angular != 0) q = mirrorPointInLine(q, def.center, radialRayAngle(def, angular));
    out = q;
    return true;
}

}  // namespace

bool radialMirrorPoint(const RadialMirrorPatternDef& def, unsigned which, const Point2D& p,
                       Point2D& out)
{
    return radialMirrorPointWith(def, which, p, out, deformsWith(def.deformation));
}

bool radialMirrorInvertPoint(const RadialMirrorPatternDef& def, unsigned which,
                             const Point2D& p, Point2D& out)
{
    return radialMirrorPointWith(def, which, p, out, true);
}

void updateRadialMirrorInstance(Entity& copy, const Entity& source,
                                const RadialMirrorPatternDef& def, unsigned which)
{
    if (!radialDefUsable(def)) return;
    int radial = 0;
    int angular = 0;
    radialParts(which, radial, angular);
    if (radial == 0 && angular == 0) return;

    copy.points.assign(source.points.begin(), source.points.end());
    copy.radius = source.radius;
    copy.majorRadius = source.majorRadius;
    copy.minorRadius = source.minorRadius;
    copy.sweepAngle = source.sweepAngle;
    copy.startAngle = source.startAngle;
    copy.ellipseRotation = source.ellipseRotation;
    if (radial != 0) {
        Point2D at;
        double angleDeg = 0.0;
        radialTangentLine(def, radial, at, angleDeg);
        reflectEntityInLine(copy, at, angleDeg);
    }
    if (angular != 0) reflectEntityInLine(copy, def.center, radialRayAngle(def, angular));
}

DeformResult radialMirrorDeformed(const Entity& source, const RadialMirrorPatternDef& def,
                                  unsigned which, double tolerance, std::vector<Entity>& out)
{
    if (!radialDefUsable(def)) return DeformResult::Refused;
    int radial = 0;
    int angular = 0;
    radialParts(which, radial, angular);
    if (radial == 0 && angular == 0) return DeformResult::Refused;

    const double z = source.points.empty() ? 0.0 : source.points.front().z;
    const auto finish = [&](Entity e) {
        e.id = source.id;
        e.isConstruction = source.isConstruction;
        for (Point3& q : e.points) q.z = z;
        out.push_back(e);
    };

    // Across a ray alone nothing bends: a reflection keeps every type.
    if (radial == 0) {
        Entity copy = source;
        reflectEntityInLine(copy, def.center, radialRayAngle(def, angular));
        out.push_back(copy);
        return DeformResult::Exact;
    }

    const std::size_t before = out.size();
    bool ok = true;
    const auto map = [&](const Point2D& p) {
        Point2D q;
        if (!radialMirrorInvertPoint(def, which, p, q)) ok = false;
        return q;
    };
    // A segment or an arc goes to the arc (or segment) through the images of
    // its two ends and its middle: an inversion maps lines and circles to
    // lines and circles, and three points fix which one.
    const auto segment = [&](const Point2D& a, const Point2D& b) {
        const Point2D mid((a.x + b.x) / 2.0, (a.y + b.y) / 2.0);
        const Point2D ia = map(a);
        const Point2D im = map(mid);
        const Point2D ib = map(b);
        if (ok) finish(arcOrLineThrough(source.id, ia, im, ib));
    };
    const auto pointOnCircle = [](const Point2D& c, double r, double deg) {
        const double t = degreesToRadians(deg);
        return Point2D(c.x + r * std::cos(t), c.y + r * std::sin(t));
    };

    switch (source.type) {
    case EntityType::Point:
        if (source.points.empty()) return DeformResult::Refused;
        {
            const Point2D q = map(source.points.front().xy());
            if (ok) finish(createPoint(source.id, q));
        }
        break;
    case EntityType::Line:
        if (source.points.size() < 2) return DeformResult::Refused;
        segment(source.points[0].xy(), source.points[1].xy());
        break;
    case EntityType::Arc: {
        if (source.points.empty()) return DeformResult::Refused;
        const Point2D c = source.points.front().xy();
        const Point2D a = map(pointOnCircle(c, source.radius, source.startAngle));
        const Point2D m = map(pointOnCircle(c, source.radius,
                                            source.startAngle + source.sweepAngle / 2.0));
        const Point2D b = map(pointOnCircle(c, source.radius,
                                            source.startAngle + source.sweepAngle));
        if (ok) finish(arcOrLineThrough(source.id, a, m, b));
        break;
    }
    case EntityType::Circle: {
        if (source.points.empty()) return DeformResult::Refused;
        const Point2D c = source.points.front().xy();
        const std::optional<geometry::Arc> image = geometry::arcFromThreePoints(
            map(pointOnCircle(c, source.radius, 0.0)),
            map(pointOnCircle(c, source.radius, 120.0)),
            map(pointOnCircle(c, source.radius, 240.0)));
        // A circle through the center would map to a whole line.
        if (!ok || !image) {
            out.resize(before);
            return DeformResult::Refused;
        }
        finish(createCircle(source.id, image->center, image->radius));
        break;
    }
    case EntityType::Rectangle:
    case EntityType::Parallelogram:
    case EntityType::Polygon: {
        std::vector<Point2D> loop;
        Point2D quad[4];
        if (quadCorners(source, quad)) {
            loop.assign(quad, quad + 4);
        } else {
            loop = tessellate(source, tolerance);
            if (loop.size() > 1 && geometry::length(Point2D(loop.front().x - loop.back().x,
                                                            loop.front().y - loop.back().y))
                                       < 1e-9) {
                loop.pop_back();
            }
        }
        if (loop.size() < 2) return DeformResult::Refused;
        for (std::size_t i = 0; i < loop.size() && ok; ++i)
            segment(loop[i], loop[(i + 1) % loop.size()]);
        break;
    }
    default: {
        // No exact image: sampled and carried through as a spline. Outward,
        // an inversion stretches lengths by up to (r2/r1)^2, so the source is
        // sampled that much finer for the result to stay within tolerance.
        const double stretch = (radial > 0)
            ? (def.outerRadius / def.innerRadius) * (def.outerRadius / def.innerRadius)
            : 1.0;
        const std::vector<Point2D> poly = tessellate(source, tolerance / stretch);
        if (poly.size() < 2) return DeformResult::Refused;
        std::vector<Point2D> mapped;
        mapped.reserve(poly.size());
        for (const Point2D& q : poly) mapped.push_back(map(q));
        if (ok) finish(createSpline(source.id, mapped));
        if (ok) return DeformResult::Tessellated;
        break;
    }
    }

    if (!ok) {
        out.resize(before);
        return DeformResult::Refused;
    }
    return DeformResult::Exact;
}

RadialMirrorBuild radialMirrorInstances(const RadialMirrorPatternDef& def,
                                        const std::vector<Entity>& sources, double tolerance,
                                        const std::vector<PatternInstanceFlip>& flips,
                                        const Point2D* pivot)
{
    RadialMirrorBuild made;
    const Point2D about = pivot ? *pivot : patternSourceCenter(sources);
    // A key nobody registered is kept, but the neighbors are placed rigidly.
    const DeformMethod* method = findDeformMethod(def.deformation);
    made.unknownMethod = def.deforms() && !method;
    // The frame a flip is measured in: forward is counter-clockwise round
    // the center, as on a circular guide, so "right" points outward.
    const double frame = radiansToDegrees(std::atan2(about.y - def.center.y,
                                                     about.x - def.center.x));
    for (unsigned which : mirrorNeighborsOf(def.neighbors)) {
        const int index = mirrorNeighborIndex(which);
        const unsigned flip = patternFlipAt(flips, index, 0);
        for (const Entity& original : sources) {
            Entity source = original;
            flipEntityAbout(source, about, flip, frame);
            std::vector<Entity> pieces;
            if (method) {
                // Through whichever method the definition names (the built-in
                // "invert" by default), with this neighbor's context.
                DeformContext ctx;
                ctx.kind = PatternKind::RadialMirror;
                ctx.ix = index;
                ctx.flip = flip;
                ctx.pivot = about;
                ctx.tolerance = tolerance;
                ctx.radial = &def;
                ctx.neighbor = which;
                const DeformResult r = deformWithMethod(*method, ctx, source, pieces);
                if (r == DeformResult::Refused) {
                    made.pieces.clear();
                    made.refused = true;
                    return made;
                }
                if (r == DeformResult::Tessellated) made.tessellated = true;
            } else {
                Entity copy = source;
                updateRadialMirrorInstance(copy, source, def, which);
                pieces.push_back(copy);
            }
            for (Entity& piece : pieces) {
                piece.patternSourceId = source.id;
                piece.patternIx = index;
                piece.patternIy = 0;
                piece.patternFlatMaster = false;
                made.pieces.push_back(piece);
            }
        }
    }
    return made;
}

unsigned radialMirrorBitForKey(const std::string& key)
{
    if (key == "outward")                 return MirrorE;
    if (key == "outwardCounterclockwise") return MirrorNE;
    if (key == "counterclockwise")        return MirrorN;
    if (key == "inwardCounterclockwise")  return MirrorNW;
    if (key == "inward")                  return MirrorW;
    if (key == "inwardClockwise")         return MirrorSW;
    if (key == "clockwise")               return MirrorS;
    if (key == "outwardClockwise")        return MirrorSE;
    return MirrorNone;
}

}  // namespace sketch
}  // namespace hobbycad
