// =====================================================================
//  src/libhobbycad/sketch/pathwalk.cpp — the ordered outward walk
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  See pathwalk.h for the rules this implements and whose they are.

#include "hobbycad/sketch/pathwalk.h"
#include "hobbycad/sketch/deform.h"

#include "hobbycad/geometry/algorithms.h"
#include "hobbycad/geometry/utils.h"
#include "hobbycad/sketch/queries.h"
#include "hobbycad/units.h"

#include <algorithm>
#include <cmath>

namespace hobbycad {
namespace sketch {

namespace {

double dist(const Point2D& a, const Point2D& b)
{
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

/// Where a point sits in the vertex list, welding within tolerance, adding
/// it when it is new. This is the "coincident endpoints" rule made concrete.
int weld(std::vector<Point2D>& vertices, const Point2D& p, double tolerance)
{
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (dist(vertices[i], p) <= tolerance) return static_cast<int>(i);
    }
    vertices.push_back(p);
    return static_cast<int>(vertices.size()) - 1;
}

/// The direction a polyline leaves its start, as a unit vector.
Point2D leaveDirection(const std::vector<Point2D>& poly)
{
    for (std::size_t i = 1; i < poly.size(); ++i) {
        const Point2D d(poly[i].x - poly[0].x, poly[i].y - poly[0].y);
        const double len = std::sqrt(d.x * d.x + d.y * d.y);
        if (len > 1e-12) return Point2D(d.x / len, d.y / len);
    }
    return Point2D(1.0, 0.0);
}

/// A polyline read from either end, so the walk never needs to care which
/// way an entity happens to be stored.
struct Traversal {
    std::vector<Point2D> poly;
    double length = 0.0;
};

Traversal traversalOf(const PathGuideEdge& edge, bool forward)
{
    Traversal t;
    t.poly = edge.poly;
    if (!forward) std::reverse(t.poly.begin(), t.poly.end());
    t.length = edge.length;
    return t;
}

/// The closest point of a polyline to `p`, as an arc length from its start.
double closestArcLength(const std::vector<Point2D>& poly, const Point2D& p, double* outDist)
{
    double best = 0.0;
    double bestD = 1e308;
    double run = 0.0;
    for (std::size_t i = 0; i + 1 < poly.size(); ++i) {
        const Point2D a = poly[i];
        const Point2D b = poly[i + 1];
        const Point2D ab(b.x - a.x, b.y - a.y);
        const double abLen2 = ab.x * ab.x + ab.y * ab.y;
        double t = 0.0;
        if (abLen2 > 1e-24) {
            t = ((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / abLen2;
            t = std::max(0.0, std::min(1.0, t));
        }
        const Point2D q(a.x + ab.x * t, a.y + ab.y * t);
        const double d = dist(q, p);
        if (d < bestD) {
            bestD = d;
            best = run + t * std::sqrt(abLen2);
        }
        run += std::sqrt(abLen2);
    }
    if (outDist) *outDist = bestD;
    return best;
}

/// One leg of the walk: an edge entered by one end, with how far along the
/// branch its entry point is.
/// One leg of the walk: an edge entered by one end.
///
/// The two length fields are deliberately separate, because collapsing them
/// into one "skip" conflates two different things and silently loses a seat
/// at every corner: on the SEED's leg the offset is a real position (the
/// seed sits partway along the edge), while on every later leg it is only a
/// phase (how far in the first pivot falls, carrying the leftover from the
/// previous leg). Keeping them apart makes `originAlong + at` the arc length
/// from the seed in both cases, with nothing added twice.
struct Leg {
    int    edge = -1;
    bool   forward = true;     ///< entered by the edge's own `va` end
    int    branch = 0;
    /// Arc length from the seed of this traversal's OWN zero point. Negative
    /// on the seed's leg, because the edge starts behind the seed.
    double originAlong = 0.0;
    /// Where along this traversal the first pivot falls.
    double firstAt = 0.0;
    Point2D inDir;             ///< the tangent arriving here, for straight-ahead
};

}  // namespace

std::vector<std::pair<int, bool>> PathGuide::leaving(int vertex) const
{
    std::vector<std::pair<int, bool>> out;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        if (edges[i].va == vertex) out.push_back({static_cast<int>(i), true});
        if (edges[i].vb == vertex) out.push_back({static_cast<int>(i), false});
    }
    return out;
}

PathGuide buildPathGuide(const std::vector<Entity>& all, const std::vector<int>& guideIds,
                         double tolerance, double tessellation)
{
    PathGuide guide;
    if (guideIds.empty()) {
        guide.problem = "A path pattern needs a guide: pick the construction geometry "
                        "the pattern should follow.";
        return guide;
    }

    for (int id : guideIds) {
        const Entity* e = findEntityById(all, id);
        if (!e) {
            guide.problem = "The guide names an entity this sketch does not have.";
            return guide;
        }
        // The guide must already be construction geometry. The pattern walks
        // what is there; it does not convert anything on a person's behalf.
        if (!e->isConstruction) {
            guide.problem = "A path pattern follows CONSTRUCTION geometry, and part of "
                            "this guide is ordinary geometry. Convert it to construction "
                            "first, or pick a different guide.";
            return guide;
        }
        const std::vector<Point2D> ends = e->connectionPoints();
        if (ends.size() < 2) {
            // A full circle has no endpoints, so it cannot join a graph built
            // on coincident endpoints. Splitting a closed curve where a
            // branch touches it is what turns a circular pattern into a path
            // pattern; until that exists, say so rather than quietly drop it.
            guide.problem = "A closed curve cannot be part of a path guide yet: it has no "
                            "endpoints to join. Use a circular pattern for a closed guide.";
            return guide;
        }

        PathGuideEdge edge;
        edge.entityId = id;
        edge.poly = tessellate(*e, tessellation);
        if (edge.poly.size() < 2) {
            guide.problem = "Part of the guide has no length.";
            return guide;
        }
        edge.length = geometry::pathLength(edge.poly);
        if (edge.length <= tolerance) {
            guide.problem = "Part of the guide has no length.";
            return guide;
        }
        // Weld by the POLYLINE's own ends, so the graph and the geometry
        // agree even when an entity reports its connection points in the
        // other order.
        edge.va = weld(guide.vertices, edge.poly.front(), tolerance);
        edge.vb = weld(guide.vertices, edge.poly.back(), tolerance);
        guide.edges.push_back(edge);
    }

    // Every edge but the first must touch something, or this is two
    // separate guides and the walk would silently cover only one of them.
    if (guide.edges.size() > 1) {
        std::vector<bool> seen(guide.edges.size(), false);
        std::vector<int> stack{0};
        seen[0] = true;
        int reached = 1;
        while (!stack.empty()) {
            const int at = stack.back();
            stack.pop_back();
            for (const int v : {guide.edges[at].va, guide.edges[at].vb}) {
                for (const std::pair<int, bool>& next : guide.leaving(v)) {
                    if (seen[next.first]) continue;
                    seen[next.first] = true;
                    ++reached;
                    stack.push_back(next.first);
                }
            }
        }
        if (reached != static_cast<int>(guide.edges.size())) {
            guide.problem = "The guide is in more than one piece. Join it with coincident "
                            "constraints: geometry that only LOOKS joined is not.";
            return guide;
        }
    }
    return guide;
}

std::vector<PathSeat> walkPathGuide(const PathGuide& guide, const PathWalkParams& params,
                                    std::string* problem,
                                    std::vector<PathBranch>* branchesOut)
{
    if (branchesOut) branchesOut->clear();
    std::vector<PathSeat> seats;
    const auto fail = [&](const char* why) {
        if (problem) *problem = why;
        seats.clear();
        return seats;
    };

    if (!guide.ok()) return fail("The guide cannot carry a pattern.");
    if (!std::isfinite(params.spacing) || std::fabs(params.spacing) <= params.tolerance) {
        return fail("A spacing of zero would put every instance in one place.");
    }
    const double step = std::fabs(params.spacing);

    // ---- where the seed sits -----------------------------------------
    int seedEdge = -1;
    double seedAt = 0.0;
    double seedOff = 1e308;
    for (std::size_t i = 0; i < guide.edges.size(); ++i) {
        double off = 0.0;
        const double at = closestArcLength(guide.edges[i].poly, params.seed, &off);
        if (off < seedOff) {
            seedOff = off;
            seedEdge = static_cast<int>(i);
            seedAt = at;
        }
    }
    if (seedEdge < 0) return fail("The seed is not on the guide.");

    // The seed itself is always an instance: a pattern contains its own
    // source position, so branch 0 index 0 exists before any walking.
    {
        const PathGuideEdge& e = guide.edges[seedEdge];
        PathSeat s;
        s.branch = 0;
        s.index = 0;
        s.position = geometry::pointAtArcLength(e.poly, seedAt);
        const Point2D t = geometry::tangentAtArcLength(e.poly, seedAt);
        s.tangentDeg = radiansToDegrees(std::atan2(t.y, t.x));
        s.onEntityId = e.entityId;
        s.alongFromSeed = 0.0;
        seats.push_back(s);
    }

    // ---- which way to leave the seed ---------------------------------
    // `direction` only steers here. After the seed a fork always splits, so
    // there is nothing further to choose and nothing to store.
    std::vector<Leg> queue;
    int nextBranch = 1;
    const PathGuideEdge& seedE = guide.edges[seedEdge];

    const bool goForward = params.direction != PatternDirection::Negative;
    const bool goBackward = params.direction != PatternDirection::Positive;

    if (goForward) {
        Leg leg;
        leg.edge = seedEdge;
        leg.forward = true;
        leg.branch = 0;                       // the seed's own branch runs forward
        leg.originAlong = -seedAt;            // the edge starts behind the seed
        leg.firstAt = seedAt + step;
        leg.inDir = geometry::tangentAtArcLength(seedE.poly, seedAt);
        queue.push_back(leg);
    }
    if (goBackward) {
        Leg leg;
        leg.edge = seedEdge;
        leg.forward = false;
        // Running the other way out of the seed is a branch of its own
        // unless it is the only way, in which case it may as well be 0.
        leg.branch = goForward ? nextBranch++ : 0;
        // Read from the other end, the seed sits this far in.
        const double back = seedE.length - seedAt;
        leg.originAlong = -back;
        leg.firstAt = back + step;
        const Point2D t = geometry::tangentAtArcLength(seedE.poly, seedAt);
        leg.inDir = Point2D(-t.x, -t.y);
        queue.push_back(leg);
    }

    // ---- the walk ----------------------------------------------------
    // Positions already used, so a cycle terminates on overlap the way a
    // circular pattern does rather than going round for ever.
    std::vector<Point2D> placed{seats.front().position};
    const double touch = std::max(0.0, params.instanceExtentAlong);

    // A cycle has no tip to stop at, and the no-overlap rule above only
    // bites when the instance HAS an extent: a point-like source has
    // none, and would lap for ever. So the walk is also bounded by the
    // guide's own total length: one lap is the most a closed guide can
    // offer, and past that it is repeating itself. Geometric, like the
    // other two rules, so it is a termination rule and not a guard.
    double guideTotal = 0.0;
    for (const PathGuideEdge& e : guide.edges) guideTotal += e.length;

    std::vector<int> indexOnBranch(1, 0);   // grows with nextBranch
    std::size_t head = 0;
    int guard = 0;

    while (head < queue.size()) {
        if (++guard > params.maxSeats) {
            // Reaching this means a termination rule is wrong, not that a
            // person asked for too much. Say so plainly.
            return fail("The walk did not terminate, which is a bug in the pattern rather "
                        "than something you did. Nothing was changed.");
        }
        const Leg leg = queue[head++];
        const PathGuideEdge& edge = guide.edges[leg.edge];
        const Traversal tr = traversalOf(edge, leg.forward);

        // Collect the branch's own geometry as it is walked. Legs of one
        // branch are queued in order and consumed in order, so appending
        // here keeps each branch's polyline in sequence even though the
        // queue interleaves different branches.
        if (branchesOut) {
            PathBranch* into = nullptr;
            for (PathBranch& b : *branchesOut)
                if (b.branch == leg.branch) { into = &b; break; }
            if (!into) {
                PathBranch fresh;
                fresh.branch = leg.branch;
                fresh.originAlong = leg.originAlong;
                branchesOut->push_back(fresh);
                into = &branchesOut->back();
            }
            for (std::size_t i = into->poly.empty() ? 0 : 1; i < tr.poly.size(); ++i)
                into->poly.push_back(tr.poly[i]);
        }

        while (static_cast<int>(indexOnBranch.size()) <= leg.branch) indexOnBranch.push_back(0);

        // Pivots along this leg, at the spacing, starting a whole step past
        // wherever the previous one fell.
        double at = leg.firstAt;
        bool stop = false;
        while (at <= tr.length + params.tolerance) {
            const Point2D pos = geometry::pointAtArcLength(tr.poly, at);

            // The no-overlap rule, which is what terminates a cycle: an
            // instance that would land on one already placed ends the run.
            if (touch > 0.0) {
                bool clash = false;
                for (const Point2D& q : placed) {
                    if (dist(q, pos) < touch * 0.5) { clash = true; break; }
                }
                if (clash) { stop = true; break; }
            }

            // One lap and no more.
            if (leg.originAlong + at > guideTotal + params.tolerance) {
                stop = true;
                break;
            }

            PathSeat s;
            s.branch = leg.branch;
            s.index = ++indexOnBranch[leg.branch];
            s.position = pos;
            const Point2D t = geometry::tangentAtArcLength(tr.poly, at);
            s.tangentDeg = radiansToDegrees(std::atan2(t.y, t.x));
            s.onEntityId = edge.entityId;
            s.alongFromSeed = leg.originAlong + at;
            seats.push_back(s);
            placed.push_back(pos);
            if (static_cast<int>(seats.size()) >= params.maxSeats) { stop = true; break; }
            at += step;
        }
        if (stop) continue;

        // ---- the junction at the far end -----------------------------
        // The pivot-fits rule: the leg is done, and whatever is left over
        // carries into the next edge so the spacing stays even across a
        // joint instead of restarting at every corner.
        // How far past the tip the next pivot would have fallen; it carries
        // into the next edge so the spacing stays even across a joint rather
        // than restarting at every corner.
        const double leftover = at - tr.length;
        const double endAlong = leg.originAlong + tr.length;
        const int endVertex = leg.forward ? edge.vb : edge.va;
        const Point2D arrive = geometry::tangentAtArcLength(tr.poly, tr.length);

        std::vector<std::pair<int, bool>> outs;
        for (const std::pair<int, bool>& cand : guide.leaving(endVertex)) {
            if (cand.first == leg.edge) continue;        // never straight back
            outs.push_back(cand);
        }
        if (outs.empty()) continue;                      // a tip: this branch is done

        // Straight ahead wins. Sorting by how well each outgoing edge
        // continues the arriving tangent does three jobs at once: it picks
        // the continuation, it fixes the tangent an instance sitting on the
        // joint would use, and it makes new branch numbers deterministic,
        // which is what keeps a suppressed instance suppressed across a
        // regeneration.
        std::vector<std::pair<double, std::pair<int, bool>>> scored;
        for (const std::pair<int, bool>& cand : outs) {
            const Traversal t = traversalOf(guide.edges[cand.first], cand.second);
            const Point2D d = leaveDirection(t.poly);
            scored.push_back({arrive.x * d.x + arrive.y * d.y, cand});
        }
        std::sort(scored.begin(), scored.end(),
                  [](const std::pair<double, std::pair<int, bool>>& a,
                     const std::pair<double, std::pair<int, bool>>& b) {
                      if (a.first != b.first) return a.first > b.first;   // straighter first
                      return a.second.first < b.second.first;             // then by id, stably
                  });

        for (std::size_t i = 0; i < scored.size(); ++i) {
            Leg next;
            next.edge = scored[i].second.first;
            next.forward = scored[i].second.second;
            // The straightest continues this branch; the rest start their own.
            next.branch = (i == 0) ? leg.branch : nextBranch++;
            next.originAlong = endAlong;
            next.firstAt = leftover;
            next.inDir = arrive;
            queue.push_back(next);
        }
    }

    // Symmetric means both ways out of the seed, which the caller asked for
    // by leaving `direction` alone; nothing to renumber here, because the
    // branch a seat belongs to is already its identity.
    if (problem) problem->clear();
    return seats;
}


namespace {

/// The walk a path pattern's definition asks for: one place for the
/// settings, shared by placement, deformation and the seed's tangent.
PathWalkParams walkParamsFor(const PathPatternDef& def, double instanceExtentAlong)
{
    PathWalkParams walk;
    walk.seed = def.seed;
    walk.spacing = def.spacing;
    walk.direction = def.direction;
    walk.tolerance = def.tolerance;
    walk.instanceExtentAlong = instanceExtentAlong;
    return walk;
}

}  // namespace

double pathSeedTangentDeg(const PathPatternDef& def, const PathGuide& guide,
                          double instanceExtentAlong)
{
    const std::vector<PathSeat> seats =
        walkPathGuide(guide, walkParamsFor(def, instanceExtentAlong), nullptr, nullptr);
    return seats.empty() ? 0.0 : seats.front().tangentDeg;
}

std::vector<PatternInstance> pathPatternInstances(const PathPatternDef& def,
                                                  const PathGuide& guide,
                                                  const Point2D& groupPivot,
                                                  double instanceExtentAlong,
                                                  std::string* error)
{
    std::vector<PatternInstance> out;
    const PathWalkParams walk = walkParamsFor(def, instanceExtentAlong);

    std::string problem;
    const std::vector<PathSeat> seats = walkPathGuide(guide, walk, &problem);
    if (seats.empty()) {
        if (error) *error = problem.empty() ? "The walk placed nothing." : problem;
        return out;
    }

    // Turns are measured against the SEED's tangent, so the source keeps the
    // angle it was drawn at and every other instance turns relative to it.
    // Measuring from absolute zero instead would spin the source itself the
    // moment the guide was not axis aligned.
    const double seedTangent = seats.front().tangentDeg;
    out.reserve(seats.size());
    for (const PathSeat& seat : seats) {
        PatternInstance one;
        one.ix = seat.branch;
        one.iy = seat.index;
        one.offset = Point2D(seat.position.x - groupPivot.x, seat.position.y - groupPivot.y);
        switch (def.orientation) {
        case PatternInstanceOrientation::Tangent:
            one.turn = seat.tangentDeg - seedTangent;
            break;
        case PatternInstanceOrientation::Normal:
            one.turn = seat.tangentDeg - seedTangent + 90.0;
            break;
        case PatternInstanceOrientation::Parallel:
            one.turn = 0.0;    // the ferris wheel: position only
            break;
        }
        out.push_back(one);
    }
    if (error) error->clear();
    return out;
}


PathPatternSurvival pathPatternAfterGuideLoss(PathPatternDef& def,
                                              const std::vector<int>& removedIds,
                                              const std::vector<Entity>& remaining)
{
    bool touched = false;
    std::vector<int> kept;
    for (int id : def.pathEntityIds) {
        bool gone = false;
        for (int dead : removedIds) {
            if (dead == id) { gone = true; break; }
        }
        if (gone) touched = true; else kept.push_back(id);
    }
    if (!touched) return PathPatternSurvival::Unaffected;

    def.pathEntityIds = kept;
    if (kept.empty()) return PathPatternSurvival::Dead;

    // Is the seed still ON the guide? If its own segment went, the walk has
    // no origin: not a smaller pattern, no pattern.
    double best = 1e308;
    for (int id : kept) {
        const Entity* e = findEntityById(remaining, id);
        if (!e) continue;
        const std::vector<Point2D> poly = tessellate(*e, def.tessellation);
        if (poly.size() < 2) continue;
        double off = 1e308;
        closestArcLength(poly, def.seed, &off);
        if (off < best) best = off;
    }
    // "On the guide" is judged against the two things that actually blur the
    // answer (how coarsely the guide was sampled, and how close two points
    // must be to count as joined) rather than an invented fudge factor. A
    // seed sitting exactly on a joint between a deleted segment and a kept
    // one measures zero against the kept one, so it survives, which is right:
    // the joint is still there.
    if (best > def.tessellation + def.tolerance) return PathPatternSurvival::Dead;
    return PathPatternSurvival::Shrunk;
}


// =====================================================================
//  Deformation along a path
// =====================================================================

namespace {

/// The frame at arc length `s` along a polyline: where it is, and which way
/// it is going. `s` outside the polyline is clamped to its ends, so an
/// instance that overhangs a tip flattens out rather than flying off.
bool frameAt(const std::vector<Point2D>& poly, double s, Point2D& pos, Point2D& tangent)
{
    if (poly.size() < 2) return false;
    double run = 0.0;
    for (std::size_t i = 0; i + 1 < poly.size(); ++i) {
        const Point2D a = poly[i];
        const Point2D b = poly[i + 1];
        const double seg = dist(a, b);
        if (seg < 1e-12) continue;
        if (s <= run + seg || i + 2 == poly.size()) {
            const double t = (s - run) / seg;
            pos = Point2D(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
            tangent = Point2D((b.x - a.x) / seg, (b.y - a.y) / seg);
            return true;
        }
        run += seg;
    }
    return false;
}

}  // namespace

bool flowPointAlongPath(const Point2D& p, const Point2D& sourcePivot, const PathBranch& branch,
                        double seatAlong, double seatTurnDeg, Point2D& out)
{
    if (branch.poly.size() < 2) return false;
    // Read the point in the seat's frame, then place it through the frame at
    // its OWN position along the branch. That per-point frame is the whole
    // difference between bending and merely moving.
    const Point2D rel(p.x - sourcePivot.x, p.y - sourcePivot.y);
    const Point2D local = geometry::rotatePoint(rel, seatTurnDeg);
    // x runs ALONG the branch, y ACROSS it. Unlike the circular case the
    // basis here is built from the tangent directly, so there is no
    // handedness trap to fall into.
    Point2D at;
    Point2D tangent;
    if (!frameAt(branch.poly, seatAlong - branch.originAlong + local.x, at, tangent)) return false;
    const Point2D normal(-tangent.y, tangent.x);
    out = Point2D(at.x + normal.x * local.y, at.y + normal.y * local.y);
    return true;
}

DeformResult deformEntityOnPath(const Entity& source, const Point2D& sourcePivot,
                                const PathBranch& branch, double seatAlong,
                                double seatTurnDeg, double tolerance,
                                std::vector<Entity>& out, bool* spansJunction)
{
    if (spansJunction) *spansJunction = false;
    if (branch.poly.size() < 2) return DeformResult::Refused;

    // Where the seat sits in the polyline's own measure.
    const double seatAt = seatAlong - branch.originAlong;
    const double total = geometry::pathLength(branch.poly);

    const auto flow = [&](const Point2D& p, Point2D& moved) {
        return flowPointAlongPath(p, sourcePivot, branch, seatAlong, seatTurnDeg, moved);
    };

    // Nothing converts exactly along a general curve, so the whole entity is
    // tessellated and comes back as one spline. That is consequence 2 above
    // in full force: a straight edge flowed along a curve is not a line.
    std::vector<Point2D> poly = tessellate(source, tolerance);
    if (poly.size() < 2) return DeformResult::Refused;

    // Refuse a fold. Along a curve the inner offset inverts where the
    // across-distance exceeds the local radius of curvature, and the test
    // for it is direct: neighboring points must keep their order along the
    // branch after flowing. Where they cross, the material has folded
    // through itself, which has no defined answer.
    std::vector<Point2D> mapped;
    mapped.reserve(poly.size());
    double lowAlong = 0.0;
    double highAlong = 0.0;
    bool first = true;
    for (const Point2D& q : poly) {
        const Point2D rel(q.x - sourcePivot.x, q.y - sourcePivot.y);
        const Point2D local = geometry::rotatePoint(rel, seatTurnDeg);
        if (first) { lowAlong = highAlong = local.x; first = false; }
        lowAlong = std::min(lowAlong, local.x);
        highAlong = std::max(highAlong, local.x);
        Point2D moved;
        if (!flow(q, moved)) return DeformResult::Refused;
        mapped.push_back(moved);
    }

    // A fold shows up as the flowed outline reversing on itself: two source
    // points that were apart across the branch landing on the wrong sides.
    // Measured as a length that collapses, which is cheap and catches the
    // case that matters.
    const double before = geometry::pathLength(poly);
    const double after = geometry::pathLength(mapped);
    if (before > 1e-9 && after < before * 0.05) {
        return DeformResult::Refused;   // collapsed through a center of curvature
    }

    // Did this instance reach a junction? The walk made the branch one
    // continuous curve through it, so the answer along the continuation is
    // right; what is missing is the material fanning into the siblings.
    if (spansJunction) {
        *spansJunction = (seatAt + lowAlong < -tolerance)
                         || (seatAt + highAlong > total + tolerance);
    }

    Entity spline = createSpline(source.id, mapped);
    spline.isConstruction = source.isConstruction;
    const double z = source.points.empty() ? 0.0 : source.points.front().z;
    for (Point3& v : spline.points) v.z = z;
    out.push_back(spline);
    return DeformResult::Tessellated;
}


PathDeformResult pathPatternDeformed(const PathPatternDef& def, const PathGuide& guide,
                                     const std::vector<Entity>& sources,
                                     const Point2D& groupPivot, double instanceExtentAlong,
                                     const std::vector<PatternInstanceFlip>& flips)
{
    PathDeformResult result;
    const DeformMethod* method = findDeformMethod(def.deformation);
    if (!method) {
        result.problem = "This pattern names a deformation method that is not available.";
        return result;
    }

    const PathWalkParams walk = walkParamsFor(def, instanceExtentAlong);

    std::vector<PathBranch> branches;
    std::string problem;
    const std::vector<PathSeat> seats = walkPathGuide(guide, walk, &problem, &branches);
    if (seats.empty()) {
        result.problem = problem.empty() ? "The walk placed nothing." : problem;
        return result;
    }

    // Turns are measured against the seed's own tangent, as in the rigid
    // case, so the source keeps the angle it was drawn at.
    const double seedTangent = seats.front().tangentDeg;

    for (const PathSeat& seat : seats) {
        const PathBranch* branch = nullptr;
        for (const PathBranch& b : branches)
            if (b.branch == seat.branch) { branch = &b; break; }
        if (!branch) continue;

        // How far the source must be turned to sit in this seat's frame.
        // Parallel keeps the source's own angle, so it turns by the seat's
        // whole tangent instead of following it.
        double turn = 0.0;
        switch (def.orientation) {
        case PatternInstanceOrientation::Tangent: turn = -seedTangent; break;
        case PatternInstanceOrientation::Normal:  turn = -seedTangent - 90.0; break;
        case PatternInstanceOrientation::Parallel:
            turn = -seat.tangentDeg;
            break;
        }
        turn -= def.instanceAngle;

        const unsigned flip = patternFlipAt(flips, seat.branch, seat.index);
        for (const Entity& original : sources) {
            // Flipped in the travel frame at the seed: forward is the path's
            // direction there, so horizontal swaps left and right of it.
            Entity source = original;
            flipEntityAbout(source, groupPivot, flip, seedTangent - 90.0);
            std::vector<Entity> out;
            bool spans = false;
            // The method gets the whole guide and every branch as well as the
            // instance's own, so one that looks past a junction can.
            DeformContext ctx;
            ctx.kind = PatternKind::Path;
            ctx.ix = seat.branch;
            ctx.iy = seat.index;
            ctx.flip = flip;
            ctx.pivot = groupPivot;
            ctx.tolerance = def.tessellation;
            ctx.pathGuide = &guide;
            ctx.branches = &branches;
            ctx.branch = branch;
            ctx.along = seat.alongFromSeed;
            ctx.turnDeg = turn;
            ctx.spansJunction = &spans;
            const DeformResult r = deformWithMethod(*method, ctx, source, out);
            if (r == DeformResult::Refused) {
                result.pieces.clear();
                result.owner.clear();
                result.sourceOf.clear();
                result.problem = (method->key == "flow")
                    ? "Cannot deform: the path curves tighter than the geometry is wide, so "
                      "part of it would fold through itself. Widen the curve, or narrow the "
                      "geometry."
                    : "Cannot deform: the method refused part of the geometry.";
                return result;
            }
            if (r == DeformResult::Tessellated) result.approximated = true;
            if (spans) result.spannedJunction = true;
            for (Entity& piece : out) {
                result.pieces.push_back(piece);
                result.owner.push_back({seat.branch, seat.index});
                result.sourceOf.push_back(source.id);
            }
        }
    }
    if (result.pieces.empty()) result.problem = "The pattern produced no geometry.";
    return result;
}

}  // namespace sketch
}  // namespace hobbycad
