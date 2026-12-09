#include "navigation.h"
#include "../navmesh/navmesh.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <vector>
#endif

namespace fs = std::filesystem;
namespace {
struct TacticalSpot {
    h3nav::Vec3 position;
    int kind;
};
struct ObjectNav {
    std::string name;
    bool attempted = false;
    std::optional<h3nav::Mesh> mesh;
    std::optional<h3nav::Query> query;
    bot_point bmin = {};
    bot_point bmax = {};
};
std::optional<h3nav::Mesh> mesh;
std::optional<h3nav::Query> query;
std::vector<std::unique_ptr<ObjectNav>> object_navs;
std::vector<bool> spawn_reachable;
std::vector<h3nav::Vec3> roam_spots;
std::vector<h3nav::Vec3> power_weapons;
std::vector<h3nav::Vec3> vehicle_spots;
std::vector<TacticalSpot> tactical_spots;
std::vector<h3nav::Link> lifts;

fs::path executable_directory() {
#ifdef _WIN32
    wchar_t path[32768];
    auto n = GetModuleFileNameW(nullptr, path, 32768);
    return n && n < 32768 ? fs::path(path).parent_path() : fs::path();
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0)
        return fs::path();
    std::vector<char> buf(size);
    if (_NSGetExecutablePath(buf.data(), &size) != 0)
        return fs::path();
    std::error_code ec;
    auto canon = fs::weakly_canonical(fs::path(buf.data()), ec);
    return (ec ? fs::path(buf.data()) : canon).parent_path();
#else
    std::error_code ec;
    auto p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path() : p.parent_path();
#endif
}

std::vector<fs::path> nav_search_dirs() {
    std::vector<fs::path> paths;
    if (auto override_dir = std::getenv("HALO3_NAVMESH_DIR"); override_dir && *override_dir) {
        paths.emplace_back(override_dir);
    } else {
        auto exe = executable_directory();
        if (!exe.empty()) {
            paths.push_back(exe);
            paths.push_back(exe / "navmeshes");
#ifdef __APPLE__
            auto res = exe.parent_path() / "Resources";
            paths.push_back(res / "navmeshes");
            paths.push_back(res);
#endif
            paths.push_back(exe / "data" / "maps");
            paths.push_back(exe / "maps");
            paths.push_back(exe / "maps" / "navmeshes");
        }
        for (auto key : {"HALO3_DATA", "HALO3_DISC"})
            if (auto root = std::getenv(key); root && *root) {
                paths.push_back(fs::path(root) / "navmeshes");
                paths.push_back(fs::path(root) / "maps");
            }
    }
    return paths;
}

bool has_spot_near(const std::vector<TacticalSpot> &list, h3nav::Vec3 p, float min_dist, int kind_filter = -1) {
    float r2 = min_dist * min_dist;
    for (const auto &s : list) {
        if (kind_filter >= 0 && s.kind != kind_filter)
            continue;
        float dx = s.position.x - p.x, dy = s.position.y - p.y, dz = s.position.z - p.z;
        if (dx * dx + dy * dy + dz * dz < r2)
            return true;
    }
    return false;
}

bool is_poly_usable(dtPolyRef ref) {
    if (!ref || !query)
        return false;
    if (spawn_reachable.empty())
        return true;
    const size_t idx = query->index(ref);
    return idx < spawn_reachable.size() && spawn_reachable[idx];
}

h3nav::Snap snap_entity_point(h3nav::Vec3 p, float width) {
    if (!query)
        return {};
    if (width > 0.f) {
        // Prefer snapping directly onto a vehicle corridor polygon when sitting near a road curb.
        const unsigned char reqTier = h3nav::Query::requiredAreaForWidth(width);
        for (unsigned char tier : {reqTier, h3nav::Query::kAreaVehicle}) {
            auto road = query->snapBox(p, 2.2f, 2.2f, 0.9f, tier);
            if (road.ref && std::fabs(road.position.z - p.z) <= 0.95f)
                return road;
            if (tier == h3nav::Query::kAreaVehicle)
                break;
        }
    }
    auto s = query->snap(p, 2.0f);
    if (s.ref)
        return s;
    // Airborne / mid-lift / elevated objective fallback: look further downward than upward.
    return query->snapBox(p, 4.0f, 8.5f, 1.5f, 0);
}
} // namespace

bool PORT_MS_ABI bot_nav_loaded() { return query.has_value(); }

void PORT_MS_ABI bot_nav_close() {
    spawn_reachable.clear();
    roam_spots.clear();
    power_weapons.clear();
    vehicle_spots.clear();
    tactical_spots.clear();
    lifts.clear();
    object_navs.clear();
    query.reset();
    mesh.reset();
}

bool PORT_MS_ABI bot_nav_open(const char *scenario, char *message, int capacity) {
    bot_nav_close();
    try {
        std::string name = scenario;
        name = name.substr(name.find_last_of("/\\") + 1);
        auto file = fs::path(name).replace_extension(".nav");
        auto paths = nav_search_dirs();
        for (auto &dir : paths) {
            auto path = dir / file;
            if (!fs::is_regular_file(path))
                continue;
            mesh.emplace(h3nav::load(path.string()));
            query.emplace(*mesh);

            // Build the primary playable reachability mask from snapped MP spawns.
            spawn_reachable.assign(query->polygonCount(), false);
            std::vector<dtPolyRef> spawn_refs;
            for (const auto &marker : mesh->markers) {
                if (marker.kind != "spawn")
                    continue;
                auto s = query->snapBox(marker.position, 2.0f, 2.5f, 1.0f);
                if (s.ref && std::find(spawn_refs.begin(), spawn_refs.end(), s.ref) == spawn_refs.end())
                    spawn_refs.push_back(s.ref);
            }
            size_t reachable_polys = 0;
            for (dtPolyRef sref : spawn_refs) {
                auto vis = query->reachable(sref);
                for (size_t pi = 0; pi < vis.size(); ++pi) {
                    if (vis[pi] && !spawn_reachable[pi]) {
                        spawn_reachable[pi] = true;
                        ++reachable_polys;
                    }
                }
            }
            if (reachable_polys == 0)
                std::fill(spawn_reachable.begin(), spawn_reachable.end(), true);

            for (const auto &link : mesh->links)
                if (link.kind == h3nav::LinkKind::Lift && is_poly_usable(link.from))
                    lifts.push_back(link);

            std::vector<float> heights;
            for (const auto &marker : mesh->markers) {
                auto snapped = query->snapBox(marker.position, 2.0f, 3.0f, 1.1f);
                if (!snapped.ref || !is_poly_usable(snapped.ref))
                    continue;
                const h3nav::Vec3 pos = snapped.position;
                roam_spots.push_back(pos);

                if (marker.kind == "spawn" || marker.kind == "weapon")
                    heights.push_back(pos.z);
                if (marker.kind == "weapon") {
                    bool added = false;
                    for (const char *power : {"sniper_rifle", "beam_rifle", "rocket_launcher", "spartan_laser",
                                              "shotgun", "energy_blade", "energy_sword", "gravity_hammer"}) {
                        if (marker.source.find(power) != std::string::npos) {
                            power_weapons.push_back(pos);
                            if (!has_spot_near(tactical_spots, pos, 1.5f, bot_spot_power))
                                tactical_spots.push_back({pos, bot_spot_power});
                            added = true;
                            break;
                        }
                    }
                    if (!added) {
                        for (const char *tactical : {"battle_rifle", "covenant_carbine", "brute_shot", "excavator"}) {
                            if (marker.source.find(tactical) != std::string::npos) {
                                if (!has_spot_near(tactical_spots, pos, 2.0f, bot_spot_tactical))
                                    tactical_spots.push_back({pos, bot_spot_tactical});
                                break;
                            }
                        }
                    }
                } else if (marker.kind == "equipment") {
                    if (marker.source.find("powerup_red") != std::string::npos ||
                        marker.source.find("powerup_blue") != std::string::npos) {
                        power_weapons.push_back(pos);
                        if (!has_spot_near(tactical_spots, pos, 1.5f, bot_spot_power))
                            tactical_spots.push_back({pos, bot_spot_power});
                    } else {
                        for (const char *eq : {"bubbleshield", "regenerator", "powerdrain"}) {
                            if (marker.source.find(eq) != std::string::npos) {
                                if (!has_spot_near(tactical_spots, pos, 2.0f, bot_spot_tactical))
                                    tactical_spots.push_back({pos, bot_spot_tactical});
                                break;
                            }
                        }
                    }
                }
            }
            if (heights.size() >= 8) {
                std::sort(heights.begin(), heights.end());
                float z_min = heights.front();
                float z_high = heights[(heights.size() * 3) / 4];
                if (z_high > z_min + 1.3f) {
                    for (const auto &marker : mesh->markers) {
                        if (marker.kind != "spawn" && marker.kind != "weapon")
                            continue;
                        auto snapped = query->snapBox(marker.position, 2.0f, 3.0f, 1.1f);
                        if (!snapped.ref || !is_poly_usable(snapped.ref))
                            continue;
                        if (snapped.position.z >= z_high &&
                            !has_spot_near(tactical_spots, snapped.position, 5.5f, bot_spot_vantage)) {
                            tactical_spots.push_back({snapped.position, bot_spot_vantage});
                        }
                    }
                }
            }
            for (const auto &marker : mesh->markers) {
                auto snapped = query->snapBox(marker.position, 4.0f, 3.0f, 1.2f, h3nav::Query::kAreaVehicleWide);
                if (!snapped.ref || !is_poly_usable(snapped.ref))
                    snapped = query->snapBox(marker.position, 3.5f, 3.0f, 1.2f, h3nav::Query::kAreaVehicle);
                if (!snapped.ref || !is_poly_usable(snapped.ref))
                    continue;
                bool dup = false;
                for (const auto &vp : vehicle_spots) {
                    float dx = vp.x - snapped.position.x, dy = vp.y - snapped.position.y,
                          dz = vp.z - snapped.position.z;
                    if (dx * dx + dy * dy + dz * dz < 25.f) {
                        dup = true;
                        break;
                    }
                }
                if (!dup)
                    vehicle_spots.push_back(snapped.position);
            }
            // Auto-load genuine mobile platform object navmeshes (<map>.<obj>.obj.nav and global <obj>.obj.nav).
            std::string prefix = fs::path(name).stem().string() + ".";
            const std::string suffix = ".obj.nav";
            std::error_code ec;
            for (const auto &de : fs::directory_iterator(dir, ec)) {
                if (!de.is_regular_file(ec))
                    continue;
                std::string fname = de.path().filename().string();
                if (fname.size() <= suffix.size() ||
                    fname.compare(fname.size() - suffix.size(), suffix.size(), suffix) != 0)
                    continue;
                std::string obj_stem = fname.substr(0, fname.size() - suffix.size());
                bool map_scoped = obj_stem.size() > prefix.size() &&
                                  obj_stem.compare(0, prefix.size(), prefix) == 0;
                bool global_platform = obj_stem.find('.') == std::string::npos;
                if (map_scoped || global_platform) {
                    if (obj_stem.find(".monitor") != std::string::npos)
                        continue;
                    bot_nav_object_load(obj_stem.c_str());
                }
            }
            std::snprintf(message, capacity, "%s", path.string().c_str());
            return true;
        }
        std::snprintf(message, capacity, "cannot locate %s", file.string().c_str());
    } catch (const std::exception &e) {
        bot_nav_close();
        std::snprintf(message, capacity, "%s", e.what());
    }
    return false;
}

int PORT_MS_ABI bot_nav_route(bot_point start, bot_point goal, float width, bot_waypoint *out, int capacity) {
    if (!query || capacity < 2)
        return 0;
    try {
        auto from = snap_entity_point({start.x, start.y, start.z}, width);
        auto to = snap_entity_point({goal.x, goal.y, goal.z}, width);
        if (!from.ref || !to.ref)
            return 0;
        auto route = query->path(from, to, width);
        int count = 0;
        for (const auto &w : route) {
            if (count == capacity)
                break;
            out[count++] = {{w.position.x, w.position.y, w.position.z},
                            w.link < 0 ? -1 : static_cast<int>(mesh->links[w.link].kind)};
        }
        return count;
    } catch (const std::exception &) {
        return 0;
    }
}

bool PORT_MS_ABI bot_nav_lift(bot_point from, float range, bot_point *start, bot_point *goal) {
    if (!mesh)
        return false;
    float closest = range * range;
    bool found = false;
    for (const auto &link : lifts) {
        float x = link.start.x - from.x, y = link.start.y - from.y, z = link.start.z - from.z;
        float d = x * x + y * y + z * z;
        if (d >= closest)
            continue;
        closest = d;
        *start = {link.start.x, link.start.y, link.start.z};
        *goal = {link.end.x, link.end.y, link.end.z};
        found = true;
    }
    return found;
}

bool PORT_MS_ABI bot_nav_roam(unsigned choice, bot_point *point) {
    if (!mesh || !point)
        return false;
    if ((choice & 3) == 0 && !power_weapons.empty()) {
        const auto &p = power_weapons[(choice / 4) % power_weapons.size()];
        *point = {p.x, p.y, p.z};
        return true;
    }
    if (!roam_spots.empty()) {
        const auto &p = roam_spots[choice % roam_spots.size()];
        *point = {p.x, p.y, p.z};
        return true;
    }
    if (!mesh->markers.empty()) {
        const auto &p = mesh->markers[choice % mesh->markers.size()].position;
        *point = {p.x, p.y, p.z};
        return true;
    }
    return false;
}

bool PORT_MS_ABI bot_nav_roam_from(bot_point from, unsigned choice, bot_point *point) {
    if (!query || !point)
        return false;
    const auto &pool = !roam_spots.empty() ? roam_spots : power_weapons;
    if (pool.empty())
        return bot_nav_roam(choice, point);
    const size_t n = pool.size();
    for (size_t attempt = 0; attempt < std::min<size_t>(n, 8); ++attempt) {
        const size_t idx = (choice + attempt * 7u) % n;
        const auto &cand = pool[idx];
        const float dx = cand.x - from.x;
        const float dy = cand.y - from.y;
        if (dx * dx + dy * dy < 36.f && n > 1)
            continue;
        *point = {cand.x, cand.y, cand.z};
        return true;
    }
    const auto &p = pool[choice % n];
    *point = {p.x, p.y, p.z};
    return true;
}

bool PORT_MS_ABI bot_nav_vehicle_roam(unsigned choice, bot_point *point) {
    if (vehicle_spots.empty())
        return bot_nav_roam(choice, point);
    const auto &p = vehicle_spots[choice % vehicle_spots.size()];
    *point = {p.x, p.y, p.z};
    return true;
}

int PORT_MS_ABI bot_nav_vehicle_spot_count() {
    return static_cast<int>(vehicle_spots.size());
}

bool PORT_MS_ABI bot_nav_vehicle_spot(int index, bot_point *point) {
    if (!point || index < 0 || static_cast<size_t>(index) >= vehicle_spots.size())
        return false;
    const auto &p = vehicle_spots[static_cast<size_t>(index)];
    *point = {p.x, p.y, p.z};
    return true;
}

bool PORT_MS_ABI bot_nav_project(bot_point target, float width, bot_point *out) {
    if (!query || !out)
        return false;
    try {
        h3nav::Vec3 pt{target.x, target.y, target.z};
        if (width > 0.f) {
            const unsigned char reqTier = h3nav::Query::requiredAreaForWidth(width);
            for (unsigned char tier = reqTier; tier >= h3nav::Query::kAreaVehicle; --tier) {
                auto s = query->snapBox(pt, 14.0f, 6.0f, 2.0f, tier);
                if (s.ref && is_poly_usable(s.ref)) {
                    *out = {s.position.x, s.position.y, s.position.z};
                    return true;
                }
                if (tier == h3nav::Query::kAreaVehicle)
                    break;
            }
        }
        auto s = query->snapBox(pt, 5.5f, 6.0f, 1.8f, 0);
        if (s.ref && is_poly_usable(s.ref)) {
            *out = {s.position.x, s.position.y, s.position.z};
            return true;
        }
    } catch (const std::exception &) {
    }
    return false;
}

int PORT_MS_ABI bot_nav_object_count() {
    int count = 0;
    for (const auto &entry : object_navs)
        if (entry && entry->query.has_value())
            ++count;
    return count;
}

int PORT_MS_ABI bot_nav_object_load(const char *basename) {
    if (!basename || !*basename)
        return -1;
    for (size_t i = 0; i < object_navs.size(); ++i) {
        if (object_navs[i] && object_navs[i]->name == basename)
            return object_navs[i]->query.has_value() ? static_cast<int>(i) : -1;
    }
    auto entry = std::make_unique<ObjectNav>();
    entry->name = basename;
    entry->attempted = true;
    auto file = fs::path(std::string(basename) + ".obj.nav");
    try {
        for (const auto &dir : nav_search_dirs()) {
            auto path = dir / file;
            if (!fs::is_regular_file(path))
                continue;
            entry->mesh.emplace(h3nav::load(path.string()));
            entry->query.emplace(*entry->mesh);
            bool have_min = false, have_max = false;
            for (const auto &m : entry->mesh->markers) {
                if (m.source == "bounds_min") {
                    entry->bmin = {m.position.x, m.position.y, m.position.z};
                    have_min = true;
                } else if (m.source == "bounds_max") {
                    entry->bmax = {m.position.x, m.position.y, m.position.z};
                    have_max = true;
                }
            }
            if (!have_min || !have_max) {
                entry->bmin = {-4.f, -2.f, -0.5f};
                entry->bmax = {4.f, 2.f, 3.5f};
            }
            break;
        }
    } catch (const std::exception &) {
        entry->query.reset();
        entry->mesh.reset();
    }
    int id = entry->query.has_value() ? static_cast<int>(object_navs.size()) : -1;
    object_navs.push_back(std::move(entry));
    return id;
}

bool PORT_MS_ABI bot_nav_object_name(int id, char *out, int capacity) {
    if (id < 0 || static_cast<size_t>(id) >= object_navs.size() || !object_navs[id] ||
        !object_navs[id]->query.has_value() || !out || capacity <= 0)
        return false;
    std::snprintf(out, static_cast<size_t>(capacity), "%s", object_navs[id]->name.c_str());
    return true;
}

bool PORT_MS_ABI bot_nav_object_bounds(int id, bot_point *bmin, bot_point *bmax) {
    if (id < 0 || static_cast<size_t>(id) >= object_navs.size() || !object_navs[id] ||
        !object_navs[id]->query.has_value())
        return false;
    if (bmin)
        *bmin = object_navs[id]->bmin;
    if (bmax)
        *bmax = object_navs[id]->bmax;
    return true;
}

int PORT_MS_ABI bot_nav_object_route(int id, bot_point local_start, bot_point local_goal, bot_waypoint *out,
                                     int capacity) {
    if (id < 0 || static_cast<size_t>(id) >= object_navs.size() || !object_navs[id] ||
        !object_navs[id]->query.has_value() || capacity < 2)
        return 0;
    const auto &entry = *object_navs[id];
    try {
        auto from = entry.query->snap({local_start.x, local_start.y, local_start.z}, 2.5f);
        auto to = entry.query->snap({local_goal.x, local_goal.y, local_goal.z}, 2.5f);
        auto route = entry.query->path(from, to, 0.f);
        int count = 0;
        for (const auto &w : route) {
            if (count == capacity)
                break;
            out[count++] = {{w.position.x, w.position.y, w.position.z},
                            w.link < 0 ? -1 : static_cast<int>(entry.mesh->links[w.link].kind)};
        }
        return count;
    } catch (const std::exception &) {
        return 0;
    }
}

int PORT_MS_ABI bot_nav_spot_count() {
    return static_cast<int>(tactical_spots.size());
}

bool PORT_MS_ABI bot_nav_spot(int index, bot_point *point, int *kind) {
    if (index < 0 || static_cast<size_t>(index) >= tactical_spots.size())
        return false;
    const auto &s = tactical_spots[static_cast<size_t>(index)];
    if (point)
        *point = {s.position.x, s.position.y, s.position.z};
    if (kind)
        *kind = s.kind;
    return true;
}

int PORT_MS_ABI bot_queue_gate_mode() {
    const char *gate = std::getenv("HALO3_QUEUE_GATE_FILE");
    if (!gate || !*gate)
        return 1;
    std::FILE *f = std::fopen(gate, "rb");
    if (!f)
        return 0;
    int ch = 0;
    while ((ch = std::fgetc(f)) != EOF) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
            continue;
        std::fclose(f);
        if (ch == '1')
            return 1;
        if (ch == '2')
            return 2;
        return 0;
    }
    std::fclose(f);
    return 0;
}

int PORT_MS_ABI bot_queue_gate_hopper() {
    const char *gate = std::getenv("HALO3_QUEUE_GATE_FILE");
    if (!gate || !*gate)
        return 0;
    std::FILE *f = std::fopen(gate, "rb");
    if (!f)
        return 0;
    char buf[64] = {};
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = '\0';
    int mode = 0;
    int hopper = 0;
    if (std::sscanf(buf, "%d %d", &mode, &hopper) >= 2 && hopper >= 1 && hopper <= 65534)
        return hopper;
    return 0;
}

bool PORT_MS_ABI bot_queue_gate_open() {
    return bot_queue_gate_mode() == 1;
}

bool PORT_MS_ABI bot_is_known_bot_xuid(unsigned long long xuid) {
    if (xuid == 0)
        return false;
    const char *path = std::getenv("HALO3_BOT_XUIDS_FILE");
    if (!path || !*path)
        return false;
    static std::string cached_path;
    static fs::file_time_type cached_mtime{};
    static bool cached_loaded = false;
    static std::vector<unsigned long long> cached_xuids;

    std::error_code ec;
    auto mtime = fs::last_write_time(path, ec);
    if (!ec && (!cached_loaded || cached_path != path || mtime != cached_mtime)) {
        std::vector<unsigned long long> next_xuids;
        if (std::FILE *f = std::fopen(path, "rb")) {
            char line[128];
            while (std::fgets(line, sizeof(line), f)) {
                const char *p = line;
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
                    ++p;
                if (!*p || *p == '#')
                    continue;
                if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
                    p += 2;
                char *end = nullptr;
                unsigned long long parsed = std::strtoull(p, &end, 16);
                if (end != p && parsed != 0)
                    next_xuids.push_back(parsed);
            }
            std::fclose(f);
            std::sort(next_xuids.begin(), next_xuids.end());
            next_xuids.erase(std::unique(next_xuids.begin(), next_xuids.end()), next_xuids.end());
            cached_xuids.swap(next_xuids);
            cached_path = path;
            cached_mtime = mtime;
            cached_loaded = true;
        }
    }
    return std::binary_search(cached_xuids.begin(), cached_xuids.end(), xuid);
}

void PORT_MS_ABI bot_write_status(const char *state, int hopper, int life_cycle, int peers) {
    const char *path = std::getenv("HALO3_BOT_STATUS_FILE");
    if (!path || !*path)
        return;
    std::string tmp = std::string(path) + ".tmp";
    if (std::FILE *f = std::fopen(tmp.c_str(), "wb")) {
        std::fprintf(f, "{\"state\":\"%s\",\"hopper\":%d,\"lifeCycle\":%d,\"peers\":%d}\n",
                     state ? state : "unknown", hopper, life_cycle, peers);
        std::fclose(f);
        std::error_code ec;
        fs::rename(tmp, path, ec);
    }
}
