// port/sdk/online (all hosts): one-shot release update check when arriving at Main Menu or Pregame Lobby.
// Uses live_host.h TCP/TLS primitives (OpenSSL on Linux/macOS, Schannel on Windows, JSSE on Android) and posts
// the same bottom notification banner achievements use (guide_toast_post, GUIDE_TOAST_UPDATE).
//
// Zero polling: each arrival at Main Menu / Pregame Lobby (initial boot, or returning after leaving menus for a match)
// spawns at most one short-lived thread that performs one HTTP request with a bounded timeout and exits immediately.
#include "update_check.h"
#include "lan_host.h"
#include "live_host.h"
#include "../include/port_release_notes.h"
#include "../xam/guide_ingame.h"

#define UPDATE_CHECK_DEFAULT_URL "https://github.com/summers-aaron/halo-3/releases/latest"
#define UPDATE_CHECK_TIMEOUT_MS 5000u
#define UPDATE_CHECK_BUF_SIZE 4096u
#define UPDATE_TAG_MAX 48u

static struct {
    int armed;                         // 1 = next ready menu/lobby frame triggers one one-shot check
    int seen_menu;                     // 1 = we have already been in menu/lobby since last leaving it
    int in_flight;                     // atomic: 1 while one-shot worker thread is running
    int pending_ready;                 // atomic: 1 when pending_tag holds a newer release to toast on menu
    char pending_tag[UPDATE_TAG_MAX];  // written by worker before pending_ready=1 (release), read on menu thread
    char last_toasted[UPDATE_TAG_MAX]; // last tag already toasted this run (menu thread only)
    char active_url[256];              // URL snapshot handed to worker thread
    char active_current[64];           // current version snapshot handed to worker thread
} g_update = { 1, 0, 0, 0, { 0 }, { 0 }, { 0 }, { 0 } };

static unsigned int str_len(const char *s)
{
    unsigned int n = 0;
    if (s)
        while (s[n])
            n++;
    return n;
}

static int str_eq(const char *a, const char *b)
{
    if (!a || !b)
        return 0;
    while (*a && *b && *a == *b) {
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

static void str_copy(char *dst, unsigned int cap, const char *src)
{
    if (!dst || cap == 0)
        return;
    unsigned int i = 0;
    if (src) {
        while (i + 1 < cap && src[i]) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = 0;
}

static void str_append(char *dst, unsigned int cap, const char *src)
{
    if (!dst || !src || cap == 0)
        return;
    unsigned int n = str_len(dst);
    unsigned int i = 0;
    while (n + 1 < cap && src[i])
        dst[n++] = src[i++];
    dst[n] = 0;
}

static char lower_ascii(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static int prefix_icase(const char *s, unsigned int len, const char *prefix)
{
    unsigned int i = 0;
    while (prefix[i]) {
        if (i >= len || lower_ascii(s[i]) != lower_ascii(prefix[i]))
            return 0;
        i++;
    }
    return 1;
}

static int parse_semver(const char *s, unsigned int out[3], int *has_prerelease)
{
    if (has_prerelease)
        *has_prerelease = 0;
    if (!s || !s[0])
        return 0;
    if (*s == 'v' || *s == 'V')
        s++;
    out[0] = out[1] = out[2] = 0;
    for (int part = 0; part < 3; part++) {
        if (*s < '0' || *s > '9')
            return part == 2 ? 1 : 0; // require at least MAJOR.MINOR
        unsigned int val = 0;
        while (*s >= '0' && *s <= '9') {
            if (val > 1000000u)
                return 0;
            val = val * 10u + (unsigned int)(*s - '0');
            s++;
        }
        out[part] = val;
        if (part < 2) {
            if (*s == '.') {
                s++;
            } else if (part == 1) {
                break; // MAJOR.MINOR without .PATCH
            } else {
                return 0;
            }
        }
    }
    if (*s == '-') {
        if (has_prerelease)
            *has_prerelease = 1;
        return 1;
    }
    if (*s == '+' || *s == 0)
        return 1;
    return 0;
}

int port_update_version_is_newer(const char *current, const char *latest)
{
    unsigned int cur[3], lat[3];
    int cur_pre = 0, lat_pre = 0;
    if (!parse_semver(current, cur, &cur_pre) || !parse_semver(latest, lat, &lat_pre))
        return 0;
    // Never nag stable players about pre-release tags (e.g. v0.10.3-rc1).
    if (lat_pre)
        return 0;
    for (int i = 0; i < 3; i++) {
        if (lat[i] != cur[i])
            return lat[i] > cur[i] ? 1 : 0;
    }
    return 0;
}

int port_update_parse_url(const char *url, int *use_tls, char *host, unsigned int host_cap, unsigned short *port,
    char *path, unsigned int path_cap)
{
    if (!url || !use_tls || !host || host_cap < 2 || !port || !path || path_cap < 2)
        return 0;
    const char *p = url;
    if (prefix_icase(p, str_len(p), "https://")) {
        *use_tls = 1;
        *port = 443;
        p += 8;
    } else if (prefix_icase(p, str_len(p), "http://")) {
        *use_tls = 0;
        *port = 80;
        p += 7;
    } else {
        return 0;
    }
    unsigned int hi = 0;
    while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') {
        if (hi + 1 >= host_cap)
            return 0;
        host[hi++] = *p++;
    }
    host[hi] = 0;
    if (hi == 0)
        return 0;
    if (*p == ':') {
        p++;
        unsigned int prt = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            prt = prt * 10u + (unsigned int)(*p - '0');
            if (prt > 65535u)
                return 0;
            digits++;
            p++;
        }
        if (digits == 0 || prt == 0)
            return 0;
        *port = (unsigned short)prt;
    }
    if (*p == '/') {
        str_copy(path, path_cap, p);
    } else if (*p == 0) {
        str_copy(path, path_cap, "/");
    } else {
        return 0;
    }
    return 1;
}

static int extract_tag_from_location(const char *val, unsigned int vlen, char *tag_out, unsigned int tag_cap)
{
    const char *needle = "/releases/tag/";
    const unsigned int nlen = str_len(needle);
    if (vlen <= nlen)
        return 0;
    for (unsigned int i = 0; i + nlen < vlen; i++) {
        if (prefix_icase(val + i, vlen - i, needle)) {
            const char *t = val + i + nlen;
            unsigned int rem = vlen - (i + nlen);
            unsigned int out = 0;
            while (out < rem && out + 1 < tag_cap) {
                char c = t[out];
                if (c == '/' || c == '?' || c == '#' || c == ' ' || c == '\t' || c == '\r' || c == '\n')
                    break;
                tag_out[out] = c;
                out++;
            }
            tag_out[out] = 0;
            return out > 0 ? 1 : 0;
        }
    }
    return 0;
}

static int extract_tag_from_json(const char *body, unsigned int blen, char *tag_out, unsigned int tag_cap)
{
    const char *key = "\"tag_name\"";
    const unsigned int klen = str_len(key);
    if (blen <= klen)
        return 0;
    for (unsigned int i = 0; i + klen < blen; i++) {
        if (__builtin_memcmp(body + i, key, klen) != 0)
            continue;
        unsigned int j = i + klen;
        while (j < blen && (body[j] == ' ' || body[j] == '\t' || body[j] == '\r' || body[j] == '\n'))
            j++;
        if (j >= blen || body[j] != ':')
            continue;
        j++;
        while (j < blen && (body[j] == ' ' || body[j] == '\t' || body[j] == '\r' || body[j] == '\n'))
            j++;
        if (j >= blen || body[j] != '"')
            continue;
        j++;
        unsigned int out = 0;
        while (j < blen && body[j] != '"' && out + 1 < tag_cap) {
            if (body[j] == '\\')
                break;
            tag_out[out++] = body[j++];
        }
        tag_out[out] = 0;
        if (j < blen && body[j] == '"' && out > 0)
            return 1;
    }
    return 0;
}

int port_update_parse_tag_from_response(const char *raw, unsigned int len, char *tag_out, unsigned int tag_cap)
{
    if (!raw || len < 12 || !tag_out || tag_cap < 2)
        return 0;
    tag_out[0] = 0;
    if (!prefix_icase(raw, len, "HTTP/1."))
        return 0;
    // Parse 3-digit HTTP status code after first space
    unsigned int p = 0;
    while (p < len && raw[p] != ' ' && raw[p] != '\r' && raw[p] != '\n')
        p++;
    while (p < len && raw[p] == ' ')
        p++;
    if (p + 3 > len || raw[p] < '0' || raw[p] > '9' || raw[p + 1] < '0' || raw[p + 1] > '9' ||
        raw[p + 2] < '0' || raw[p + 2] > '9')
        return 0;
    const int status = (raw[p] - '0') * 100 + (raw[p + 1] - '0') * 10 + (raw[p + 2] - '0');

    // Locate end of headers (\r\n\r\n)
    unsigned int header_end = len;
    for (unsigned int i = 0; i + 3 < len; i++) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            header_end = i + 4;
            break;
        }
    }

    // 3xx redirect (e.g. GitHub /releases/latest -> /releases/tag/vX.Y.Z)
    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
        unsigned int i = 0;
        while (i < header_end && raw[i] != '\n')
            i++;
        if (i < header_end)
            i++;
        while (i < header_end) {
            unsigned int eol = i;
            while (eol < header_end && raw[eol] != '\n')
                eol++;
            unsigned int line_len = eol - i;
            if (line_len > 0 && raw[i + line_len - 1] == '\r')
                line_len--;
            if (line_len == 0)
                break;
            if (prefix_icase(raw + i, line_len, "location:")) {
                const char *v = raw + i + 9;
                unsigned int vl = line_len - 9;
                while (vl > 0 && (*v == ' ' || *v == '\t')) {
                    v++;
                    vl--;
                }
                if (extract_tag_from_location(v, vl, tag_out, tag_cap))
                    return 1;
            }
            i = eol < header_end ? eol + 1 : header_end;
        }
        return 0;
    }

    // 200 OK JSON fallback (e.g. GitHub API or custom endpoint returning {"tag_name":"vX.Y.Z"})
    if (status == 200 && header_end < len)
        return extract_tag_from_json(raw + header_end, len - header_end, tag_out, tag_cap);

    return 0;
}

static int headers_finished(const char *buf, unsigned int total)
{
    for (unsigned int i = 0; i + 3 < total; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n')
            return 1;
    }
    return 0;
}

static int fetch_latest_tag(const char *url, const char *current_ver, char *tag_out, unsigned int tag_cap)
{
    int use_tls = 0;
    char host[128];
    unsigned short port = 0;
    char path[160];
    if (!port_update_parse_url(url, &use_tls, host, sizeof(host), &port, path, sizeof(path)))
        return 0;

    if (live_host_startup() != 0)
        return 0;
    unsigned int ip = 0;
    if (live_host_resolve(host, &ip) != 0)
        return 0;

    live_host_socket fd = LIVE_HOST_NO_SOCKET;
    live_host_tls *tls = 0;
    int status = live_host_tcp_open(1, &fd);
    if (status == LIVE_HOST_OK)
        status = live_host_tcp_connect(fd, ip, port);
    if (status == LIVE_HOST_IN_PROGRESS)
        status = live_host_tcp_wait_connect(fd, UPDATE_CHECK_TIMEOUT_MS);
    if (status != LIVE_HOST_OK) {
        if (fd != LIVE_HOST_NO_SOCKET)
            live_host_tcp_close(fd);
        return 0;
    }

    if (use_tls) {
        const char *ca = lan_host_getenv("HALO3_TLS_CA_FILE");
        if (!ca || !*ca)
            ca = lan_host_getenv("SSL_CERT_FILE");
        const char *err = live_host_tls_connect(fd, host, ca && *ca ? ca : 0, UPDATE_CHECK_TIMEOUT_MS, &tls);
        if (err != 0 || tls == 0) {
            live_host_tcp_close(fd);
            return 0;
        }
    } else if (live_host_tcp_set_nonblocking(fd, 0) != LIVE_HOST_OK) {
        live_host_tcp_close(fd);
        return 0;
    }

    // Use GET without following redirects: GitHub's /releases/latest answers with a tiny 302 Location header
    // (we stop reading as soon as headers complete for 3xx), and JSON endpoints work with 200 OK too.
    char req[512];
    req[0] = 0;
    str_append(req, sizeof(req), "GET ");
    str_append(req, sizeof(req), path);
    str_append(req, sizeof(req), " HTTP/1.1\r\nHost: ");
    str_append(req, sizeof(req), host);
    if (port != (use_tls ? 443 : 80)) {
        char port_str[8];
        unsigned int pv = port, pi = 0;
        char rev[8];
        while (pv > 0 && pi < 7) {
            rev[pi++] = (char)('0' + (pv % 10u));
            pv /= 10u;
        }
        for (unsigned int k = 0; k < pi; k++)
            port_str[k] = rev[pi - 1 - k];
        port_str[pi] = 0;
        str_append(req, sizeof(req), ":");
        str_append(req, sizeof(req), port_str);
    }
    str_append(req, sizeof(req), "\r\nUser-Agent: Halo3PC/");
    str_append(req, sizeof(req), current_ver && current_ver[0] ? current_ver : PORT_RELEASE_VERSION);
    str_append(req, sizeof(req), "\r\nAccept: */*\r\nConnection: close\r\n\r\n");

    const unsigned int req_len = str_len(req);
    int send_ok = 1;
    for (unsigned int sent = 0; sent < req_len;) {
        const int n = tls ? live_host_tls_send(tls, req + sent, (int)(req_len - sent))
                          : live_host_tcp_send(fd, req + sent, (int)(req_len - sent));
        if (n <= 0) {
            send_ok = 0;
            break;
        }
        sent += (unsigned int)n;
    }

    char raw[UPDATE_CHECK_BUF_SIZE];
    unsigned int total = 0;
    if (send_ok) {
        while (total + 1 < sizeof(raw)) {
            if (!tls && live_host_tcp_wait_readable(fd, UPDATE_CHECK_TIMEOUT_MS) <= 0)
                break;
            const int n = tls ? live_host_tls_recv(tls, raw + total, (int)(sizeof(raw) - 1 - total))
                              : live_host_tcp_recv(fd, raw + total, (int)(sizeof(raw) - 1 - total));
            if (n <= 0)
                break;
            total += (unsigned int)n;
            // For 3xx redirects, stop immediately once headers arrive (no need to read redirect body).
            if (total >= 12 && raw[9] == '3' && headers_finished(raw, total))
                break;
        }
    }
    raw[total] = 0;

    if (tls)
        live_host_tls_close(tls);
    live_host_tcp_close(fd);

    if (total == 0)
        return 0;
    return port_update_parse_tag_from_response(raw, total, tag_out, tag_cap);
}

static void update_check_worker(void *arg)
{
    (void)arg;
    char latest[UPDATE_TAG_MAX];
    latest[0] = 0;
    if (fetch_latest_tag(g_update.active_url, g_update.active_current, latest, sizeof(latest)) &&
        port_update_version_is_newer(g_update.active_current, latest)) {
        str_copy(g_update.pending_tag, sizeof(g_update.pending_tag), latest);
        __atomic_store_n(&g_update.pending_ready, 1, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&g_update.in_flight, 0, __ATOMIC_RELEASE);
}

static int resolve_check_config(char *url_out, unsigned int url_cap, char *ver_out, unsigned int ver_cap)
{
    const char *toggle = lan_host_getenv("HALO3_UPDATE_CHECK");
    if (toggle && str_eq(toggle, "0"))
        return 0;
    const char *url_override = lan_host_getenv("HALO3_UPDATE_CHECK_URL");
    if (url_override) {
        if (!url_override[0] || str_eq(url_override, "0"))
            return 0;
    } else if (!(toggle && str_eq(toggle, "1"))) {
        // Stay offline during automated headless/scripted test runs unless explicitly configured.
        const char *headless = lan_host_getenv("HALO3_HEADLESS");
        const char *window = lan_host_getenv("HALO3_WINDOW");
        const char *script = lan_host_getenv("HALO3_INPUT_SCRIPT");
        const char *scenario = lan_host_getenv("HALO3_SCENARIO");
        const char *sim = lan_host_getenv("HALO3_SIM");
        if ((headless && str_eq(headless, "1")) || (window && str_eq(window, "0")) ||
            (script && script[0]) || (scenario && scenario[0]) || (sim && sim[0]))
            return 0;
    }

    const char *cur_override = lan_host_getenv("HALO3_UPDATE_CURRENT_VERSION");
    const char *current = (cur_override && cur_override[0]) ? cur_override : PORT_RELEASE_VERSION;
    unsigned int dummy[3];
    if (!parse_semver(current, dummy, 0))
        return 0;

    str_copy(url_out, url_cap, (url_override && url_override[0]) ? url_override : UPDATE_CHECK_DEFAULT_URL);
    str_copy(ver_out, ver_cap, current);
    return 1;
}

PORT_MS_ABI void port_update_check_on_menu_state(int in_menu_or_lobby, int in_game, int ready_to_show)
{
    if (in_game && g_update.seen_menu)
        g_update.armed = 1;
    if (!in_menu_or_lobby || !ready_to_show)
        return;

    g_update.seen_menu = 1;

    // Deliver any update found by the one-shot worker while on the Main Menu / Lobby screen.
    if (__atomic_load_n(&g_update.pending_ready, __ATOMIC_ACQUIRE)) {
        char tag[UPDATE_TAG_MAX];
        str_copy(tag, sizeof(tag), g_update.pending_tag);
        __atomic_store_n(&g_update.pending_ready, 0, __ATOMIC_RELEASE);
        if (tag[0] && !str_eq(tag, g_update.last_toasted)) {
            str_copy(g_update.last_toasted, sizeof(g_update.last_toasted), tag);
            char text[GUIDE_LABEL * 2];
            text[0] = 0;
            str_append(text, sizeof(text), "Halo 3 ");
            str_append(text, sizeof(text), tag);
            str_append(text, sizeof(text), " is available");
            guide_toast_post(GUIDE_TOAST_UPDATE, "Update Available", text, "", "");
        }
    }

    if (!g_update.armed)
        return;
    if (__atomic_load_n(&g_update.in_flight, __ATOMIC_ACQUIRE))
        return;

    g_update.armed = 0;
    if (!resolve_check_config(g_update.active_url, sizeof(g_update.active_url),
                              g_update.active_current, sizeof(g_update.active_current)))
        return;

    __atomic_store_n(&g_update.in_flight, 1, __ATOMIC_RELEASE);
    if (live_host_thread_start(update_check_worker, 0) != 0)
        __atomic_store_n(&g_update.in_flight, 0, __ATOMIC_RELEASE);
}

void port_update_check_reset_for_test(void)
{
    while (__atomic_load_n(&g_update.in_flight, __ATOMIC_ACQUIRE))
        live_host_sleep_ms(5);
    __builtin_memset(&g_update, 0, sizeof(g_update));
    g_update.armed = 1;
}

int port_update_check_is_in_flight(void)
{
    return __atomic_load_n(&g_update.in_flight, __ATOMIC_ACQUIRE);
}
