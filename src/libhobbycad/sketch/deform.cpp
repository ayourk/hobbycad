// =====================================================================
//  src/libhobbycad/sketch/deform.cpp — deformation methods as registered
//  callbacks
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "hobbycad/sketch/deform.h"

#include "hobbycad/sketch/queries.h"
#include "hobbycad/translate.h"

#include <algorithm>
#include <deque>

namespace hobbycad {
namespace sketch {

namespace {

// The built-ins' labels, marked for extraction under the panel's context so
// the front ends translate them the way they do every other row.
const char* const kBendLabel = HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Bend");
const char* const kFlowLabel = HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Flow");
const char* const kInvertLabel = HOBBYCAD_TRANSLATE_NOOP("hobbycad::SketchProperties", "Invert");

std::deque<DeformMethod> builtIns()
{
    std::deque<DeformMethod> methods;

    // Around a circle or an arc: along becomes angle, across becomes radius.
    // Exact for straight edges (they become arcs and radial lines).
    DeformMethod bend;
    bend.key = "bend";
    bend.label = kBendLabel;
    bend.kinds = {PatternKind::Circular};
    bend.pointMap = [](const DeformContext& ctx, const Point2D& in, Point2D& out) {
        return ctx.circle && ctx.place
               && bendPointForInstance(in, ctx.pivot, *ctx.place, *ctx.circle, out);
    };
    bend.exact = [](const DeformContext& ctx, const Entity& source, std::vector<Entity>& out,
                    DeformResult& result) {
        if (!ctx.circle || !ctx.place) return false;
        result = deformEntityOnCircle(source, ctx.pivot, *ctx.place, *ctx.circle,
                                      ctx.tolerance, out);
        return true;
    };
    methods.push_back(bend);

    // Along a path: each point placed through the frame at its own position
    // along the instance's branch. Refuses a fold.
    DeformMethod flow;
    flow.key = "flow";
    flow.label = kFlowLabel;
    flow.kinds = {PatternKind::Path};
    flow.pointMap = [](const DeformContext& ctx, const Point2D& in, Point2D& out) {
        return ctx.branch
               && flowPointAlongPath(in, ctx.pivot, *ctx.branch, ctx.along, ctx.turnDeg, out);
    };
    flow.exact = [](const DeformContext& ctx, const Entity& source, std::vector<Entity>& out,
                    DeformResult& result) {
        if (!ctx.branch) return false;
        result = deformEntityOnPath(source, ctx.pivot, *ctx.branch, ctx.along, ctx.turnDeg,
                                    ctx.tolerance, out, ctx.spansJunction);
        return true;
    };
    methods.push_back(flow);

    // Across a radial mirror's arcs: inversion, which takes lines and circles
    // to lines and circles, so they come out exact.
    DeformMethod invert;
    invert.key = "invert";
    invert.label = kInvertLabel;
    invert.kinds = {PatternKind::RadialMirror};
    invert.pointMap = [](const DeformContext& ctx, const Point2D& in, Point2D& out) {
        return ctx.radial && radialMirrorInvertPoint(*ctx.radial, ctx.neighbor, in, out);
    };
    invert.exact = [](const DeformContext& ctx, const Entity& source, std::vector<Entity>& out,
                      DeformResult& result) {
        if (!ctx.radial) return false;
        result = radialMirrorDeformed(source, *ctx.radial, ctx.neighbor, ctx.tolerance, out);
        return true;
    };
    methods.push_back(invert);

    return methods;
}

/// A deque, so a pointer handed out stays good as more methods register.
std::deque<DeformMethod>& registry()
{
    static std::deque<DeformMethod> methods = builtIns();
    return methods;
}

}  // namespace

bool DeformMethod::supports(PatternKind kind) const
{
    return std::find(kinds.begin(), kinds.end(), kind) != kinds.end();
}

bool registerDeformMethod(const DeformMethod& method)
{
    if (method.key.empty() || !method.pointMap || method.kinds.empty()) return false;
    if (findDeformMethod(method.key)) return false;
    registry().push_back(method);
    return true;
}

const DeformMethod* findDeformMethod(const std::string& key)
{
    if (key.empty()) return nullptr;
    for (const DeformMethod& m : registry())
        if (m.key == key) return &m;
    return nullptr;
}

bool deformsWith(const std::string& key)
{
    return findDeformMethod(key) != nullptr;
}

std::vector<const DeformMethod*> deformMethodsFor(PatternKind kind)
{
    std::vector<const DeformMethod*> out;
    for (const DeformMethod& m : registry())
        if (m.supports(kind)) out.push_back(&m);
    return out;
}

std::string builtInDeformMethod(PatternKind kind)
{
    switch (kind) {
    case PatternKind::Circular:     return "bend";
    case PatternKind::Path:         return "flow";
    case PatternKind::RadialMirror: return "invert";
    case PatternKind::Rectangular:
    case PatternKind::Mirror:       break;
    }
    return std::string();
}

DeformResult deformWithMethod(const DeformMethod& method, const DeformContext& ctx,
                              const Entity& source, std::vector<Entity>& out)
{
    const std::size_t before = out.size();
    if (method.exact) {
        DeformResult result = DeformResult::Refused;
        if (method.exact(ctx, source, out, result)) {
            if (result == DeformResult::Refused) out.resize(before);
            return result;
        }
        out.resize(before);   // declined: whatever it left is not the answer
    }

    // The point map, over the entity sampled to the tolerance. A point maps
    // to a point, exactly; anything with extent comes back as one spline
    // through the mapped samples, and says it was approximated.
    const double z = source.points.empty() ? 0.0 : source.points.front().z;
    std::vector<Point2D> samples;
    if (source.type == EntityType::Point) {
        if (source.points.empty()) return DeformResult::Refused;
        samples.push_back(source.points.front().xy());
    } else {
        samples = tessellate(source, ctx.tolerance);
        if (samples.size() < 2) return DeformResult::Refused;
    }
    std::vector<Point2D> mapped;
    mapped.reserve(samples.size());
    for (const Point2D& p : samples) {
        Point2D q;
        if (!method.pointMap(ctx, p, q)) return DeformResult::Refused;
        mapped.push_back(q);
    }
    Entity piece = (source.type == EntityType::Point) ? createPoint(source.id, mapped.front())
                                                      : createSpline(source.id, mapped);
    piece.isConstruction = source.isConstruction;
    for (Point3& v : piece.points) v.z = z;
    out.push_back(piece);
    return source.type == EntityType::Point ? DeformResult::Exact : DeformResult::Tessellated;
}

}  // namespace sketch
}  // namespace hobbycad
