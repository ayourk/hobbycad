// =====================================================================
//  src/libhobbycad/hobbycad/sketch/property_schema.h — what a properties
//  sheet shows for an entity
//  SPDX-License-Identifier: GPL-3.0-only
//  Part of HobbyCAD (ayourk/hobbycad)
// =====================================================================
//  Capability tier of the front-end support layer. For each entity: which
//  geometry fields exist, what each holds, whether it can be edited, and
//  what its points are called. properties.h applies an edit by the same
//  names, so a sheet built from this and a command line agree.
//
//  Labels are English with a translation context; a front end translates
//  them when it shows them. Which fields a sheet groups together, and in
//  what section, is the front end's arrangement.
// =====================================================================

#ifndef HOBBYCAD_SKETCH_PROPERTY_SCHEMA_H
#define HOBBYCAD_SKETCH_PROPERTY_SCHEMA_H

#include "../core.h"
#include "constraint.h"
#include "entity.h"
#include "group.h"
#include "pattern.h"

#include <string>
#include <vector>

namespace hobbycad {
namespace sketch {

/// What a field holds, which decides how it is shown and read back.
enum class FieldKind {
    Point,    ///< one of the entity's points
    Length,   ///< millimeters
    Angle,    ///< degrees
    Count,    ///< a whole number
    /// An on-or-off setting, shown as a word rather than a number.
    ///
    /// It reads and writes through the OPTION path, not the numeric one:
    /// `applyPatternOption` rather than `applyPatternEdit`. A front end that
    /// treats it as a number would present "1" as a length in millimeters.
    Flag,
    Text,
    /// One of a fixed list; choiceLabels() gives the labels in value order,
    /// and the value is the index.
    Choice,
};

/// A label with an optional number ("Corner %1" and 2).
struct FieldLabel {
    const char* source = "";   ///< English, may hold "%1"
    int number = 0;            ///< what "%1" stands for; 0 when unused
};

/// One field of an entity's geometry.
struct PropertyField {
    /// The name an edit goes through: a setEntityNumber() name, "pointN"
    /// for setEntityPoint(), or "text". Empty for a readout.
    std::string key;
    FieldKind kind = FieldKind::Length;
    FieldLabel label;
    int pointIndex = -1;     ///< for a Point field
    bool editable = false;   ///< before the entity's own locks (fieldLocked)
};

/// The translation context of every label here.
HOBBYCAD_EXPORT const char* propertyLabelContext();

/// The translation context of entityTypeName() (undo.h).
HOBBYCAD_EXPORT const char* entityTypeContext();

/// What each of the entity's points is called, in order.
HOBBYCAD_EXPORT std::vector<FieldLabel> pointLabels(const Entity& e);

/// The geometry fields a sheet shows for the entity, in order.
HOBBYCAD_EXPORT std::vector<PropertyField> entityGeometryFields(const Entity& e);

/// The fields a sheet shows for a rectangular pattern, in order. The kinds
/// already exist (Count, Length and Angle) so a tree that walks these
/// gets the pattern for free, the way it does an entity's geometry.
///
/// Keys are the names setPatternNumber() takes.
HOBBYCAD_EXPORT std::vector<PropertyField> patternFields(const RectPatternDef& def);

/// The fields a sheet shows for a circular or arc pattern, in order.
HOBBYCAD_EXPORT std::vector<PropertyField> circPatternFields(const CircPatternDef& def);

/// The rows a path definition shows. No count row, because there is no
/// count: the path's extent decides how many instances exist.
HOBBYCAD_EXPORT std::vector<PropertyField> pathPatternFields(const PathPatternDef& def);

/// The current value of one of those rows, or NaN for an unknown key.
HOBBYCAD_EXPORT double pathPatternFieldNumber(const PathPatternDef& def,
                                              const PropertyField& field);

/// The rows a mirror shows. Only the line's angle: a mirror has exactly one
/// instance, so there is no count, no spacing and no in-place turn to offer.
/// The string a `FieldKind::Text` row shows, keyed on the field.
///
/// Needed because there is now more than one text row on an entity: the text
/// itself and the font family. A front end that reached for `entity.text`
/// directly would print the words where the font belongs.
HOBBYCAD_EXPORT std::string entityFieldText(const Entity& e, const PropertyField& field);

HOBBYCAD_EXPORT std::vector<PropertyField> mirrorPatternFields(const MirrorPatternDef& def);

/// The current value of one of those rows, or NaN for an unknown key.
HOBBYCAD_EXPORT double mirrorPatternFieldNumber(const MirrorPatternDef& def,
                                                const PropertyField& field);

/// The rows a radial mirror shows: the cell's center, radii and wedge, the
/// deformation switch, and one tick per neighbor in polar words.
HOBBYCAD_EXPORT std::vector<PropertyField> radialMirrorPatternFields(
    const RadialMirrorPatternDef& def);

/// The current value of one of those rows, or NaN for an unknown key.
HOBBYCAD_EXPORT double radialMirrorPatternFieldNumber(const RadialMirrorPatternDef& def,
                                                      const PropertyField& field);

/// The number a circular pattern field shows (NaN if not one of them).
HOBBYCAD_EXPORT double circPatternFieldNumber(const CircPatternDef& def,
                                              const PropertyField& field);

/// The number a pattern field shows (NaN if the key is not one of them).
HOBBYCAD_EXPORT double patternFieldNumber(const RectPatternDef& def, const PropertyField& field);

/// The rows a selected pattern INSTANCE shows: its index (a read-only Text,
/// keyed "index", shown as "ix,iy"), its flip (a Choice, keyed "flip", whose
/// values are PatternFlip) and whether it is suppressed (a Flag, keyed
/// "suppressed").
HOBBYCAD_EXPORT std::vector<PropertyField> patternInstanceFields();

/// The labels of a Choice field, in value order. For "deformation" they
/// depend on the pattern kind: None, then each method registered for it.
HOBBYCAD_EXPORT std::vector<FieldLabel> choiceLabels(const std::string& key,
                                                     PatternKind kind = PatternKind::Rectangular);

/// The value each entry of a Choice field stands for, where that is not its
/// index: for "deformation", the method keys ("" for None); for "justify",
/// the words the file and the command line use ("left" ... "justify-all").
HOBBYCAD_EXPORT std::vector<std::string> choiceKeys(const std::string& key, PatternKind kind);

/// The rows a pattern group shows, whichever kind it holds. One dispatch
/// for every front end, so a new kind is added here once rather than in each
/// panel that lists a pattern's fields.
HOBBYCAD_EXPORT std::vector<PropertyField> patternFieldsFor(const Group& group);

/// The current value of one of those rows, whichever kind the group holds.
HOBBYCAD_EXPORT double patternFieldNumberFor(const Group& group, const PropertyField& field);

/// The number a Length, Angle or Count field shows (NaN for the others).
HOBBYCAD_EXPORT double fieldNumber(const Entity& e, const PropertyField& field);

/// The entity point a dimension would drive to own this field (an
/// ellipse's major radius is its axis point 1), or -1.
HOBBYCAD_EXPORT int fieldDrivingPoint(const Entity& e, const PropertyField& field);

/// True when the field cannot be edited now: it is a readout, the entity
/// is projected from another sketch (its source drives it), or a dimension
/// drives it (edit the dimension instead). Takes any container of
/// constraints.
template <typename Constraints>
bool fieldLocked(const Entity& e, const PropertyField& field, const Constraints& constraints)
{
    if (!field.editable || e.projectionSourceId >= 0) return true;
    const int point = fieldDrivingPoint(e, field);
    if (point < 0) return false;
    for (const Constraint& c : constraints) {
        if (dimensionDrivesPoint(c, e.id, point)) return true;
    }
    return false;
}

}  // namespace sketch
}  // namespace hobbycad

#endif  // HOBBYCAD_SKETCH_PROPERTY_SCHEMA_H
