// =====================================================================
//  src/libhobbycad/hobbycad/sketch/properties.h — editing an entity property by name
//  SPDX-License-Identifier: GPL-3.0-only
//  Part of HobbyCAD (ayourk/hobbycad)
// =====================================================================
//  The model half of "edit an entity property by name": what a properties
//  panel, a command line or a script sends after it has read the user's
//  text. The rules per property (positivity, ranges, what else moves when
//  a value changes) live here once, so every front end agrees.
// =====================================================================

#ifndef HOBBYCAD_SKETCH_PROPERTIES_H
#define HOBBYCAD_SKETCH_PROPERTIES_H

#include "../core.h"
#include "../types.h"
#include "entity.h"
#include "group.h"
#include "pattern.h"

#include <string>

namespace hobbycad {
namespace sketch {

enum class PropertyProblem {
    None,
    UnknownProperty,   ///< no such numeric property
    NotANumber,        ///< the value is NaN or infinite
    NotPositive,       ///< the property needs a value above zero
    OutOfRange,        ///< outside the property's range (sides: 3..100)
    NoSuchPoint,       ///< point index outside the entity's points
    Degenerate         ///< the entity cannot take it (a zero-length line's length)
};

struct PropertyEdit {
    PropertyProblem problem = PropertyProblem::None;
    bool changed = false;
    int editedPointIndex = -1;   ///< the point a setEntityPoint moved, for a pinned solve
};

/// Set a numeric property: "radius", "diameter", "startAngle",
/// "sweepAngle", "length", "width", "height", "sides", "majorRadius",
/// "minorRadius", "ellipseRotation", "ellipseStart", "ellipseSweep",
/// "fontSize", "textRotation". Lengths in millimeters, angles in degrees.
/// Dependent geometry follows: an arc's endpoints resync from its radius
/// and angles, a circle rescales about its center, an ellipse's axis points
/// follow its numbers, a text's rotation handle is recomputed. Length keeps
/// the line's direction and first point; width and height move a
/// rectangle's second corner on the side it already is; a slot's width is
/// twice its radius. An ellipse edit reports the axis point it moved in
/// editedPointIndex (1 for the major axis and rotation, 2 for the minor).
HOBBYCAD_EXPORT PropertyEdit setEntityNumber(Entity& e, const std::string& property, double value);

/// Move one of the entity's points.
HOBBYCAD_EXPORT PropertyEdit setEntityPoint(Entity& e, int index, const Point2D& p);

/// Set a text entity's caption (the rotation handle follows).
HOBBYCAD_EXPORT PropertyEdit setEntityText(Entity& e, const std::string& text);

/// Set the font family. Empty means "the default", which is what an unset
/// family has always meant to the renderer.
HOBBYCAD_EXPORT PropertyEdit setEntityFontFamily(Entity& e, const std::string& family);

/// Set any `FieldKind::Text` field by its key.
///
/// The dispatch lives here rather than in each front end because an entity
/// now has more than one text field (its words and its font) so "the text
/// field" is no longer a single thing. A caller that hardcoded
/// `setEntityText` would write the font into the words.
HOBBYCAD_EXPORT PropertyEdit setEntityFieldText(Entity& e, const std::string& key,
                                                const std::string& value);

/// Set one of a pattern's numbers by name: "countX", "countY", "distanceX",
/// "distanceY", "angle", "instanceAngle".
///
/// The ranges live here, as they do for an entity's own properties: a count
/// must be at least 1. A DISTANCE is deliberately unbounded: it may be
/// zero or negative, because overlapping instances are a person's choice to
/// make. That choice is advisory for rigid instances and refused only once
/// deformation is on, which is not this function's business.
/// How far one scroll-wheel notch moves a pattern spacing: a fixed share of
/// the spacing the gesture STARTED from, 5 percent coarse or 1 percent fine,
/// and never less than a share of 1 mm.
///
/// Additive rather than multiplicative, unlike the Scale tool, and on
/// purpose. A spacing may be zero or negative (overlap is a person's call)
/// and a multiplied zero never moves while a multiplied negative runs the
/// wrong way. A step fixed at the gesture's start crosses zero cleanly,
/// always means "further apart" for a notch up, and still returns exactly
/// to where it began after the same number of notches down.
HOBBYCAD_EXPORT double patternSpacingStep(double spacingAtStart, bool fine);

/// Step a rectangular pattern's spacing along the chosen axes.
///
/// Goes through setPatternNumber so the spacing LOCK is honored the same way
/// the panel honors it. That matters: with the spacings linked, stepping
/// both axes one after the other would apply the change twice, so a linked
/// grid is stepped along ONE axis and the lock carries the other. Either key
/// then moves the whole grid, which is what the lock is for.
HOBBYCAD_EXPORT PropertyEdit stepPatternSpacing(RectPatternDef& def, bool alongX, bool alongY,
                                                double deltaX, double deltaY);

HOBBYCAD_EXPORT PropertyEdit setPatternNumber(RectPatternDef& def, const std::string& property,
                                              double value);

/// Set one of a circular pattern's numbers by name: "count", "radius",
/// "totalAngle", "startAngle", "instanceAngle".
///
/// A radius must be positive (a circle of zero radius has no places to
/// put anything) and a count at least one. The angles are unbounded: a
/// negative sweep runs the other way round, which is a choice, not a
/// mistake.
HOBBYCAD_EXPORT PropertyEdit setCircPatternNumber(CircPatternDef& def,
                                                  const std::string& property, double value);

/// True for the names setCircPatternNumber understands.
HOBBYCAD_EXPORT bool isNumericCircPatternProperty(const std::string& property);

/// Edit one number of a path definition, with the range checks in one place.
///
/// There is no count to set: the path's extent decides how many instances
/// exist, so the only length here is the spacing.
HOBBYCAD_EXPORT PropertyEdit setPathPatternNumber(PathPatternDef& def,
                                                  const std::string& property, double value);

/// True for the names setPathPatternNumber understands.
HOBBYCAD_EXPORT bool isNumericPathPatternProperty(const std::string& property);

/// Edit one number of a mirror definition. Only the line's angle: the line's
/// POSITION is edited by moving the construction line the pattern owns.
HOBBYCAD_EXPORT PropertyEdit setMirrorPatternNumber(MirrorPatternDef& def,
                                                    const std::string& property, double value);

/// True for the names setMirrorPatternNumber understands.
HOBBYCAD_EXPORT bool isNumericMirrorPatternProperty(const std::string& property);

/// Edit one number of a radial mirror: the center ("centerX", "centerY"),
/// the radii ("innerRadius", "outerRadius") or the wedge ("startAngle",
/// "sweep"). Unlike the plain mirror these are the cell itself, since an arc
/// and a ray are not dragged into place the way a line is. The inner radius
/// must stay above zero and below the outer one, and the sweep within one
/// turn.
HOBBYCAD_EXPORT PropertyEdit setRadialMirrorPatternNumber(RadialMirrorPatternDef& def,
                                                          const std::string& property,
                                                          double value);

/// True for the names setRadialMirrorPatternNumber understands.
HOBBYCAD_EXPORT bool isNumericRadialMirrorPatternProperty(const std::string& property);

/// Edit one number of a pattern group's definition, whichever kind it
/// holds. The one dispatch every front end calls.
HOBBYCAD_EXPORT PropertyEdit setGroupPatternNumber(Group& group, const std::string& property,
                                                   double value);

/// True for the names setPatternNumber understands.
HOBBYCAD_EXPORT bool isNumericPatternProperty(const std::string& property);

/// True for the names setEntityNumber understands.
HOBBYCAD_EXPORT bool isNumericEntityProperty(const std::string& property);

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_PROPERTIES_H
