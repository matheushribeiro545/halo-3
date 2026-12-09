#pragma once
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace h3bots {

// Server-configured per-hopper bot backfill policy carried in an optional 'h3bt' (v1)
// BLF chunk inside matchmaking_hopper_011.bin (UTF-8 JSON payload).
//
// Example JSON payload:
// {
//   "default": { "legendary": 1 },
//   "hoppers": {
//     "101": { "legendary": 3, "mythic": 2, "heroic": 1 },
//     "Lone Wolves": { "mix": { "legendary": 3, "mythic": 2, "heroic": 1 }, "give_up_seconds": 90 },
//     "107": { "enabled": false }
//   }
// }
//
// Retail Xbox 360 and older clients ignore unknown BLF chunks, keeping matchmaking_hopper_011.bin
// 100% backwards-compatible while letting the server control bot backfill & difficulty mixes.

constexpr unsigned long k_hopper_bots_chunk_tag = 0x68336274UL; // 'h3bt'
constexpr int k_hopper_bots_chunk_version = 1;
constexpr int k_hopper_bots_max_entries = 32;

struct HopperBotRule {
    bool has_rule;
    bool enabled;
    int give_up_seconds;    // >0 overrides default give-up timer; <=0 uses hopper/default
    int counts[5];          // [0=easy, 1=normal, 2=heroic, 3=legendary, 4=mythic]
    int default_difficulty; // fallback when counts are all zero (0..4, default 3=Legendary)
};

struct HopperBotEntry {
    int hopper_id;     // >=0 if keyed by numeric hopper identifier, -1 if keyed by name
    char name[32];     // non-empty if keyed by hopper name
    HopperBotRule rule;
};

struct HopperBotTable {
    bool valid;
    HopperBotRule fallback;
    int count;
    HopperBotEntry entries[k_hopper_bots_max_entries];
};

inline HopperBotRule default_hopper_bot_rule() {
    HopperBotRule r = {};
    r.has_rule = false;
    r.enabled = true;
    r.give_up_seconds = 0;
    r.default_difficulty = 3; // Legendary
    return r;
}

inline int parse_difficulty_token(const char *s, int len) {
    if (!s || len <= 0)
        return -1;
    auto eq = [&](const char *lit) {
        int n = (int)strlen(lit);
        if (n != len)
            return false;
        for (int i = 0; i < n; ++i) {
            if (tolower((unsigned char)s[i]) != lit[i])
                return false;
        }
        return true;
    };
    if (eq("easy") || eq("recruit") || eq("0"))
        return 0;
    if (eq("normal") || eq("1"))
        return 1;
    if (eq("heroic") || eq("2"))
        return 2;
    if (eq("legendary") || eq("onyx") || eq("hyper") || eq("3"))
        return 3;
    if (eq("mythic") || eq("4"))
        return 4;
    return -1;
}

namespace detail {

struct JsonCursor {
    const char *p;
    const char *end;

    void skip_ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
            ++p;
    }

    bool consume(char c) {
        skip_ws();
        if (p < end && *p == c) {
            ++p;
            return true;
        }
        return false;
    }

    bool read_string(char *out, int cap, int *out_len = nullptr) {
        skip_ws();
        if (p >= end || *p != '"')
            return false;
        ++p;
        int n = 0;
        while (p < end && *p != '"') {
            char ch = *p++;
            if (ch == '\\' && p < end) {
                char esc = *p++;
                switch (esc) {
                case '"': ch = '"'; break;
                case '\\': ch = '\\'; break;
                case '/': ch = '/'; break;
                case 'n': ch = '\n'; break;
                case 'r': ch = '\r'; break;
                case 't': ch = '\t'; break;
                default: ch = esc; break;
                }
            }
            if (out && n + 1 < cap)
                out[n] = ch;
            ++n;
        }
        if (p >= end || *p != '"')
            return false;
        ++p;
        if (out && cap > 0)
            out[n < cap ? n : (cap - 1)] = 0;
        if (out_len)
            *out_len = n;
        return true;
    }

    bool read_int(int &out) {
        skip_ws();
        if (p >= end)
            return false;
        const char *start = p;
        if (*p == '-')
            ++p;
        if (p >= end || !isdigit((unsigned char)*p)) {
            p = start;
            return false;
        }
        long val = 0;
        bool neg = (*start == '-');
        while (p < end && isdigit((unsigned char)*p)) {
            val = val * 10 + (*p - '0');
            if (val > 1000000L)
                val = 1000000L;
            ++p;
        }
        // Skip optional fractional part if someone wrote a float.
        if (p < end && *p == '.') {
            ++p;
            while (p < end && isdigit((unsigned char)*p))
                ++p;
        }
        out = (int)(neg ? -val : val);
        return true;
    }

    bool read_bool(bool &out) {
        skip_ws();
        if (end - p >= 4 && !memcmp(p, "true", 4)) {
            p += 4;
            out = true;
            return true;
        }
        if (end - p >= 5 && !memcmp(p, "false", 5)) {
            p += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool skip_value(int depth = 0) {
        if (depth > 16)
            return false;
        skip_ws();
        if (p >= end)
            return false;
        if (*p == '"')
            return read_string(nullptr, 0);
        if (*p == '{') {
            ++p;
            if (consume('}'))
                return true;
            for (;;) {
                if (!read_string(nullptr, 0) || !consume(':') || !skip_value(depth + 1))
                    return false;
                if (consume(','))
                    continue;
                return consume('}');
            }
        }
        if (*p == '[') {
            ++p;
            if (consume(']'))
                return true;
            for (;;) {
                if (!skip_value(depth + 1))
                    return false;
                if (consume(','))
                    continue;
                return consume(']');
            }
        }
        if (end - p >= 4 && !memcmp(p, "true", 4)) {
            p += 4;
            return true;
        }
        if (end - p >= 5 && !memcmp(p, "false", 5)) {
            p += 5;
            return true;
        }
        if (end - p >= 4 && !memcmp(p, "null", 4)) {
            p += 4;
            return true;
        }
        int dummy = 0;
        return read_int(dummy);
    }
};

inline bool ieq(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

inline void parse_mix_object(JsonCursor &c, HopperBotRule &rule) {
    if (!c.consume('{')) {
        c.skip_value();
        return;
    }
    if (c.consume('}'))
        return;
    for (;;) {
        char key[32] = {};
        int klen = 0;
        if (!c.read_string(key, sizeof(key), &klen) || !c.consume(':'))
            return;
        int d = parse_difficulty_token(key, klen);
        int cnt = 0;
        if (d >= 0 && d < 5 && c.read_int(cnt)) {
            if (cnt < 0)
                cnt = 0;
            if (cnt > 15)
                cnt = 15;
            rule.counts[d] = cnt;
            rule.has_rule = true;
        } else {
            if (!c.skip_value())
                return;
        }
        if (c.consume(','))
            continue;
        c.consume('}');
        return;
    }
}

inline bool parse_rule_value(JsonCursor &c, HopperBotRule &rule) {
    rule = default_hopper_bot_rule();
    c.skip_ws();
    if (c.p >= c.end)
        return false;
    // Shorthand: "101": "mythic" or "101": 4
    if (*c.p == '"') {
        char tok[32] = {};
        int tlen = 0;
        if (!c.read_string(tok, sizeof(tok), &tlen))
            return false;
        int d = parse_difficulty_token(tok, tlen);
        if (d >= 0) {
            rule.default_difficulty = d;
            rule.has_rule = true;
            return true;
        }
        return false;
    }
    if (isdigit((unsigned char)*c.p)) {
        int d = 3;
        if (!c.read_int(d))
            return false;
        if (d < 0)
            d = 0;
        if (d > 4)
            d = 4;
        rule.default_difficulty = d;
        rule.has_rule = true;
        return true;
    }
    if (!c.consume('{'))
        return c.skip_value();
    rule.has_rule = true;
    if (c.consume('}'))
        return true;
    for (;;) {
        char key[32] = {};
        int klen = 0;
        if (!c.read_string(key, sizeof(key), &klen) || !c.consume(':'))
            return false;
        int diff_key = parse_difficulty_token(key, klen);
        if (ieq(key, "enabled")) {
            bool en = true;
            if (c.read_bool(en))
                rule.enabled = en;
            else if (!c.skip_value())
                return false;
        } else if (ieq(key, "give_up_seconds") || ieq(key, "wait_seconds")) {
            int secs = 0;
            if (c.read_int(secs))
                rule.give_up_seconds = secs;
            else if (!c.skip_value())
                return false;
        } else if (ieq(key, "difficulty") || ieq(key, "default_difficulty")) {
            c.skip_ws();
            if (c.p < c.end && *c.p == '"') {
                char tok[32] = {};
                int tlen = 0;
                if (c.read_string(tok, sizeof(tok), &tlen)) {
                    int d = parse_difficulty_token(tok, tlen);
                    if (d >= 0)
                        rule.default_difficulty = d;
                }
            } else {
                int d = 3;
                if (c.read_int(d)) {
                    if (d < 0)
                        d = 0;
                    if (d > 4)
                        d = 4;
                    rule.default_difficulty = d;
                } else if (!c.skip_value()) {
                    return false;
                }
            }
        } else if (ieq(key, "mix") || ieq(key, "difficulties")) {
            parse_mix_object(c, rule);
        } else if (diff_key >= 0 && diff_key < 5) {
            int cnt = 0;
            if (c.read_int(cnt)) {
                if (cnt < 0)
                    cnt = 0;
                if (cnt > 15)
                    cnt = 15;
                rule.counts[diff_key] = cnt;
            } else if (!c.skip_value()) {
                return false;
            }
        } else {
            if (!c.skip_value())
                return false;
        }
        if (c.consume(','))
            continue;
        return c.consume('}');
    }
}

inline bool parse_nonneg_int_key(const char *s, int &out) {
    if (!s || !*s)
        return false;
    long v = 0;
    for (const char *q = s; *q; ++q) {
        if (!isdigit((unsigned char)*q))
            return false;
        v = v * 10 + (*q - '0');
        if (v > 65535L)
            return false;
    }
    out = (int)v;
    return true;
}

} // namespace detail

inline bool parse_hopper_bot_table(const void *payload, unsigned long size, HopperBotTable &out) {
    out = {};
    out.fallback = default_hopper_bot_rule();
    if (!payload || size < 2 || size > 16384)
        return false;
    detail::JsonCursor c = {(const char *)payload, (const char *)payload + size};
    if (!c.consume('{'))
        return false;
    if (c.consume('}')) {
        out.valid = true;
        return true;
    }
    for (;;) {
        char key[32] = {};
        if (!c.read_string(key, sizeof(key)) || !c.consume(':'))
            return false;
        if (detail::ieq(key, "default")) {
            HopperBotRule r;
            if (!detail::parse_rule_value(c, r))
                return false;
            out.fallback = r;
        } else if (detail::ieq(key, "hoppers")) {
            if (!c.consume('{')) {
                if (!c.skip_value())
                    return false;
            } else if (!c.consume('}')) {
                for (;;) {
                    char hkey[32] = {};
                    if (!c.read_string(hkey, sizeof(hkey)) || !c.consume(':'))
                        return false;
                    HopperBotRule r;
                    if (!detail::parse_rule_value(c, r))
                        return false;
                    if (out.count < k_hopper_bots_max_entries) {
                        HopperBotEntry &e = out.entries[out.count++];
                        int id = -1;
                        if (detail::parse_nonneg_int_key(hkey, id)) {
                            e.hopper_id = id;
                            e.name[0] = 0;
                        } else {
                            e.hopper_id = -1;
                            strncpy(e.name, hkey, sizeof(e.name) - 1);
                            e.name[sizeof(e.name) - 1] = 0;
                        }
                        e.rule = r;
                    }
                    if (c.consume(','))
                        continue;
                    if (!c.consume('}'))
                        return false;
                    break;
                }
            }
        } else {
            if (!c.skip_value())
                return false;
        }
        if (c.consume(','))
            continue;
        if (!c.consume('}'))
            return false;
        break;
    }
    out.valid = true;
    return true;
}

inline HopperBotRule resolve_hopper_bot_rule(const HopperBotTable &table, int hopper_id, const char *hopper_name) {
    if (!table.valid)
        return default_hopper_bot_rule();
    for (int i = 0; i < table.count; ++i) {
        if (table.entries[i].hopper_id >= 0 && table.entries[i].hopper_id == hopper_id)
            return table.entries[i].rule;
    }
    if (hopper_name && hopper_name[0]) {
        for (int i = 0; i < table.count; ++i) {
            if (table.entries[i].hopper_id < 0 && table.entries[i].name[0] &&
                detail::ieq(table.entries[i].name, hopper_name))
                return table.entries[i].rule;
        }
    }
    if (table.fallback.has_rule)
        return table.fallback;
    return default_hopper_bot_rule();
}

inline int dominant_rule_difficulty(const HopperBotRule &rule) {
    int best_d = rule.default_difficulty;
    if (best_d < 0 || best_d > 4)
        best_d = 3;
    int best_c = 0;
    for (int d = 0; d < 5; ++d) {
        if (rule.counts[d] > best_c) {
            best_c = rule.counts[d];
            best_d = d;
        }
    }
    return best_d;
}

// Assign per-bot difficulties (0..4) for `needed_bots` slots according to the hopper's rule.
// - If pool_size == needed_bots: exact multiset from counts[0..4], shuffled by `seed`.
// - If pool_size > needed_bots: shuffled sample without replacement (no tier exceeds its count).
// - If pool_size < needed_bots: repeats shuffled full cycles of the pool to preserve ratios.
// - If pool_size == 0: fills with rule.default_difficulty (default 3 = Legendary).
inline void assign_bot_difficulties(const HopperBotRule &rule, int needed_bots, unsigned int seed, int *out_diffs) {
    if (!out_diffs || needed_bots <= 0)
        return;
    int pool[75];
    int pool_size = 0;
    for (int d = 0; d < 5; ++d) {
        int c = rule.counts[d];
        if (c < 0)
            c = 0;
        if (c > 15)
            c = 15;
        for (int k = 0; k < c && pool_size < 75; ++k)
            pool[pool_size++] = d;
    }
    if (pool_size == 0) {
        int fallback = rule.default_difficulty;
        if (fallback < 0 || fallback > 4)
            fallback = 3;
        for (int i = 0; i < needed_bots; ++i)
            out_diffs[i] = fallback;
        return;
    }
    unsigned int rng = seed ? seed : 0x4833424fu;
    auto next_u32 = [&]() {
        rng = rng * 1664525u + 1013904223u;
        return rng;
    };
    int assigned = 0;
    while (assigned < needed_bots) {
        int cycle[75];
        for (int i = 0; i < pool_size; ++i)
            cycle[i] = pool[i];
        // Fisher-Yates shuffle
        for (int i = pool_size - 1; i > 0; --i) {
            int j = (int)(next_u32() % (unsigned int)(i + 1));
            int tmp = cycle[i];
            cycle[i] = cycle[j];
            cycle[j] = tmp;
        }
        for (int i = 0; i < pool_size && assigned < needed_bots; ++i)
            out_diffs[assigned++] = cycle[i];
    }
}

} // namespace h3bots
