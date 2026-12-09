#include "navmesh.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>

namespace h3nav {
namespace {
float distance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

// Detour findNearestPoly discounts climb when directly above a polygon. QA needs
// true Euclidean distance and all candidates, including vertically stacked decks,
// while penalizing snapping upward through ceilings onto upper decks.
class Closest : public dtPolyQuery {
  public:
    Closest(const dtNavMeshQuery &query, Vec3 point, float maxDist, float horizLimit, float downLimit,
            float upLimit, unsigned char minArea = 0)
        : query(query), point(point), maxDist(maxDist), horizLimit(horizLimit), downLimit(downLimit),
          upLimit(upLimit), minArea(minArea), result{0, {}, maxDist},
          bestScore(std::numeric_limits<float>::infinity()) {}

    void process(const dtMeshTile *, dtPoly **polys, dtPolyRef *refs, int count) override {
        auto pos = detour(point);
        for (int i = 0; i < count; ++i) {
            if (minArea && polys[i]->getArea() < minArea)
                continue;
            float p[3];
            if (dtStatusFailed(query.closestPointOnPoly(refs[i], pos.data(), p, nullptr)))
                continue;
            Vec3 hp = halo(p);
            const float dx = hp.x - point.x;
            const float dy = hp.y - point.y;
            const float dz = hp.z - point.z;
            if (std::hypot(dx, dy) > horizLimit || dz > upLimit || -dz > downLimit)
                continue;
            const float d = std::hypot(dx, dy, dz);
            if (d >= maxDist)
                continue;
            // Strongly discourage snapping upward onto an overhead catwalk/ceiling (> 0.35 WU above query).
            float score = d;
            if (dz > 0.35f)
                score += (dz - 0.35f) * 3.5f;
            if (score < bestScore || (score == bestScore && (!result.ref || refs[i] < result.ref))) {
                bestScore = score;
                result = {refs[i], hp, d};
            }
        }
    }

    const dtNavMeshQuery &query;
    Vec3 point;
    float maxDist;
    float horizLimit;
    float downLimit;
    float upLimit;
    unsigned char minArea;
    Snap result;
    float bestScore;
};
} // namespace

Query::Query(const Mesh &source) : mesh(source) {
    const dtNavMesh &nav = *mesh.nav;
    if (dtStatusFailed(query.init(&nav, 1024)))
        throw std::runtime_error("could not initialize Detour query");
    for (int i = 0; i < nav.getMaxTiles(); ++i) {
        const auto *tile = nav.getTile(i);
        if (!tile->header)
            continue;
        for (int j = 0; j < tile->header->polyCount; ++j) {
            const auto &poly = tile->polys[j];
            Vec3 c{};
            for (int k = 0; k < poly.vertCount; ++k) {
                Vec3 v = halo(tile->verts + 3 * poly.verts[k]);
                c.x += v.x;
                c.y += v.y;
                c.z += v.z;
            }
            c = {c.x / poly.vertCount, c.y / poly.vertCount, c.z / poly.vertCount};
            dtPolyRef ref = nav.getPolyRefBase(tile) | j;
            indices.emplace(ref, nodes.size());
            if (poly.getArea() >= kAreaVehicle)
                hasVehicleAreas = true;
            nodes.push_back({ref, c, poly.getArea(), 255, {}});
        }
    }
    std::queue<size_t> bfs;
    for (size_t ni = 0; ni < nodes.size(); ++ni) {
        auto &node = nodes[ni];
        const dtMeshTile *tile;
        const dtPoly *poly;
        nav.getTileAndPolyByRefUnsafe(node.ref, &tile, &poly);
        unsigned edgeMask = 0;
        for (unsigned i = poly->firstLink; i != DT_NULL_LINK; i = tile->links[i].next) {
            size_t dest = indices.at(tile->links[i].ref);
            const dtLink &portal = tile->links[i];
            edgeMask |= (1u << portal.edge);
            Vec3 a = halo(tile->verts + 3 * poly->verts[portal.edge]);
            Vec3 b = halo(tile->verts + 3 * poly->verts[(portal.edge + 1) % poly->vertCount]);
            float width = std::hypot(a.x - b.x, a.y - b.y);
            float tMid = 0.5f;
            if (portal.side != 0xff) {
                width *= (portal.bmax - portal.bmin) / 255.f;
                tMid = 0.5f * (portal.bmin + portal.bmax) / 255.f;
            }
            Vec3 mid{a.x + (b.x - a.x) * tMid, a.y + (b.y - a.y) * tMid, a.z + (b.z - a.z) * tMid};
            // Route through the shared portal midpoint rather than cutting across skewed polygon centroids.
            float edgeCost = distance(node.center, mid) + distance(mid, nodes[dest].center);
            node.edges.push_back({dest, -1, edgeCost, width, mid});
        }
        unsigned fullMask = (1u << poly->vertCount) - 1u;
        if ((edgeMask & fullMask) != fullMask || node.area < kAreaVehicleWide) {
            node.wallHops = 0;
            bfs.push(ni);
        }
    }
    while (!bfs.empty()) {
        size_t cur = bfs.front();
        bfs.pop();
        unsigned char nextHop = nodes[cur].wallHops < 15 ? static_cast<unsigned char>(nodes[cur].wallHops + 1) : 15;
        for (const auto &e : nodes[cur].edges) {
            if (nodes[e.to].wallHops > nextHop) {
                nodes[e.to].wallHops = nextHop;
                bfs.push(e.to);
            }
        }
    }
    for (size_t i = 0; i < mesh.links.size(); ++i) {
        auto &l = mesh.links[i];
        auto &n = nodes[indices.at(l.from)];
        size_t dest = indices.at(l.to);
        float cost = distance(n.center, l.start) + distance(l.end, nodes[dest].center);
        if (l.kind != LinkKind::Teleport)
            cost += distance(l.start, l.end);
        const float horiz = std::hypot(l.end.x - l.start.x, l.end.y - l.start.y);
        const float dz = l.end.z - l.start.z;
        if (l.kind == LinkKind::Jump) {
            // Prefer safe walkable ramps/bridges over risky long/high gap jumps (e.g. Guardian voids)
            // while keeping required jumps fully reachable when no walkable path exists.
            float pen = 1.2f;
            if (horiz > 1.25f)
                pen += 4.5f * (horiz - 1.25f);
            if (dz > 0.45f)
                pen += 6.0f * (dz - 0.45f);
            if (horiz > 1.75f || (horiz > 1.45f && dz > 0.40f))
                pen += 22.0f;
            cost += pen;
        } else if (l.kind == LinkKind::Drop) {
            float pen = 0.8f;
            if (horiz > 1.15f)
                pen += 5.0f * (horiz - 1.15f);
            if (horiz > 1.85f)
                pen += 18.0f;
            cost += pen;
        }
        n.edges.push_back({dest, static_cast<int>(i), cost, 0, l.end});
        float separation = distance(n.center, nodes[dest].center);
        if (separation > 0)
            heuristicScale = std::min(heuristicScale, cost / separation);
    }

    scratch.parent.resize(nodes.size(), nodes.size());
    scratch.action.resize(nodes.size(), -1);
    scratch.cost.resize(nodes.size(), std::numeric_limits<float>::infinity());
    scratch.stamp.resize(nodes.size(), 0);
}

Snap Query::snap(Vec3 point, float radius) const {
    return snapArea(point, radius, 0);
}

Snap Query::snapArea(Vec3 point, float radius, unsigned char minArea) const {
    Closest match(query, point, radius, radius, radius, radius, minArea);
    dtQueryFilter filter;
    const float ext[3] = {radius, radius, radius};
    if (dtStatusFailed(query.queryPolygons(detour(point).data(), ext, &filter, &match)))
        throw std::runtime_error("Detour polygon query failed");
    return match.result;
}

Snap Query::snapBox(Vec3 point, float horizRadius, float downRadius, float upRadius, unsigned char minArea) const {
    const float maxVert = std::max(downRadius, upRadius);
    const float maxDist = std::hypot(horizRadius, maxVert) + 1e-3f;
    Closest match(query, point, maxDist, horizRadius, downRadius, upRadius, minArea);
    dtQueryFilter filter;
    // Center the Detour query box vertically on [point.z - downRadius, point.z + upRadius].
    Vec3 boxCenter{point.x, point.y, point.z + 0.5f * (upRadius - downRadius)};
    const float halfVert = 0.5f * (upRadius + downRadius);
    const float ext[3] = {horizRadius, halfVert, horizRadius};
    if (dtStatusFailed(query.queryPolygons(detour(boxCenter).data(), ext, &filter, &match)))
        throw std::runtime_error("Detour polygon query failed");
    return match.result;
}

std::vector<bool> Query::reachable(dtPolyRef ref) const {
    std::vector<bool> visited(nodes.size());
    if (!ref)
        return visited;
    std::vector<size_t> stack{indices.at(ref)};
    visited[stack.front()] = true;
    while (!stack.empty()) {
        auto i = stack.back();
        stack.pop_back();
        for (auto &e : nodes[i].edges) {
            if (visited[e.to])
                continue;
            visited[e.to] = true;
            stack.push_back(e.to);
        }
    }
    return visited;
}

std::vector<Waypoint> Query::path(const Snap &start, const Snap &end, float minimumPortalWidth) const {
    if (!start.ref || !end.ref)
        return {};
    const size_t first = index(start.ref);
    dtQueryFilter wallFilter;

    auto pushAwayFromWalls = [&](dtPolyRef ref, const float *pt, float margin, Vec3 &outHalo) -> bool {
        if (!ref || margin <= 0.05f)
            return false;
        float hitDist = 0.f;
        float hitPos[3]{};
        float hitNormal[3]{};
        if (dtStatusFailed(query.findDistanceToWall(ref, pt, margin, &wallFilter, &hitDist, hitPos, hitNormal)))
            return false;
        if (hitDist >= margin)
            return false;
        const float nlen = std::hypot(hitNormal[0], hitNormal[2]);
        if (nlen < 1e-4f)
            return false;
        const float nx = hitNormal[0] / nlen;
        const float nz = hitNormal[2] / nlen;
        const float pushFull = margin - hitDist;

        for (float frac : {1.0f, 0.5f}) {
            const float step = pushFull * frac;
            const float desired[3] = {pt[0] + nx * step, pt[1], pt[2] + nz * step};
            float slid[3]{};
            dtPolyRef visited[16]{};
            int nvis = 0;
            if (dtStatusFailed(query.moveAlongSurface(ref, pt, desired, &wallFilter, slid, visited, &nvis, 16)) ||
                nvis <= 0)
                continue;
            const dtPolyRef endRef = visited[nvis - 1];
            float newDist = 0.f;
            float dummyPos[3]{}, dummyNorm[3]{};
            if (dtStatusFailed(
                    query.findDistanceToWall(endRef, slid, margin, &wallFilter, &newDist, dummyPos, dummyNorm)))
                continue;
            if (newDist > hitDist + 0.02f) {
                float snapped[3]{};
                if (dtStatusSucceed(query.closestPointOnPoly(endRef, slid, snapped, nullptr)))
                    outHalo = halo(snapped);
                else
                    outHalo = halo(slid);
                return true;
            }
        }
        return false;
    };

    auto solve = [&](const Snap &goalSnap, unsigned char tier, bool strictBoundary,
                     float portalMin) -> std::vector<Waypoint> {
        const size_t last = index(goalSnap.ref);
        if (++scratch.generation == 0) {
            std::fill(scratch.stamp.begin(), scratch.stamp.end(), 0);
            scratch.generation = 1;
        }
        const uint32_t gen = scratch.generation;
        auto nodeCost = [&](size_t idx) -> float & {
            if (scratch.stamp[idx] != gen) {
                scratch.stamp[idx] = gen;
                scratch.cost[idx] = std::numeric_limits<float>::infinity();
                scratch.parent[idx] = nodes.size();
                scratch.action[idx] = -1;
            }
            return scratch.cost[idx];
        };

        using Item = std::pair<float, size_t>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
        nodeCost(first) = 0.f;
        // Ensure last is stamped so its cost reads infinity if unreached.
        (void)nodeCost(last);

        auto estimate = [&](size_t i) {
            return heuristicScale * distance(nodes[i].center, nodes[last].center);
        };
        queue.emplace(estimate(first), first);
        while (!queue.empty()) {
            auto [score, n] = queue.top();
            queue.pop();
            if (n == last)
                break;
            if (score > nodeCost(n) + estimate(n))
                continue;
            const unsigned char fromArea = nodes[n].area;
            for (auto &e : nodes[n].edges) {
                if (minimumPortalWidth > 0.f) {
                    // Vehicles never use off-mesh traversal links (teleporters, lifts, jumps, drops).
                    if (e.link >= 0)
                        continue;
                    if (portalMin > 4.0f) {
                        if (e.width < portalMin)
                            continue;
                    } else if (fromArea >= tier && nodes[e.to].area >= tier) {
                        // Both polygons passed continuous 3D vehicle-clearance checks; only reject micro-slivers.
                        if (e.width < 0.45f)
                            continue;
                    } else {
                        // Escaping or crossing non-vehicle ground: require genuine portal width.
                        if (e.width < portalMin)
                            continue;
                    }
                }
                const unsigned char toArea = nodes[e.to].area;
                // Hard vehicle boundary: once inside a valid vehicle corridor, never enter
                // narrow/indoor/rocky polygons. If spawned inside a narrow bay (fromArea < tier),
                // allow escaping out to wider ground with a steep cost penalty.
                if (strictBoundary && tier >= kAreaVehicle && fromArea >= tier && toArea < tier)
                    continue;
                float step_cost = e.cost;
                if (tier >= kAreaVehicle) {
                    if (toArea < tier) {
                        // Never route a ground vehicle over a steep rock ledge or stair when bridging
                        // a non-vehicle seam; prefer flat, wide open road polygons.
                        float dz = nodes[e.to].center.z - nodes[n].center.z;
                        float h = std::hypot(nodes[e.to].center.x - nodes[n].center.x,
                                             nodes[e.to].center.y - nodes[n].center.y);
                        if (!strictBoundary && h > 0.25f && std::fabs(dz) / h > 0.36f)
                            continue;
                        float widthPen = 4.0f / std::max(e.width, 0.5f);
                        step_cost *= (strictBoundary ? 6.0f : (2.4f + widthPen));
                    } else {
                        // Clearance-weighted A*: strongly prefer wide open center lanes over wall-edge polygons.
                        unsigned char hops = nodes[e.to].wallHops;
                        if (hops == 0)
                            step_cost *= 1.48f;
                        else if (hops == 1)
                            step_cost *= 1.16f;
                        if (toArea < kAreaVehicleHeavy && tier == kAreaVehicleWide)
                            step_cost *= 1.15f;
                    }
                }
                float next = nodeCost(n) + step_cost;
                float &destCost = nodeCost(e.to);
                if (next >= destCost)
                    continue;
                destCost = next;
                scratch.parent[e.to] = n;
                scratch.action[e.to] = e.link;
                queue.emplace(next + estimate(e.to), e.to);
            }
        }
        if (!std::isfinite(nodeCost(last)))
            return {};
        std::vector<size_t> route;
        for (size_t n = last; n != first; n = scratch.parent[n])
            route.push_back(n);
        std::reverse(route.begin(), route.end());
        std::vector<Waypoint> result;
        Vec3 begin = start.position;
        std::vector<dtPolyRef> corridor{start.ref};
        const float cornerMargin =
            minimumPortalWidth > 0.f ? std::clamp(minimumPortalWidth * 0.72f, 0.65f, 1.75f) : 0.24f;
        auto walk = [&](Vec3 destination) {
            int capacity = static_cast<int>(corridor.size()) + 3, used = 0;
            std::vector<float> points(capacity * 3);
            std::vector<dtPolyRef> straightRefs(capacity);
            auto status = query.findStraightPath(detour(begin).data(), detour(destination).data(),
                                                 corridor.data(), static_cast<int>(corridor.size()),
                                                 points.data(), nullptr, straightRefs.data(), &used, capacity);
            if (dtStatusFailed(status) || dtStatusDetail(status, DT_PARTIAL_RESULT) ||
                dtStatusDetail(status, DT_BUFFER_TOO_SMALL))
                throw std::runtime_error("Detour could not string-pull the walking corridor");
            for (int i = 0; i < used; ++i) {
                Vec3 wp = halo(&points[3 * i]);
                if (i > 0 && i + 1 < used) {
                    dtPolyRef ref = straightRefs[i];
                    if (!ref && i > 0)
                        ref = straightRefs[i - 1];
                    pushAwayFromWalls(ref, &points[3 * i], cornerMargin, wp);
                }
                result.push_back({wp, -1});
            }
        };
        for (size_t n : route) {
            if (scratch.action[n] >= 0) {
                const auto &link = mesh.links[scratch.action[n]];
                walk(link.start);
                result.back().link = scratch.action[n];
                begin = link.end;
                corridor.clear();
            }
            corridor.push_back(nodes[n].ref);
        }
        walk(goalSnap.position);
        return result;
    };

    if (minimumPortalWidth <= 0.f)
        return solve(end, kAreaFoot, false, 0.f);

    const float portalMin = minimumPortalWidth > 4.0f ? minimumPortalWidth : std::min(minimumPortalWidth, 1.8f);
    const unsigned char reqTier = requiredAreaForWidth(minimumPortalWidth);
    if (!hasVehicleAreas) {
        // Synthetic/unbaked test mesh without area tiers: enforce exact portal width directly.
        return solve(end, kAreaFoot, false, minimumPortalWidth);
    }
    // Pass 1: Strict vehicle-tier corridor (clamping indoor/narrow goals to exterior staging road).
    const unsigned char minTier =
        reqTier == kAreaVehicleHeavy ? kAreaVehicleWide : reqTier;
    Snap stagedEnd = end;
    if (nodes[index(stagedEnd.ref)].area < reqTier) {
        Snap outside = snapArea(end.position, 24.f, reqTier);
        if (!outside.ref && minTier < reqTier)
            outside = snapArea(end.position, 24.f, minTier);
        if (outside.ref)
            stagedEnd = outside;
    }
    for (unsigned char tier = reqTier; tier >= minTier; --tier) {
        Snap target = end;
        if (nodes[index(target.ref)].area < tier) {
            Snap outside = snapArea(end.position, 24.f, tier);
            if (outside.ref)
                target = outside;
        }
        if (nodes[index(target.ref)].area >= tier) {
            auto r = solve(target, tier, true, portalMin);
            if (!r.empty())
                return r;
        }
        if (tier == minTier)
            break;
    }
    // Pass 2: Bridge tile/terrain-bump seams between highway islands while STILL enforcing
    // full vehicle width (`e.width >= minimumPortalWidth`) on every non-tier portal so wide
    // vehicles (Warthog >= 1.95 WU, Scorpion >= 2.75 WU) never squeeze through doorways!
    auto bridged = solve(stagedEnd, reqTier, false, minimumPortalWidth);
    if (!bridged.empty())
        return bridged;
    return {};
}
} // namespace h3nav
