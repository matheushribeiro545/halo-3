#pragma once
#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace h3nav {
// Public coordinates are Halo world units, Z up.
struct Vec3 {
    float x, y, z;
};
inline std::array<float, 3> detour(Vec3 p) { return {p.x, p.z, -p.y}; }
inline Vec3 halo(const float *p) { return {p[0], -p[2], p[1]}; }
enum class LinkKind : uint32_t { Teleport, Lift, Jump, Drop };
struct Link {
    LinkKind kind;
    dtPolyRef from, to;
    Vec3 start, end;
};
struct Marker {
    std::string kind;
    Vec3 position;
    std::string source;
};
struct Mesh {
    std::unique_ptr<dtNavMesh, decltype(&dtFreeNavMesh)> nav{nullptr, dtFreeNavMesh};
    std::vector<Link> links;
    std::vector<Marker> markers;
};
Mesh load(const std::string &path);
void save(const Mesh &mesh, const std::string &path);

struct Snap {
    dtPolyRef ref = 0;
    Vec3 position{};
    float distance;
};
// A link index on a waypoint identifies the action to take to reach the next waypoint.
struct Waypoint {
    Vec3 position;
    int link = -1;
};
class Query {
  public:
    explicit Query(const Mesh &mesh);
    static constexpr unsigned char kAreaFoot = 0;
    static constexpr unsigned char kAreaVehicle = 2;
    static constexpr unsigned char kAreaVehicleWide = 3;
    static constexpr unsigned char kAreaVehicleHeavy = 4;
    static unsigned char requiredAreaForWidth(float width) {
        if (width <= 0.f)
            return kAreaFoot;
        if (width < 1.75f)
            return kAreaVehicle;
        if (width < 2.55f)
            return kAreaVehicleWide;
        return kAreaVehicleHeavy;
    }
    Snap snap(Vec3 point, float radius) const;
    Snap snapArea(Vec3 point, float radius, unsigned char minArea) const;
    Snap snapBox(Vec3 point, float horizRadius, float downRadius, float upRadius, unsigned char minArea = 0) const;
    std::vector<Waypoint> path(const Snap &start, const Snap &end, float minimumPortalWidth = 0) const;
    std::vector<bool> reachable(dtPolyRef start) const;
    size_t index(dtPolyRef ref) const { return indices.at(ref); }
    unsigned char polygonArea(dtPolyRef ref) const { return nodes[indices.at(ref)].area; }
    size_t polygonCount() const { return nodes.size(); }

  private:
    struct Edge {
        size_t to;
        int link;
        float cost, width;
        Vec3 portal;
    };
    struct Node {
        dtPolyRef ref;
        Vec3 center;
        unsigned char area;
        unsigned char wallHops;
        std::vector<Edge> edges;
    };
    struct Scratch {
        std::vector<size_t> parent;
        std::vector<int> action;
        std::vector<float> cost;
        std::vector<uint32_t> stamp;
        uint32_t generation = 0;
    };
    const Mesh &mesh;
    dtNavMeshQuery query;
    float heuristicScale = 1;
    bool hasVehicleAreas = false;
    std::vector<Node> nodes;
    std::unordered_map<dtPolyRef, size_t> indices;
    mutable Scratch scratch;
};
} // namespace h3nav
