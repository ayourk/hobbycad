// =====================================================================
//  src/libhobbycad/sketch/properties.cpp — editing an entity property by name
//  SPDX-License-Identifier: GPL-3.0-only
//  Part of HobbyCAD (ayourk/hobbycad)
// =====================================================================

#include <hobbycad/sketch/properties.h>
#include <hobbycad/sketch/property_schema.h>
#include <hobbycad/geometry/utils.h>

#include <algorithm>
#include <cmath>

namespace hobbycad {
namespace sketch {

namespace {

const char* const kNumericProperties[] = {
    "radius", "diameter", "startAngle", "sweepAngle", "length", "width", "height",
    "sides", "majorRadius", "minorRadius", "ellipseRotation", "ellipseStart",
    "ellipseSweep", "fontSize", "textRotation",
    // Stored as flags but edited as 0 or 1, so a Flag row needs no separate
    // path in any front end.
    "bold", "italic",
    // A choice is its index, the same way.
};

PropertyEdit refused(PropertyProblem why)
{
    PropertyEdit edit;
    edit.problem = why;
    return edit;
}

PropertyEdit done()
{
    PropertyEdit edit;
    edit.changed = true;
    return edit;
}

}  // namespace

bool isNumericEntityProperty(const std::string& property)
{
    for (const char* name : kNumericProperties) if (property == name) return true;
    return false;
}

PropertyEdit setEntityNumber(Entity& e, const std::string& property, double value)
{
    if (!isNumericEntityProperty(property)) return refused(PropertyProblem::UnknownProperty);
    if (!std::isfinite(value)) return refused(PropertyProblem::NotANumber);

    if (property == "bold" || property == "italic") {
        if (e.type != EntityType::Text) return refused(PropertyProblem::UnknownProperty);
        const bool on = (value != 0.0);
        if (property == "bold") e.fontBold = on; else e.fontItalic = on;
        resyncTextHandle(e);
        return done();
    }
    if (property == "radius") {
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        e.radius = value;
        if (e.type == EntityType::Arc) resyncArcEndpoints(e);
        else if (e.type == EntityType::Circle) rescaleCircleToRadius(e, value);
        return done();
    }
    if (property == "diameter") {
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        const double r = value / 2.0;
        e.radius = r;
        if (e.type == EntityType::Arc) resyncArcEndpoints(e);
        else if (e.type == EntityType::Circle) rescaleCircleToRadius(e, r);
        return done();
    }
    if (property == "startAngle") {
        e.startAngle = value;
        resyncArcEndpoints(e);
        return done();
    }
    if (property == "sweepAngle") {
        e.sweepAngle = value;
        resyncArcEndpoints(e);
        return done();
    }
    if (property == "length") {
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        if (e.points.size() < 2) return refused(PropertyProblem::Degenerate);
        const Point2D p0(e.points[0]);
        const Point2D dir = Point2D(e.points[1]) - p0;
        const double cur = geometry::length(dir);
        if (cur <= geometry::kDegenerateLen) return refused(PropertyProblem::Degenerate);
        const Point2D p1 = p0 + dir * (value / cur);
        e.points[1] = Point3{p1.x, p1.y, 0.0};
        return done();
    }
    if (property == "width" && e.type == EntityType::Slot) {
        // A slot's width is across its rounded ends: twice its radius.
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        e.radius = value / 2.0;
        return done();
    }
    if (property == "width" || property == "height") {
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        if (e.points.size() < 2) return refused(PropertyProblem::Degenerate);
        if (property == "width") {
            const double sign = (e.points[1].x >= e.points[0].x) ? 1.0 : -1.0;
            e.points[1].x = e.points[0].x + sign * value;
        } else {
            const double sign = (e.points[1].y >= e.points[0].y) ? 1.0 : -1.0;
            e.points[1].y = e.points[0].y + sign * value;
        }
        return done();
    }
    if (property == "sides") {
        const int sides = static_cast<int>(value);
        if (sides < 3 || sides > 100) return refused(PropertyProblem::OutOfRange);
        e.sides = sides;
        return done();
    }
    if (property == "majorRadius" || property == "minorRadius"
        || property == "ellipseRotation" || property == "ellipseStart"
        || property == "ellipseSweep") {
        const bool radius = property == "majorRadius" || property == "minorRadius";
        if (radius && !geometry::isPositiveLength(value)) {
            return refused(PropertyProblem::NotPositive);
        }
        // The axis point an edit moves, so a solve can hold it where the
        // user put it.
        int moved = -1;
        if (property == "majorRadius") {
            e.majorRadius = value;
            moved = 1;
        } else if (property == "minorRadius") {
            e.minorRadius = value;
            moved = 2;
        } else if (property == "ellipseRotation") {
            e.ellipseRotation = value;
            moved = 1;
        } else if (property == "ellipseStart") {
            e.ellipseStart = value;
        } else {
            e.ellipseSweep = value;
        }
        // The axis points are what the solver sees; left alone they would
        // pull the numbers back on the next solve.
        syncEllipseAxisPoints(e);
        PropertyEdit edit = done();
        if (e.type == EntityType::Ellipse) edit.editedPointIndex = moved;
        return edit;
    }
    if (property == "fontSize") {
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        e.fontSize = value;
        resyncTextHandle(e);
        return done();
    }
    // textRotation
    e.textRotation = value;
    resyncTextHandle(e);
    return done();
}

PropertyEdit setEntityPoint(Entity& e, int index, const Point2D& p)
{
    if (index < 0 || index >= static_cast<int>(e.points.size())) return refused(PropertyProblem::NoSuchPoint);
    e.points[static_cast<size_t>(index)] = Point3{p.x, p.y, 0.0};
    resyncTextHandle(e);
    PropertyEdit edit = done();
    edit.editedPointIndex = index;
    return edit;
}

PropertyEdit setEntityText(Entity& e, const std::string& text)
{
    e.text = text;
    resyncTextHandle(e);
    return done();
}

PropertyEdit setEntityFontFamily(Entity& e, const std::string& family)
{
    if (e.type != EntityType::Text) return refused(PropertyProblem::UnknownProperty);
    e.fontFamily = family;
    // The rotation handle sits a couple of font heights out, and a different
    // family measures differently, so it is re-derived here as it is for the
    // text and the size.
    resyncTextHandle(e);
    return done();
}

PropertyEdit setEntityFieldText(Entity& e, const std::string& key,
                                const std::string& value)
{
    if (key == "fontFamily") return setEntityFontFamily(e, value);
    if (key == "text") return setEntityText(e, value);
    return refused(PropertyProblem::UnknownProperty);
}


// =====================================================================
//  Pattern properties
// =====================================================================

namespace {

const char* const kNumericPatternProperties[] = {
    "countX", "countY", "distanceX", "distanceY", "angle", "instanceAngle",
    // The two spacing flags, as 0 or 1: the panel ticks a box, but the
    // command line and the properties tree type a value, and they set the
    // same thing.
    "linkSpacing", "keepSpacingOnResize",
    // The choices, by index (PatternDirection, PatternDistance), and the
    // margins a span with margins leaves at each end.
    "directionX", "directionY", "distanceTypeX", "distanceTypeY", "marginX", "marginY",
};

}  // namespace

bool isNumericPatternProperty(const std::string& property)
{
    for (const char* name : kNumericPatternProperties) if (property == name) return true;
    return false;
}

double patternSpacingStep(double spacingAtStart, bool fine)
{
    const double base = std::max(std::fabs(spacingAtStart), 1.0);
    return base * (fine ? 0.01 : 0.05);
}

PropertyEdit stepPatternSpacing(RectPatternDef& def, bool alongX, bool alongY, double deltaX,
                                double deltaY)
{
    if (!alongX && !alongY) return refused(PropertyProblem::UnknownProperty);
    if (def.linkSpacing) {
        // One axis only: the lock carries the other. Stepping both would
        // move each of them twice.
        return alongX ? setPatternNumber(def, "distanceX", def.distanceX + deltaX)
                      : setPatternNumber(def, "distanceY", def.distanceY + deltaY);
    }
    PropertyEdit edit;
    if (alongX) {
        edit = setPatternNumber(def, "distanceX", def.distanceX + deltaX);
        if (edit.problem != PropertyProblem::None) return edit;
    }
    if (alongY) edit = setPatternNumber(def, "distanceY", def.distanceY + deltaY);
    return edit;
}

PropertyEdit setPatternNumber(RectPatternDef& def, const std::string& property, double value)
{
    if (!isNumericPatternProperty(property)) return refused(PropertyProblem::UnknownProperty);
    if (!std::isfinite(value)) return refused(PropertyProblem::NotANumber);

    if (property == "countX" || property == "countY") {
        // A count is whole and at least one: one means the original alone.
        const double rounded = std::floor(value + 0.5);
        if (rounded < 1.0) return refused(PropertyProblem::OutOfRange);
        int& target = (property == "countX") ? def.countX : def.countY;
        const int next = static_cast<int>(rounded);
        if (target == next) return done();
        target = next;
        return done();
    }

    // A distance is deliberately unbounded. Zero and negative values put
    // instances on top of each other, which is allowed: overlap is
    // advisory for rigid instances, and refused only when deformation is
    // on: a decision that belongs to the caller, not here.
    // With the spacings linked, moving one moves the other at the ratio
    // captured when the lock went on, so the grid keeps its proportions.
    if (property == "distanceX") {
        def.distanceX = value;
        if (def.linkSpacing) def.distanceY = value * def.spacingRatio;
        return done();
    }
    if (property == "distanceY") {
        def.distanceY = value;
        if (def.linkSpacing && std::fabs(def.spacingRatio) > 1e-12)
            def.distanceX = value / def.spacingRatio;
        return done();
    }
    if (property == "angle") { def.angle = value; return done(); }
    if (property == "instanceAngle") { def.instanceAngle = value; return done(); }
    if (property == "linkSpacing") {
        // The ratio is captured as the lock goes on, so engaging it never
        // moves anything: only later edits are tied together.
        def.linkSpacing = value != 0.0;
        if (def.linkSpacing && std::fabs(def.distanceX) > 1e-12)
            def.spacingRatio = def.distanceY / def.distanceX;
        return done();
    }
    if (property == "keepSpacingOnResize") {
        def.keepSpacingOnResize = value != 0.0;
        return done();
    }
    if (property == "directionX" || property == "directionY"
        || property == "distanceTypeX" || property == "distanceTypeY") {
        // Both enums hold three values, so one range check serves the four.
        const double rounded = std::floor(value + 0.5);
        if (rounded != value || rounded < 0.0 || rounded > 2.0)
            return refused(PropertyProblem::OutOfRange);
        const int which = static_cast<int>(rounded);
        if (property == "directionX") def.directionX = static_cast<PatternDirection>(which);
        else if (property == "directionY") def.directionY = static_cast<PatternDirection>(which);
        else if (property == "distanceTypeX") def.distanceTypeX = static_cast<PatternDistance>(which);
        else def.distanceTypeY = static_cast<PatternDistance>(which);
        return done();
    }
    // A margin is unbounded like a distance: one wider than half the span
    // is the person's choice, and the regeneration says what it made of it.
    if (property == "marginX") { def.marginX = value; return done(); }
    if (property == "marginY") { def.marginY = value; return done(); }

    return refused(PropertyProblem::UnknownProperty);
}


namespace {

const char* const kNumericCircPatternProperties[] = {
    "count", "radius", "totalAngle", "startAngle", "instanceAngle",
    // The orbit center, and whether it is pinned there or follows the source.
    "centerX", "centerY", "centerPinned",
};

// No "count": on a path the geometry decides how many instances there are.
const char* const kNumericPathPatternProperties[] = {
    "spacing", "instanceAngle", "tessellation", "tolerance",
};

}  // namespace

bool isNumericCircPatternProperty(const std::string& property)
{
    for (const char* name : kNumericCircPatternProperties)
        if (property == name) return true;
    return false;
}

bool isNumericPathPatternProperty(const std::string& property)
{
    for (const char* name : kNumericPathPatternProperties)
        if (property == name) return true;
    return false;
}

bool isNumericMirrorPatternProperty(const std::string& property)
{
    return property == "angle" || property == "halfWidth" || property == "halfHeight";
}

PropertyEdit setMirrorPatternNumber(MirrorPatternDef& def, const std::string& property,
                                    double value)
{
    if (!isNumericMirrorPatternProperty(property))
        return refused(PropertyProblem::UnknownProperty);
    if (!std::isfinite(value)) return refused(PropertyProblem::NotANumber);
    if (property == "angle") {
        // Deliberately unbounded: an angle of 190 is an angle of 10 with the
        // cell turned the other way, and neither is a mistake.
        def.angle = value;
        return done();
    }
    // A half-extent of zero or less puts the mirror line through the source,
    // which reflects it onto itself: a copy nobody can see.
    if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
    if (property == "halfWidth") def.halfWidth = value; else def.halfHeight = value;
    return done();
}

PropertyEdit setGroupPatternNumber(Group& group, const std::string& property, double value)
{
    switch (group.patternKind) {
    case PatternKind::Circular:
        return setCircPatternNumber(group.circPattern, property, value);
    case PatternKind::Path:
        return setPathPatternNumber(group.pathPattern, property, value);
    case PatternKind::Mirror:
        return setMirrorPatternNumber(group.mirrorPattern, property, value);
    case PatternKind::RadialMirror:
        return setRadialMirrorPatternNumber(group.radialMirrorPattern, property, value);
    case PatternKind::Rectangular:
        break;
    }
    return setPatternNumber(group.pattern, property, value);
}

bool isNumericRadialMirrorPatternProperty(const std::string& property)
{
    return property == "centerX" || property == "centerY" || property == "innerRadius"
        || property == "outerRadius" || property == "startAngle" || property == "sweep";
}

PropertyEdit setRadialMirrorPatternNumber(RadialMirrorPatternDef& def,
                                          const std::string& property, double value)
{
    if (!isNumericRadialMirrorPatternProperty(property))
        return refused(PropertyProblem::UnknownProperty);
    if (!std::isfinite(value)) return refused(PropertyProblem::NotANumber);
    if (property == "centerX") { def.center.x = value; return done(); }
    if (property == "centerY") { def.center.y = value; return done(); }
    if (property == "startAngle") { def.startAngle = value; return done(); }
    if (property == "sweep") {
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        if (value > 360.0) return refused(PropertyProblem::OutOfRange);
        def.sweep = value;
        return done();
    }
    // The radii keep their order: an inner arc outside the outer one leaves
    // no cell between them, and an inner radius of zero puts the center in
    // the cell, where an inversion has no answer.
    if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
    if (property == "innerRadius") {
        if (value >= def.outerRadius) return refused(PropertyProblem::OutOfRange);
        def.innerRadius = value;
    } else {
        if (value <= def.innerRadius) return refused(PropertyProblem::OutOfRange);
        def.outerRadius = value;
    }
    return done();
}

PropertyEdit setPathPatternNumber(PathPatternDef& def, const std::string& property, double value)
{
    if (!isNumericPathPatternProperty(property)) return refused(PropertyProblem::UnknownProperty);
    if (!std::isfinite(value)) return refused(PropertyProblem::NotANumber);

    if (property == "spacing") {
        // Zero would stack every instance in one place, which is not a choice
        // anyone is making on purpose. A NEGATIVE spacing is allowed, like
        // everywhere else in this feature: it runs the walk the other way and
        // overlap is a person's call.
        if (std::fabs(value) < 1e-9) return refused(PropertyProblem::NotPositive);
        def.spacing = value;
        return done();
    }
    if (property == "instanceAngle") { def.instanceAngle = value; return done(); }
    if (property == "tessellation" || property == "tolerance") {
        // Both change the RESULT rather than decorating it (how finely the
        // guide is sampled, and how close two endpoints must be to count as
        // joined) so neither may be zero or negative.
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        if (property == "tessellation") def.tessellation = value; else def.tolerance = value;
        return done();
    }

    return refused(PropertyProblem::UnknownProperty);
}

PropertyEdit setCircPatternNumber(CircPatternDef& def, const std::string& property, double value)
{
    if (!isNumericCircPatternProperty(property)) return refused(PropertyProblem::UnknownProperty);
    if (!std::isfinite(value)) return refused(PropertyProblem::NotANumber);

    if (property == "count") {
        const double rounded = std::floor(value + 0.5);
        if (rounded < 1.0) return refused(PropertyProblem::OutOfRange);
        def.count = static_cast<int>(rounded);
        return done();
    }
    if (property == "radius") {
        // A guide of no radius has nowhere to put an instance.
        if (!geometry::isPositiveLength(value)) return refused(PropertyProblem::NotPositive);
        def.radius = value;
        return done();
    }
    // The angles are deliberately unbounded: a negative sweep runs the other
    // way round the guide, which is a choice rather than a mistake.
    if (property == "totalAngle") { def.totalAngle = value; return done(); }
    if (property == "startAngle") { def.startAngle = value; return done(); }
    if (property == "instanceAngle") { def.instanceAngle = value; return done(); }
    // Moving the center pins it: a person who has said where the middle goes
    // does not want it to walk off with the source.
    if (property == "centerX" || property == "centerY") {
        if (property == "centerX") def.center.x = value; else def.center.y = value;
        def.hasCenter = true;
        return done();
    }
    if (property == "centerPinned") {
        // Unpinned, the next regeneration puts the center back where the
        // source rides the guide.
        def.hasCenter = value != 0.0;
        return done();
    }

    return refused(PropertyProblem::UnknownProperty);
}

}  // namespace sketch
}  // namespace hobbycad
