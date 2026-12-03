// =====================================================================
//  src/libhobbycad/sketch/edit_session.cpp — editing a sketch with its own
//  undo history
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include <hobbycad/sketch/edit_session.h>

#include <hobbycad/sketch/solver.h>

#include <cmath>

namespace hobbycad {
namespace sketch {

// ---- Equality ---------------------------------------------------------

namespace {

bool sameNumber(double a, double b)
{
    return a == b || (std::isnan(a) && std::isnan(b));
}

}  // namespace

bool sameEntity(const Entity& a, const Entity& b)
{
    return a.id == b.id && a.type == b.type && a.points == b.points
        && a.radius == b.radius && a.startAngle == b.startAngle
        && a.sweepAngle == b.sweepAngle && a.sides == b.sides
        && a.majorRadius == b.majorRadius && a.minorRadius == b.minorRadius
        && a.ellipseRotation == b.ellipseRotation && a.ellipseStart == b.ellipseStart
        && a.ellipseSweep == b.ellipseSweep && a.text == b.text
        && a.fontFamily == b.fontFamily && a.fontSize == b.fontSize
        && a.fontBold == b.fontBold && a.fontItalic == b.fontItalic
        && a.textRotation == b.textRotation && a.arcFlipped == b.arcFlipped
        && a.splineBezier == b.splineBezier && a.splineClosed == b.splineClosed
        && a.splineRational == b.splineRational && a.weights == b.weights
        && a.conicRho == b.conicRho
        && a.pathEntityIds == b.pathEntityIds && a.offsetParentId == b.offsetParentId
        && a.offsetDistance == b.offsetDistance && a.offsetSide == b.offsetSide
        && a.projectionSourceId == b.projectionSourceId
        && a.projectionSourceSketchId == b.projectionSourceSketchId
        && a.patternSourceId == b.patternSourceId
        && a.patternIx == b.patternIx && a.patternIy == b.patternIy
        && a.patternSuppressed == b.patternSuppressed
        && a.patternFlatMaster == b.patternFlatMaster
        && a.isConstruction == b.isConstruction && a.isCenterline == b.isCenterline
        && a.color == b.color && a.constrained == b.constrained
        && a.groupId == b.groupId;
}

bool sameConstraint(const Constraint& a, const Constraint& b)
{
    return a.id == b.id && a.type == b.type && a.entityIds == b.entityIds
        && a.pointIndices == b.pointIndices && sameNumber(a.value, b.value)
        && a.expression == b.expression && a.isDriving == b.isDriving
        && a.enabled == b.enabled && a.labelPosition == b.labelPosition
        && a.labelVisible == b.labelVisible && sameNumber(a.labelAngle, b.labelAngle)
        && a.supplementary == b.supplementary;
}

/// Two pattern definitions, field by field. A parameter edit is invisible
/// to diffCommand without this, so a changed spacing would never reach the
/// undo stack.
bool samePattern(const RectPatternDef& a, const RectPatternDef& b)
{
    return a.countX == b.countX && a.countY == b.countY
        && sameNumber(a.distanceX, b.distanceX) && sameNumber(a.distanceY, b.distanceY)
        && a.distanceTypeX == b.distanceTypeX && a.distanceTypeY == b.distanceTypeY
        && a.directionX == b.directionX && a.directionY == b.directionY
        && sameNumber(a.angle, b.angle) && sameNumber(a.instanceAngle, b.instanceAngle)
        && a.hasPivot == b.hasPivot && a.pivot == b.pivot
        && a.linkSpacing == b.linkSpacing && sameNumber(a.spacingRatio, b.spacingRatio)
        // sizedExtentX/Y are bookkeeping the follow pass rewrites, not state
        // a person edits, so they are deliberately not compared.
        && a.keepSpacingOnResize == b.keepSpacingOnResize
        && sameNumber(a.marginX, b.marginX) && sameNumber(a.marginY, b.marginY);
}

bool sameCircPattern(const CircPatternDef& a, const CircPatternDef& b)
{
    return a.count == b.count && sameNumber(a.totalAngle, b.totalAngle)
        && sameNumber(a.startAngle, b.startAngle) && sameNumber(a.radius, b.radius)
        && a.fit == b.fit && a.direction == b.direction && a.orientation == b.orientation
        && sameNumber(a.instanceAngle, b.instanceAngle)
        // The center counts when it is pinned; unpinned it is bookkeeping
        // regeneration rewrites from where the source sits.
        && a.hasCenter == b.hasCenter && (!a.hasCenter || a.center == b.center)
        && a.deformation == b.deformation;
}

/// Undo diffing must see every field, or an edit silently fails to record.
bool samePathPattern(const PathPatternDef& a, const PathPatternDef& b)
{
    return a.pathEntityIds == b.pathEntityIds
        && a.seed.x == b.seed.x && a.seed.y == b.seed.y
        && a.spacing == b.spacing
        && a.direction == b.direction
        && a.orientation == b.orientation
        && a.instanceAngle == b.instanceAngle
        && a.deformation == b.deformation
        && a.instancesAreReal == b.instancesAreReal
        && a.tessellation == b.tessellation
        && a.tolerance == b.tolerance;
}

/// Undo diffing must see every field, or an edit silently fails to record.
bool sameMirrorPattern(const MirrorPatternDef& a, const MirrorPatternDef& b)
{
    for (int i = 0; i < 4; ++i)
        if (a.lineIds[i] != b.lineIds[i]) return false;
    return a.center.x == b.center.x && a.center.y == b.center.y
        && a.halfWidth == b.halfWidth && a.halfHeight == b.halfHeight
        && a.angle == b.angle && a.neighbors == b.neighbors
        && a.axisLineId == b.axisLineId;
}

bool sameRadialMirrorPattern(const RadialMirrorPatternDef& a, const RadialMirrorPatternDef& b)
{
    for (int i = 0; i < 4; ++i)
        if (a.edgeIds[i] != b.edgeIds[i]) return false;
    return a.center.x == b.center.x && a.center.y == b.center.y
        && a.innerRadius == b.innerRadius && a.outerRadius == b.outerRadius
        && a.startAngle == b.startAngle && a.sweep == b.sweep
        && a.neighbors == b.neighbors && a.deformation == b.deformation
        && a.axisArcId == b.axisArcId && a.axisEdge == b.axisEdge
        && a.centerPointId == b.centerPointId;
}

namespace {

bool samePatternFlips(const std::vector<PatternInstanceFlip>& a,
                      const std::vector<PatternInstanceFlip>& b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].ix != b[i].ix || a[i].iy != b[i].iy || a[i].flip != b[i].flip) return false;
    return true;
}

}  // namespace

bool sameGroup(const Group& a, const Group& b)
{
    return a.id == b.id && a.name == b.name && a.kind == b.kind
        && a.entityIds == b.entityIds && a.constraintIds == b.constraintIds
        && a.childGroupIds == b.childGroupIds && a.parentGroupId == b.parentGroupId
        && a.locked == b.locked && a.hasPivot == b.hasPivot && a.pivot == b.pivot
        && a.hasPattern == b.hasPattern && a.patternKind == b.patternKind
        && a.patternGuideId == b.patternGuideId
        && a.patternSuppressed == b.patternSuppressed
        && samePatternFlips(a.patternFlips, b.patternFlips)
        && samePattern(a.pattern, b.pattern) && sameCircPattern(a.circPattern, b.circPattern)
        && samePathPattern(a.pathPattern, b.pathPattern)
        && sameMirrorPattern(a.mirrorPattern, b.mirrorPattern)
        && sameRadialMirrorPattern(a.radialMirrorPattern, b.radialMirrorPattern);
}

// ---- Listener ---------------------------------------------------------

EditListener::~EditListener() = default;

void EditListener::entityRemoved(int /*entityId*/)
{
}

void EditListener::constraintRemoved(int /*constraintId*/)
{
}

EditCallbacks::EditCallbacks(std::function<void(int)> onEntityRemoved,
                             std::function<void(int)> onConstraintRemoved)
    : m_entity(std::move(onEntityRemoved))
    , m_constraint(std::move(onConstraintRemoved))
{
}

void EditCallbacks::entityRemoved(int entityId)
{
    if (m_entity) m_entity(entityId);
}

void EditCallbacks::constraintRemoved(int constraintId)
{
    if (m_constraint) m_constraint(constraintId);
}

// ---- Checking a new constraint ----------------------------------------

ConstraintCheck checkNewConstraint(const std::vector<Entity>& entities,
                                   const std::vector<Constraint>& constraints,
                                   const Constraint& constraint,
                                   const ConstraintCheckOptions& options)
{
    ConstraintCheck check;
    const auto refuse = [&check](ConstraintProblem problem, int entityId = -1) {
        check.problem = problem;
        check.entityId = entityId;
        return check;
    };

    // Every operand exists, and none is named twice. The same entity twice
    // is a relation only between different points of it ("coincident 1.0
    // 1.1" closes a line onto itself).
    std::vector<EntityType> kinds;
    const auto pointOf = [&constraint](std::size_t k) {
        return k < constraint.pointIndices.size() ? constraint.pointIndices[k] : 0;
    };
    for (std::size_t k = 0; k < constraint.entityIds.size(); ++k) {
        const int id = constraint.entityIds[k];
        const Entity* e = findEntityById(entities, id);
        if (!e) return refuse(ConstraintProblem::UnknownEntity, id);
        for (std::size_t j = 0; j < k; ++j) {
            if (constraint.entityIds[j] == id && pointOf(j) == pointOf(k)) {
                return refuse(ConstraintProblem::RepeatedOperand, id);
            }
        }
        kinds.push_back(e->type);
    }

    // The right kind of operands: libslvs aborts on some wrong pairings.
    if (options.operands) {
        const std::string why = constraintOperandError(constraint.type, kinds);
        if (!why.empty()) {
            check.reason = why;
            return refuse(ConstraintProblem::WrongOperands);
        }
    }

    // A radius or distance of zero collapses geometry.
    if (options.value && !isValidConstraintValue(constraint.type, constraint.value)) {
        return refuse(ConstraintProblem::BadValue);
    }

    // Redundancy is caught when the constraint is added: once a redundant
    // set is in place, the solver cannot say which member is the extra one.
    if (options.solver && constraint.isDriving && Solver::isAvailable()) {
        Solver solver;
        const OverConstraintInfo info =
            solver.checkOverConstrain(entities, constraints, constraint);
        if (info.wouldOverConstrain) {
            check.reason = info.reason;
            check.conflictingIds = info.conflictingConstraintIds;
            return refuse(info.isRedundant ? ConstraintProblem::Redundant
                                           : ConstraintProblem::OverConstrains);
        }
    }
    return check;
}

// ---- The session ------------------------------------------------------

EditSession::EditSession(int depth)
    : m_history(depth)
{
}

void EditSession::record(const UndoCommand& command)
{
    m_history.push(command);
}

UndoCommand EditSession::withDescription(UndoCommand cmd, const std::string& description)
{
    if (!description.empty()) cmd.description = description;
    return cmd;
}

}  // namespace sketch
}  // namespace hobbycad
