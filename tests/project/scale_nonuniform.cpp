// =====================================================================
//  tests/project/scale_nonuniform.cpp — stretching unequally
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  A UNIFORM scale is a similarity transform: it preserves angles and maps
//  a circle to a circle, which is why its constraint repair is a one-line
//  multiply and why nothing about it is ever refused.
//
//  A NON-UNIFORM one is a different animal, and every test here exists
//  because of one of the two ways it differs:
//
//    it does not keep a circle round  -> the circle CONVERTS to an ellipse,
//                                        and that is reported, not silent;
//    it does not preserve angles      -> a constraint that depends on an
//                                        angle, or on a radius existing, is
//                                        REFUSED, naming which and why.
//
//  That split is the house rule applied again: convert and report what has
//  a defined answer, refuse what does not.
#include <hobbycad/sketch/transform.h>
#include <hobbycad/sketch/entity.h>
#include <hobbycad/units.h>
#include <cmath>
#include <cstdio>

using namespace hobbycad;
using namespace hobbycad::sketch;

static int fails = 0;
static void ck(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++fails;
}
static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

/// A scale of fx by fy about the origin.
static GroupTransformParams stretch(double fx, double fy, double angleDeg = 0.0) {
    GroupTransformParams p;
    p.kind = GroupTransformKind::Scale;
    p.factor = fx;
    p.factorY = fy;
    p.scaleAngleDeg = angleDeg;
    p.centerGiven = true;
    p.center = Point2D(0.0, 0.0);
    return p;
}

int main() {
    std::printf("non-uniform scale: telling it apart from a uniform one\n");
    {
        GroupTransformParams uniform = stretch(2.0, 0.0);
        ck(!isNonUniformScale(uniform),
           "factorY of zero means UNIFORM, which is the default");

        GroupTransformParams same = stretch(2.0, 2.0);
        ck(!isNonUniformScale(same),
           "and two EQUAL factors are uniform too, so nothing is refused for them");

        ck(isNonUniformScale(stretch(2.0, 3.0)), "two different factors are non-uniform");

        GroupTransformParams notScale;
        notScale.kind = GroupTransformKind::Rotate;
        notScale.factorY = 3.0;
        ck(!isNonUniformScale(notScale), "and a rotate is never a non-uniform scale");
    }

    std::printf("non-uniform scale: a circle becomes an ellipse\n");
    {
        std::vector<Entity> entities{createCircle(1, Point2D(0.0, 0.0), 10.0)};
        std::vector<Constraint> constraints;
        const GroupTransformResult r =
            transformEntities(entities, constraints, {1}, stretch(2.0, 3.0), 100, 100);

        ck(r.refusal.empty(), "a circle alone can be stretched unequally");
        ck(entities[0].type == EntityType::Ellipse, "and it BECOMES an ellipse");
        ck(near(entities[0].majorRadius, 20.0) && near(entities[0].minorRadius, 30.0),
           "with each axis taking its own factor");
        ck(entities[0].radius == 0.0, "and no radius left, because it has none");
        ck(r.convertedEntityIds.size() == 1 && r.convertedEntityIds[0] == 1,
           "the change of TYPE is reported rather than left to be discovered");
        bool said = false;
        for (const std::string& note : r.notes)
            if (note.find("ellipse") != std::string::npos) said = true;
        ck(said, "and the note says so in words");
    }

    std::printf("non-uniform scale: an arc keeps its sweep\n");
    {
        std::vector<Entity> entities{createArc(1, Point2D(0.0, 0.0), 10.0, 30.0, 90.0)};
        std::vector<Constraint> constraints;
        const GroupTransformResult r =
            transformEntities(entities, constraints, {1}, stretch(2.0, 3.0), 100, 100);

        ck(r.refusal.empty(), "an arc can be stretched unequally");
        ck(entities[0].type == EntityType::Ellipse, "and becomes an elliptical arc");
        ck(r.convertedEntityIds.size() == 1, "and the conversion is reported");

        // Checked as GEOMETRY, not as field values. An earlier version of
        // this test asserted startAngle and sweepAngle survived: they did,
        // but an Ellipse keeps its extent in ellipseStart/ellipseSweep, so
        // the arc was silently becoming a whole ellipse and the test passed
        // anyway. Asking where the endpoints ARE cannot be fooled that way.
        ck(!near(entities[0].ellipseSweep, 360.0),
           "it is an ARC of an ellipse, not a whole one");

        const double t0 = degreesToRadians(entities[0].ellipseStart);
        const double t1 = degreesToRadians(entities[0].ellipseStart + entities[0].ellipseSweep);
        const double rot = degreesToRadians(entities[0].ellipseRotation);
        const auto at = [&](double t) {
            const double lx = entities[0].majorRadius * std::cos(t);
            const double ly = entities[0].minorRadius * std::sin(t);
            return Point2D(entities[0].points[0].x + lx * std::cos(rot) - ly * std::sin(rot),
                           entities[0].points[0].y + lx * std::sin(rot) + ly * std::cos(rot));
        };
        // Where the ORIGINAL arc's ends were, scaled by hand.
        const double a0 = degreesToRadians(30.0);
        const double a1 = degreesToRadians(120.0);
        ck(near(at(t0).x, 10.0 * std::cos(a0) * 2.0, 1e-6)
               && near(at(t0).y, 10.0 * std::sin(a0) * 3.0, 1e-6),
           "its START is where the arc's start went under the stretch");
        ck(near(at(t1).x, 10.0 * std::cos(a1) * 2.0, 1e-6)
               && near(at(t1).y, 10.0 * std::sin(a1) * 3.0, 1e-6),
           "and its END is where the arc's end went");
    }

    std::printf("non-uniform scale: a uniform one converts NOTHING\n");
    {
        // The guard against over-reach: the new code must not touch the
        // common case.
        std::vector<Entity> entities{createCircle(1, Point2D(0.0, 0.0), 10.0)};
        std::vector<Constraint> constraints;
        const GroupTransformResult r =
            transformEntities(entities, constraints, {1}, stretch(2.0, 2.0), 100, 100);

        ck(r.refusal.empty(), "a uniform scale is applied");
        ck(entities[0].type == EntityType::Circle, "and a circle STAYS a circle");
        ck(near(entities[0].radius, 20.0), "with its radius scaled");
        ck(r.convertedEntityIds.empty(), "nothing is reported as converted");
    }

    std::printf("non-uniform scale: what it refuses, and why\n");
    {
        // Each of these constraints depends on an angle, or on a circle
        // staying round. After an unequal stretch it would name a condition
        // that no longer exists, so it is refused rather than left to the
        // solver to fail on.
        struct Case { ConstraintType type; const char* what; };
        const Case cases[] = {
            {ConstraintType::Radius,        "Radius"},
            {ConstraintType::Diameter,      "Diameter"},
            {ConstraintType::Angle,         "Angle"},
            {ConstraintType::FixedAngle,    "FixedAngle"},
            {ConstraintType::Perpendicular, "Perpendicular"},
            {ConstraintType::Tangent,       "Tangent"},
            {ConstraintType::Equal,         "Equal"},
            {ConstraintType::Concentric,    "Concentric"},
        };
        for (const Case& one : cases) {
            std::vector<Entity> entities{createCircle(1, Point2D(0.0, 0.0), 10.0)};
            Constraint c;
            c.id = 5;
            c.type = one.type;
            c.entityIds = {1};
            std::vector<Constraint> constraints{c};

            const std::string why =
                nonUniformScaleRefusal(entities, constraints, {1}, stretch(2.0, 3.0));
            char msg[160];
            std::snprintf(msg, sizeof(msg), "%s is refused under an unequal stretch",
                          one.what);
            ck(!why.empty(), msg);

            // And the transform really does refuse, not just the predicate.
            const std::vector<Entity> before = entities;
            const GroupTransformResult r =
                transformEntities(entities, constraints, {1}, stretch(2.0, 3.0), 100, 100);
            std::snprintf(msg, sizeof(msg), "  and %s leaves the geometry untouched",
                          one.what);
            ck(!r.refusal.empty() && entities[0].type == before[0].type
                   && near(entities[0].radius, before[0].radius),
               msg);
        }
    }

    std::printf("non-uniform scale: what it allows\n");
    {
        // A Distance between two points survives when the stretch is uniform
        // and is not in the refusal list at all: it is the VALUE that would
        // be wrong, and a distance in a stretched set is a real question with
        // a real answer only when both factors agree. Horizontal and Vertical
        // survive an axis-aligned stretch, so they must not be refused.
        std::vector<Entity> entities{createLine(1, Point2D(0.0, 0.0), Point2D(10.0, 0.0))};
        Constraint h;
        h.id = 5;
        h.type = ConstraintType::Horizontal;
        h.entityIds = {1};
        std::vector<Constraint> constraints{h};

        ck(nonUniformScaleRefusal(entities, constraints, {1}, stretch(2.0, 3.0)).empty(),
           "Horizontal is NOT refused: an axis-aligned stretch keeps it horizontal");

        const GroupTransformResult r =
            transformEntities(entities, constraints, {1}, stretch(2.0, 3.0), 100, 100);
        ck(r.refusal.empty(), "so the stretch goes ahead");
        ck(near(entities[0].points[1].x, 20.0) && near(entities[0].points[1].y, 0.0),
           "and the line stretches along x alone");
    }

    std::printf("non-uniform scale: it has a direction\n");
    {
        // Turned a quarter, the two factors swap which way they act. Without
        // scaleAngleDeg an unequal stretch could only ever run along the
        // world axes.
        std::vector<Entity> entities{createLine(1, Point2D(0.0, 0.0), Point2D(10.0, 0.0))};
        std::vector<Constraint> constraints;
        transformEntities(entities, constraints, {1}, stretch(2.0, 3.0, 90.0), 100, 100);
        // At 90 degrees the "x" factor runs up the page, so the line along
        // world x is stretched by the Y factor instead.
        ck(near(entities[0].points[1].x, 30.0, 1e-6)
               && near(entities[0].points[1].y, 0.0, 1e-6),
           "turned a quarter, the line takes the OTHER factor");
    }

    std::printf("non-uniform scale: a factor must be a size\n");
    {
        std::vector<Entity> entities{createLine(1, Point2D(0.0, 0.0), Point2D(10.0, 0.0))};
        std::vector<Constraint> constraints;
        GroupTransformParams bad = stretch(2.0, 3.0);
        bad.factor = -1.0;
        const GroupTransformResult r =
            transformEntities(entities, constraints, {1}, bad, 100, 100);
        ck(!r.refusal.empty(), "a negative factor is refused");
        ck(near(entities[0].points[1].x, 10.0), "and changes nothing");
    }

    if (fails == 0) std::printf("scale_nonuniform: ALL PASS\n");
    else            std::printf("scale_nonuniform: %d FAILURE(S)\n", fails);
    return fails ? 1 : 0;
}
