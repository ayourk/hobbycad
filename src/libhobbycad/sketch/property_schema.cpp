// =====================================================================
//  src/libhobbycad/sketch/property_schema.cpp — what a properties sheet
//  shows for an entity
//  SPDX-License-Identifier: GPL-3.0-only
//  Part of HobbyCAD (ayourk/hobbycad)
// =====================================================================

#include <hobbycad/sketch/property_schema.h>

#include <hobbycad/sketch/deform.h>

#include <hobbycad/geometry/utils.h>
#include <hobbycad/translate.h>

#include <cmath>
#include <limits>

namespace hobbycad {
namespace sketch {

namespace {

/// Every label, named here so the code below reads by meaning.
enum Label {
    Position, Start, End, CornerN, Center, CenterN, MajorAxis, MinorAxis,
    HandleDerived, PointN, Length, Width, Height, Radius, Diameter,
    StartAngle, SweepAngle, Sides, MajorRadius, MinorRadius, ControlPoints,
    TextLabel, FontSize, Rotation,
    // Pattern. Appended so the values above keep their indices.
    CountAcross, CountUp, SpacingAcross, SpacingUp, PatternAngle, InstanceAngle,
    PatternCount, GuideRadius, SweptAngle, FirstAngle,
    LinkSpacing, KeepSpacing, CenterPinned, Deformation, PathSpacing, Sampling, JoinTolerance,
    FontFamily, FontBold, FontItalic,
    MirrorAngle, CellHalfWidth, CellHalfHeight,
    MirrorNorth, MirrorNorthEast, MirrorEast, MirrorSouthEast,
    MirrorSouth, MirrorSouthWest, MirrorWest, MirrorNorthWest,
    CenterX, CenterY, InnerRadius, OuterRadius,
    MirrorOutward, MirrorOutwardCcw, MirrorCcw, MirrorInwardCcw,
    MirrorInward, MirrorInwardCw, MirrorCw, MirrorOutwardCw,
    InstanceFlip, InstanceSuppressed, FlipNone, FlipHorizontal, FlipVertical, FlipBoth,
    InstanceIndex, DeformNone,
    Justification, LineSpacing, LetterSpacing, FirstLineIndent,
    JustifyLeft, JustifyCenter, JustifyRight, JustifyFull, JustifyAll,
    FrameMargin, VerticalAlignment, FitToFrame, AlignTop, AlignMiddle, AlignBottom,
    FitWidth, FitHeight, FitBoth, FitProportional,
    PathOffset, PathShift, PathReverse,
    DirectionAcross, DirectionUp, DistanceTypeAcross, DistanceTypeUp, MarginAcross, MarginUp,
    DirRightward, DirLeftward, DirCentered, DirUpward, DirDownward,
    DistSpacing, DistExtent, DistSpanMargins,
};

/// The labels, in Label order, marked for extraction one per line (the
/// extraction tool needs the context written out at each).
const char* const kLabels[] = {
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Position"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Start"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "End"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Corner %1"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Center"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Center %1"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Major axis"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Minor axis"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Handle (derived)"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Point %1"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Length"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Width"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Height"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Radius"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Diameter"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Start Angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Sweep Angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Sides"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Major Radius"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Minor Radius"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Control Points"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Text"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Font Size"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Rotation"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Count across"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Count up"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Spacing across"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Spacing up"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Pattern angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Instance angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Count"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Guide radius"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Swept angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "First angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Link spacings"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Keep spacing when resized"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Center pinned"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Deformation"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Spacing along path"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Path sampling"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Join tolerance"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Font"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Bold"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Italic"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror angle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Cell half width"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Cell half height"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror north"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror north-east"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror east"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror south-east"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror south"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror south-west"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror west"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror north-west"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Center X"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Center Y"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Inner radius"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Outer radius"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror outward"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror outward, counterclockwise"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror counterclockwise"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror inward, counterclockwise"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror inward"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror inward, clockwise"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror clockwise"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Mirror outward, clockwise"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Flip"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Suppressed"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "No flip"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Horizontal"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Vertical"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Both"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Instance index"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "None"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Justification"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Line spacing"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Letter spacing"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "First-line indent"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Left"),
    // Not "Center": that text is already a point's label ("center point").
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Centered"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Right"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Justify"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Justify all"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Frame margin"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Vertical alignment"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Fit to frame"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Top"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Middle"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Bottom"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Fit width"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Fit height"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Stretch to fill"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Fit proportionally"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Offset from path"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Start along path"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Reverse path"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Direction across"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Direction up"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Distance type across"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Distance type up"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Margin across"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Margin up"),
    // Not "Right", "Left" and "Centered": those are text justification
    // here, and translate as alignment.
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Rightward"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Leftward"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Centered on source"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Upward"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Downward"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Spacing"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Total extent"),
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Span with margins"),
};

FieldLabel label(Label which, int number = 0)
{
    return FieldLabel{kLabels[which], number};
}

PropertyField pointField(const Entity& e, int index, bool editable)
{
    PropertyField f;
    f.key = "point" + std::to_string(index);
    f.kind = FieldKind::Point;
    f.label = pointLabels(e)[static_cast<std::size_t>(index)];
    f.pointIndex = index;
    f.editable = editable;
    return f;
}

PropertyField numberField(const char* key, FieldKind kind, Label which)
{
    PropertyField f;
    f.key = key;
    f.kind = kind;
    f.label = label(which);
    f.editable = true;
    return f;
}

/// A readout: shown, never edited, and with no setter behind it.
PropertyField readout(FieldKind kind, Label which)
{
    PropertyField f;
    f.kind = kind;
    f.label = label(which);
    return f;
}

bool isConic(const Entity& e)
{
    return e.type == EntityType::Spline && e.conicRho > 0.0 && e.points.size() == 4;
}

}  // namespace

const char* propertyLabelContext()
{
    return "hobbycad::SketchProperties";
}

const char* entityTypeContext()
{
    return "hobbycad::SketchEntity";
}

std::vector<FieldLabel> pointLabels(const Entity& e)
{
    std::vector<FieldLabel> known;
    switch (e.type) {
    case EntityType::Point:
    case EntityType::Text:
        known = {label(Position)};
        break;
    case EntityType::Line:
        known = {label(Start), label(End)};
        break;
    case EntityType::Rectangle:
    case EntityType::Parallelogram:
        for (std::size_t i = 0; i < e.points.size(); ++i) {
            known.push_back(label(CornerN, static_cast<int>(i) + 1));
        }
        break;
    case EntityType::Circle:
    case EntityType::Polygon:
        known = {label(Center)};
        break;
    case EntityType::Arc:
        known = {label(Center), label(Start), label(End)};
        break;
    case EntityType::Slot:
        known = {label(CenterN, 1), label(CenterN, 2)};
        break;
    case EntityType::Ellipse:
        // The axes are real points, so they are named for what they are.
        known = {label(Center), label(MajorAxis), label(MinorAxis)};
        break;
    case EntityType::Spline:
        // A conic's inner control points follow from rho and the apex.
        if (isConic(e)) {
            known = {label(Start), label(HandleDerived), label(HandleDerived), label(End)};
        }
        break;
    case EntityType::Dimension:
        break;
    }
    std::vector<FieldLabel> out;
    for (std::size_t i = 0; i < e.points.size(); ++i) {
        out.push_back(i < known.size() ? known[i] : label(PointN, static_cast<int>(i) + 1));
    }
    return out;
}

std::vector<PropertyField> entityGeometryFields(const Entity& e)
{
    std::vector<PropertyField> out;
    const std::size_t n = e.points.size();
    switch (e.type) {
    case EntityType::Point:
        if (n >= 1) out.push_back(pointField(e, 0, true));
        break;
    case EntityType::Line:
        if (n >= 2) {
            out.push_back(pointField(e, 0, true));
            out.push_back(pointField(e, 1, true));
            out.push_back(numberField("length", FieldKind::Length, Length));
        }
        break;
    case EntityType::Rectangle:
    case EntityType::Parallelogram:
        if (n >= 4) {
            // Four stored corners (turned, or a parallelogram): width and
            // height describe only an axis-aligned rectangle.
            for (int i = 0; i < 4; ++i) out.push_back(pointField(e, i, false));
        } else if (n >= 2) {
            out.push_back(pointField(e, 0, false));
            out.push_back(pointField(e, 1, false));
            out.push_back(numberField("width", FieldKind::Length, Width));
            out.push_back(numberField("height", FieldKind::Length, Height));
        }
        break;
    case EntityType::Circle:
        if (n >= 1) {
            out.push_back(pointField(e, 0, true));
            out.push_back(numberField("radius", FieldKind::Length, Radius));
            out.push_back(numberField("diameter", FieldKind::Length, Diameter));
        }
        break;
    case EntityType::Arc:
        if (n >= 1) {
            out.push_back(pointField(e, 0, false));
            out.push_back(numberField("radius", FieldKind::Length, Radius));
            out.push_back(numberField("startAngle", FieldKind::Angle, StartAngle));
            out.push_back(numberField("sweepAngle", FieldKind::Angle, SweepAngle));
        }
        break;
    case EntityType::Polygon:
        if (n >= 1) {
            out.push_back(pointField(e, 0, true));
            out.push_back(numberField("sides", FieldKind::Count, Sides));
            out.push_back(numberField("radius", FieldKind::Length, Radius));
        }
        break;
    case EntityType::Slot:
        if (n >= 2) {
            out.push_back(pointField(e, 0, true));
            out.push_back(pointField(e, 1, true));
            out.push_back(readout(FieldKind::Length, Length));
            out.push_back(numberField("width", FieldKind::Length, Width));
        }
        break;
    case EntityType::Ellipse:
        if (n >= 1) {
            out.push_back(pointField(e, 0, true));
            out.push_back(numberField("majorRadius", FieldKind::Length, MajorRadius));
            out.push_back(numberField("minorRadius", FieldKind::Length, MinorRadius));
        }
        break;
    case EntityType::Spline:
        if (n >= 1) {
            out.push_back(readout(FieldKind::Count, ControlPoints));
            const bool conic = isConic(e);
            for (std::size_t i = 0; i < n; ++i) {
                const bool derived = conic && (i == 1 || i == 2);
                out.push_back(pointField(e, static_cast<int>(i), !derived));
            }
        }
        break;
    case EntityType::Text:
        if (n >= 1) {
            out.push_back(pointField(e, 0, true));
            PropertyField text;
            text.key = "text";
            text.kind = FieldKind::Text;
            text.label = label(TextLabel);
            text.editable = true;
            out.push_back(text);
            out.push_back(numberField("fontSize", FieldKind::Length, FontSize));
            // The font, bold and italic existed on the entity and the
            // renderer used them, but nothing could SET them: rendered but
            // unreachable. These three rows are what make them reachable.
            PropertyField family;
            family.key = "fontFamily";
            family.kind = FieldKind::Text;
            family.label = label(FontFamily);
            family.editable = true;
            out.push_back(family);
            out.push_back(numberField("bold", FieldKind::Flag, FontBold));
            out.push_back(numberField("italic", FieldKind::Flag, FontItalic));
            out.push_back(numberField("textRotation", FieldKind::Angle, Rotation));
        }
        break;
    case EntityType::Dimension:
        break;
    }
    return out;
}

double fieldNumber(const Entity& e, const PropertyField& field)
{
    const double none = std::numeric_limits<double>::quiet_NaN();
    if (field.kind == FieldKind::Point || field.kind == FieldKind::Text) return none;
    const bool twoPoints = e.points.size() >= 2;
    const double span =
        twoPoints ? geometry::length(Point2D(e.points[1]) - Point2D(e.points[0])) : 0.0;
    const std::string& k = field.key;
    if (k.empty()) {
        // Readouts: a slot's center-to-center length, a spline's point count.
        if (e.type == EntityType::Slot) return span;
        if (e.type == EntityType::Spline) return static_cast<double>(e.points.size());
        return none;
    }
    if (k == "length") return span;
    if (k == "width") {
        if (e.type == EntityType::Slot) return e.radius * 2.0;
        return twoPoints ? std::fabs(e.points[1].x - e.points[0].x) : none;
    }
    if (k == "height") return twoPoints ? std::fabs(e.points[1].y - e.points[0].y) : none;
    if (k == "radius") return e.radius;
    if (k == "diameter") return e.radius * 2.0;
    if (k == "startAngle") return e.startAngle;
    if (k == "sweepAngle") return e.sweepAngle;
    if (k == "sides") return static_cast<double>(e.sides);
    if (k == "majorRadius") return e.majorRadius;
    if (k == "minorRadius") return e.minorRadius;
    if (k == "ellipseRotation") return e.ellipseRotation;
    if (k == "ellipseStart") return e.ellipseStart;
    if (k == "ellipseSweep") return e.ellipseSweep;
    if (k == "fontSize") return e.fontSize;
    if (k == "bold") return e.fontBold ? 1.0 : 0.0;
    if (k == "italic") return e.fontItalic ? 1.0 : 0.0;
    if (k == "textRotation") return e.textRotation;
    return none;
}

int fieldDrivingPoint(const Entity& e, const PropertyField& field)
{
    if (e.type != EntityType::Ellipse) return -1;
    // A Distance to axis point 1 owns the major radius, to point 2 the minor.
    if (field.key == "majorRadius") return 1;
    if (field.key == "minorRadius") return 2;
    return -1;
}


std::vector<PropertyField> patternFields(const RectPatternDef& def)
{
    // A count reads "per side" when its axis is symmetric, but the label
    // stays the same: the direction row beside it says which it is, and a
    // second set of labels would be one more thing to keep in step.
    // Each axis reads count, distance, what the distance measures, its
    // margin (only while that is a span with margins: elsewhere it does
    // nothing) and which way the axis runs.
    std::vector<PropertyField> out;
    out.push_back(numberField("countX", FieldKind::Count, CountAcross));
    out.push_back(numberField("distanceX", FieldKind::Length, SpacingAcross));
    out.push_back(numberField("distanceTypeX", FieldKind::Choice, DistanceTypeAcross));
    if (def.distanceTypeX == PatternDistance::SpanWithMargin)
        out.push_back(numberField("marginX", FieldKind::Length, MarginAcross));
    out.push_back(numberField("directionX", FieldKind::Choice, DirectionAcross));
    out.push_back(numberField("countY", FieldKind::Count, CountUp));
    out.push_back(numberField("distanceY", FieldKind::Length, SpacingUp));
    out.push_back(numberField("distanceTypeY", FieldKind::Choice, DistanceTypeUp));
    if (def.distanceTypeY == PatternDistance::SpanWithMargin)
        out.push_back(numberField("marginY", FieldKind::Length, MarginUp));
    out.push_back(numberField("directionY", FieldKind::Choice, DirectionUp));
    out.push_back(numberField("angle", FieldKind::Angle, PatternAngle));
    out.push_back(numberField("instanceAngle", FieldKind::Angle, InstanceAngle));
    // The spacing lock existed as an option with no row anywhere, so it was
    // unreachable outside the command line until the Flag kind gave it one.
    out.push_back(numberField("linkSpacing", FieldKind::Flag, LinkSpacing));
    out.push_back(numberField("keepSpacingOnResize", FieldKind::Flag, KeepSpacing));
    return out;
}

double patternFieldNumber(const RectPatternDef& def, const PropertyField& field)
{
    if (field.key == "countX") return def.countX;
    if (field.key == "countY") return def.countY;
    if (field.key == "distanceX") return def.distanceX;
    if (field.key == "distanceY") return def.distanceY;
    if (field.key == "angle") return def.angle;
    if (field.key == "instanceAngle") return def.instanceAngle;
    if (field.key == "linkSpacing") return def.linkSpacing ? 1.0 : 0.0;
    if (field.key == "keepSpacingOnResize") return def.keepSpacingOnResize ? 1.0 : 0.0;
    if (field.key == "distanceTypeX") return static_cast<double>(def.distanceTypeX);
    if (field.key == "distanceTypeY") return static_cast<double>(def.distanceTypeY);
    if (field.key == "marginX") return def.marginX;
    if (field.key == "marginY") return def.marginY;
    if (field.key == "directionX") return static_cast<double>(def.directionX);
    if (field.key == "directionY") return static_cast<double>(def.directionY);
    return std::numeric_limits<double>::quiet_NaN();
}


std::vector<PropertyField> circPatternFields(const CircPatternDef& def)
{
    std::vector<PropertyField> out;
    out.push_back(numberField("count", FieldKind::Count, PatternCount));
    out.push_back(numberField("radius", FieldKind::Length, GuideRadius));
    // Where the pattern orbits. Shown even while it is derived, because a
    // person needs to see where the middle IS before deciding to move it;
    // typing in either row pins it there.
    out.push_back(numberField("centerX", FieldKind::Length, CenterX));
    out.push_back(numberField("centerY", FieldKind::Length, CenterY));
    out.push_back(numberField("centerPinned", FieldKind::Flag, CenterPinned));
    out.push_back(numberField("totalAngle", FieldKind::Angle, SweptAngle));
    // The angle the sweep begins at only says something on a guide with
    // ends; on a full circle every start looks the same.
    if (std::fabs(def.totalAngle) < 360.0) {
        out.push_back(numberField("startAngle", FieldKind::Angle, FirstAngle));
    }
    out.push_back(numberField("instanceAngle", FieldKind::Angle, InstanceAngle));
    // Deformation bends each copy to follow the guide, so it says nothing
    // unless the copies are following the guide in the first place. Leaving
    // the row out off Tangent beats showing a control that would be refused:
    // the panel then never offers a contradiction.
    if (def.orientation == PatternInstanceOrientation::Tangent) {
        out.push_back(numberField("deformation", FieldKind::Choice, Deformation));
    }
    return out;
}

std::vector<PropertyField> pathPatternFields(const PathPatternDef& def)
{
    std::vector<PropertyField> out;
    // No count row: the path's extent decides how many instances exist, so a
    // count would be a control that cannot do anything.
    out.push_back(numberField("spacing", FieldKind::Length, PathSpacing));
    out.push_back(numberField("instanceAngle", FieldKind::Angle, InstanceAngle));
    // Same rule as the circular kind: deformation only says something
    // alongside Tangent, so off Tangent the row is not offered at all.
    if (def.orientation == PatternInstanceOrientation::Tangent) {
        out.push_back(numberField("deformation", FieldKind::Choice, Deformation));
    }
    // These two change the RESULT rather than decorating it, so they are
    // shown rather than buried: how finely the guide is sampled, and how
    // close two endpoints must be to count as joined. The second is the
    // usability trap here: geometry that only LOOKS joined.
    out.push_back(numberField("tessellation", FieldKind::Length, Sampling));
    out.push_back(numberField("tolerance", FieldKind::Length, JoinTolerance));
    return out;
}

std::string entityFieldText(const Entity& e, const PropertyField& field)
{
    if (field.key == "fontFamily") return e.fontFamily;
    return e.text;
}

std::vector<PropertyField> mirrorPatternFields(const MirrorPatternDef& def)
{
    (void)def;
    std::vector<PropertyField> out;
    // Where each axis SITS is edited by dragging its line, which is real
    // construction geometry the pattern owns: that is the whole reason for
    // owning lines rather than storing numbers. What is left here is the
    // cell those lines bound, and the angle of the whole grid.
    out.push_back(numberField("halfWidth", FieldKind::Length, CellHalfWidth));
    out.push_back(numberField("halfHeight", FieldKind::Length, CellHalfHeight));
    out.push_back(numberField("angle", FieldKind::Angle, MirrorAngle));
    // One row per direction the King can go, so they are ticked rather than
    // spelled. Listed clockwise from north, which is how a person reads a
    // compass, even though the INDEX runs counter-clockwise from east to
    // follow the angle.
    out.push_back(numberField("north", FieldKind::Flag, MirrorNorth));
    out.push_back(numberField("northEast", FieldKind::Flag, MirrorNorthEast));
    out.push_back(numberField("east", FieldKind::Flag, MirrorEast));
    out.push_back(numberField("southEast", FieldKind::Flag, MirrorSouthEast));
    out.push_back(numberField("south", FieldKind::Flag, MirrorSouth));
    out.push_back(numberField("southWest", FieldKind::Flag, MirrorSouthWest));
    out.push_back(numberField("west", FieldKind::Flag, MirrorWest));
    out.push_back(numberField("northWest", FieldKind::Flag, MirrorNorthWest));
    return out;
}

double mirrorPatternFieldNumber(const MirrorPatternDef& def, const PropertyField& field)
{
    if (field.key == "angle") return def.angle;
    if (field.key == "halfWidth") return def.halfWidth;
    if (field.key == "halfHeight") return def.halfHeight;
    const unsigned bit = mirrorBitForKey(field.key);
    if (bit != MirrorNone) return (def.neighbors & bit) ? 1.0 : 0.0;
    return std::numeric_limits<double>::quiet_NaN();
}

std::vector<PropertyField> patternInstanceFields()
{
    // The index first, read-only: it is how the instance is named anywhere
    // else, the command line's "pattern instance" included.
    PropertyField index = readout(FieldKind::Text, InstanceIndex);
    index.key = "index";
    return {index,
            numberField("flip", FieldKind::Choice, InstanceFlip),
            numberField("suppressed", FieldKind::Flag, InstanceSuppressed)};
}

std::vector<std::string> choiceKeys(const std::string& key, PatternKind kind)
{
    // Rigid first, then every method registered for the kind: a plug-in's
    // method shows up here with no change to any panel.
    if (key == "deformation") {
        std::vector<std::string> keys{std::string()};
        for (const DeformMethod* m : deformMethodsFor(kind)) keys.push_back(m->key);
        return keys;
    }
    // The command line's words for a direction, shorter than the labels.
    if (key == "directionX") return {"right", "left", "centered"};
    if (key == "directionY") return {"up", "down", "centered"};
    return {};
}

std::vector<FieldLabel> choiceLabels(const std::string& key, PatternKind kind)
{
    // In PatternFlip order, so the index is the value.
    if (key == "flip")
        return {label(FlipNone), label(FlipHorizontal), label(FlipVertical), label(FlipBoth)};
    if (key == "valign") return {label(AlignTop), label(AlignMiddle), label(AlignBottom)};
    // In PatternDirection order. Named as the axes read at a pattern angle
    // of 0, the way the count and spacing rows already are: the first axis
    // runs right, the second up.
    if (key == "directionX") return {label(DirRightward), label(DirLeftward), label(DirCentered)};
    if (key == "directionY") return {label(DirUpward), label(DirDownward), label(DirCentered)};
    // In PatternDistance order.
    if (key == "distanceTypeX" || key == "distanceTypeY")
        return {label(DistSpacing), label(DistExtent), label(DistSpanMargins)};
    if (key == "fit")
        return {label(DeformNone), label(FitWidth), label(FitHeight), label(FitBoth),
                label(FitProportional)};
    // In TextJustify order, so the index is the value.
    if (key == "justify")
        return {label(JustifyLeft), label(JustifyCenter), label(JustifyRight), label(JustifyFull),
                label(JustifyAll)};
    if (key == "deformation") {
        std::vector<FieldLabel> labels{label(DeformNone)};
        for (const DeformMethod* m : deformMethodsFor(kind))
            labels.push_back(FieldLabel{m->label.c_str(), 0});
        return labels;
    }
    return {};
}

std::vector<PropertyField> patternFieldsFor(const Group& group)
{
    switch (group.patternKind) {
    case PatternKind::Circular:     return circPatternFields(group.circPattern);
    case PatternKind::Path:         return pathPatternFields(group.pathPattern);
    case PatternKind::Mirror:       return mirrorPatternFields(group.mirrorPattern);
    case PatternKind::RadialMirror: return radialMirrorPatternFields(group.radialMirrorPattern);
    case PatternKind::Rectangular:  break;
    }
    return patternFields(group.pattern);
}

double patternFieldNumberFor(const Group& group, const PropertyField& field)
{
    switch (group.patternKind) {
    case PatternKind::Circular:     return circPatternFieldNumber(group.circPattern, field);
    case PatternKind::Path:         return pathPatternFieldNumber(group.pathPattern, field);
    case PatternKind::Mirror:       return mirrorPatternFieldNumber(group.mirrorPattern, field);
    case PatternKind::RadialMirror:
        return radialMirrorPatternFieldNumber(group.radialMirrorPattern, field);
    case PatternKind::Rectangular:  break;
    }
    return patternFieldNumber(group.pattern, field);
}

std::vector<PropertyField> radialMirrorPatternFields(const RadialMirrorPatternDef& def)
{
    (void)def;
    std::vector<PropertyField> out;
    out.push_back(numberField("centerX", FieldKind::Length, CenterX));
    out.push_back(numberField("centerY", FieldKind::Length, CenterY));
    out.push_back(numberField("innerRadius", FieldKind::Length, InnerRadius));
    out.push_back(numberField("outerRadius", FieldKind::Length, OuterRadius));
    out.push_back(numberField("startAngle", FieldKind::Angle, StartAngle));
    out.push_back(numberField("sweep", FieldKind::Angle, SweepAngle));
    out.push_back(numberField("deformation", FieldKind::Choice, Deformation));
    // Outward first and then round the cell the way the angle runs, so the
    // rows read in the same order as the plain mirror's compass.
    out.push_back(numberField("outward", FieldKind::Flag, MirrorOutward));
    out.push_back(numberField("outwardCounterclockwise", FieldKind::Flag, MirrorOutwardCcw));
    out.push_back(numberField("counterclockwise", FieldKind::Flag, MirrorCcw));
    out.push_back(numberField("inwardCounterclockwise", FieldKind::Flag, MirrorInwardCcw));
    out.push_back(numberField("inward", FieldKind::Flag, MirrorInward));
    out.push_back(numberField("inwardClockwise", FieldKind::Flag, MirrorInwardCw));
    out.push_back(numberField("clockwise", FieldKind::Flag, MirrorCw));
    out.push_back(numberField("outwardClockwise", FieldKind::Flag, MirrorOutwardCw));
    return out;
}

namespace {

/// Where a definition's method sits in its Deformation choice, or -1 when it
/// names a method nobody registered (kept, but not offered).
double deformationIndex(PatternKind kind, const std::string& method)
{
    const std::vector<std::string> keys = choiceKeys("deformation", kind);
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == method) return static_cast<double>(i);
    return -1.0;
}

}  // namespace

double radialMirrorPatternFieldNumber(const RadialMirrorPatternDef& def,
                                      const PropertyField& field)
{
    if (field.key == "centerX") return def.center.x;
    if (field.key == "centerY") return def.center.y;
    if (field.key == "innerRadius") return def.innerRadius;
    if (field.key == "outerRadius") return def.outerRadius;
    if (field.key == "startAngle") return def.startAngle;
    if (field.key == "sweep") return def.sweep;
    if (field.key == "deformation") return deformationIndex(PatternKind::RadialMirror, def.deformation);
    const unsigned bit = radialMirrorBitForKey(field.key);
    if (bit != MirrorNone) return (def.neighbors & bit) ? 1.0 : 0.0;
    return std::numeric_limits<double>::quiet_NaN();
}

double pathPatternFieldNumber(const PathPatternDef& def, const PropertyField& field)
{
    if (field.key == "spacing") return def.spacing;
    if (field.key == "instanceAngle") return def.instanceAngle;
    if (field.key == "deformation") return deformationIndex(PatternKind::Path, def.deformation);
    if (field.key == "tessellation") return def.tessellation;
    if (field.key == "tolerance") return def.tolerance;
    return std::numeric_limits<double>::quiet_NaN();
}

double circPatternFieldNumber(const CircPatternDef& def, const PropertyField& field)
{
    if (field.key == "count") return def.count;
    if (field.key == "radius") return def.radius;
    if (field.key == "totalAngle") return def.totalAngle;
    if (field.key == "startAngle") return def.startAngle;
    if (field.key == "instanceAngle") return def.instanceAngle;
    // Regeneration keeps `center` current even while it is derived, so this
    // is where the guide actually is either way.
    if (field.key == "centerX") return def.center.x;
    if (field.key == "centerY") return def.center.y;
    if (field.key == "centerPinned") return def.hasCenter ? 1.0 : 0.0;
    if (field.key == "deformation") return deformationIndex(PatternKind::Circular, def.deformation);
    return std::numeric_limits<double>::quiet_NaN();
}

}  // namespace sketch
}  // namespace hobbycad
