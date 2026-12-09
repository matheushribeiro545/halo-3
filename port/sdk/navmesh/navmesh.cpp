#include "navmesh.h"
#include "DetourAlloc.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <zlib.h>

namespace h3nav {
namespace {
// v1 is an explicitly little-endian, 32-bit dtPolyRef Detour 1.6 tile set.
static_assert(sizeof(dtPolyRef) == 4 && sizeof(float) == 4 && sizeof(dtNavMeshParams) == 28);
void require(bool valid, const char *message) {
    if (!valid)
        throw std::runtime_error(message);
}
void checkHost() {
    const uint32_t one = 1;
    require(*reinterpret_cast<const unsigned char *>(&one) == 1, "sidecars require a little-endian host");
}
template <class T> void put(std::ostream &out, const T &value) {
    out.write(reinterpret_cast<const char *>(&value), sizeof(value));
}
template <class T> T get(std::istream &in) {
    T value;
    in.read(reinterpret_cast<char *>(&value), sizeof(value));
    return value;
}
bool finite(Vec3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
unsigned refBits(unsigned capacity) {
    unsigned bits = 0;
    for (unsigned i = capacity - 1; i; i >>= 1)
        ++bits;
    return bits;
}
void validateTile(const unsigned char *data, size_t size, int limit) {
    require(size >= sizeof(dtMeshHeader), "truncated Detour header");
    const auto &h = *reinterpret_cast<const dtMeshHeader *>(data);
    require(h.magic == DT_NAVMESH_MAGIC && h.version == DT_NAVMESH_VERSION && h.polyCount > 0 &&
                h.polyCount <= limit && h.vertCount > 0 && h.vertCount <= 65535 && h.maxLinkCount > 0 &&
                h.detailMeshCount == h.polyCount && h.offMeshConCount == 0 && h.detailVertCount >= 0 &&
                h.detailTriCount > 0 && h.bvNodeCount >= 0 && finite(halo(h.bmin)) && finite(halo(h.bmax)) &&
                std::isfinite(h.bvQuantFactor) && h.bvQuantFactor > 0,
            "invalid Detour header");
    size_t offset = sizeof(h);
    auto take = [&](int count, size_t stride) {
        require(count >= 0 && static_cast<size_t>(count) <= (size - offset) / stride, "truncated Detour tile");
        const size_t bytes = static_cast<size_t>(count) * stride;
        const unsigned char *start = data + offset;
        offset += bytes; // All v1 sections are multiples of four bytes.
        return start;
    };
    const auto *verts = reinterpret_cast<const float *>(take(h.vertCount, 12));
    const auto *polys = reinterpret_cast<const dtPoly *>(take(h.polyCount, sizeof(dtPoly)));
    take(h.maxLinkCount, sizeof(dtLink));
    const auto *details =
        reinterpret_cast<const dtPolyDetail *>(take(h.detailMeshCount, sizeof(dtPolyDetail)));
    const auto *detailVerts = reinterpret_cast<const float *>(take(h.detailVertCount, 12));
    const auto *tris = take(h.detailTriCount, 4);
    const auto *tree = reinterpret_cast<const dtBVNode *>(take(h.bvNodeCount, sizeof(dtBVNode)));
    require(offset == size, "unexpected Detour tile size");
    for (int i = 0; i < h.vertCount * 3; ++i)
        require(std::isfinite(verts[i]), "invalid tile vertex");
    for (int i = 0; i < h.detailVertCount * 3; ++i)
        require(std::isfinite(detailVerts[i]), "invalid detail vertex");
    for (int i = 0; i < h.polyCount; ++i) {
        auto &p = polys[i];
        require(p.vertCount >= 3 && p.vertCount <= DT_VERTS_PER_POLYGON &&
                    p.getType() == DT_POLYTYPE_GROUND,
                "invalid polygon");
        for (int k = 0; k < p.vertCount; ++k) {
            unsigned n = p.neis[k];
            require(p.verts[k] < h.vertCount &&
                        ((n & DT_EXT_LINK) ? (n & ~DT_EXT_LINK) <= 7 : n <= unsigned(h.polyCount)),
                    "invalid polygon index");
        }
        auto &d = details[i];
        require(uint64_t(d.vertBase) + d.vertCount <= unsigned(h.detailVertCount) && d.triCount &&
                    uint64_t(d.triBase) + d.triCount <= unsigned(h.detailTriCount),
                "invalid detail mesh");
        for (unsigned t = d.triBase; t < d.triBase + d.triCount; ++t)
            for (int k = 0; k < 3; ++k)
                require(tris[4 * t + k] < p.vertCount + d.vertCount, "invalid detail triangle");
    }
    for (int i = 0; i < h.bvNodeCount; ++i)
        require(tree[i].i < h.polyCount && tree[i].i >= i - h.bvNodeCount, "invalid bounding volume node");
}
} // namespace
void save(const Mesh &mesh, const std::string &path) {
    checkHost();
    const dtNavMesh &nav = *mesh.nav;
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path, std::ios::binary);
    out.write("H3NAV\x01\0\0", 8);
    put(out, *nav.getParams());
    uint32_t count = 0;
    for (int i = 0; i < nav.getMaxTiles(); ++i)
        if (nav.getTile(i)->header)
            ++count;
    put(out, count);
    put(out, uint32_t(mesh.links.size()));
    put(out, uint32_t(mesh.markers.size()));
    for (int i = 0; i < nav.getMaxTiles(); ++i) {
        const dtMeshTile *tile = nav.getTile(i);
        if (!tile->header)
            continue;
        uLongf size = compressBound(tile->dataSize);
        std::vector<unsigned char> compressed(size);
        require(compress2(compressed.data(), &size, tile->data, tile->dataSize, Z_BEST_SPEED) == Z_OK,
                "tile compression failed");
        put(out, nav.getTileRef(tile));
        put(out, uint32_t(tile->dataSize));
        put(out, uint32_t(size));
        out.write(reinterpret_cast<char *>(compressed.data()), size);
    }
    for (auto &link : mesh.links) {
        put(out, link.kind);
        put(out, link.from);
        put(out, link.to);
        put(out, link.start);
        put(out, link.end);
    }
    for (auto &m : mesh.markers) {
        require(!m.kind.empty() && m.kind.size() <= 255, "invalid marker kind");
        put(out, uint8_t(m.kind.size()));
        out.write(m.kind.data(), m.kind.size());
        put(out, m.position);
        require(m.source.size() <= 65535, "marker source exceeds format limit");
        put(out, uint16_t(m.source.size()));
        out.write(m.source.data(), m.source.size());
    }
    out.close();
}
Mesh load(const std::string &path) {
    checkHost();
    std::ifstream in(path, std::ios::binary);
    require(in.is_open(), "cannot open sidecar");
    in.exceptions(std::ios::badbit | std::ios::failbit);
    char magic[8];
    in.read(magic, sizeof(magic));
    require(!std::memcmp(magic, "H3NAV\x01\0\0", 8), "unknown sidecar version");
    auto params = get<dtNavMeshParams>(in);
    auto count = get<uint32_t>(in), linkCount = get<uint32_t>(in), markerCount = get<uint32_t>(in);
    require(params.maxTiles > 0 && params.maxTiles <= (1 << 20) && count &&
                count <= unsigned(params.maxTiles) && params.maxPolys > 0 && params.maxPolys <= (1 << 20) &&
                linkCount <= 4000000 && markerCount <= 1000000 && std::isfinite(params.tileWidth) &&
                std::isfinite(params.tileHeight) && params.tileWidth > 0 && params.tileHeight > 0 &&
                finite(halo(params.orig)),
            "invalid sidecar dimensions");
    require(refBits(params.maxTiles) + refBits(params.maxPolys) <= 22, "tile set exceeds reference bit budget");
    Mesh mesh;
    mesh.nav.reset(dtAllocNavMesh());
    require(mesh.nav && dtStatusSucceed(mesh.nav->init(&params)), "could not initialize tile set");
    for (uint32_t i = 0; i < count; ++i) {
        auto ref = get<dtTileRef>(in), bytes = get<uint32_t>(in), packed = get<uint32_t>(in);
        require(ref && bytes && bytes <= (1 << 24) && packed && packed <= compressBound(bytes),
                "invalid tile length");
        std::vector<unsigned char> compressed(packed);
        in.read(reinterpret_cast<char *>(compressed.data()), packed);
        std::unique_ptr<unsigned char, decltype(&dtFree)> data(
            static_cast<unsigned char *>(dtAlloc(bytes, DT_ALLOC_PERM)), dtFree);
        uLongf length = bytes;
        require(data && uncompress(data.get(), &length, compressed.data(), packed) == Z_OK &&
                    length == bytes,
                "corrupt compressed tile");
        validateTile(data.get(), bytes, params.maxPolys);
        require(dtStatusSucceed(mesh.nav->addTile(data.get(), bytes, DT_TILE_FREE_DATA, ref, nullptr)),
                "invalid or duplicate Detour tile");
        data.release();
    }
    for (uint32_t i = 0; i < linkCount; ++i) {
        Link link;
        link.kind = get<LinkKind>(in);
        link.from = get<dtPolyRef>(in);
        link.to = get<dtPolyRef>(in);
        link.start = get<Vec3>(in);
        link.end = get<Vec3>(in);
        require(link.kind <= LinkKind::Drop && mesh.nav->isValidPolyRef(link.from) &&
                    mesh.nav->isValidPolyRef(link.to) && finite(link.start) && finite(link.end),
                "invalid directed link");
        mesh.links.push_back(link);
    }
    for (uint32_t i = 0; i < markerCount; ++i) {
        std::string kind(get<uint8_t>(in), '\0');
        require(!kind.empty(), "empty marker kind");
        in.read(kind.data(), kind.size());
        auto p = get<Vec3>(in);
        require(finite(p), "invalid marker position");
        std::string source(get<uint16_t>(in), '\0');
        in.read(source.data(), source.size());
        mesh.markers.push_back({kind, p, source});
    }
    require(in.peek() == EOF, "unexpected trailing sidecar data");
    return mesh;
}
} // namespace h3nav
