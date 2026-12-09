#pragma once

#include "navigation.h"
#include <math.h>

namespace h3bots {

// Engine-independent team coordination blackboard ("hivemind") for multiplayer squads.
// One TeamMind instance lives per team. Game adapters feed per-tick snapshots of all
// alive teammates (both humans and bots), deaths, spotted enemy vehicles, and active
// tactical fields; individual bots query it for claims, spacing, anti-vehicle focus,
// blast deconfliction, shelter, and zone splitting.
class TeamMind {
  public:
    static constexpr int kMaxMembers = 16;
    static constexpr int kMaxClaims = 32;
    static constexpr int kMaxDangers = 8;
    static constexpr int kMaxActionZones = 8;
    static constexpr int kMaxVehicleThreats = 4;
    static constexpr int kMaxFields = 6;
    static constexpr int kMaxZones = 8;

    enum class ClaimKind : unsigned char {
        none = 0,
        vehicle_seat = 1,
        item = 2,
        objective = 3,
        launch_pad = 4,
        tactical_spot = 5,
    };

    enum class SquadJob : unsigned char {
        slayer = 0,
        flag_returner = 1,
        flag_puller = 2,
        carrier_escort = 3,
        ferry_driver = 4,
        interceptor = 5,
        hill_anchor = 6,
        perimeter_guard = 7,
    };

    struct TeamDirective {
        bool has_our_dropped_flag;
        bot_point our_dropped_flag;
        bool has_our_carrier;
        bot_point our_carrier_pos;
        long our_carrier_unit;
        bool has_enemy_carrier;
        bot_point enemy_carrier_pos;
        bool has_hill;
        bot_point hill_center;
        bool has_enemy_flag;
        bot_point enemy_flag_pos;
    };

    struct Member {
        int slot;
        bot_point pos;
        bot_point vel;
        long vehicle_id;
        int seat_index;
        bool alive;
        bool is_human;
        bool is_driver;
        bool honking;
        bool has_free_gunner;
        bool carrying_objective;
        bool has_anti_tank;
    };

    struct Claim {
        ClaimKind kind;
        long object_id;
        int sub_id; // seat index for vehicle_seat, pad hash for launch_pad
        int owner_slot;
        float owner_dist;
        int until_tick;
    };

    struct DangerZone {
        bot_point pos;
        int tick;
        int count; // stacked deaths near the same spot
    };

    struct ActionZone {
        bot_point pos;
        int tick;
        float heat; // honest battlefront heat from teammate X-markers, callouts, spotted vehicles
    };

    struct VehicleThreat {
        long vehicle_id;
        bot_point pos;
        bool heavy;
        int seen_tick;
        bool air;
    };

    struct FriendlyField {
        long object_id;
        bot_point pos;
        bool is_regenerator;
        int until_tick;
    };

    // --- RTS Commander Mission System ---
    static constexpr int kMaxMissions = 6;
    static constexpr int kMaxMissionSlots = 3;

    enum class MissionKind : int {
        none = 0,
        warthog_flag_run = 1,
        anti_vehicle_hunt = 2,
        power_weapon_secure = 3,
        elephant_assault = 4,
        vehicle_control = 5,
    };

    enum class MissionRole : int {
        none = 0,
        driver = 1,
        gunner = 2,
        runner = 3,
        hunter = 4,
        raider = 5,
        pilot = 6,
    };

    enum class MissionPhase : int {
        none = 0,
        muster = 1,
        execute = 2,
        extract = 3,
    };

    struct CommanderVehicle {
        long vehicle_id;
        bot_point pos;
        int seat_count;
        bool has_gunner_seat;
        bool has_passenger_seat;
        bool friendly_driver;
        int friendly_riders;
        bool wedged;
        bool is_air;
        bool is_heavy_armor;
    };

    struct CommanderItem {
        long object_id;
        bot_point pos;
        int value;
        bool anti_vehicle;
        bool is_powerup;
    };

    struct CommanderOrder {
        MissionKind kind = MissionKind::none;
        MissionRole role = MissionRole::none;
        MissionPhase phase = MissionPhase::none;
        long target_object = -1;
        long secondary_object = -1;
        bot_point target_pos = {};
        int expires_tick = 0;
    };

    struct Mission {
        MissionKind kind = MissionKind::none;
        MissionPhase phase = MissionPhase::none;
        long target_object = -1;
        long secondary_object = -1;
        bot_point target_pos = {};
        int slots[kMaxMissionSlots] = {-1, -1, -1};
        MissionRole roles[kMaxMissionSlots] = {MissionRole::none, MissionRole::none, MissionRole::none};
        int slot_count = 0;
        int started_tick = 0;
        int expires_tick = 0;
    };

    struct GunnerFocus {
        long vehicle_id;
        bot_point target_pos;
        int tick;
    };

    void reset() {
        member_count_ = 0;
        for (auto &m : members_)
            m = {};
        for (auto &p : prev_alive_)
            p = false;
        for (auto &lp : prev_pos_)
            lp = {};
        for (auto &c : claims_)
            c = {ClaimKind::none, -1, -1, -1, 1e9f, 0};
        for (auto &d : dangers_)
            d = {};
        danger_cursor_ = 0;
        for (auto &az : actions_)
            az = {};
        action_cursor_ = 0;
        spawn_anchor_ = {};
        has_spawn_anchor_ = false;
        spawn_anchor_tick_ = 0;
        spawn_samples_ = 0;
        for (auto &v : threats_)
            v = {-1, {}, false, 0, false};
        for (auto &f : fields_)
            f = {-1, {}, false, 0};
        for (auto &z : assigned_zone_)
            z = -1;
        for (auto &j : jobs_)
            j = SquadJob::slayer;
        for (auto &hp : holdout_valid_)
            hp = false;
        for (auto &mi : missions_)
            mi = {};
        for (auto &co : orders_)
            co = {};
        for (auto &gf : gunner_focus_)
            gf = {-1, {}, 0};
    }

    void begin_tick(int tick) {
        member_count_ = 0;
        for (auto &c : claims_) {
            if (c.kind != ClaimKind::none && tick >= c.until_tick)
                c = {};
        }
        for (auto &v : threats_) {
            if (v.vehicle_id != -1 && tick - v.seen_tick > threat_ttl(v))
                v = {-1, {}, false, 0, false};
        }
        for (auto &f : fields_) {
            if (f.object_id != -1 && tick >= f.until_tick)
                f = {-1, {}, false, 0};
        }
    }

    void record_member(const Member &m, int tick) {
        if (m.slot < 0 || m.slot >= kMaxMembers)
            return;
        if (m.alive) {
            if (!prev_alive_[m.slot])
                record_team_spawn(m.pos, tick);
            if (member_count_ < kMaxMembers)
                members_[member_count_++] = m;
            prev_alive_[m.slot] = true;
            prev_pos_[m.slot] = m.pos;
        } else {
            if (prev_alive_[m.slot])
                record_death(prev_pos_[m.slot], tick);
            prev_alive_[m.slot] = false;
            release_slot(m.slot);
        }
    }

    void release_slot(int slot) {
        for (auto &c : claims_) {
            if (c.kind != ClaimKind::none && c.kind != ClaimKind::launch_pad && c.owner_slot == slot)
                c = {};
        }
    }

    void record_team_spawn(bot_point pos, int tick) {
        if (!has_spawn_anchor_) {
            spawn_anchor_ = pos;
            has_spawn_anchor_ = true;
            spawn_samples_ = 1;
            spawn_anchor_tick_ = tick;
            return;
        }
        float d = dist3(spawn_anchor_, pos);
        float alpha = spawn_samples_ < 4 ? (1.0f / static_cast<float>(spawn_samples_ + 1))
                                         : ((d > 22.f || tick - spawn_anchor_tick_ > 300) ? 0.45f : 0.25f);
        spawn_anchor_.x += (pos.x - spawn_anchor_.x) * alpha;
        spawn_anchor_.y += (pos.y - spawn_anchor_.y) * alpha;
        spawn_anchor_.z += (pos.z - spawn_anchor_.z) * alpha;
        ++spawn_samples_;
        spawn_anchor_tick_ = tick;
    }

    bool has_spawn_anchor(bot_point &out_pos) const {
        if (!has_spawn_anchor_)
            return false;
        out_pos = spawn_anchor_;
        return true;
    }

    // Honest team map-sense: returns [-1..+1] indicating whether `candidate` lies back in our own
    // team's spawn area (< 0), midfield (~0), or across on the opposing side of the map (> 0).
    float frontline_bias(bot_point candidate, bot_point map_center) const {
        if (!has_spawn_anchor_)
            return 0.f;
        float ax = map_center.x - spawn_anchor_.x;
        float ay = map_center.y - spawn_anchor_.y;
        float alen = sqrtf(ax * ax + ay * ay);
        if (alen < 4.0f)
            return 0.f;
        float px = ax / alen;
        float py = ay / alen;
        float proj = (candidate.x - map_center.x) * px + (candidate.y - map_center.y) * py;
        float scale = alen > 10.f ? alen : 10.f;
        float v = proj / scale;
        if (v < -1.0f)
            v = -1.0f;
        if (v > 1.0f)
            v = 1.0f;
        return v;
    }

    bot_point opposing_side_target(bot_point map_center) const {
        if (!has_spawn_anchor_)
            return map_center;
        return {map_center.x + (map_center.x - spawn_anchor_.x) * 0.65f,
                map_center.y + (map_center.y - spawn_anchor_.y) * 0.65f, map_center.z};
    }

    void record_action(bot_point pos, float weight, int tick) {
        if (weight <= 0.f)
            return;
        for (auto &a : actions_) {
            if (a.tick > 0 && tick - a.tick >= 0 && tick - a.tick < 420 && dist3(a.pos, pos) < 10.0f) {
                a.pos.x += (pos.x - a.pos.x) * 0.35f;
                a.pos.y += (pos.y - a.pos.y) * 0.35f;
                a.pos.z += (pos.z - a.pos.z) * 0.35f;
                a.tick = tick;
                a.heat = a.heat * 0.75f + weight;
                if (a.heat > 3.0f)
                    a.heat = 3.0f;
                return;
            }
        }
        int dst = -1;
        for (int i = 0; i < kMaxActionZones; ++i) {
            if (actions_[i].tick <= 0 || tick - actions_[i].tick >= 420) {
                dst = i;
                break;
            }
        }
        if (dst < 0)
            dst = action_cursor_++ % kMaxActionZones;
        actions_[dst] = {pos, tick, weight > 3.0f ? 3.0f : weight};
    }

    // Returns [0..2.5] battlefront attraction near recent honest team cues (X-markers, callouts, spotted armor).
    float action_attraction(bot_point pos, int tick) const {
        float total = 0.f;
        for (const auto &a : actions_) {
            if (a.tick <= 0)
                continue;
            int age = tick - a.tick;
            if (age < 0 || age >= 420)
                continue;
            float d = dist3(a.pos, pos);
            if (d >= 26.f)
                continue;
            float fade = 1.0f - static_cast<float>(age) / 420.f;
            float prox = 1.0f - d / 26.f;
            total += fade * prox * a.heat;
        }
        return total > 2.5f ? 2.5f : total;
    }

    bool hottest_action_zone(bot_point here, int tick, bot_point &out_pos, float max_dist = 120.f) const {
        float best_score = 0.f;
        int best_idx = -1;
        for (int i = 0; i < kMaxActionZones; ++i) {
            const auto &a = actions_[i];
            if (a.tick <= 0)
                continue;
            int age = tick - a.tick;
            if (age < 0 || age >= 420)
                continue;
            float d = dist3(here, a.pos);
            if (d > max_dist)
                continue;
            float fade = 1.0f - static_cast<float>(age) / 420.f;
            float sc = (a.heat * fade) / (1.0f + d * 0.025f);
            if (sc > best_score) {
                best_score = sc;
                best_idx = i;
            }
        }
        if (best_idx < 0)
            return false;
        out_pos = actions_[best_idx].pos;
        return true;
    }

    void record_death(bot_point pos, int tick) {
        record_action(pos, 1.25f, tick);
        for (auto &d : dangers_) {
            if (d.tick > 0 && tick - d.tick < 540 && dist3(d.pos, pos) < 6.0f) {
                d.pos.x = (d.pos.x + pos.x) * 0.5f;
                d.pos.y = (d.pos.y + pos.y) * 0.5f;
                d.pos.z = (d.pos.z + pos.z) * 0.5f;
                d.tick = tick;
                if (d.count < 4)
                    ++d.count;
                return;
            }
        }
        dangers_[danger_cursor_ % kMaxDangers] = {pos, tick, 1};
        ++danger_cursor_;
    }

    void record_vehicle_threat(long vehicle_id, bot_point pos, bool heavy, int tick, bool air = false) {
        if (vehicle_id == -1)
            return;
        bool major = heavy || air;
        record_action(pos, major ? 1.5f : 0.9f, tick);
        int oldest = 0;
        for (int i = 0; i < kMaxVehicleThreats; ++i) {
            if (threats_[i].vehicle_id == vehicle_id) {
                threats_[i] = {vehicle_id, pos, major, tick, air};
                return;
            }
            if (threats_[i].vehicle_id == -1) {
                threats_[i] = {vehicle_id, pos, major, tick, air};
                return;
            }
            if (threats_[i].seen_tick < threats_[oldest].seen_tick)
                oldest = i;
        }
        threats_[oldest] = {vehicle_id, pos, major, tick, air};
    }

    void clear_vehicle_threat(long vehicle_id) {
        if (vehicle_id == -1)
            return;
        for (auto &v : threats_) {
            if (v.vehicle_id == vehicle_id)
                v = {-1, {}, false, 0, false};
        }
    }

    int active_vehicle_threat_ids(long *out_ids, int max_count, int tick) const {
        int n = 0;
        for (const auto &v : threats_) {
            if (v.vehicle_id != -1 && tick - v.seen_tick <= threat_ttl(v) && n < max_count)
                out_ids[n++] = v.vehicle_id;
        }
        return n;
    }

    void record_friendly_field(long object_id, bot_point pos, bool is_regenerator, int until_tick) {
        if (object_id == -1)
            return;
        int empty = -1;
        for (int i = 0; i < kMaxFields; ++i) {
            if (fields_[i].object_id == object_id) {
                fields_[i] = {object_id, pos, is_regenerator, until_tick};
                return;
            }
            if (fields_[i].object_id == -1 && empty < 0)
                empty = i;
        }
        int dst = empty >= 0 ? empty : 0;
        fields_[dst] = {object_id, pos, is_regenerator, until_tick};
    }

    // --- 1. Human-Teammate Awareness ---

    // True if an alive human teammate is on foot within `radius` of `pos` (yield vehicles/power weapons to them).
    bool human_near_on_foot(bot_point pos, float radius) const {
        const float r2 = radius * radius;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (m.alive && m.is_human && m.vehicle_id == -1 && dist3_sq(m.pos, pos) <= r2)
                return true;
        }
        return false;
    }

    // True if an alive human teammate is currently driving `vehicle_id`.
    bool human_driving_vehicle(long vehicle_id) const {
        if (vehicle_id == -1)
            return false;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (m.alive && m.is_human && m.vehicle_id == vehicle_id && m.is_driver)
                return true;
        }
        return false;
    }

    // True if an alive human teammate is driving `vehicle_id` and honking the horn to rally a gunner/passenger.
    bool human_honking_vehicle(long vehicle_id) const {
        if (vehicle_id == -1)
            return false;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (m.alive && m.is_human && m.vehicle_id == vehicle_id && m.is_driver && m.honking)
                return true;
        }
        return false;
    }

    // True if an alive human teammate on foot is closing in on a bot-driven vehicle to board it.
    bool human_approaching_vehicle(bot_point veh_pos, float max_range = 11.0f) const {
        const float r2 = max_range * max_range;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || !m.is_human || m.vehicle_id != -1)
                continue;
            float dx = veh_pos.x - m.pos.x, dy = veh_pos.y - m.pos.y, dz = veh_pos.z - m.pos.z;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > r2)
                continue;
            if (d2 <= 25.0f) // within 5 WU: wait so they can board!
                return true;
            float d = sqrtf(d2);
            float toward = (m.vel.x * dx + m.vel.y * dy) / (d > 1e-4f ? d : 1.f);
            if (toward > 0.35f)
                return true;
        }
        return false;
    }

    // True if an alive human teammate is carrying the flag/bomb/skull (prioritize escorting/ferrying them).
    bool human_carrying_objective(bot_point &out_pos) const {
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (m.alive && m.is_human && m.carrying_objective) {
                out_pos = m.pos;
                return true;
            }
        }
        return false;
    }

    // True if an active friendly/known Bubble Shield field blocks the line of fire between `a` and `b`.
    bool field_blocks_shot(bot_point a, bot_point b, int tick, float radius = 1.85f) const {
        for (const auto &f : fields_) {
            if (f.object_id == -1 || tick >= f.until_tick || f.is_regenerator)
                continue;
            float da2 = dist3_sq(a, f.pos);
            float db2 = dist3_sq(b, f.pos);
            float r2 = radius * radius;
            bool a_in = da2 < r2;
            bool b_in = db2 < r2;
            if (a_in != b_in)
                return true;
            if (!a_in && !b_in) {
                float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
                float ab2 = abx * abx + aby * aby + abz * abz;
                if (ab2 > 1e-4f) {
                    float t = ((f.pos.x - a.x) * abx + (f.pos.y - a.y) * aby + (f.pos.z - a.z) * abz) / ab2;
                    if (t > 0.f && t < 1.f) {
                        bot_point closest = {a.x + abx * t, a.y + aby * t, a.z + abz * t};
                        if (dist3_sq(closest, f.pos) < r2)
                            return true;
                    }
                }
            }
        }
        return false;
    }

    int alive_count() const { return member_count_; }

    // --- 2. Unified Resource Claims (Vehicle Seats, Items, Dropped Objective, Launch Pads) ---

    bool can_claim(ClaimKind kind, long object_id, int sub_id, int slot, float dist, int tick,
                   bot_point object_pos, bool yield_to_human = true, float human_radius = 5.5f) const {
        if (object_id == -1 && kind != ClaimKind::launch_pad)
            return false;
        if (yield_to_human && human_near_on_foot(object_pos, human_radius))
            return false;
        for (const auto &c : claims_) {
            if (c.kind == kind && c.object_id == object_id && c.sub_id == sub_id && tick < c.until_tick) {
                if (c.owner_slot == slot)
                    return true;
                if (kind == ClaimKind::launch_pad)
                    return false;
                // Preempt only if significantly closer (hysteresis prevents thrashing).
                return dist + 1.5f < c.owner_dist;
            }
        }
        return true;
    }

    bool claim(ClaimKind kind, long object_id, int sub_id, int slot, float dist, int tick, int ttl_ticks,
               bot_point object_pos, bool yield_to_human = true, float human_radius = 5.5f) {
        if (!can_claim(kind, object_id, sub_id, slot, dist, tick, object_pos, yield_to_human, human_radius))
            return false;
        int empty = -1;
        for (int i = 0; i < kMaxClaims; ++i) {
            auto &c = claims_[i];
            if (c.kind == kind && c.object_id == object_id && c.sub_id == sub_id && tick < c.until_tick) {
                c.owner_slot = slot;
                c.owner_dist = dist;
                c.until_tick = tick + ttl_ticks;
                return true;
            }
            if (c.kind == ClaimKind::none && empty < 0)
                empty = i;
        }
        // Release any previous claim of the same kind by this slot (except launch pads).
        if (kind != ClaimKind::launch_pad) {
            for (auto &c : claims_) {
                if (c.kind == kind && c.owner_slot == slot)
                    c = {};
            }
        }
        if (empty < 0) {
            // Evict soonest-expiring slot.
            empty = 0;
            for (int i = 1; i < kMaxClaims; ++i) {
                if (claims_[i].until_tick < claims_[empty].until_tick)
                    empty = i;
            }
        }
        claims_[empty] = {kind, object_id, sub_id, slot, dist, tick + ttl_ticks};
        return true;
    }

    static int hash_pad(bot_point p) {
        int qx = static_cast<int>(floorf(p.x * 0.5f));
        int qy = static_cast<int>(floorf(p.y * 0.5f));
        int qz = static_cast<int>(floorf(p.z * 0.5f));
        return (qx * 73856093) ^ (qy * 19349663) ^ (qz * 83492791);
    }

    bool claim_launch_pad(int slot, bot_point pad_pos, int tick, int cooldown_ticks = 36) {
        int h = hash_pad(pad_pos);
        return claim(ClaimKind::launch_pad, 0, h, slot, 0.f, tick, cooldown_ticks, pad_pos, false, 0.f);
    }

    // Owner-aware tactical/power/vantage spot claim: prevents bots from locking themselves out of their
    // own spot on replan while keeping teammates spread across distinct map control points.
    bool can_claim_spot(int spot_index, int slot, float dist, int tick, bot_point spot_pos) const {
        return can_claim(ClaimKind::tactical_spot, spot_index, 0, slot, dist, tick, spot_pos, false, 0.f);
    }

    bool claim_spot(int spot_index, int slot, float dist, int tick, bot_point spot_pos, int ttl_ticks = 90) {
        return claim(ClaimKind::tactical_spot, spot_index, 0, slot, dist, tick, ttl_ticks, spot_pos, false, 0.f);
    }

    // Shared Driver <-> Gunner Target Focus: lets a Warthog/Prowler wheelman hold broadside sightlines
    // on the exact enemy the turret gunner is actively firing at.
    void record_gunner_target(long vehicle_id, bot_point target_pos, int tick) {
        if (vehicle_id < 0)
            return;
        int oldest = 0;
        for (int i = 0; i < 4; ++i) {
            if (gunner_focus_[i].vehicle_id == vehicle_id || gunner_focus_[i].vehicle_id == -1) {
                gunner_focus_[i] = {vehicle_id, target_pos, tick};
                return;
            }
            if (gunner_focus_[i].tick < gunner_focus_[oldest].tick)
                oldest = i;
        }
        gunner_focus_[oldest] = {vehicle_id, target_pos, tick};
    }

    bool gunner_target_for_vehicle(long vehicle_id, int tick, bot_point &out_pos) const {
        if (vehicle_id < 0)
            return false;
        for (const auto &gf : gunner_focus_) {
            if (gf.vehicle_id == vehicle_id && tick - gf.tick <= 45) {
                out_pos = gf.target_pos;
                return true;
            }
        }
        return false;
    }

    // --- 3. Danger Zones ("Killboxes") & Anti-Clumping Spacing ---

    // Returns [0..1.5] penalty for recent teammate deaths near `pos` (TTL = 18s / 540 ticks).
    float danger_penalty(bot_point pos, int tick) const {
        float total = 0.f;
        for (const auto &d : dangers_) {
            if (d.tick <= 0)
                continue;
            int age = tick - d.tick;
            if (age < 0 || age >= 540)
                continue;
            float dist = dist3(d.pos, pos);
            if (dist >= 8.5f)
                continue;
            float fade = 1.0f - static_cast<float>(age) / 540.f;
            float prox = 1.0f - dist / 8.5f;
            total += fade * prox * (0.45f + 0.25f * static_cast<float>(d.count));
        }
        return total > 1.5f ? 1.5f : total;
    }

    // Returns [0..1.5] crowding penalty if other friendly teammates on foot are within 4.2 WU of `pos`.
    float crowd_penalty(int exclude_slot, bot_point pos) const {
        float total = 0.f;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || m.slot == exclude_slot || m.vehicle_id != -1)
                continue;
            float dist = dist3(m.pos, pos);
            if (dist < 4.2f)
                total += (1.0f - dist / 4.2f) * 0.75f;
        }
        return total > 1.5f ? 1.5f : total;
    }

    // --- 4. Friendly-Fire / Explosive Deconfliction ---

    // True if any alive teammate (human or bot) is within `blast_radius` of `impact_pos`.
    bool friendly_in_blast(int exclude_slot, bot_point impact_pos, float blast_radius) const {
        const float r2 = blast_radius * blast_radius;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || m.slot == exclude_slot)
                continue;
            if (dist3_sq(m.pos, impact_pos) <= r2)
                return true;
        }
        return false;
    }

    // True if an alive teammate stands directly inside the 3D shot corridor between `muzzle` and `target`.
    bool friendly_in_line_of_fire(int exclude_slot, bot_point muzzle, bot_point target,
                                  float cone_radius = 0.55f) const {
        float abx = target.x - muzzle.x, aby = target.y - muzzle.y, abz = target.z - muzzle.z;
        float ab2 = abx * abx + aby * aby + abz * abz;
        if (ab2 < 0.25f)
            return false;
        const float r2 = cone_radius * cone_radius;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || m.slot == exclude_slot)
                continue;
            bot_point chest = {m.pos.x, m.pos.y, m.pos.z + 0.45f};
            float t = ((chest.x - muzzle.x) * abx + (chest.y - muzzle.y) * aby + (chest.z - muzzle.z) * abz) / ab2;
            if (t <= 0.02f || t >= 0.96f)
                continue;
            bot_point closest = {muzzle.x + abx * t, muzzle.y + aby * t, muzzle.z + abz * t};
            if (dist3_sq(closest, chest) <= r2)
                return true;
        }
        return false;
    }

    // True if an alive teammate on foot is directly blocking our path within 1.25 WU ahead ("excuse me").
    bool teammate_blocking_ahead(int exclude_slot, bot_point here, float move_yaw) const {
        float fx = cosf(move_yaw), fy = sinf(move_yaw);
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || m.slot == exclude_slot || m.vehicle_id != -1)
                continue;
            float dx = m.pos.x - here.x, dy = m.pos.y - here.y, dz = m.pos.z - here.z;
            if (fabsf(dz) > 0.8f)
                continue;
            float d2 = dx * dx + dy * dy;
            if (d2 < 0.04f || d2 > 1.56f)
                continue;
            float d = sqrtf(d2);
            if ((dx * fx + dy * fy) / d > 0.55f)
                return true;
        }
        return false;
    }

    // --- 5. Anti-Vehicle Focus ---

    // Finds the highest-priority spotted enemy vehicle (prefers heavy tanks/aircraft, then closest).
    bool find_vehicle_threat(bot_point here, int tick, bot_point &out_pos, long *out_id = nullptr) const {
        float best_score = -1.f;
        int best_idx = -1;
        for (int i = 0; i < kMaxVehicleThreats; ++i) {
            const auto &v = threats_[i];
            if (v.vehicle_id == -1 || tick - v.seen_tick > threat_ttl(v))
                continue;
            float d = dist3(here, v.pos);
            if (d > 95.f)
                continue;
            float score = ((v.heavy || v.air) ? 140.f : 75.f) / (1.0f + d * 0.045f);
            if (score > best_score) {
                best_score = score;
                best_idx = i;
            }
        }
        if (best_idx < 0)
            return false;
        out_pos = threats_[best_idx].pos;
        if (out_id)
            *out_id = threats_[best_idx].vehicle_id;
        return true;
    }

    // --- 6. Friendly Tactical Equipment Shelter (Bubble Shield / Regenerator) ---

    bool find_friendly_shelter(bot_point here, float max_range, int tick, bot_point &out_pos) const {
        float best_d = max_range;
        bool found = false;
        for (const auto &f : fields_) {
            if (f.object_id == -1 || tick >= f.until_tick)
                continue;
            float d = dist3(here, f.pos);
            if (d < best_d) {
                best_d = d;
                out_pos = f.pos;
                found = true;
            }
        }
        return found;
    }

    // --- 7. Multi-Zone Splitting (Territories) ---

    // Assigns each alive bot teammate to one of `zone_count` active zones so the team fans out
    // across distinct objectives rather than dogpiling a single territory.
    void assign_zones(const bot_point *zones, int zone_count) {
        for (int i = 0; i < kMaxMembers; ++i)
            assigned_zone_[i] = -1;
        if (zone_count <= 0)
            return;
        if (zone_count > kMaxZones)
            zone_count = kMaxZones;
        int zone_loads[kMaxZones] = {};
        // Greedy balanced assignment: bots pick the closest under-loaded zone.
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || m.is_human)
                continue;
            int best_z = 0;
            float best_cost = 1e9f;
            for (int z = 0; z < zone_count; ++z) {
                float d = dist3(m.pos, zones[z]);
                float cost = d + static_cast<float>(zone_loads[z]) * 22.0f;
                if (cost < best_cost) {
                    best_cost = cost;
                    best_z = z;
                }
            }
            assigned_zone_[m.slot] = best_z;
            ++zone_loads[best_z];
        }
    }

    int assigned_zone(int slot) const {
        return (slot >= 0 && slot < kMaxMembers) ? assigned_zone_[slot] : -1;
    }

    // --- 8. Deterministic Lateral Flank Lane Bias ---

    // Returns a signed lateral offset (-1, 0, +1) for a bot slot so squads pushing a distant
    // objective naturally spread across left, center, and right lanes.
    int lane_sign(int slot) const {
        int rank = 0;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (m.alive && !m.is_human && m.slot < slot)
                ++rank;
        }
        static constexpr int kPattern[3] = {0, -1, 1};
        return kPattern[rank % 3];
    }

    // --- 9. Centralized Squad Task Director (Hard Quotas + Human-Action Awareness) ---

    void assign_squad_jobs(const TeamDirective &dir) {
        for (int i = 0; i < kMaxMembers; ++i)
            jobs_[i] = SquadJob::slayer;
        bool taken[kMaxMembers] = {};

        // Step A: Count jobs already covered by alive human teammates!
        bool human_returning = false;
        bool human_ferrying = false;
        int humans_in_hill = 0;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || !m.is_human)
                continue;
            if (dir.has_our_dropped_flag && dist3(m.pos, dir.our_dropped_flag) < 5.0f)
                human_returning = true;
            if (dir.has_our_carrier && m.is_driver && m.vehicle_id != -1 &&
                dist3(m.pos, dir.our_carrier_pos) < 30.f)
                human_ferrying = true;
            if (dir.has_hill && dist3(m.pos, dir.hill_center) < 5.0f)
                ++humans_in_hill;
        }

        auto pick_closest_bot = [&](bot_point target, bool prefer_driver) -> int {
            int best_slot = -1;
            float best_d = 1e9f;
            for (int i = 0; i < member_count_; ++i) {
                const auto &m = members_[i];
                if (!m.alive || m.is_human || taken[m.slot] || m.carrying_objective)
                    continue;
                float d = dist3(m.pos, target);
                if (prefer_driver && m.is_driver)
                    d *= 0.35f;
                if (d < best_d) {
                    best_d = d;
                    best_slot = m.slot;
                }
            }
            return best_slot;
        };

        // 1. Dropped friendly flag: at most 1 closest bot returns it (0 if a human is already on it!),
        //    plus 1 perimeter guard watching the approach lane. Remaining bots keep playing the map.
        if (dir.has_our_dropped_flag) {
            if (!human_returning) {
                int s = pick_closest_bot(dir.our_dropped_flag, false);
                if (s >= 0) {
                    jobs_[s] = SquadJob::flag_returner;
                    taken[s] = true;
                }
            }
            int g = pick_closest_bot(dir.our_dropped_flag, false);
            if (g >= 0) {
                jobs_[g] = SquadJob::perimeter_guard;
                taken[g] = true;
            }
        }

        // 2. Active friendly carrier: at most 1 ferry driver (0 if a human is already ferrying),
        //    plus up to 2 escorts clearing ahead.
        if (dir.has_our_carrier) {
            if (!human_ferrying) {
                int f = pick_closest_bot(dir.our_carrier_pos, true);
                if (f >= 0) {
                    jobs_[f] = SquadJob::ferry_driver;
                    taken[f] = true;
                }
            }
            for (int e = 0; e < 2; ++e) {
                int s = pick_closest_bot(dir.our_carrier_pos, false);
                if (s >= 0) {
                    jobs_[s] = SquadJob::carrier_escort;
                    taken[s] = true;
                }
            }
        }

        // 3. Enemy carrier: up to 2 closest bots intercept.
        if (dir.has_enemy_carrier) {
            for (int k = 0; k < 2; ++k) {
                int s = pick_closest_bot(dir.enemy_carrier_pos, false);
                if (s >= 0) {
                    jobs_[s] = SquadJob::interceptor;
                    taken[s] = true;
                }
            }
        }

        // 4. King of the Hill: cap inside-hill anchors at (2 - humans_in_hill), plus up to 2 perimeter guards.
        if (dir.has_hill) {
            int need_anchors = humans_in_hill >= 2 ? 0 : (2 - humans_in_hill);
            for (int a = 0; a < need_anchors; ++a) {
                int s = pick_closest_bot(dir.hill_center, false);
                if (s >= 0) {
                    jobs_[s] = SquadJob::hill_anchor;
                    taken[s] = true;
                }
            }
            for (int g = 0; g < 2; ++g) {
                int s = pick_closest_bot(dir.hill_center, false);
                if (s >= 0) {
                    jobs_[s] = SquadJob::perimeter_guard;
                    taken[s] = true;
                }
            }
        }

        // 5. Enemy flag pullers: at most 2 bots push the enemy flag stand when we don't have it yet.
        if (dir.has_enemy_flag && !dir.has_our_carrier) {
            for (int p = 0; p < 2; ++p) {
                int s = pick_closest_bot(dir.enemy_flag_pos, false);
                if (s >= 0) {
                    jobs_[s] = SquadJob::flag_puller;
                    taken[s] = true;
                }
            }
        }
    }

    SquadJob job(int slot) const {
        return (slot >= 0 && slot < kMaxMembers) ? jobs_[slot] : SquadJob::slayer;
    }

    // --- 10. Infection Distributed Holdout Allocator (No Dogpiling on One Pixel) ---

    void assign_infection_posts(const bot_point *spots, const int *spot_flags, int spot_count,
                                const bot_point *zombies, int zombie_count) {
        for (int i = 0; i < kMaxMembers; ++i)
            holdout_valid_[i] = false;
        if (spot_count <= 0)
            return;
        bot_point occupied[kMaxMembers * 2];
        int occ_count = 0;
        // Seed occupied posts with alive human survivors so bots spread out around them for crossfire!
        for (int i = 0; i < member_count_; ++i) {
            if (members_[i].alive && members_[i].is_human && occ_count < kMaxMembers * 2)
                occupied[occ_count++] = members_[i].pos;
        }
        bool used_spot[64] = {};
        int limit = spot_count < 64 ? spot_count : 64;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || m.is_human)
                continue;
            int best_idx = -1;
            float best_score = -1e9f;
            for (int s = 0; s < limit; ++s) {
                if (used_spot[s])
                    continue;
                const bot_point &sp = spots[s];
                float min_z = zombie_count > 0 ? 1e9f : 24.f;
                for (int z = 0; z < zombie_count; ++z) {
                    float dz = dist3(sp, zombies[z]);
                    if (dz < min_z)
                        min_z = dz;
                }
                float min_ally = occ_count > 0 ? 1e9f : 8.f;
                for (int o = 0; o < occ_count; ++o) {
                    float da = dist3(sp, occupied[o]);
                    if (da < min_ally)
                        min_ally = da;
                }
                // Crossfire sweet spot: 3.5..14.0 WU from other survivors (+6), heavy penalty if < 3.5 WU (-40)!
                float spacing = min_ally < 3.5f ? -40.f : (min_ally <= 14.0f ? 6.0f : 0.f);
                float score = min_z * 1.4f - dist3(m.pos, sp) * 0.22f + spacing +
                              ((spot_flags && (spot_flags[s] & 2)) ? 4.f : 0.f);
                if (score > best_score) {
                    best_score = score;
                    best_idx = s;
                }
            }
            if (best_idx >= 0) {
                used_spot[best_idx] = true;
                holdout_pos_[m.slot] = spots[best_idx];
                holdout_valid_[m.slot] = true;
                if (occ_count < kMaxMembers * 2)
                    occupied[occ_count++] = spots[best_idx];
            }
        }
    }

    bool holdout_post(int slot, bot_point &out_pos) const {
        if (slot < 0 || slot >= kMaxMembers || !holdout_valid_[slot])
            return false;
        out_pos = holdout_pos_[slot];
        return true;
    }

    // --- 11. 360-Degree Watch Sector Fanning for Defending Squads ---

    // Returns a distinct watch yaw (radians) for `slot` among all alive teammates within 10 WU of `anchor`
    // so defenders cover all directions instead of staring at the same wall.
    float watch_sector_yaw(int slot, bot_point anchor) const {
        int rank = 0, total = 0;
        for (int i = 0; i < member_count_; ++i) {
            const auto &m = members_[i];
            if (!m.alive || dist3(m.pos, anchor) > 10.0f)
                continue;
            if (m.slot < slot)
                ++rank;
            ++total;
        }
        if (total <= 0)
            total = 1;
        return (6.2831853f * static_cast<float>(rank)) / static_cast<float>(total);
    }

    // --- 12. RTS Commander: Persistent Multi-Bot Plays & Counter-Plays ---

    void update_commander(const TeamDirective &dir, const CommanderVehicle *vehicles, int vehicle_count,
                          const CommanderItem *items, int item_count, long enemy_elephant_id,
                          bot_point enemy_elephant_pos, int tick, bot_point map_center = {},
                          bool has_map_center = false) {
        auto find_member = [&](int slot) -> const Member * {
            for (int i = 0; i < member_count_; ++i)
                if (members_[i].slot == slot)
                    return &members_[i];
            return nullptr;
        };
        auto find_vehicle = [&](long id) -> const CommanderVehicle * {
            if (id < 0 || !vehicles)
                return nullptr;
            for (int i = 0; i < vehicle_count; ++i)
                if (vehicles[i].vehicle_id == id)
                    return &vehicles[i];
            return nullptr;
        };
        auto find_item = [&](long id) -> const CommanderItem * {
            if (id < 0 || !items)
                return nullptr;
            for (int i = 0; i < item_count; ++i)
                if (items[i].object_id == id)
                    return &items[i];
            return nullptr;
        };
        auto find_threat = [&](long id) -> const VehicleThreat * {
            if (id < 0)
                return nullptr;
            for (const auto &v : threats_)
                if (v.vehicle_id == id && tick - v.seen_tick <= threat_ttl(v))
                    return &v;
            return nullptr;
        };

        // Step 1: Prune expired/dead/completed missions and advance phases.
        bool busy[kMaxMembers] = {};
        bool pw_busy[kMaxMembers] = {};
        for (auto &m : missions_) {
            if (m.kind == MissionKind::none)
                continue;
            if (tick >= m.expires_tick) {
                m = {};
                continue;
            }
            // Drop dead or carrying-elsewhere members from this mission.
            int alive_n = 0;
            for (int k = 0; k < m.slot_count; ++k) {
                const Member *mem = find_member(m.slots[k]);
                if (!mem || !mem->alive || mem->is_human)
                    continue;
                m.slots[alive_n] = m.slots[k];
                m.roles[alive_n] = m.roles[k];
                ++alive_n;
            }
            m.slot_count = alive_n;
            if (m.slot_count == 0) {
                m = {};
                continue;
            }

            if (m.kind == MissionKind::warthog_flag_run) {
                const auto *cv = find_vehicle(m.target_object);
                if (!cv || cv->wedged || !dir.has_enemy_flag) {
                    m = {};
                    continue;
                }
                bool drv_in = false;
                int seated = 0;
                for (int k = 0; k < m.slot_count; ++k) {
                    const Member *mem = find_member(m.slots[k]);
                    if (mem && mem->vehicle_id == m.target_object) {
                        ++seated;
                        if (mem->is_driver)
                            drv_in = true;
                    }
                }
                if (dir.has_our_carrier) {
                    m.phase = MissionPhase::extract;
                    m.target_pos = dir.our_carrier_pos;
                } else if (m.phase == MissionPhase::muster) {
                    m.target_pos = cv->pos;
                    if (drv_in && (seated >= 2 || (tick - m.started_tick) >= 150)) {
                        m.phase = MissionPhase::execute;
                        m.target_pos = dir.enemy_flag_pos;
                    }
                } else {
                    m.target_pos = dir.enemy_flag_pos;
                }
            } else if (m.kind == MissionKind::anti_vehicle_hunt) {
                const auto *vt = find_threat(m.target_object);
                if (!vt) {
                    m = {};
                    continue;
                }
                const Member *hunter_mem = find_member(m.slots[0]);
                if (m.phase == MissionPhase::muster) {
                    const auto *it = find_item(m.secondary_object);
                    if (!it || (hunter_mem && hunter_mem->has_anti_tank)) {
                        // Weapon was picked up (or hunter is already armed) -> move to hunt phase!
                        m.secondary_object = -1;
                        m.phase = MissionPhase::execute;
                        m.target_pos = vt->pos;
                    } else {
                        m.target_pos = it->pos;
                    }
                } else {
                    m.target_pos = vt->pos;
                }
            } else if (m.kind == MissionKind::vehicle_control) {
                const auto *cv = find_vehicle(m.target_object);
                const Member *pilot_mem = find_member(m.slots[0]);
                if (!cv || cv->wedged || !pilot_mem) {
                    m = {};
                    continue;
                }
                bool seated_as_driver = pilot_mem->vehicle_id == m.target_object && pilot_mem->is_driver;
                if (m.phase == MissionPhase::muster) {
                    if (seated_as_driver) {
                        m.phase = MissionPhase::execute;
                    } else if (cv->friendly_driver) {
                        // Another teammate already claimed this vehicle.
                        m = {};
                        continue;
                    } else {
                        m.target_pos = cv->pos;
                    }
                }
                if (m.phase == MissionPhase::execute) {
                    if (!seated_as_driver) {
                        m = {};
                        continue;
                    }
                    // Choose honest battlefield patrol/attack target for our air/armor asset:
                    // 1) Spotted enemy vehicle threat (pilots prioritize air/heavy; armor prioritizes ground heavy)
                    // 2) Active team battlefront hotzone (teammate X-markers / callouts)
                    // 3) Active objective / opposing side of the map from our spawn anchor.
                    const VehicleThreat *best_t = nullptr;
                    for (const auto &vt : threats_) {
                        if (vt.vehicle_id == -1 || tick - vt.seen_tick > threat_ttl(vt))
                            continue;
                        bool prefer = cv->is_air ? (vt.air || vt.heavy) : vt.heavy;
                        bool cur_prefer = best_t ? (cv->is_air ? (best_t->air || best_t->heavy) : best_t->heavy) : false;
                        if (!best_t || (prefer && !cur_prefer) ||
                            (prefer == cur_prefer && vt.seen_tick > best_t->seen_tick))
                            best_t = &vt;
                    }
                    bot_point hot = {};
                    if (best_t) {
                        m.target_pos = best_t->pos;
                    } else if (hottest_action_zone(pilot_mem->pos, tick, hot)) {
                        m.target_pos = hot;
                    } else if (dir.has_enemy_flag) {
                        m.target_pos = dir.enemy_flag_pos;
                    } else if (dir.has_hill) {
                        m.target_pos = dir.hill_center;
                    } else if (has_map_center && has_spawn_anchor_) {
                        m.target_pos = opposing_side_target(map_center);
                    } else {
                        m.target_pos = cv->pos;
                    }
                }
            } else if (m.kind == MissionKind::power_weapon_secure) {
                const auto *it = find_item(m.target_object);
                if (!it) {
                    m = {};
                    continue;
                }
                m.target_pos = it->pos;
            } else if (m.kind == MissionKind::elephant_assault) {
                if (enemy_elephant_id < 0 || enemy_elephant_id != m.target_object) {
                    m = {};
                    continue;
                }
                m.target_pos = enemy_elephant_pos;
            }

            if (m.kind != MissionKind::none) {
                for (int k = 0; k < m.slot_count; ++k)
                    if (m.slots[k] >= 0 && m.slots[k] < kMaxMembers) {
                        busy[m.slots[k]] = true;
                        if (m.kind == MissionKind::power_weapon_secure)
                            pw_busy[m.slots[k]] = true;
                    }
            }
        }

        // Reserve bots doing urgent flag duties so Commander never pulls them off a flag return/carry.
        for (int i = 0; i < member_count_; ++i) {
            const auto &mem = members_[i];
            if (!mem.alive || mem.is_human)
                continue;
            if (mem.carrying_objective || jobs_[mem.slot] == SquadJob::flag_returner)
                busy[mem.slot] = true;
        }

        auto has_mission = [&](MissionKind k, long target_obj = -1) -> bool {
            for (const auto &m : missions_) {
                if (m.kind == k && (target_obj < 0 || m.target_object == target_obj))
                    return true;
            }
            return false;
        };
        auto alloc_mission = [&]() -> Mission * {
            for (auto &m : missions_)
                if (m.kind == MissionKind::none)
                    return &m;
            return nullptr;
        };
        auto count_missions = [&](MissionKind k) -> int {
            int n = 0;
            for (const auto &m : missions_)
                if (m.kind == k)
                    ++n;
            return n;
        };
        auto preempt_power_weapon = [&](int slot) {
            if (slot < 0 || slot >= kMaxMembers || !pw_busy[slot])
                return;
            for (auto &m : missions_) {
                if (m.kind == MissionKind::power_weapon_secure && m.slot_count > 0 && m.slots[0] == slot) {
                    m = {};
                    break;
                }
            }
            pw_busy[slot] = false;
            busy[slot] = false;
        };
        auto pick_free_bot = [&](bot_point target, float max_dist, bool prefer_driver,
                                 long prefer_vehicle, bool on_foot_only = false,
                                 bool can_preempt_pw = false) -> int {
            int best_slot = -1;
            float best_d = max_dist;
            for (int i = 0; i < member_count_; ++i) {
                const auto &mem = members_[i];
                if (!mem.alive || mem.is_human || (busy[mem.slot] && !(can_preempt_pw && pw_busy[mem.slot])))
                    continue;
                if (on_foot_only && mem.vehicle_id != -1)
                    continue;
                float d = dist3(mem.pos, target);
                if (prefer_vehicle >= 0 && mem.vehicle_id == prefer_vehicle)
                    d *= 0.15f;
                else if (prefer_driver && mem.is_driver)
                    d *= 0.45f;
                if (d < best_d) {
                    best_d = d;
                    best_slot = mem.slot;
                }
            }
            return best_slot;
        };

        // Play 1: Anti-Vehicle Hunter (spotted enemy Scorpion/Wraith/Banshee/Hornet/Warthog ->
        // dispatch an already-armed anti-tank bot OR grab Spartan Laser/Rockets/Missile Pod & destroy it!)
        bool has_enemy_air = false;
        bool has_enemy_heavy = false;
        for (const auto &vt : threats_) {
            if (vt.vehicle_id == -1 || tick - vt.seen_tick > threat_ttl(vt))
                continue;
            if (vt.air)
                has_enemy_air = true;
            if (vt.heavy)
                has_enemy_heavy = true;
        }
        if (count_missions(MissionKind::anti_vehicle_hunt) < 2) {
            const VehicleThreat *top_threat = nullptr;
            bool already_hunting_any = count_missions(MissionKind::anti_vehicle_hunt) > 0;
            for (const auto &vt : threats_) {
                if (vt.vehicle_id == -1 || tick - vt.seen_tick > threat_ttl(vt))
                    continue;
                if (has_mission(MissionKind::anti_vehicle_hunt, vt.vehicle_id))
                    continue;
                // Second simultaneous hunter is reserved for distinct heavy armor / aircraft threats.
                if (already_hunting_any && !vt.heavy && !vt.air)
                    continue;
                if (!top_threat || ((vt.heavy || vt.air) && !(top_threat->heavy || top_threat->air)) ||
                    vt.seen_tick > top_threat->seen_tick)
                    top_threat = &vt;
            }
            if (top_threat) {
                long best_av_item = -1;
                bot_point av_pos = top_threat->pos;
                int hunter = -1;
                // Fast path: if a free (or power_weapon_secure) teammate on foot ALREADY carries
                // Laser/Rockets/Fuel Rod/Missile Pod, send them straight to hunt the spotted threat!
                float best_armed_d = 90.f;
                for (int i = 0; i < member_count_; ++i) {
                    const auto &mem = members_[i];
                    if (!mem.alive || mem.is_human || (busy[mem.slot] && !pw_busy[mem.slot]) ||
                        mem.vehicle_id != -1 || !mem.has_anti_tank)
                        continue;
                    float d = dist3(mem.pos, top_threat->pos);
                    if (d < best_armed_d) {
                        best_armed_d = d;
                        hunter = mem.slot;
                    }
                }
                if (hunter < 0 && items && item_count > 0) {
                    float best_cost = 1e9f;
                    for (int ii = 0; ii < item_count; ++ii) {
                        if (!items[ii].anti_vehicle)
                            continue;
                        if (human_near_on_foot(items[ii].pos, 5.5f))
                            continue;
                        bool item_taken = false;
                        for (const auto &em : missions_) {
                            if (em.kind == MissionKind::anti_vehicle_hunt && em.secondary_object == items[ii].object_id) {
                                item_taken = true;
                                break;
                            }
                        }
                        if (item_taken)
                            continue;
                        int cand = pick_free_bot(items[ii].pos, 85.f, false, -1, true, true);
                        if (cand >= 0) {
                            const Member *cm = find_member(cand);
                            // Strongly prefer true anti-tank power weapons (Laser/Rockets/Missile Pod/Fuel Rod)
                            // over Plasma Pistol when countering discovered armor or aircraft!
                            float power_bonus = items[ii].value >= 5 ? 25.f : 0.f;
                            float cost = cm ? (dist3(cm->pos, items[ii].pos) +
                                               dist3(items[ii].pos, top_threat->pos) * 0.25f -
                                               items[ii].value * 6.f - power_bonus)
                                            : 1e9f;
                            if (cost < best_cost) {
                                best_cost = cost;
                                best_av_item = items[ii].object_id;
                                av_pos = items[ii].pos;
                                hunter = cand;
                            }
                        }
                    }
                }
                if (hunter >= 0) {
                    preempt_power_weapon(hunter);
                    if (Mission *m = alloc_mission()) {
                        *m = {};
                        m->kind = MissionKind::anti_vehicle_hunt;
                        m->phase = best_av_item >= 0 ? MissionPhase::muster : MissionPhase::execute;
                        m->target_object = top_threat->vehicle_id;
                        m->secondary_object = best_av_item;
                        m->target_pos = best_av_item >= 0 ? av_pos : top_threat->pos;
                        m->slots[0] = hunter;
                        m->roles[0] = MissionRole::hunter;
                        m->slot_count = 1;
                        m->started_tick = tick;
                        m->expires_tick = tick + 1200;
                        busy[hunter] = true;
                    }
                }
            }
        }

        // Play 2: Warthog / Prowler / Mongoose Flag Run (2-3 linked bots: Driver + Gunner + Runner!)
        if (dir.has_enemy_flag && !dir.has_our_carrier && !has_mission(MissionKind::warthog_flag_run) &&
            vehicles && vehicle_count > 0) {
            const CommanderVehicle *best_v = nullptr;
            float best_score = -1e9f;
            for (int vi = 0; vi < vehicle_count; ++vi) {
                const auto &cv = vehicles[vi];
                if (cv.wedged || (!cv.has_gunner_seat && !cv.has_passenger_seat))
                    continue;
                int near_free = 0;
                for (int i = 0; i < member_count_; ++i) {
                    const auto &mem = members_[i];
                    if (mem.alive && !mem.is_human && !busy[mem.slot] &&
                        (mem.vehicle_id == cv.vehicle_id || dist3(mem.pos, cv.pos) < 42.f))
                        ++near_free;
                }
                if (near_free < 2)
                    continue;
                float sc = (cv.has_gunner_seat ? 25.f : 10.f) + (cv.has_passenger_seat ? 15.f : 0.f) +
                           (cv.friendly_driver ? 20.f : 0.f) + cv.friendly_riders * 12.f -
                           dist3(cv.pos, dir.enemy_flag_pos) * 0.08f;
                if (sc > best_score) {
                    best_score = sc;
                    best_v = &cv;
                }
            }
            if (best_v) {
                int drv = pick_free_bot(best_v->pos, 42.f, true, best_v->vehicle_id);
                if (drv >= 0) {
                    busy[drv] = true;
                    int gun = best_v->has_gunner_seat ? pick_free_bot(best_v->pos, 42.f, false, best_v->vehicle_id) : -1;
                    if (gun >= 0)
                        busy[gun] = true;
                    int run = best_v->has_passenger_seat ? pick_free_bot(best_v->pos, 42.f, false, best_v->vehicle_id) : -1;
                    if (run >= 0)
                        busy[run] = true;
                    if (gun >= 0 || run >= 0) {
                        if (Mission *m = alloc_mission()) {
                            *m = {};
                            m->kind = MissionKind::warthog_flag_run;
                            m->phase = MissionPhase::muster;
                            m->target_object = best_v->vehicle_id;
                            m->target_pos = best_v->pos;
                            m->slots[m->slot_count] = drv;
                            m->roles[m->slot_count++] = MissionRole::driver;
                            if (gun >= 0) {
                                m->slots[m->slot_count] = gun;
                                m->roles[m->slot_count++] = MissionRole::gunner;
                            }
                            if (run >= 0) {
                                m->slots[m->slot_count] = run;
                                m->roles[m->slot_count++] = MissionRole::runner;
                            }
                            m->started_tick = tick;
                            m->expires_tick = tick + 1050;
                        }
                    } else {
                        busy[drv] = false;
                    }
                }
            }
        }

        // Play 2B: Air & Heavy Armor Control ("Get that Banshee/Hornet to control the skies" / "Get the Scorpion!")
        // Never yank a bot away from a friendly-driven Warthog/Prowler waiting for a gunner right beside them.
        if (count_missions(MissionKind::vehicle_control) < 2 && vehicles && vehicle_count > 0) {
            auto near_waiting_crew_veh = [&](int slot) -> bool {
                const Member *cm = find_member(slot);
                if (!cm)
                    return false;
                for (int vj = 0; vj < vehicle_count; ++vj) {
                    const auto &wv = vehicles[vj];
                    if (wv.friendly_driver && wv.has_gunner_seat && wv.friendly_riders < wv.seat_count &&
                        dist3(cm->pos, wv.pos) < 14.f)
                        return true;
                }
                return false;
            };
            const CommanderVehicle *best_dom = nullptr;
            int best_pilot = -1;
            float best_dom_score = -1e9f;
            for (int vi = 0; vi < vehicle_count; ++vi) {
                const auto &cv = vehicles[vi];
                if (cv.wedged || cv.friendly_driver || (!cv.is_air && !cv.is_heavy_armor))
                    continue;
                if (has_mission(MissionKind::vehicle_control, cv.vehicle_id))
                    continue;
                if (human_near_on_foot(cv.pos, 7.0f))
                    continue;
                int cand = pick_free_bot(cv.pos, 65.f, false, -1, true);
                if (cand < 0 || near_waiting_crew_veh(cand))
                    continue;
                const Member *cm = find_member(cand);
                float d_bot = cm ? dist3(cm->pos, cv.pos) : 65.f;
                float sc = (cv.is_air ? 40.f : 32.f) + (cv.is_air && has_enemy_air ? 35.f : 0.f) +
                           (has_enemy_heavy ? 20.f : 0.f) - d_bot * 0.6f;
                if (has_spawn_anchor_)
                    sc -= dist3(cv.pos, spawn_anchor_) * 0.12f; // claim our side's asset first
                if (sc > best_dom_score) {
                    best_dom_score = sc;
                    best_dom = &cv;
                    best_pilot = cand;
                }
            }
            if (best_dom && best_pilot >= 0) {
                if (Mission *m = alloc_mission()) {
                    *m = {};
                    m->kind = MissionKind::vehicle_control;
                    m->phase = MissionPhase::muster;
                    m->target_object = best_dom->vehicle_id;
                    m->target_pos = best_dom->pos;
                    m->slots[0] = best_pilot;
                    m->roles[0] = best_dom->is_air ? MissionRole::pilot : MissionRole::driver;
                    m->slot_count = 1;
                    m->started_tick = tick;
                    m->expires_tick = tick + 1050;
                    busy[best_pilot] = true;
                }
            }
        }

        // Play 3: Elephant Assault (2 raiders board enemy Elephant up the back ramp to kill the driver!)
        if (enemy_elephant_id >= 0 && !has_mission(MissionKind::elephant_assault, enemy_elephant_id)) {
            int r1 = pick_free_bot(enemy_elephant_pos, 45.f, false, -1);
            if (r1 >= 0) {
                busy[r1] = true;
                int r2 = pick_free_bot(enemy_elephant_pos, 45.f, false, -1);
                if (r2 >= 0)
                    busy[r2] = true;
                if (Mission *m = alloc_mission()) {
                    *m = {};
                    m->kind = MissionKind::elephant_assault;
                    m->phase = MissionPhase::execute;
                    m->target_object = enemy_elephant_id;
                    m->target_pos = enemy_elephant_pos;
                    m->slots[0] = r1;
                    m->roles[0] = MissionRole::raider;
                    m->slot_count = 1;
                    if (r2 >= 0) {
                        m->slots[1] = r2;
                        m->roles[1] = MissionRole::raider;
                        m->slot_count = 2;
                    }
                    m->started_tick = tick;
                    m->expires_tick = tick + 600;
                }
            }
        }

        // Play 4: Power Weapon / Touch Powerup Control (1 dedicated bot secures live Sniper/Rockets/Laser/OS/Camo)
        if (!has_mission(MissionKind::power_weapon_secure) && items && item_count > 0) {
            const CommanderItem *best_it = nullptr;
            int best_bot = -1;
            float best_sc = -1e9f;
            for (int ii = 0; ii < item_count; ++ii) {
                if (items[ii].value < 4 && !items[ii].is_powerup)
                    continue;
                bool item_reserved = false;
                for (const auto &em : missions_) {
                    if (em.kind != MissionKind::none &&
                        (em.target_object == items[ii].object_id || em.secondary_object == items[ii].object_id)) {
                        item_reserved = true;
                        break;
                    }
                }
                if (item_reserved || human_near_on_foot(items[ii].pos, 5.5f))
                    continue;
                int cand = pick_free_bot(items[ii].pos, 32.f, false, -1, true);
                if (cand < 0)
                    continue;
                const Member *cm = find_member(cand);
                float sc = items[ii].value * 8.f + (items[ii].is_powerup ? 6.f : 0.f) -
                           (cm ? dist3(cm->pos, items[ii].pos) * 0.45f : 100.f);
                if (sc > best_sc) {
                    best_sc = sc;
                    best_it = &items[ii];
                    best_bot = cand;
                }
            }
            if (best_it && best_bot >= 0) {
                if (Mission *m = alloc_mission()) {
                    *m = {};
                    m->kind = MissionKind::power_weapon_secure;
                    m->phase = MissionPhase::muster;
                    m->target_object = best_it->object_id;
                    m->target_pos = best_it->pos;
                    m->slots[0] = best_bot;
                    m->roles[0] = MissionRole::hunter;
                    m->slot_count = 1;
                    m->started_tick = tick;
                    m->expires_tick = tick + 450;
                    busy[best_bot] = true;
                }
            }
        }

        // Step 3: Materialize fast per-slot CommanderOrder lookup table.
        for (int i = 0; i < kMaxMembers; ++i)
            orders_[i] = {};
        for (const auto &m : missions_) {
            if (m.kind == MissionKind::none)
                continue;
            for (int k = 0; k < m.slot_count; ++k) {
                int sl = m.slots[k];
                if (sl >= 0 && sl < kMaxMembers) {
                    CommanderOrder co;
                    co.kind = m.kind;
                    co.role = m.roles[k];
                    co.phase = m.phase;
                    co.target_object = m.target_object;
                    co.secondary_object = m.secondary_object;
                    co.target_pos = m.target_pos;
                    co.expires_tick = m.expires_tick;
                    orders_[sl] = co;
                }
            }
        }
    }

    CommanderOrder order(int slot) const {
        return (slot >= 0 && slot < kMaxMembers) ? orders_[slot] : CommanderOrder{};
    }

    int active_mission_count() const {
        int n = 0;
        for (const auto &m : missions_)
            if (m.kind != MissionKind::none)
                ++n;
        return n;
    }

  private:
    static float dist3_sq(bot_point a, bot_point b) {
        float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return dx * dx + dy * dy + dz * dz;
    }
    static float dist3(bot_point a, bot_point b) { return sqrtf(dist3_sq(a, b)); }
    static int threat_ttl(const VehicleThreat &v) { return (v.heavy || v.air) ? 750 : 360; }

    Member members_[kMaxMembers] = {};
    int member_count_ = 0;
    bool prev_alive_[kMaxMembers] = {};
    bot_point prev_pos_[kMaxMembers] = {};
    Claim claims_[kMaxClaims] = {};
    DangerZone dangers_[kMaxDangers] = {};
    int danger_cursor_ = 0;
    ActionZone actions_[kMaxActionZones] = {};
    int action_cursor_ = 0;
    bot_point spawn_anchor_ = {};
    bool has_spawn_anchor_ = false;
    int spawn_anchor_tick_ = 0;
    int spawn_samples_ = 0;
    VehicleThreat threats_[kMaxVehicleThreats] = {};
    FriendlyField fields_[kMaxFields] = {};
    int assigned_zone_[kMaxMembers] = {};
    SquadJob jobs_[kMaxMembers] = {};
    bot_point holdout_pos_[kMaxMembers] = {};
    bool holdout_valid_[kMaxMembers] = {};
    Mission missions_[kMaxMissions] = {};
    CommanderOrder orders_[kMaxMembers] = {};
    GunnerFocus gunner_focus_[4] = {};
};

} // namespace h3bots
