// gh-updater: generic GitHub release updater for kaiHEN Switch 2 homebrew.
// v1.0.0 is the first public release (internal beta builds ran
// 2026-12-15/16; see CHANGELOG.md). It adds self-update from its
// own GitHub releases, configured by the self_repo line in
// tools.txt (see parse_self_repo in logic.h).
// The graphical UI (framebuffer + embedded JP bitmap font)
// that opens on a GitHub browser home (search / URL entry /
// bookmarks / update candidates); the beta-era text UI remains as a
// fallback when framebuffer creation fails. Start screen can be
// set with "# gh-updater: start=tools" in tools.txt.
// Successor to the nx2-flow-only beta updater (hardware-verified
// during development); same safety
// design, generalized to a registry of tools.
//
// Tools are listed in sdmc:/switch/gh-updater/tools.txt (written with
// presets on first run: nx2-flow, S2-Loader, SeedSwap, HEN Switcher).
// Built-in
// presets are only for tools NOT installable via brewstore (user
// policy, 2026-12-16); RetroArch and SW2 NRO Forwarder were removed
// during beta development for that reason. Existing tools.txt entries for them are
// left untouched. Each tool is a GitHub repo + asset pattern,
// installed either as a zip extracted to the SD root under a per-tool
// path whitelist, or as a single .nro. Presets added by a newer
// gh-updater are merged into an existing tools.txt by appending (see
// plan_preset_merge in logic.h); user entries are never modified and
// a deleted preset is not resurrected.
//
// Channels per tool (X on the tool screen): stable / prerelease.
//  - Stable: releases/latest redirect + constructed asset URL when the
//    asset pattern allows it ({tag}/{version} placeholders or a fixed
//    name), so no GitHub API call is needed. Otherwise the API list.
//  - Prerelease: GitHub API releases list; the asset URL comes from the
//    API's browser_download_url (asset names need not match the tag).
// A tool with no stable release at all (S2-Loader today) simply shows
// "(none)" on the stable channel; its preset defaults to prerelease.
//
// Safety rules (unchanged from the beta builds, generalized):
//  - Downloads land in a temp file and are validated (HTTP 200,
//    Content-Length match, openable zip with the required entry, or
//    NRO0 magic for .nro) before anything on the card is touched.
//  - Current program files are backed up before overwriting; backup
//    failure aborts the install. Y restores the most recent backup.
//  - Zip entries are written only under the tool's configured allow
//    prefixes; kaihen/ and nx2-flow/compat/ are rejected regardless of
//    config, as are absolute paths and ".." components. Nothing is
//    deleted except the updater's own temp files.
//  - Each file is written to a temp name and renamed into place.
//
// Installed version: NACP display_version of the tool's version_file,
// falling back to the last tag this updater installed (state.txt).
//
// TLS uses the console's ssl service (system trust store) with peer CA,
// hostname and date verification, as in the beta builds.

#include <switch.h>

#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <minizip/unzip.h>
#include <netdb.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "logic.h"

// UI language: 0 = Japanese, 1 = English (strings.h T()).
// Set from tools.txt lang line, else console language.
static int g_lang = 0;
// Backup cap per tool (0 = unlimited) and file-manager
// protection (1 = ON). Persisted as "# gh-updater: ..." lines
// in tools.txt, like lang/font/start; parsed in main().
static int g_backup_cap = 0;
static int g_filer_protect = 1;
#include "strings.h"

#define UPDATER_VERSION "1.0.5"
#define CONFIG_DIR "sdmc:/switch/gh-updater"
#define CONFIG_PATH CONFIG_DIR "/tools.txt"
#define STATE_PATH CONFIG_DIR "/state.txt"
#define TEMP_DOWNLOAD "sdmc:/switch/gh-updater-download.tmp"
#define LOG_PATH "sdmc:/switch/gh-updater.log"
#define BACKUP_ROOT "sdmc:/switch/gh-updater-backup"
#define LEGACY_BACKUP_ROOT "sdmc:/switch/nx2-flow-updater-backup"
#define USER_AGENT "gh-updater/" UPDATER_VERSION " (kaiHEN Switch 2 homebrew)"

#define MAX_REDIRECTS 6
#define HEADER_MAX 32768
#define IO_BUF_SIZE (64 * 1024)
#define MIN_DOWNLOAD_SIZE 1024
#define MAX_DOWNLOAD_SIZE (1536ull * 1024 * 1024) // generous cap for large zip tools
#define MAX_API_SIZE (4 * 1024 * 1024)
#define MAX_CONFIG_SIZE (256 * 1024)

static const char* DEFAULT_CONFIG =
    "# gh-updater tool registry. One [tool] block per tool.\n"
    "# Lines starting with # are comments. Restart gh-updater after edits.\n"
    "#\n"
    "# name         display name (also the backup/state folder name)\n"
    "# repo         GitHub owner/repo\n"
    "# asset        release asset name; * is a glob, {tag} and {version}\n"
    "#              are filled from the release tag. Patterns without *\n"
    "#              let the stable channel skip the GitHub API.\n"
    "# type         zip  = extract to SD root under the allow prefixes\n"
    "#              nro  = single file copied to target\n"
    "# allow        zip only: comma-separated folder prefixes entries\n"
    "#              may be written under (kaihen/ and nx2-flow/compat/\n"
    "#              are always refused)\n"
    "# require      zip only: entry that must be present (optional)\n"
    "# target       nro only: install path, under switch/\n"
    "# version_file .nro whose NACP version is shown as installed\n"
    "# backup       comma-separated files backed up before overwrite\n"
    "#              (default: version_file, or target for nro)\n"
    "# channel      stable (default) or prerelease\n"
    "#\n"
    "# The next line records which built-in presets have been offered;\n"
    "# gh-updater appends new presets automatically and never brings\n"
    "# back one you deleted. Leave the line in place.\n"
    "# gh-updater: presets-offered=nx2-flow,s2-loader,seedswap,hen-switcher\n"
    "#\n"
    "# Start screen: github (default) or tools. The home screen's\n"
    "# Minus button toggles it and appends a new line; last wins.\n"
    "# gh-updater: start=github\n"
    "#\n"
    "# Font: noto (default) or custom (your font.ttf).\n"
    "# The home screen's font picker appends a new line; last wins.\n"
    "# custom renders sdmc:/switch/gh-updater/font.ttf (or .otf/.ttc)\n"
    "# supplied by you; bundled fonts are OFL-licensed.\n"
    "# gh-updater: font=noto\n"
    "#\n"
    "# Backup cap per tool: 0 (unlimited, default), 3, 5 or 10.\n"
    "# The newest backup of each tool is always kept and does\n"
    "# not count. The backup manager (home screen) cycles it\n"
    "# with X and appends a new line; last wins.\n"
    "# gh-updater: backup_cap=0\n"
    "#\n"
    "# File-manager protection: on (default) refuses delete /\n"
    "# move / rename of /kaihen, /hbmenu.nro and\n"
    "# /switch/gh-updater, and destinations inside them.\n"
    "# Minus in the file manager toggles it; last line wins.\n"
    "# gh-updater: filer_protect=on\n"
"#\n"
"# UI language: Japanese or English. With no lang line the\n"
"# console language decides (Japanese console = Japanese,\n"
"# otherwise English). The home screen language picker\n"
"# appends a lang line (ja or en); last wins.\n"
    "#\n"
    "# Self-update: gh-updater updates itself from its official\n"
    "# GitHub releases (Garnet0115/gh-updater, asset gh-updater.nro);\n"
    "# the line below is preconfigured. Forks: point it at your own\n"
    "# owner/repo instead.\n"
    "# gh-updater: self_repo=Garnet0115/gh-updater\n"
    "\n"
    "[tool]\n"
    "name=nx2-flow\n"
    "repo=Olmectron/nx2-flow\n"
    "asset=nx2-flow-{version}.zip\n"
    "type=zip\n"
    "allow=switch/nx2-flow/,nx2-flow/\n"
    "require=switch/nx2-flow/nx2-flow.nro\n"
    "version_file=switch/nx2-flow/nx2-flow.nro\n"
    "backup=switch/nx2-flow/nx2-flow.nro,switch/nx2-flow/nx2-game.nro,"
    "switch/nx2-flow/licenses.txt,nx2-flow/standin.nso\n"
    "channel=stable\n"
    "\n"
    "[tool]\n"
    "name=S2-Loader\n"
    "repo=flex36ty/S2-Loader\n"
    "asset=s2loader.nro\n"
    "type=nro\n"
    "target=switch/s2loader.nro\n"
    "channel=prerelease\n"
    "\n"
    "[tool]\n"
    "name=SeedSwap\n"
    "repo=Hinoaaaaaf212/SeedSwap\n"
    "asset=seedswap.nro\n"
    "type=nro\n"
    "target=switch/seedswap.nro\n"
    "channel=stable\n"
    "\n"
    "[tool]\n"
    "name=HEN Switcher\n"
    "repo=Garnet0115/hen-switcher\n"
    "asset=hen-switcher.nro\n"
    "type=nro\n"
    "target=switch/hen-switcher/hen-switcher.nro\n"
    "channel=stable\n";

static PadState g_pad;
static bool g_gui_active = false; // set when the GUI is up
extern char g_status_text[8192];
extern long long g_progress_done;
extern long long g_progress_total;
extern unsigned long long g_progress_start_tick;
static FILE* g_log;
static Tool g_tools[MAX_TOOLS];
static int g_tool_count;
static char g_notice[1024];

// ---------------------------------------------------------------- logging

static void log_line(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (!g_gui_active)
        printf("%s\n", buf);
    if (g_log) {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        fprintf(g_log, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n",
                tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                tmv.tm_hour, tmv.tm_min, tmv.tm_sec, buf);
        fflush(g_log);
    }
}

static char g_screen[16384];
static void gui_render_status(void); // GUI screens section below
static void screen_set(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_screen, sizeof(g_screen), fmt, ap);
    va_end(ap);
    if (g_gui_active) {
        snprintf(g_status_text, sizeof(g_status_text), "%s", g_screen);
        gui_render_status();
        return;
    }
    consoleClear();
    printf("%s", g_screen);
    consoleUpdate(NULL);
}

static void screen_append(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    strncat(g_screen, buf, sizeof(g_screen) - strlen(g_screen) - 1);
    if (g_gui_active) {
        snprintf(g_status_text, sizeof(g_status_text), "%s", g_screen);
        gui_render_status();
        return;
    }
    consoleClear();
    printf("%s", g_screen);
    consoleUpdate(NULL);
}

static u64 wait_buttons(u64 mask) {
    while (appletMainLoop()) {
        padUpdate(&g_pad);
        u64 down = padGetButtonsDown(&g_pad);
        if (down & mask)
            return down & mask;
        svcSleepThread(16 * 1000 * 1000);
    }
    return 0;
}

// ------------------------------------------------------- installed version

// Read NACP display_version (offset 0x3060 in the NACP) from an .nro file.
static bool read_nro_version(const char* path, char* out, size_t out_size) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    bool ok = false;
    uint32_t hdr[4];
    if (fseek(f, 0x10, SEEK_SET) == 0 && fread(hdr, 4, 4, f) == 4 &&
        hdr[0] == 0x304f524e /* NRO0 */) {
        uint32_t asset_off = hdr[2];
        uint32_t asset[2];
        uint64_t sections[6];
        if (fseek(f, (long)asset_off, SEEK_SET) == 0 &&
            fread(asset, 4, 2, f) == 2 && asset[0] == 0x54455341 /* ASET */ &&
            fread(sections, 8, 6, f) == 6 && sections[3] >= 0x3070) {
            char ver[0x10] = {0};
            long ver_off = (long)(asset_off + sections[2] + 0x3060);
            if (fseek(f, ver_off, SEEK_SET) == 0 &&
                fread(ver, 1, sizeof(ver) - 1, f) > 0 && ver[0]) {
                snprintf(out, out_size, "%s", ver);
                ok = true;
            }
        }
    }
    fclose(f);
    return ok;
}

static void refresh_installed(Tool* tool) {
    tool->installed[0] = '\0';
    if (tool->version_file[0]) {
        char path[600];
        snprintf(path, sizeof(path), "sdmc:/%s", tool->version_file);
        read_nro_version(path, tool->installed, sizeof(tool->installed));
    }
    if (!tool->installed[0] && tool->state_tag[0])
        normalize_version(tool->state_tag, tool->installed,
                          sizeof(tool->installed));
    if (!tool->installed[0] && tool->is_self)
        // Own NACP unreadable (running from another path/name):
        // the running binary's version is the installed one.
        snprintf(tool->installed, sizeof(tool->installed), "%s",
                 UPDATER_VERSION);
}

static char* read_whole_file(const char* path, size_t max_size, size_t* len_out) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return NULL;
    char* buf = malloc(max_size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t len = fread(buf, 1, max_size, f);
    fclose(f);
    buf[len] = '\0';
    if (len_out)
        *len_out = len;
    return buf;
}

static void save_state(void) {
    mkdir("sdmc:/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(STATE_PATH, "w");
    if (!f)
        return;
    for (int i = 0; i < g_tool_count; i++) {
        if (g_tools[i].state_tag[0])
            fprintf(f, "%s=%s\n", g_tools[i].id, g_tools[i].state_tag);
    }
    fclose(f);
}

// ------------------------------------------------------------------- HTTPS

typedef struct {
    char host[256];
    char path[1536];
    int port;
} Url;

static bool parse_url(const char* url, Url* out) {
    if (strncmp(url, "https://", 8) != 0)
        return false;
    const char* host = url + 8;
    const char* slash = strchr(host, '/');
    const char* host_end = slash ? slash : host + strlen(host);
    const char* colon = memchr(host, ':', (size_t)(host_end - host));
    const char* name_end = colon ? colon : host_end;
    size_t host_len = (size_t)(name_end - host);
    if (host_len == 0 || host_len >= sizeof(out->host))
        return false;
    memcpy(out->host, host, host_len);
    out->host[host_len] = '\0';
    out->port = colon ? atoi(colon + 1) : 443;
    if (out->port <= 0 || out->port > 65535)
        return false;
    snprintf(out->path, sizeof(out->path), "%s", slash ? slash : "/");
    return true;
}

// Resolve a possibly-relative redirect Location against the current URL.
static bool join_url(const char* base, const char* location, char* out, size_t out_size) {
    if (strncmp(location, "https://", 8) == 0) {
        return snprintf(out, out_size, "%s", location) < (int)out_size;
    }
    Url b;
    if (!parse_url(base, &b))
        return false;
    if (strncmp(location, "//", 2) == 0)
        return snprintf(out, out_size, "https:%s", location) < (int)out_size;
    if (location[0] == '/') {
        if (b.port == 443)
            return snprintf(out, out_size, "https://%s%s", b.host, location) < (int)out_size;
        return snprintf(out, out_size, "https://%s:%d%s", b.host, b.port, location) < (int)out_size;
    }
    char dir[1536];
    snprintf(dir, sizeof(dir), "%s", b.path);
    char* last = strrchr(dir, '/');
    if (last)
        last[1] = '\0';
    else
        strcpy(dir, "/");
    if (b.port == 443)
        return snprintf(out, out_size, "https://%s%s%s", b.host, dir, location) < (int)out_size;
    return snprintf(out, out_size, "https://%s:%d%s%s", b.host, b.port, dir, location) < (int)out_size;
}

typedef struct {
    SslContext context;
    SslConnection connection;
    int sock;
    bool context_open;
    bool connection_open;
    // Buffered reader over sslConnectionRead.
    uint8_t buf[IO_BUF_SIZE];
    size_t buf_pos;
    size_t buf_len;
    bool eof;
} Tls;

static void tls_close(Tls* tls) {
    if (tls->connection_open) {
        sslConnectionClose(&tls->connection);
        tls->connection_open = false;
    }
    if (tls->context_open) {
        sslContextClose(&tls->context);
        tls->context_open = false;
    }
    if (tls->sock >= 0) {
        close(tls->sock);
        tls->sock = -1;
    }
}

static bool tls_open(Tls* tls, const Url* url, char* err, size_t err_size) {
    memset(tls, 0, sizeof(*tls));
    tls->sock = -1;

    char service[8];
    snprintf(service, sizeof(service), "%d", url->port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* addrs = NULL;
    int gai = getaddrinfo(url->host, service, &hints, &addrs);
    if (gai != 0) {
        snprintf(err, err_size, "DNS lookup failed for %s (%s). "
                 "Check the Wi-Fi connection and DNS settings.",
                 url->host, gai_strerror(gai));
        return false;
    }
    int last_errno = 0;
    for (struct addrinfo* a = addrs; a; a = a->ai_next) {
        int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) {
            last_errno = errno;
            continue;
        }
        struct timeval tv = { .tv_sec = 30, .tv_usec = 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) {
            tls->sock = fd;
            break;
        }
        last_errno = errno;
        close(fd);
    }
    freeaddrinfo(addrs);
    if (tls->sock < 0) {
        snprintf(err, err_size, "Could not connect to %s:%d (%s).",
                 url->host, url->port, strerror(last_errno));
        return false;
    }

    Result rc = sslCreateContext(&tls->context, SslVersion_Auto24);
    if (R_FAILED(rc)) {
        snprintf(err, err_size, "sslCreateContext failed (0x%x).", rc);
        tls_close(tls);
        return false;
    }
    tls->context_open = true;
    rc = sslContextCreateConnection(&tls->context, &tls->connection);
    if (R_FAILED(rc)) {
        snprintf(err, err_size, "sslContextCreateConnection failed (0x%x).", rc);
        tls_close(tls);
        return false;
    }
    tls->connection_open = true;
    sslConnectionSetOption(&tls->connection, SslOptionType_DoNotCloseSocket, true);
    int ssl_fd = socketSslConnectionSetSocketDescriptor(&tls->connection, tls->sock);
    if (ssl_fd < 0 && errno != ENOENT) {
        snprintf(err, err_size, "SSL socket setup failed (0x%x).", socketGetLastResult());
        tls_close(tls);
        return false;
    }
    rc = sslConnectionSetHostName(&tls->connection, url->host, (u32)strlen(url->host) + 1);
    if (R_FAILED(rc)) {
        snprintf(err, err_size, "sslConnectionSetHostName failed (0x%x).", rc);
        tls_close(tls);
        return false;
    }
    rc = sslConnectionSetVerifyOption(&tls->connection,
                                      SslVerifyOption_PeerCa |
                                      SslVerifyOption_HostName |
                                      SslVerifyOption_DateCheck);
    if (R_FAILED(rc)) {
        snprintf(err, err_size, "sslConnectionSetVerifyOption failed (0x%x).", rc);
        tls_close(tls);
        return false;
    }
    rc = sslConnectionDoHandshake(&tls->connection, NULL, NULL, NULL, 0);
    if (R_FAILED(rc)) {
        snprintf(err, err_size,
                 "TLS handshake with %s failed (0x%x). If the console clock "
                 "is wrong, certificate date checks fail - check the date/time.",
                 url->host, rc);
        tls_close(tls);
        return false;
    }
    return true;
}

// Read up to len bytes. Returns bytes read, 0 on EOF, -1 on error.
static ssize_t tls_read(Tls* tls, void* out, size_t len) {
    if (tls->buf_pos >= tls->buf_len) {
        if (tls->eof)
            return 0;
        u32 got = 0;
        Result rc = sslConnectionRead(&tls->connection, tls->buf,
                                      sizeof(tls->buf), &got);
        if (R_FAILED(rc) || got == 0) {
            tls->eof = true;
            return R_FAILED(rc) ? -1 : 0;
        }
        tls->buf_pos = 0;
        tls->buf_len = got;
    }
    size_t avail = tls->buf_len - tls->buf_pos;
    if (len > avail)
        len = avail;
    memcpy(out, tls->buf + tls->buf_pos, len);
    tls->buf_pos += len;
    return (ssize_t)len;
}

static bool tls_write_all(Tls* tls, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        u32 wrote = 0;
        Result rc = sslConnectionWrite(&tls->connection, data + sent,
                                       (u32)(len - sent), &wrote);
        if (R_FAILED(rc) || wrote == 0)
            return false;
        sent += wrote;
    }
    return true;
}

typedef struct {
    int status;
    long long content_length; // -1 if absent
    bool chunked;
    char location[2048];
} HttpHead;

// Send a GET and read the response head. Body bytes already buffered in
// tls remain available through tls_read. accept may be NULL for */*.
static bool http_get_head_ex(Tls* tls, const Url* url, const char* accept,
                             const char* extra_header,
                             HttpHead* head, char* err, size_t err_size) {
    char request[4096];
    int n = snprintf(request, sizeof(request),
                     "GET %s HTTP/1.1\r\n"
                     "Host: %s\r\n"
                     "User-Agent: %s\r\n"
                     "Accept: %s\r\n"
                     "%s"
                     "Connection: close\r\n"
                     "\r\n",
                     url->path, url->host, USER_AGENT,
                     accept ? accept : "*/*",
                     extra_header ? extra_header : "");
    if (n <= 0 || n >= (int)sizeof(request)) {
        snprintf(err, err_size, "Request too long.");
        return false;
    }
    if (!tls_write_all(tls, request, (size_t)n)) {
        snprintf(err, err_size, "Failed to send request to %s.", url->host);
        return false;
    }

    static char header[HEADER_MAX];
    size_t used = 0;
    // Read until end of headers. Byte-at-a-time through the buffered reader
    // is fine for a header block.
    while (used < sizeof(header) - 1) {
        char c;
        ssize_t r = tls_read(tls, &c, 1);
        if (r < 0) {
            snprintf(err, err_size, "Connection to %s failed while reading the response.", url->host);
            return false;
        }
        if (r == 0)
            break;
        header[used++] = c;
        if (used >= 4 && memcmp(header + used - 4, "\r\n\r\n", 4) == 0)
            break;
    }
    header[used] = '\0';
    if (used < 4 || memcmp(header + used - 4, "\r\n\r\n", 4) != 0) {
        snprintf(err, err_size, "Malformed or oversized response from %s.", url->host);
        return false;
    }

    memset(head, 0, sizeof(*head));
    head->content_length = -1;
    if (sscanf(header, "HTTP/%*d.%*d %d", &head->status) != 1) {
        snprintf(err, err_size, "Could not parse response from %s.", url->host);
        return false;
    }
    // Scan header lines case-insensitively.
    for (char* line = header; line; ) {
        char* next = strstr(line, "\r\n");
        if (next)
            *next = '\0';
        if (strncasecmp(line, "Content-Length:", 15) == 0)
            head->content_length = strtoll(line + 15, NULL, 10);
        else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0 &&
                 strcasestr(line, "chunked"))
            head->chunked = true;
        else if (strncasecmp(line, "Location:", 9) == 0) {
            const char* v = line + 9;
            while (*v == ' ' || *v == '\t')
                v++;
            snprintf(head->location, sizeof(head->location), "%s", v);
        }
        line = next ? next + 2 : NULL;
    }
    return true;
}

static bool http_get_head(Tls* tls, const Url* url, const char* accept,
                          HttpHead* head, char* err, size_t err_size) {
    return http_get_head_ex(tls, url, accept, NULL, head, err, err_size);
}

// Body sinks: a file on the SD card, or a capped memory buffer.
typedef bool (*SinkFn)(void* ctx, const uint8_t* data, size_t len);

static bool file_sink(void* ctx, const uint8_t* data, size_t len) {
    return fwrite(data, 1, len, (FILE*)ctx) == len;
}

typedef struct {
    char* buf;
    size_t len;
    size_t cap;
    size_t max;
} MemSink;

static bool mem_sink(void* ctx, const uint8_t* data, size_t len) {
    MemSink* m = (MemSink*)ctx;
    if (m->len + len > m->max)
        return false;
    if (m->len + len + 1 > m->cap) {
        size_t cap = m->cap ? m->cap : 65536;
        while (cap < m->len + len + 1)
            cap *= 2;
        char* buf = realloc(m->buf, cap);
        if (!buf)
            return false;
        m->buf = buf;
        m->cap = cap;
    }
    memcpy(m->buf + m->len, data, len);
    m->len += len;
    m->buf[m->len] = '\0';
    return true;
}

// Stream the body to a sink. Returns bytes written, or -1 on error.
typedef void (*ProgressFn)(unsigned long long done, long long total, void* user);

static long long http_read_body(Tls* tls, const HttpHead* head,
                                SinkFn sink, void* sink_ctx,
                                ProgressFn progress, void* user,
                                char* err, size_t err_size) {
    static uint8_t buf[IO_BUF_SIZE];
    unsigned long long done = 0;

    if (head->chunked) {
        for (;;) {
            // Chunk size line.
            char line[64];
            size_t li = 0;
            for (;;) {
                char c;
                ssize_t r = tls_read(tls, &c, 1);
                if (r <= 0) {
                    snprintf(err, err_size, "Connection closed inside chunked body.");
                    return -1;
                }
                if (c == '\n')
                    break;
                if (c != '\r' && li < sizeof(line) - 1)
                    line[li++] = c;
            }
            line[li] = '\0';
            unsigned long long chunk = strtoull(line, NULL, 16);
            if (chunk == 0) {
                // Trailer lines until an empty line; ignore contents.
                int empty = 0;
                while (!empty) {
                    li = 0;
                    for (;;) {
                        char c;
                        ssize_t r = tls_read(tls, &c, 1);
                        if (r <= 0)
                            return (long long)done;
                        if (c == '\n')
                            break;
                        if (c != '\r')
                            li++;
                    }
                    empty = (li == 0);
                }
                break;
            }
            unsigned long long left = chunk;
            while (left > 0) {
                size_t want = left > sizeof(buf) ? sizeof(buf) : (size_t)left;
                ssize_t r = tls_read(tls, buf, want);
                if (r <= 0) {
                    snprintf(err, err_size, "Connection closed mid-download.");
                    return -1;
                }
                if (sink && !sink(sink_ctx, buf, (size_t)r)) {
                    snprintf(err, err_size, "Writing the download failed (full card or too large?).");
                    return -1;
                }
                done += (unsigned long long)r;
                left -= (unsigned long long)r;
                if (progress)
                    progress(done, -1, user);
            }
            // Trailing CRLF after each chunk.
            char crlf[2];
            size_t got = 0;
            while (got < 2) {
                ssize_t r = tls_read(tls, crlf + got, 2 - got);
                if (r <= 0) {
                    snprintf(err, err_size, "Connection closed mid-download.");
                    return -1;
                }
                got += (size_t)r;
            }
        }
        return (long long)done;
    }

    unsigned long long left = head->content_length >= 0
        ? (unsigned long long)head->content_length : ULLONG_MAX;
    while (left > 0) {
        size_t want = left > sizeof(buf) ? sizeof(buf) : (size_t)left;
        ssize_t r = tls_read(tls, buf, want);
        if (r < 0) {
            snprintf(err, err_size, "Connection failed mid-download.");
            return -1;
        }
        if (r == 0)
            break;
        if (sink && !sink(sink_ctx, buf, (size_t)r)) {
            snprintf(err, err_size, "Writing the download failed (full card or too large?).");
            return -1;
        }
        done += (unsigned long long)r;
        if (left != ULLONG_MAX)
            left -= (unsigned long long)r;
        if (progress)
            progress(done, head->content_length, user);
    }
    if (head->content_length >= 0 && done != (unsigned long long)head->content_length) {
        snprintf(err, err_size,
                 "Download incomplete: got %llu of %lld bytes. Nothing was installed.",
                 done, head->content_length);
        return -1;
    }
    return (long long)done;
}

static bool is_redirect(int status) {
    return status == 301 || status == 302 || status == 303 ||
           status == 307 || status == 308;
}

// Shared GET-with-redirects driver. Exactly one of dest_path / final_url /
// mem must be set:
//  - dest_path: stream the body to that file.
//  - final_url: discard the body, return the post-redirect URL.
//  - mem: collect the body in memory (capped at mem->max).
// status_out (optional) receives the final HTTP status.
// Returns bytes downloaded, or -1 on error (err filled).
static long long https_get_ex(const char* url, const char* accept,
                              const char* dest_path,
                              char* final_url, size_t final_url_size,
                              MemSink* mem,
                              ProgressFn progress, void* user,
                              int* status_out,
                              char* err, size_t err_size) {
    char current[2048];
    snprintf(current, sizeof(current), "%s", url);
    for (int hop = 0; hop <= MAX_REDIRECTS; hop++) {
        Url parsed;
        if (!parse_url(current, &parsed)) {
            snprintf(err, err_size, "Unsupported URL: %s", current);
            return -1;
        }
        log_line("GET https://%s%s", parsed.host, parsed.path);
        Tls tls;
        if (!tls_open(&tls, &parsed, err, err_size))
            return -1;
        HttpHead head;
        if (!http_get_head(&tls, &parsed, accept, &head, err, err_size)) {
            tls_close(&tls);
            return -1;
        }
        log_line("  -> HTTP %d, content-length %lld%s", head.status,
                 head.content_length, head.chunked ? " (chunked)" : "");
        if (status_out)
            *status_out = head.status;
        if (is_redirect(head.status) && head.location[0]) {
            char next[2048];
            bool ok = join_url(current, head.location, next, sizeof(next));
            tls_close(&tls);
            if (!ok) {
                snprintf(err, err_size, "Bad redirect from %s.", parsed.host);
                return -1;
            }
            snprintf(current, sizeof(current), "%s", next);
            continue;
        }
        if (head.status != 200) {
            tls_close(&tls);
            if (head.status == 404)
                snprintf(err, err_size,
                         "HTTP 404 from %s. The release file name may have "
                         "changed; update manually this time.", parsed.host);
            else if (head.status == 403 || head.status == 429)
                snprintf(err, err_size,
                         "HTTP %d from %s (rate limited?). Wait a while and retry.",
                         head.status, parsed.host);
            else
                snprintf(err, err_size, "HTTP %d from %s.", head.status, parsed.host);
            return -1;
        }
        if (final_url) {
            // Caller only wanted the post-redirect URL; body is discarded.
            snprintf(final_url, final_url_size, "%s", current);
            tls_close(&tls);
            return 0;
        }
        if (mem) {
            long long bytes = http_read_body(&tls, &head, mem_sink, mem,
                                             progress, user, err, err_size);
            tls_close(&tls);
            return bytes;
        }
        FILE* dest = fopen(dest_path, "wb");
        if (!dest) {
            tls_close(&tls);
            snprintf(err, err_size, "Could not create %s (%s).",
                     dest_path, strerror(errno));
            return -1;
        }
        long long bytes = http_read_body(&tls, &head, file_sink, dest,
                                         progress, user, err, err_size);
        bool close_ok = fclose(dest) == 0;
        tls_close(&tls);
        if (bytes >= 0 && !close_ok) {
            snprintf(err, err_size, "Writing to the SD card failed (full card?).");
            return -1;
        }
        return bytes;
    }
    snprintf(err, err_size, "Too many redirects.");
    return -1;
}


// ------------------------------------------------------------- file helpers

static bool mkdirs_for_file(const char* path) {
    char copy[1024];
    if (strlen(path) >= sizeof(copy))
        return false;
    strcpy(copy, path);
    char* p = strchr(copy, ':');
    p = p ? p + 1 : copy;
    if (*p == '/')
        p++;
    for (; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(copy, 0777) != 0 && errno != EEXIST)
                return false;
            *p = '/';
        }
    }
    return true;
}

// Copy src to dest via a temp name in dest's folder + rename, size-checked.
static bool copy_file_atomic(const char* src, const char* dest,
                             char* err, size_t err_size) {
    struct stat st;
    if (stat(src, &st) != 0) {
        snprintf(err, err_size, "Could not read %s (%s).", src, strerror(errno));
        return false;
    }
    if (!mkdirs_for_file(dest)) {
        snprintf(err, err_size, "Could not create folders for %s.", dest);
        return false;
    }
    char temp[1400];
    snprintf(temp, sizeof(temp), "%s.updater-tmp", dest);
    FILE* in = fopen(src, "rb");
    if (!in) {
        snprintf(err, err_size, "Could not open %s (%s).", src, strerror(errno));
        return false;
    }
    FILE* out = fopen(temp, "wb");
    if (!out) {
        fclose(in);
        snprintf(err, err_size, "Could not write %s (%s).", temp, strerror(errno));
        return false;
    }
    static uint8_t buf[IO_BUF_SIZE];
    unsigned long long written = 0;
    bool ok = true;
    size_t r;
    while ((r = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, r, out) != r) {
            ok = false;
            break;
        }
        written += r;
    }
    if (ferror(in))
        ok = false;
    bool close_ok = fclose(out) == 0;
    fclose(in);
    if (!ok || !close_ok || written != (unsigned long long)st.st_size) {
        remove(temp);
        snprintf(err, err_size,
                 "Copying %s failed (wrote %llu of %lld bytes; full card?).",
                 src, written, (long long)st.st_size);
        return false;
    }
    remove(dest);
    if (rename(temp, dest) != 0) {
        snprintf(err, err_size, "Could not move %s into place (%s).",
                 dest, strerror(errno));
        return false;
    }
    return true;
}

// ---------------------------------------------------------- backup/restore

static void backup_dir_name(const char* version, char* out, size_t out_size) {
    if (!version[0]) {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        snprintf(out, out_size, "unknown-%04d%02d%02d-%02d%02d%02d",
                 tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                 tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
        return;
    }
    size_t j = 0;
    for (size_t i = 0; version[i] && j + 1 < out_size; i++) {
        char c = version[i];
        out[j++] = (isalnum((unsigned char)c) || c == '.' || c == '-' ||
                    c == '_') ? c : '_';
    }
    out[j] = '\0';
    if (j == 0)
        snprintf(out, out_size, "unknown");
}

// Root of this tool's backups. nx2-flow backups made by the beta nx2-flow-updater live in the
// legacy root; they are found for restore but new backups go to the new
// root under the tool id.
static void backup_root_for(const Tool* tool, bool legacy,
                            char* out, size_t out_size) {
    if (legacy)
        snprintf(out, out_size, "%s", LEGACY_BACKUP_ROOT);
    else
        snprintf(out, out_size, "%s/%s", BACKUP_ROOT, tool->id);
}

static bool backup_current(Tool* tool, char* dir_out, size_t dir_out_size,
                           char* err, size_t err_size) {
    char dir_name[128];
    backup_dir_name(tool->installed, dir_name, sizeof(dir_name));
    snprintf(dir_out, dir_out_size, "%s", dir_name);
    char root[700];
    backup_root_for(tool, false, root, sizeof(root));
    if (tool->backup_count > 0) {
        char probe[1400];
        snprintf(probe, sizeof(probe), "%s/%s/%s",
                 root, dir_name, tool->backup[0]);
        struct stat st;
        if (stat(probe, &st) == 0) {
            log_line("backup for %s %s already exists, keeping it",
                     tool->name, dir_name);
            return true;
        }
    }
    int copied = 0;
    for (int i = 0; i < tool->backup_count; i++) {
        char src[700], dest[1400];
        snprintf(src, sizeof(src), "sdmc:/%s", tool->backup[i]);
        snprintf(dest, sizeof(dest), "%s/%s/%s", root, dir_name, tool->backup[i]);
        struct stat st;
        if (stat(src, &st) != 0) {
            log_line("backup: skipping missing %s", src);
            continue;
        }
        log_line("backup: %s -> %s", src, dest);
        if (!copy_file_atomic(src, dest, err, err_size))
            return false;
        copied++;
    }
    log_line("backup complete: %d file(s) in %s/%s", copied, root, dir_name);
    return true;
}

static bool find_latest_backup_in(const Tool* tool, bool legacy,
                                  char* version_out, size_t out_size) {
    if (tool->backup_count == 0)
        return false;
    char root[700];
    backup_root_for(tool, legacy, root, sizeof(root));
    DIR* dir = opendir(root);
    if (!dir)
        return false;
    bool found = false;
    time_t best_mtime = 0;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.')
            continue;
        char probe[1400];
        snprintf(probe, sizeof(probe), "%s/%s/%s",
                 root, ent->d_name, tool->backup[0]);
        struct stat st;
        if (stat(probe, &st) != 0)
            continue;
        char dir_path[1000];
        snprintf(dir_path, sizeof(dir_path), "%s/%s", root, ent->d_name);
        struct stat dst;
        time_t mtime = stat(dir_path, &dst) == 0 ? dst.st_mtime : st.st_mtime;
        if (!found || mtime >= best_mtime) {
            found = true;
            best_mtime = mtime;
            snprintf(version_out, out_size, "%s", ent->d_name);
        }
    }
    closedir(dir);
    return found;
}

static void refresh_backup(Tool* tool) {
    tool->backup_legacy = false;
    if (find_latest_backup_in(tool, false,
                              tool->backup_ver, sizeof(tool->backup_ver)))
        return;
    // The beta nx2-flow-updater kept nx2-flow backups in their own root; still restorable.
    if (strcmp(tool->id, "nx2-flow") == 0 &&
        find_latest_backup_in(tool, true,
                              tool->backup_ver, sizeof(tool->backup_ver))) {
        tool->backup_legacy = true;
        return;
    }
    tool->backup_ver[0] = '\0';
}

static int restore_backup(Tool* tool, char* err, size_t err_size) {
    char root[700];
    backup_root_for(tool, tool->backup_legacy, root, sizeof(root));
    int restored = 0;
    for (int i = 0; i < tool->backup_count; i++) {
        char src[1400], dest[700];
        snprintf(src, sizeof(src), "%s/%s/%s",
                 root, tool->backup_ver, tool->backup[i]);
        snprintf(dest, sizeof(dest), "sdmc:/%s", tool->backup[i]);
        struct stat st;
        if (stat(src, &st) != 0) {
            log_line("restore: skipping missing %s", src);
            continue;
        }
        log_line("restore: %s -> %s", src, dest);
        screen_append("Restoring %s\n", tool->backup[i]);
        if (!copy_file_atomic(src, dest, err, err_size))
            return -1;
        restored++;
    }
    if (restored == 0) {
        snprintf(err, err_size, "Backup %s contains no program files.",
                 tool->backup_ver);
        return -1;
    }
    log_line("restore complete: %d file(s) from backup %s%s",
             restored, tool->backup_ver,
             tool->backup_legacy ? " (legacy v1.x location)" : "");
    return restored;
}

// ------------------------------------------------------------- zip install

// Validate the downloaded zip without touching the card. Returns the
// number of entries that would be installed, or -1.
static int validate_zip(Tool* tool, const char* zip_path,
                        char* err, size_t err_size) {
    struct stat st;
    if (stat(zip_path, &st) != 0) {
        snprintf(err, err_size, "Downloaded file vanished (%s).", strerror(errno));
        return -1;
    }
    if (st.st_size < MIN_DOWNLOAD_SIZE ||
        (unsigned long long)st.st_size > MAX_DOWNLOAD_SIZE) {
        snprintf(err, err_size,
                 "Downloaded file size %lld bytes is outside the expected "
                 "range. Nothing was installed.", (long long)st.st_size);
        return -1;
    }
    unzFile zip = unzOpen(zip_path);
    if (!zip) {
        snprintf(err, err_size, "Downloaded file is not a readable zip. Nothing was installed.");
        return -1;
    }
    int allowed = 0, total = 0, skipped = 0;
    bool has_require = tool->require[0] == '\0';
    int rc = unzGoToFirstFile(zip);
    while (rc == UNZ_OK) {
        char name[1024];
        unz_file_info info;
        if (unzGetCurrentFileInfo(zip, &info, name, sizeof(name),
                                  NULL, 0, NULL, 0) == UNZ_OK) {
            total++;
            size_t nl = strlen(name);
            bool is_dir = nl > 0 && name[nl - 1] == '/';
            if (!is_dir) {
                if (entry_allowed(tool, name))
                    allowed++;
                else {
                    skipped++;
                    if (skipped <= 20)
                        log_line("  zip entry skipped (not allowed): %s", name);
                }
                if (strcmp(name, tool->require) == 0)
                    has_require = true;
            }
            if (total <= 20)
                log_line("  zip entry: %s (%lu bytes)", name,
                         info.uncompressed_size);
        }
        rc = unzGoToNextFile(zip);
    }
    unzClose(zip);
    log_line("zip: %d entries, %d to install, %d skipped",
             total, allowed, skipped);
    if (!has_require) {
        snprintf(err, err_size,
                 "Zip does not contain %s. Nothing was installed.",
                 tool->require);
        return -1;
    }
    if (allowed == 0) {
        snprintf(err, err_size,
                 "Zip contains no files under the allowed folders for %s. "
                 "Nothing was installed.", tool->name);
        return -1;
    }
    return allowed;
}

static bool install_zip(Tool* tool, const char* zip_path, int expected,
                        char* err, size_t err_size) {
    unzFile zip = unzOpen(zip_path);
    if (!zip) {
        snprintf(err, err_size, "Could not reopen the downloaded zip.");
        return false;
    }
    static uint8_t buf[IO_BUF_SIZE];
    int done_files = 0, last_pct = -1;
    int rc = unzGoToFirstFile(zip);
    while (rc == UNZ_OK) {
        char name[1024];
        unz_file_info info;
        if (unzGetCurrentFileInfo(zip, &info, name, sizeof(name),
                                  NULL, 0, NULL, 0) != UNZ_OK) {
            unzClose(zip);
            snprintf(err, err_size, "Could not read a zip entry header.");
            return false;
        }
        size_t name_len = strlen(name);
        bool is_dir = name_len > 0 && name[name_len - 1] == '/';
        if (!is_dir && entry_allowed(tool, name)) {
            char dest[1200], temp[1240];
            snprintf(dest, sizeof(dest), "sdmc:/%s", name);
            snprintf(temp, sizeof(temp), "%s.updater-tmp", dest);
            if (expected <= 20)
                screen_append("Installing %s\n", name);
            log_line("installing %s -> %s", name, dest);
            if (!mkdirs_for_file(dest)) {
                unzClose(zip);
                snprintf(err, err_size, "Could not create folders for %s.", dest);
                return false;
            }
            if (unzOpenCurrentFile(zip) != UNZ_OK) {
                unzClose(zip);
                snprintf(err, err_size, "Could not open %s inside the zip.", name);
                return false;
            }
            FILE* out = fopen(temp, "wb");
            if (!out) {
                unzCloseCurrentFile(zip);
                unzClose(zip);
                snprintf(err, err_size, "Could not write %s (%s).",
                         temp, strerror(errno));
                return false;
            }
            unsigned long long written = 0;
            bool write_ok = true;
            int read_rc;
            while ((read_rc = unzReadCurrentFile(zip, buf, sizeof(buf))) > 0) {
                if (fwrite(buf, 1, (size_t)read_rc, out) != (size_t)read_rc) {
                    write_ok = false;
                    break;
                }
                written += (unsigned long long)read_rc;
            }
            bool close_ok = fclose(out) == 0;
            int crc_rc = unzCloseCurrentFile(zip);
            if (!write_ok || !close_ok || read_rc < 0 || crc_rc != UNZ_OK ||
                written != info.uncompressed_size) {
                remove(temp);
                unzClose(zip);
                snprintf(err, err_size,
                         "Extracting %s failed (wrote %llu of %lu bytes). "
                         "The previous file was left in place.",
                         name, written, info.uncompressed_size);
                return false;
            }
            remove(dest);
            if (rename(temp, dest) != 0) {
                unzClose(zip);
                snprintf(err, err_size, "Could not move %s into place (%s).",
                         dest, strerror(errno));
                return false;
            }
            done_files++;
            if (g_gui_active) {
                g_progress_done = done_files;
                g_progress_total = expected;
                snprintf(g_status_text, sizeof(g_status_text),
                         T(STR_000),
                         tool->name, done_files, expected);
                gui_render_status();
            }
            if (expected > 20) {
                int pct = done_files * 100 / expected;
                if (pct != last_pct && pct % 5 == 0) {
                    last_pct = pct;
                    screen_append("Installing... %d%% (%d/%d files)\n",
                                  pct, done_files, expected);
                }
            }
        }
        rc = unzGoToNextFile(zip);
    }
    unzClose(zip);
    log_line("installed %d file(s) for %s", done_files, tool->name);
    return true;
}

// Validate a downloaded single .nro: size sanity + NRO0 magic.
static bool validate_nro(const char* path, char* err, size_t err_size) {
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size < 64 * 1024 ||
        (unsigned long long)st.st_size > MAX_DOWNLOAD_SIZE) {
        snprintf(err, err_size,
                 "Downloaded file size is outside the expected range. "
                 "Nothing was installed.");
        return false;
    }
    FILE* f = fopen(path, "rb");
    uint32_t magic = 0;
    bool ok = f && fseek(f, 0x10, SEEK_SET) == 0 &&
              fread(&magic, 4, 1, f) == 1 && magic == 0x304f524e;
    if (f)
        fclose(f);
    if (!ok) {
        snprintf(err, err_size,
                 "Downloaded file is not an .nro (no NRO0 magic). "
                 "Nothing was installed.");
        return false;
    }
    return true;
}

// ------------------------------------------------------------ release fetch

static const Target* current_target(const Tool* tool) {
    return tool->channel_pre ? &tool->pre : &tool->stable;
}

// Stable target via releases/latest redirect + constructed asset URL.
// A repo with no stable release redirects to the releases list page;
// that is reported as known/none, not an error.
static bool fetch_stable_redirect(Tool* tool, char* err, size_t err_size) {
    char url[512];
    snprintf(url, sizeof(url), "https://github.com/%s/releases/latest",
             tool->repo);
    char final_url[2048] = {0};
    long long r = https_get_ex(url, NULL, NULL, final_url, sizeof(final_url),
                               NULL, NULL, NULL, NULL, err, err_size);
    if (r < 0)
        return false;
    const char* tag = strstr(final_url, "/releases/tag/");
    tool->stable.known = true;
    if (!tag) {
        tool->stable.found = false;
        log_line("%s: no stable release (redirect to %s)",
                 tool->name, final_url);
        return true;
    }
    tag += strlen("/releases/tag/");
    snprintf(tool->stable.tag, sizeof(tool->stable.tag), "%s", tag);
    for (char* p = tool->stable.tag; *p; p++) {
        if (*p == '/' || *p == '?' || *p == '#') {
            *p = '\0';
            break;
        }
    }
    normalize_version(tool->stable.tag, tool->stable.ver,
                      sizeof(tool->stable.ver));
    if (!construct_asset_name(tool->asset, tool->stable.tag,
                              tool->stable.asset_name,
                              sizeof(tool->stable.asset_name))) {
        tool->stable.found = false;
        snprintf(err, err_size,
                 "Asset pattern %s needs the GitHub API to resolve.",
                 tool->asset);
        return false;
    }
    snprintf(tool->stable.url, sizeof(tool->stable.url),
             "https://github.com/%s/releases/download/%s/%s",
             tool->repo, tool->stable.tag, tool->stable.asset_name);
    tool->stable.found = true;
    log_line("%s latest stable: %s (%s)",
             tool->name, tool->stable.tag, tool->stable.asset_name);
    return true;
}

// Both channels from the GitHub API releases list (one call).
static bool fetch_api(Tool* tool, char* err, size_t err_size) {
    char url[512];
    snprintf(url, sizeof(url),
             "https://api.github.com/repos/%s/releases?per_page=20",
             tool->repo);
    MemSink mem = { .buf = NULL, .len = 0, .cap = 0, .max = MAX_API_SIZE };
    int status = 0;
    long long r = https_get_ex(url, "application/vnd.github+json",
                               NULL, NULL, 0, &mem, NULL, NULL, &status,
                               err, err_size);
    if (r < 0) {
        free(mem.buf);
        if (status == 403 || status == 429) {
            snprintf(err, err_size,
                     "GitHub API rate limit (HTTP %d). Wait a while and "
                     "retry; the stable channel of most tools does not "
                     "need the API.", status);
        }
        log_line("%s api lookup failed: %s", tool->name, err);
        return false;
    }
    log_line("%s api releases list: %lld bytes", tool->name, r);
    if (mem.buf)
        parse_releases(mem.buf, mem.len, tool);
    free(mem.buf);
    log_line("%s stable=%s prerelease=%s", tool->name,
             tool->stable.found ? tool->stable.tag : "(none)",
             tool->pre.found ? tool->pre.tag : "(none)");
    return true;
}

// Make sure the tool's current channel target is known.
static bool ensure_target(Tool* tool, char* err, size_t err_size) {
    if (tool->is_self && !tool->self_configured) {
        snprintf(err, err_size,
                 "Self-update is not set up: the self_repo line in "
                 "%s is not a valid owner/repo (default: %s).",
                 CONFIG_PATH, SELF_REPO_DEFAULT);
        return false;
    }
    const Target* target = current_target(tool);
    if (target->known)
        return true;
    if (!tool->channel_pre && asset_constructible(tool->asset))
        return fetch_stable_redirect(tool, err, err_size);
    return fetch_api(tool, err, err_size);
}

// -------------------------------------------------------------------- UI

static void draw_tool_header(const Tool* tool) {
    const Target* target = current_target(tool);
    screen_set(
        "gh-updater %s - %s\n"
        "========================================\n\n"
        "Installed : %s\n"
        "Channel   : %s\n"
        "Target    : %s\n\n",
        UPDATER_VERSION, tool->name,
        tool->installed[0] ? tool->installed : "(not found / unknown)",
        tool->channel_pre ? "Prerelease (beta/alpha)" : "Stable",
        target->found ? target->ver
                      : (target->known ? "(none found)" : "(not checked)"));
}

static const char* update_marker(const Tool* tool) {
    if (tool->is_self && !tool->self_configured)
        return "  [self_repo not set]";
    const Target* target = current_target(tool);
    if (!target->known)
        return "";
    if (!target->found)
        return "  [no release]";
    if (!tool->installed[0])
        return "  [not installed?]";
    int cmp = version_cmp(target->ver, tool->installed);
    if (cmp > 0)
        return "  [UPDATE available]";
    if (cmp < 0)
        return "  [target older]";
    return "  [up to date]";
}

static void draw_list(int selected) {
    screen_set(
        "gh-updater %s\n"
        "========================================\n\n",
        UPDATER_VERSION);
    if (g_notice[0])
        screen_append("%s\n\n", g_notice);
    for (int i = 0; i < g_tool_count; i++) {
        const Tool* tool = &g_tools[i];
        const Target* target = current_target(tool);
        screen_append("%s %-16s %s -> %s%s%s\n",
                      i == selected ? ">" : " ",
                      tool->name,
                      tool->installed[0] ? tool->installed : "?",
                      target->found ? target->ver
                                    : (target->known ? "none" : "?"),
                      tool->channel_pre ? " (pre)" : "",
                      update_marker(tool));
    }
    screen_append(
        "\nUp/Down : select tool\n"
        "A       : open tool\n"
        "X       : check all tools for updates\n"
        "B / +   : exit\n"
        "\nTools: %s\nLog: %s\n", CONFIG_PATH, LOG_PATH);
}

static void draw_tool(const Tool* tool) {
    const Target* target = current_target(tool);
    draw_tool_header(tool);
    if (g_notice[0])
        screen_append("%s\n\n", g_notice);
    if (tool->is_self && !tool->self_configured) {
        screen_append(
            "Self-update is not set up: the self_repo line in\n"
            "%s is not a valid owner/repo.\n\n"
            "Set it to the repository to update from, e.g.\n"
            "   # gh-updater: self_repo=Garnet0115/gh-updater\n"
            "(the official repo; forks use their own, with the\n"
            "fixed-name asset gh-updater.nro on each release),\n"
            "then restart gh-updater.\n\n"
            "Until then nothing is downloaded. Y still restores a\n"
            "backup of gh-updater itself.\n\n", CONFIG_PATH);
    } else if (!target->found && target->known) {
        screen_append("No %s release with a matching asset was found.\n",
                      tool->channel_pre ? "prerelease" : "stable");
        if (!tool->channel_pre)
            screen_append("This tool may only publish prereleases - "
                          "press X.\n");
        screen_append("\n");
    } else if (target->found) {
        if (tool->channel_pre)
            screen_append("WARNING: experimental prerelease build.\n");
        if (tool->installed[0] &&
            version_cmp(target->ver, tool->installed) < 0)
            screen_append("WARNING: target is OLDER than installed "
                          "(downgrade).\n");
        if (tool->installed[0] && strcmp(tool->installed, target->ver) == 0)
            screen_append("Already this version; A reinstalls it.\n");
        screen_append("Asset: %s\n\n", target->asset_name);
    }
    screen_append(
        "A : download and install (backed up first)\n"
        "X : switch channel (stable <-> prerelease)\n");
    if (tool->backup_ver[0])
        screen_append("Y : restore backup %s%s\n", tool->backup_ver,
                      tool->backup_legacy ? " (v1.x location)" : "");
    else
        screen_append("Y : restore backup (none yet)\n");
    screen_append("B : back to tool list\n");
}

typedef struct {
    const Tool* tool;
    unsigned long long last_shown;
} ProgressCtx;

static void download_progress(unsigned long long done, long long total,
                              void* user) {
    ProgressCtx* ctx = (ProgressCtx*)user;
    if (done - ctx->last_shown < 256 * 1024 && total > 0 &&
        done < (unsigned long long)total)
        return;
    ctx->last_shown = done;
    if (g_gui_active) {
        if (g_progress_done < 0)
            g_progress_start_tick = armGetSystemTick();
        g_progress_done = (long long)done;
        g_progress_total = total;
        snprintf(g_status_text, sizeof(g_status_text),
                 T(STR_001),
                 ctx->tool->name, current_target(ctx->tool)->ver);
        gui_render_status();
        return;
    }
    draw_tool_header(ctx->tool);
    if (total > 0) {
        int pct = (int)(done * 100 / (unsigned long long)total);
        char bar[41];
        int filled = pct * 40 / 100;
        for (int i = 0; i < 40; i++)
            bar[i] = i < filled ? '#' : '-';
        bar[40] = '\0';
        screen_append("Downloading %s %s...\n[%s] %d%%\n%llu / %lld bytes\n",
                      ctx->tool->name, current_target(ctx->tool)->ver,
                      bar, pct, done, total);
    } else {
        screen_append("Downloading %s %s...\n%llu bytes\n",
                      ctx->tool->name, current_target(ctx->tool)->ver, done);
    }
}

// Install the tool's current target. Returns true on success; on failure
// err is filled and the previous install is untouched except possibly
// for files already replaced before a mid-extract error (each file is
// replaced atomically; the backup + Y restore covers that case).
// Defined in backup_part.h (GUI section); prunes backups beyond
// the per-tool cap after a successful update.
static void backup_prune_after_update(const char* exempt_path);

static bool install_target(Tool* tool, char* err, size_t err_size) {
    const Target* target = current_target(tool);
    log_line("installing %s %s (%s channel) from %s", tool->name,
             target->ver, tool->channel_pre ? "prerelease" : "stable",
             target->url);
    draw_tool_header(tool);
    screen_append("Downloading %s %s...\n", tool->name, target->ver);
    remove(TEMP_DOWNLOAD);
    g_progress_done = -1;
    g_progress_total = -1;
    ProgressCtx ctx = { .tool = tool, .last_shown = 0 };
    long long r = https_get_ex(target->url, NULL, TEMP_DOWNLOAD,
                               NULL, 0, NULL, download_progress, &ctx,
                               NULL, err, err_size);
    if (r < 0) {
        remove(TEMP_DOWNLOAD);
        return false;
    }
    log_line("downloaded %lld bytes", r);

    g_progress_done = -1;
    g_progress_total = -1;
    draw_tool_header(tool);
    screen_append("Download complete (%lld bytes). Checking...\n", r);
    int zip_entries = 0;
    bool valid = tool->is_zip
        ? (zip_entries = validate_zip(tool, TEMP_DOWNLOAD, err, err_size)) >= 0
        : validate_nro(TEMP_DOWNLOAD, err, err_size);
    if (!valid) {
        remove(TEMP_DOWNLOAD);
        return false;
    }

    screen_append("Backing up current files...\n");
    char backup_made[128] = {0};
    if (!backup_current(tool, backup_made, sizeof(backup_made),
                        err, err_size)) {
        remove(TEMP_DOWNLOAD);
        size_t used = strlen(err);
        snprintf(err + used, err_size - used,
                 "\nBackup failed, so nothing was installed.");
        return false;
    }

    screen_append("Installing...\n");
    bool ok;
    if (tool->is_zip) {
        ok = install_zip(tool, TEMP_DOWNLOAD, zip_entries, err, err_size);
    } else {
        char dest[700];
        snprintf(dest, sizeof(dest), "sdmc:/%s", tool->target);
        ok = copy_file_atomic(TEMP_DOWNLOAD, dest, err, err_size);
        if (ok)
            log_line("installed %s -> %s", target->asset_name, dest);
    }
    remove(TEMP_DOWNLOAD);
    if (!ok)
        return false;

    snprintf(tool->state_tag, sizeof(tool->state_tag), "%s", target->tag);
    save_state();
    refresh_installed(tool);
    // Cap pruning after the successful update; the backup this
    // update made/relied on is exempt (it is the rollback point
    // named in the notice below) on top of the newest-per-tool
    // exemption.
    {
        char exempt[900];
        snprintf(exempt, sizeof(exempt), "%s/%s/%s", BACKUP_ROOT,
                 tool->id, backup_made);
        backup_prune_after_update(backup_made[0] ? exempt : NULL);
    }
    refresh_backup(tool);
    log_line("%s installed version now: %s", tool->name,
             tool->installed[0] ? tool->installed : "(unknown)");
    snprintf(g_notice, sizeof(g_notice),
             "Done. %s %s installed.\n"
             "If anything is wrong, press Y to restore backup %s.%s",
             tool->name,
             tool->installed[0] ? tool->installed : target->ver,
             backup_made[0] ? backup_made : "(none)",
             tool->is_self
                 ? "\nRestart gh-updater to use the new version."
                 : "");
    return true;
}

// Per-tool screen loop. Returns false when the applet is closing.
static bool tool_screen(Tool* tool) {
    char err[1024] = {0};
    refresh_installed(tool);
    refresh_backup(tool);
    if (!current_target(tool)->known &&
        !(tool->is_self && !tool->self_configured)) {
        draw_tool_header(tool);
        screen_append("Checking GitHub...\n"
                      "(needs Wi-Fi; 90DNS should be set - see README)\n");
        if (!ensure_target(tool, err, sizeof(err)))
            snprintf(g_notice, sizeof(g_notice), "Check failed:\n%s", err);
    }
    for (;;) {
        draw_tool(tool);
        u64 pressed = wait_buttons(HidNpadButton_A | HidNpadButton_B |
                                   HidNpadButton_Plus | HidNpadButton_X |
                                   HidNpadButton_Y);
        g_notice[0] = '\0';
        if (!pressed)
            return false;
        if (pressed & (HidNpadButton_B | HidNpadButton_Plus))
            return true;
        if (pressed & HidNpadButton_X) {
            if (tool->is_self && !tool->self_configured) {
                snprintf(g_notice, sizeof(g_notice),
                         "Set self_repo in %s first (see above).",
                         CONFIG_PATH);
                continue;
            }
            tool->channel_pre = !tool->channel_pre;
            log_line("%s channel switched to %s", tool->name,
                     tool->channel_pre ? "prerelease" : "stable");
            if (!current_target(tool)->known) {
                draw_tool_header(tool);
                screen_append("Checking GitHub...\n");
                if (!ensure_target(tool, err, sizeof(err))) {
                    tool->channel_pre = !tool->channel_pre;
                    snprintf(g_notice, sizeof(g_notice),
                             "Check failed:\n%s\nChannel unchanged.", err);
                }
            }
            continue;
        }
        if (pressed & HidNpadButton_Y) {
            if (!tool->backup_ver[0]) {
                snprintf(g_notice, sizeof(g_notice),
                         "No backup yet. One is made automatically\n"
                         "before each install.");
                continue;
            }
            draw_tool_header(tool);
            screen_append("Restore backup %s?\n\n"
                          "Current program files will be replaced with\n"
                          "the backed-up ones. Settings and saves are\n"
                          "not touched.\n\n"
                          "Press A to restore, B to cancel.\n",
                          tool->backup_ver);
            u64 confirm = wait_buttons(HidNpadButton_A | HidNpadButton_B |
                                       HidNpadButton_Plus);
            if (!(confirm & HidNpadButton_A)) {
                log_line("restore cancelled by user");
                continue;
            }
            draw_tool_header(tool);
            screen_append("Restoring backup %s...\n", tool->backup_ver);
            char restore_ver[128];
            snprintf(restore_ver, sizeof(restore_ver), "%s", tool->backup_ver);
            if (restore_backup(tool, err, sizeof(err)) < 0) {
                log_line("ERROR: %s", err);
                snprintf(g_notice, sizeof(g_notice),
                         "Restore failed:\n%s", err);
            } else {
                snprintf(tool->state_tag, sizeof(tool->state_tag),
                         "%s", restore_ver);
                save_state();
                snprintf(g_notice, sizeof(g_notice),
                         "Restored backup %s.%s", restore_ver,
                         tool->is_self
                             ? "\nRestart gh-updater to use it."
                             : "");
            }
            refresh_installed(tool);
            refresh_backup(tool);
            continue;
        }
        // A: install.
        const Target* target = current_target(tool);
        if (tool->is_self && !tool->self_configured) {
            snprintf(g_notice, sizeof(g_notice),
                     "Self-update is not set up yet; nothing was "
                     "downloaded.");
            continue;
        }
        if (!target->found) {
            snprintf(g_notice, sizeof(g_notice),
                     "No target release on this channel. Press X to\n"
                     "switch channel.");
            continue;
        }
        bool downgrade = tool->installed[0] &&
                         version_cmp(target->ver, tool->installed) < 0;
        if (tool->channel_pre || downgrade) {
            draw_tool_header(tool);
            if (tool->channel_pre)
                screen_append("WARNING: %s is an experimental prerelease\n"
                              "build. It may be unstable.\n", target->ver);
            if (downgrade)
                screen_append("WARNING: %s is OLDER than the installed %s.\n"
                              "Installing it is a downgrade.\n",
                              target->ver, tool->installed);
            screen_append("\nCurrent files are backed up first; Y restores\n"
                          "them.\n\nPress A again to install %s anyway.\n"
                          "Press B to cancel.\n", target->ver);
            u64 confirm = wait_buttons(HidNpadButton_A | HidNpadButton_B |
                                       HidNpadButton_Plus);
            if (!(confirm & HidNpadButton_A)) {
                log_line("install of %s %s cancelled at confirm screen",
                         tool->name, target->ver);
                continue;
            }
        }
        if (!install_target(tool, err, sizeof(err))) {
            log_line("ERROR: %s", err);
            snprintf(g_notice, sizeof(g_notice), "Error:\n%s\nLog: %s",
                     err, LOG_PATH);
        }
    }
}

#include "gui_part.h"

static void check_all_gui(void);

// ---------------------------------------------------------- GUI screens
//
// Graphical front end. The text UI above remains as a fallback
// when framebuffer creation fails. All install/network/safety logic
// is shared; only presentation and input differ.
//
// Startup screen is the GitHub browser home (search, URL entry,
// bookmarks, update candidates). tools.txt may carry
//   # gh-updater: start=tools
// to start on the tool list instead (last such line wins; the home
// screen's Minus button toggles and records it).

#define BOOKMARKS_PATH CONFIG_DIR "/bookmarks.txt"
#define MAX_BOOKMARKS 64
#define MAX_SEARCH_RESULTS 20
#define MAX_RELEASES_FETCH 10

static Bookmark g_bookmarks[MAX_BOOKMARKS];
static int g_bookmark_count = 0;
static bool g_start_on_tools = false;

// Status modal state, fed by screen_set/screen_append in GUI mode.
char g_status_text[8192];
long long g_progress_done = -1;
long long g_progress_total = -1;
unsigned long long g_progress_start_tick = 0;

static void gui_draw_background(void) {
    // Subtle vertical gradient, deep ink at the bottom.
    for (int y = 0; y < GUI_H; y++) {
        int t = y * 255 / GUI_H;
        int r = 0x11 + (0x0b - 0x11) * t / 255;
        int g = 0x16 + (0x0e - 0x16) * t / 255;
        int b = 0x22 + (0x14 - 0x22) * t / 255;
        gui_fill_rect(0, y, GUI_W, 1, RGBA8_MAXALPHA(r, g, b));
    }
    gui_fill_rect(0, 0, GUI_W, 6, COL_ACCENT);
}

static int gui_updates_known(void) {
    int updates = 0;
    for (int i = 0; i < g_tool_count; i++) {
        const Target* t = current_target(&g_tools[i]);
        if (t->found && g_tools[i].installed[0] &&
            version_cmp(t->ver, g_tools[i].installed) > 0)
            updates++;
    }
    return updates;
}

static bool gui_any_checked(void) {
    for (int i = 0; i < g_tool_count; i++)
        if (current_target(&g_tools[i])->known)
            return true;
    return false;
}

// Top bar with tabs. tab: 0 GitHub, 1 tools, 2 bookmarks,
// -1 none active (file manager / backup manager).
static void gui_topbar(int tab) {
    gui_draw_background();
    // Logo mark.
    gui_round_rect(72, 52, 72, 72, 18, COL_ACCENT);
    gui_text(72 + 17, 52 + 10, 42, COL_WHITE, "↓");
    gui_text(168, 58, 46, COL_TEXT, "gh-updater");
    gui_text(172, 118, 24, COL_FAINT, "GitHub release updater");
    char ver[64];
    snprintf(ver, sizeof(ver), "v%s", UPDATER_VERSION);
    int vw = gui_text_width(ver, 24);
    gui_text(GUI_W - 72 - vw, 66, 24, COL_SUB, ver);

    const char* tabs[3] = { "GitHub", T(STR_002), T(STR_003) };
    int x = 72;
    int y = 168;
    for (int i = 0; i < 3; i++) {
        int w = gui_text_width(tabs[i], 28) + 64;
        if (i == 1)
            w += 56; // room for the count badge
        bool active = i == tab;
        gui_round_rect(x, y, w, 64, 32, active ? COL_CARD_HI : COL_CARD);
        if (active)
            gui_round_outline(x, y, w, 64, 30, COL_ACCENT2);
        gui_text(x + 32, y + 15, 28, active ? COL_TEXT : COL_SUB, tabs[i]);
        if (i == 1) {
            char count[32];
            int updates = gui_updates_known();
            if (updates > 0)
                snprintf(count, sizeof(count), "%d", updates);
            else
                snprintf(count, sizeof(count), "%d", g_tool_count);
            int bw = gui_text_width(count, 24) + 28;
            int bx = x + w - bw - 14;
            gui_round_rect(bx, y + 12, bw, 40, 20,
                           updates > 0 ? COL_GREEN : COL_LINE);
            gui_text(bx + 14, y + 16, 24,
                     updates > 0 ? COL_BLACK : COL_SUB, count);
        }
        x += w + 20;
    }
    gui_text(GUI_W - 72 - gui_text_width(T(STR_004), 24),
             y + 16, 24, COL_FAINT, T(STR_004));
}

static void gui_footer(const char* hints[][2], int count) {
    int x = 72;
    int y = GUI_H - 92;
    gui_fill_rect(0, GUI_H - 116, GUI_W, 1, COL_LINE);
    for (int i = 0; i < count; i++)
        x += gui_hint(x, y, hints[i][0], hints[i][1]);
}

// Scrollbar at the right of a list area (rows end at
// x = GUI_W - 72). Drawn only when the list overflows its page.
// Ported from hen-switcher v0.1.6.
static void gui_list_scrollbar(int y, int h, int count, int page,
                               int top) {
    if (count <= page)
        return;
    int tx = GUI_W - 56, tw = 10;
    gui_round_rect(tx, y, tw, h, tw / 2, COL_LINE);
    int thumb_y, thumb_h;
    list_scrollbar(count, page, top, h, &thumb_y, &thumb_h);
    gui_round_rect(tx, y + thumb_y, tw, thumb_h, tw / 2, COL_SUB);
}

// "3/12" position indicator, right-aligned at x_right.
static void gui_list_position(int x_right, int y, int count,
                              int sel) {
    if (count <= 0)
        return;
    char buf[32];
    snprintf(buf, sizeof(buf), "%d/%d", sel + 1, count);
    gui_text(x_right - gui_text_width(buf, 24), y, 24, COL_FAINT,
             buf);
}

// Marquee clock: elapsed ms since the selection settled on a
// row, identified by index + row key text (so a list whose
// contents change under the same index restarts the delay).
// Screens redraw and poll input every frame, so the marquee
// animates in the normal frame loop with no extra timer.
typedef struct {
    int sel;
    char key[512];
    unsigned long long start_tick;
} MarqueeClock;

static void marquee_clock_reset(MarqueeClock* clock) {
    clock->sel = -1;
    clock->key[0] = '\0';
    clock->start_tick = armGetSystemTick();
}

static long long marquee_clock_ms(MarqueeClock* clock, int sel,
                                  const char* key) {
    if (clock->sel != sel ||
        strcmp(clock->key, key ? key : "") != 0) {
        clock->sel = sel;
        snprintf(clock->key, sizeof(clock->key), "%s",
                 key ? key : "");
        clock->start_tick = armGetSystemTick();
        return 0;
    }
    unsigned long long now = armGetSystemTick();
    unsigned long long freq = armGetSystemTickFreq();
    if (freq == 0)
        return 0;
    return (long long)((now - clock->start_tick) * 1000 / freq);
}

// Persist a "# gh-updater: <setting>" line in tools.txt
// (append-only, last line wins; same scheme as lang/font/start).
static void persist_setting(const char* setting) {
    FILE* f = fopen(CONFIG_PATH, "a");
    if (f) {
        fprintf(f, "# gh-updater: %s\n", setting);
        fclose(f);
    } else {
        log_line("could not persist setting %s", setting);
    }
}

// Render the status modal (install progress, busy messages).
void gui_render_status(void) {
    if (!gui_begin())
        return;
    gui_topbar(1);
    int pw = 1240, ph = 620;
    int px = (GUI_W - pw) / 2, py = 300;
    gui_round_rect(px, py, pw, ph, 26, COL_CARD);
    gui_round_outline(px, py, pw, ph, 26, COL_LINE);
    gui_text_wrap(px + 56, py + 48, 28, COL_TEXT, g_status_text,
                  pw - 112, 46, 8);
    if (g_progress_total > 0 && g_progress_done >= 0) {
        int pct = (int)(g_progress_done * 100 / g_progress_total);
        if (pct > 100) pct = 100;
        int bx = px + 56, bw = pw - 112, by = py + ph - 150;
        gui_round_rect(bx, by, bw, 26, 13, COL_LINE);
        if (pct > 0)
            gui_round_rect(bx, by, bw * pct / 100, 26, 13, COL_ACCENT2);
        char line[256];
        double mb_done = g_progress_done / 1048576.0;
        double mb_total = g_progress_total / 1048576.0;
        double speed = 0;
        unsigned long long now = armGetSystemTick();
        double elapsed = (double)(now - g_progress_start_tick) /
                         (double)armGetSystemTickFreq();
        if (elapsed > 0.5)
            speed = mb_done / elapsed;
        if (speed > 0)
            snprintf(line, sizeof(line),
                     "%d%%  %.1f / %.1f MB  (%.1f MB/s)",
                     pct, mb_done, mb_total, speed);
        else
            snprintf(line, sizeof(line), "%d%%  %.1f / %.1f MB",
                     pct, mb_done, mb_total);
        gui_text(bx, by + 44, 28, COL_SUB, line);
    } else if (g_progress_done > 0) {
        char line[128];
        snprintf(line, sizeof(line), "%.1f MB",
                 g_progress_done / 1048576.0);
        gui_text(px + 56, py + ph - 100, 28, COL_SUB, line);
    }
    gui_end();
}

static void gui_busy(const char* title, const char* body) {
    snprintf(g_status_text, sizeof(g_status_text), "%s\n\n%s",
             title, body);
    g_progress_done = -1;
    g_progress_total = -1;
    gui_render_status();
}

// ------------------------------------------------------------- input

typedef struct {
    u64 down;       // buttons pressed this frame (incl. stick L/R)
    int nav_dir;    // -1 up / +1 down: d-pad or stick, hold repeat
    bool tapped;
    int tap_x, tap_y;
} GuiInput;

static u64 g_prev_buttons = 0;
static int g_stick_dir = 0; // 1 up, 2 down, 3 left, 4 right
static unsigned long long g_stick_next = 0;
static bool g_touch_active = false;
static int g_touch_x = 0, g_touch_y = 0;

static GuiInput gui_poll(void) {
    GuiInput in;
    memset(&in, 0, sizeof(in));
    padUpdate(&g_pad);
    u64 buttons = padGetButtons(&g_pad);
    in.down = buttons & ~g_prev_buttons;
    g_prev_buttons = buttons;

    // List navigation (hen-switcher v0.1.6 scheme): d-pad held
    // or either stick pushed past the threshold moves once
    // immediately, then repeats while held (after a short
    // delay), so long lists can be scrolled through. Frame
    // counts assume the ~60fps redraw loop.
    {
        int dir = 0;
        if (buttons & HidNpadButton_Up)
            dir = -1;
        else if (buttons & HidNpadButton_Down)
            dir = 1;
        if (dir == 0) {
            for (int i = 0; i < 2 && dir == 0; i++) {
                HidAnalogStickState st = padGetStickPos(&g_pad, i);
                if (st.y > 16000)
                    dir = -1;
                else if (st.y < -16000)
                    dir = 1;
            }
        }
        static int nav_prev_dir = 0;
        static int nav_held_frames = 0;
        if (dir == 0) {
            nav_prev_dir = 0;
            nav_held_frames = 0;
        } else if (dir != nav_prev_dir) {
            nav_prev_dir = dir;
            nav_held_frames = 0;
            in.nav_dir = dir;
        } else {
            nav_held_frames++;
            if (nav_held_frames >= 20 &&
                (nav_held_frames - 20) % 5 == 0)
                in.nav_dir = dir;
        }
    }

    // Left stick left/right as d-pad with repeat (vertical is
    // nav_dir above).
    HidAnalogStickState stick = padGetStickPos(&g_pad, 0);
    int dir = 0;
    if (stick.x < -16000) dir = 3;
    else if (stick.x > 16000) dir = 4;
    unsigned long long now = armGetSystemTick();
    unsigned long long freq = armGetSystemTickFreq();
    if (dir != g_stick_dir) {
        g_stick_dir = dir;
        if (dir) {
            in.down |= dir == 3 ? HidNpadButton_Left
                                : HidNpadButton_Right;
            g_stick_next = now + freq * 38 / 100;
        }
    } else if (dir && now >= g_stick_next) {
        in.down |= dir == 3 ? HidNpadButton_Left
                            : HidNpadButton_Right;
        g_stick_next = now + freq * 11 / 100;
    }

    // Touch tap (press + release at roughly the same place).
    HidTouchScreenState ts;
    if (hidGetTouchScreenStates(&ts, 1) > 0) {
        if (ts.count > 0) {
            if (!g_touch_active) {
                g_touch_active = true;
                g_touch_x = (int)ts.touches[0].x;
                g_touch_y = (int)ts.touches[0].y;
            }
        } else if (g_touch_active) {
            g_touch_active = false;
            in.tapped = true;
            in.tap_x = g_touch_x;
            in.tap_y = g_touch_y;
            // Panel coordinates are expected to be 1920x1080; clamp
            // defensively in case a panel reports another size.
            if (in.tap_x < 0) in.tap_x = 0;
            if (in.tap_y < 0) in.tap_y = 0;
            if (in.tap_x >= GUI_W) in.tap_x = GUI_W - 1;
            if (in.tap_y >= GUI_H) in.tap_y = GUI_H - 1;
        }
    }
    return in;
}

static bool gui_tap_in(const GuiInput* in, int x, int y, int w, int h) {
    return in->tapped && in->tap_x >= x && in->tap_x < x + w &&
           in->tap_y >= y && in->tap_y < y + h;
}

// Modal message; waits for A/B/+ or tap.
static void gui_message(const char* title, const char* body) {
    for (;;) {
        if (!appletMainLoop())
            return;
        GuiInput in = gui_poll();
        if (in.down & (HidNpadButton_A | HidNpadButton_B |
                       HidNpadButton_Plus) || in.tapped)
            return;
        if (!gui_begin())
            continue;
        gui_topbar(0);
        int pw = 1240, ph = 600;
        int px = (GUI_W - pw) / 2, py = 320;
        gui_round_rect(px, py, pw, ph, 26, COL_CARD);
        gui_round_outline(px, py, pw, ph, 26, COL_LINE);
        gui_text(px + 56, py + 44, 36, COL_TEXT, title);
        gui_text_wrap(px + 56, py + 124, 28, COL_SUB, body,
                      pw - 112, 44, 7);
        gui_round_rect(px + pw - 280, py + ph - 104, 224, 64, 32,
                       COL_ACCENT);
        int tw = gui_text_width("OK", 28);
        gui_text(px + pw - 280 + (224 - tw) / 2, py + ph - 89, 28,
                 COL_WHITE, "OK");
        gui_end();
    }
}

// Modal confirm; A = yes, B/+ = no. Tap right button = yes.
static bool gui_confirm(const char* title, const char* body,
                        const char* ok_label) {
    for (;;) {
        if (!appletMainLoop())
            return false;
        GuiInput in = gui_poll();
        int pw = 1240, ph = 600;
        int px = (GUI_W - pw) / 2, py = 300;
        int ok_x = px + pw - 320, btn_y = py + ph - 112;
        int cancel_x = px + pw - 600;
        if (in.down & HidNpadButton_A ||
            gui_tap_in(&in, ok_x, btn_y, 264, 72))
            return true;
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus) ||
            gui_tap_in(&in, cancel_x, btn_y, 264, 72))
            return false;
        if (!gui_begin())
            continue;
        gui_topbar(0);
        gui_round_rect(px, py, pw, ph, 26, COL_CARD);
        gui_round_outline(px, py, pw, ph, 26, COL_LINE);
        gui_text(px + 56, py + 44, 36, COL_TEXT, title);
        gui_text_wrap(px + 56, py + 124, 28, COL_SUB, body,
                      pw - 112, 44, 7);
        gui_round_rect(cancel_x, btn_y, 264, 72, 34, COL_CARD_HI);
        int cw = gui_text_width(T(STR_005), 28);
        gui_text(cancel_x + (264 - cw) / 2, btn_y + 18, 28,
                 COL_TEXT, T(STR_005));
        gui_round_rect(ok_x, btn_y, 264, 72, 34, COL_ACCENT);
        int ow = gui_text_width(ok_label, 28);
        gui_text(ok_x + (264 - ow) / 2, btn_y + 18, 28,
                 COL_WHITE, ok_label);
        gui_end();
    }
}

// ---------------------------------------------------------- bookmarks

static void bookmarks_load(void) {
    g_bookmark_count = 0;
    size_t len = 0;
    char* text = read_whole_file(BOOKMARKS_PATH, MAX_CONFIG_SIZE, &len);
    if (text) {
        g_bookmark_count = parse_bookmarks(text, g_bookmarks,
                                           MAX_BOOKMARKS);
        free(text);
    }
    log_line("bookmarks: %d loaded", g_bookmark_count);
}

static void bookmarks_save(void) {
    mkdir("sdmc:/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(BOOKMARKS_PATH, "w");
    if (!f) {
        log_line("bookmarks: could not write %s", BOOKMARKS_PATH);
        return;
    }
    fputs("# gh-updater bookmarks\n", f);
    for (int i = 0; i < g_bookmark_count; i++) {
        char line[512];
        if (format_bookmark(&g_bookmarks[i], line, sizeof(line)))
            fputs(line, f);
    }
    fclose(f);
}

static bool bookmark_add(const char* name, const char* repo) {
    if (bookmark_exists(g_bookmarks, g_bookmark_count, repo))
        return false;
    if (g_bookmark_count >= MAX_BOOKMARKS)
        return false;
    Bookmark* bm = &g_bookmarks[g_bookmark_count++];
    snprintf(bm->name, sizeof(bm->name), "%s", name);
    snprintf(bm->repo, sizeof(bm->repo), "%s", repo);
    bookmarks_save();
    log_line("bookmark added: %s (%s)", name, repo);
    return true;
}

static void bookmark_remove(int index) {
    if (index < 0 || index >= g_bookmark_count)
        return;
    log_line("bookmark removed: %s", g_bookmarks[index].repo);
    memmove(&g_bookmarks[index], &g_bookmarks[index + 1],
            (g_bookmark_count - index - 1) * sizeof(Bookmark));
    g_bookmark_count--;
    bookmarks_save();
}

static int find_tool_by_repo(const char* repo) {
    for (int i = 0; i < g_tool_count; i++)
        if (strcasecmp(g_tools[i].repo, repo) == 0)
            return i;
    return -1;
}

// Reload tools.txt after an append, preserving known targets and
// channel choices for repos that were already registered.
static void reload_tools(void) {
    static Tool old[MAX_TOOLS];
    int old_count = g_tool_count;
    memcpy(old, g_tools, sizeof(Tool) * old_count);
    size_t len = 0;
    char* config = read_whole_file(CONFIG_PATH, MAX_CONFIG_SIZE, &len);
    if (!config)
        return;
    g_tool_count = parse_config(config, g_tools, MAX_TOOLS, NULL);
    free(config);
    size_t state_len = 0;
    char* state = read_whole_file(STATE_PATH, MAX_CONFIG_SIZE,
                                  &state_len);
    if (state) {
        parse_state(state, g_tools, g_tool_count);
        free(state);
    }
    for (int i = 0; i < g_tool_count; i++) {
        for (int j = 0; j < old_count; j++) {
            if (strcasecmp(g_tools[i].repo, old[j].repo) == 0) {
                g_tools[i].stable = old[j].stable;
                g_tools[i].pre = old[j].pre;
                g_tools[i].channel_pre = old[j].channel_pre;
                if (!g_tools[i].state_tag[0])
                    snprintf(g_tools[i].state_tag,
                             sizeof(g_tools[i].state_tag), "%s",
                             old[j].state_tag);
                break;
            }
        }
        refresh_installed(&g_tools[i]);
        refresh_backup(&g_tools[i]);
    }
    log_line("config reloaded: %d tool(s)", g_tool_count);
}

// --------------------------------------------------------- text input

// On-screen keyboard fallback (used when the swkbd applet is not
// available under kaiHEN). Returns false on cancel.
static bool gui_keyboard(const char* title, const char* initial,
                         char* out, size_t out_size) {
    static const char* rows_lower[] = {
        "1234567890-._/",
        "qwertyuiop",
        "asdfghjkl",
        "zxcvbnm",
        ":@#~?&=%+",
    };
    static const char* rows_upper[] = {
        "1234567890-._/",
        "QWERTYUIOP",
        "ASDFGHJKL",
        "ZXCVBNM",
        ":@#~?&=%+",
    };
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", initial ? initial : "");
    bool shift = false;
    int row = 0, col = 0;
    // Action row indices after the character rows.
    const int action_row = 5;
    const char* actions[] = { "Shift", "Space", "BS", "OK", "Cancel" };
    for (;;) {
        if (!appletMainLoop())
            return false;
        GuiInput in = gui_poll();
        const char** rows = shift ? rows_upper : rows_lower;
        int row_len = row < action_row ? (int)strlen(rows[row]) : 5;
        if (col >= row_len)
            col = row_len - 1;
        if (in.nav_dir < 0)
            row = (row + action_row) % (action_row + 1);
        if (in.nav_dir > 0)
            row = (row + 1) % (action_row + 1);
        if (in.down & HidNpadButton_Left)
            col = (col + row_len - 1) % row_len;
        if (in.down & HidNpadButton_Right)
            col = (col + 1) % row_len;
        if (in.down & HidNpadButton_Y) { // backspace shortcut
            size_t n = strlen(buf);
            if (n)
                buf[n - 1] = '\0';
        }
        if (in.down & HidNpadButton_B)
            return false;
        if (in.down & HidNpadButton_Plus) {
            snprintf(out, out_size, "%s", buf);
            return buf[0] != '\0';
        }
        // Touch: hit-test cells below after layout constants.
        const int kx = 260, ky = 430, kw = 96, kh = 84, gap = 10;
        int tap_row = -1, tap_col = -1;
        if (in.tapped) {
            int ry = (in.tap_y - ky) / (kh + gap);
            int rx = (in.tap_x - kx) / (kw + gap);
            if (ry >= 0 && ry < action_row && rx >= 0 &&
                rx < (int)strlen(rows[ry])) {
                tap_row = ry;
                tap_col = rx;
            } else if (in.tap_y >= ky + action_row * (kh + gap) &&
                       in.tap_y < ky + action_row * (kh + gap) + kh) {
                // Action buttons are wider; approximate by fifths.
                int ax = (in.tap_x - kx) * 5 / (14 * (kw + gap));
                if (ax >= 0 && ax < 5) {
                    tap_row = action_row;
                    tap_col = ax;
                }
            }
            if (tap_row >= 0) {
                row = tap_row;
                col = tap_col;
                in.down |= HidNpadButton_A;
            }
        }
        if (in.down & HidNpadButton_A) {
            if (row < action_row) {
                size_t n = strlen(buf);
                if (n + 1 < sizeof(buf) && n + 1 < out_size) {
                    buf[n] = rows[row][col];
                    buf[n + 1] = '\0';
                }
                if (shift && isalpha((unsigned char)rows[row][col]))
                    shift = false;
            } else if (col == 0) {
                shift = !shift;
            } else if (col == 1) {
                size_t n = strlen(buf);
                if (n + 1 < sizeof(buf)) {
                    buf[n] = ' ';
                    buf[n + 1] = '\0';
                }
            } else if (col == 2) {
                size_t n = strlen(buf);
                if (n)
                    buf[n - 1] = '\0';
            } else if (col == 3) {
                snprintf(out, out_size, "%s", buf);
                return buf[0] != '\0';
            } else {
                return false;
            }
        }
        if (!gui_begin())
            continue;
        gui_topbar(0);
        gui_text(72, 272, 42, COL_TEXT, title);
        // Input field.
        gui_round_rect(72, 340, GUI_W - 144, 76, 20, COL_CARD);
        gui_round_outline(72, 340, GUI_W - 144, 76, 20, COL_ACCENT2);
        gui_text_clip(104, 358, 36, COL_TEXT, buf[0] ? buf : " ",
                      GUI_W - 240);
        int tw = gui_text_width(buf, 36);
        if (tw < GUI_W - 280)
            gui_fill_rect(104 + tw + 4, 356, 3, 44, COL_ACCENT2);
        // Keys.
        for (int r = 0; r < action_row; r++) {
            int len = (int)strlen(rows[r]);
            int start_x = kx + (14 - len) * (kw + gap) / 2;
            for (int c = 0; c < len; c++) {
                int x = start_x + c * (kw + gap);
                int y = ky + r * (kh + gap);
                bool focus = r == row && c == col;
                gui_round_rect(x, y, kw, kh, 16,
                               focus ? COL_ACCENT : COL_CARD);
                char key[2] = { rows[r][c], '\0' };
                int w = gui_text_width(key, 32);
                gui_text(x + (kw - w) / 2, y + 22, 32,
                         focus ? COL_WHITE : COL_TEXT, key);
            }
        }
        int ay = ky + action_row * (kh + gap);
        int aw = (14 * (kw + gap) - gap) / 5;
        for (int c = 0; c < 5; c++) {
            int x = kx + c * (aw + gap);
            bool focus = row == action_row && col == c;
            bool active_shift = c == 0 && shift;
            gui_round_rect(x, ay, aw, kh, 16,
                           focus ? COL_ACCENT
                                 : active_shift ? COL_CARD_HI : COL_CARD);
            int w = gui_text_width(actions[c], 28);
            gui_text(x + (aw - w) / 2, ay + 24, 28,
                     focus ? COL_WHITE : COL_TEXT, actions[c]);
        }
        const char* hints[][2] = {
            { "A", T(STR_006) }, { "Y", T(STR_007) },
            { "+", T(STR_008) }, { "B", T(STR_005) },
        };
        gui_footer(hints, 4);
        gui_end();
    }
}

// Text entry: system software keyboard first, on-screen fallback.
static bool gui_text_input(const char* title, const char* guide,
                           const char* initial,
                           char* out, size_t out_size) {
    SwkbdConfig cfg;
    Result rc = swkbdCreate(&cfg, 0);
    if (R_SUCCEEDED(rc)) {
        swkbdConfigMakePresetDefault(&cfg);
        swkbdConfigSetType(&cfg, SwkbdType_QWERTY);
        swkbdConfigSetHeaderText(&cfg, title);
        swkbdConfigSetGuideText(&cfg, guide);
        if (initial && initial[0])
            swkbdConfigSetInitialText(&cfg, initial);
        swkbdConfigSetStringLenMin(&cfg, 1);
        swkbdConfigSetStringLenMax(&cfg, 255);
        char buf[512] = {0};
        rc = swkbdShow(&cfg, buf, sizeof(buf));
        swkbdClose(&cfg);
        if (R_SUCCEEDED(rc) && buf[0]) {
            snprintf(out, out_size, "%s", buf);
            return true;
        }
        log_line("swkbdShow result 0x%x (cancel or unavailable)", rc);
        // Cancel and "applet unavailable" look the same here; offer
        // the built-in keyboard instead of silently giving up.
        if (!gui_confirm(title,
                         T(STR_009),
                         T(STR_010)))
            return false;
    } else {
        log_line("swkbdCreate failed (0x%x); using built-in keyboard",
                 rc);
    }
    return gui_keyboard(title, initial, out, out_size);
}

// ------------------------------------------------- filer / backups
//
// SD file manager and backup manager screens. Included here,
// after the GUI helpers (top bar, footer, poll, confirm/message,
// text input) they build on.

#include "filer_part.h"
#include "backup_part.h"

// ------------------------------------------------------------ add flow

// Replace the version/tag substring in an asset name with a
// placeholder so future releases keep matching. Exact name if the
// version does not appear in it.
static void generalize_asset_pattern(const char* asset_name,
                                     const char* tag,
                                     char* out, size_t out_size) {
    char ver[96];
    normalize_version(tag, ver, sizeof(ver));
    const char* hit = ver[0] && strlen(ver) >= 3
        ? strstr(asset_name, ver) : NULL;
    const char* placeholder = "{version}";
    if (!hit && tag[0] && strlen(tag) >= 3) {
        hit = strstr(asset_name, tag);
        placeholder = "{tag}";
        ver[0] = '\0';
        snprintf(ver, sizeof(ver), "%s", tag);
    }
    if (!hit) {
        snprintf(out, out_size, "%s", asset_name);
        return;
    }
    snprintf(out, out_size, "%.*s%s%s",
             (int)(hit - asset_name), asset_name, placeholder,
             hit + strlen(ver));
}

// Fetch a byte range of a URL into memory (for zip central
// directory inspection). start/end inclusive; start<0 means suffix
// of -start bytes. Returns bytes or -1.
static long long https_get_range(const char* url, long long start,
                                 long long end, MemSink* mem,
                                 char* err, size_t err_size) {
    char current[2048];
    snprintf(current, sizeof(current), "%s", url);
    char range_hdr[128];
    if (start < 0)
        snprintf(range_hdr, sizeof(range_hdr),
                 "Range: bytes=%lld\r\n", start);
    else
        snprintf(range_hdr, sizeof(range_hdr),
                 "Range: bytes=%lld-%lld\r\n", start, end);
    for (int hop = 0; hop <= MAX_REDIRECTS; hop++) {
        Url parsed;
        if (!parse_url(current, &parsed)) {
            snprintf(err, err_size, "Unsupported URL.");
            return -1;
        }
        Tls tls;
        if (!tls_open(&tls, &parsed, err, err_size))
            return -1;
        HttpHead head;
        if (!http_get_head_ex(&tls, &parsed, NULL, range_hdr,
                              &head, err, err_size)) {
            tls_close(&tls);
            return -1;
        }
        if (is_redirect(head.status) && head.location[0]) {
            char next[2048];
            bool ok = join_url(current, head.location, next,
                               sizeof(next));
            tls_close(&tls);
            if (!ok)
                return -1;
            snprintf(current, sizeof(current), "%s", next);
            continue;
        }
        if (head.status != 200 && head.status != 206) {
            tls_close(&tls);
            snprintf(err, err_size, "HTTP %d from %s.",
                     head.status, parsed.host);
            return -1;
        }
        // Read at most mem->max bytes even if the server ignored the
        // range and is sending the whole file.
        static uint8_t buf[IO_BUF_SIZE];
        long long done = 0;
        while (done < (long long)mem->max) {
            size_t want = sizeof(buf);
            if (done + (long long)want > (long long)mem->max)
                want = (size_t)(mem->max - done);
            ssize_t r = tls_read(&tls, buf, want);
            if (r < 0) {
                tls_close(&tls);
                snprintf(err, err_size, "Range read failed.");
                return -1;
            }
            if (r == 0)
                break;
            if (!mem_sink(mem, buf, (size_t)r)) {
                tls_close(&tls);
                snprintf(err, err_size, "Range too large.");
                return -1;
            }
            done += r;
            if (head.status == 206 && head.content_length >= 0 &&
                done >= head.content_length)
                break;
        }
        tls_close(&tls);
        return done;
    }
    snprintf(err, err_size, "Too many redirects.");
    return -1;
}

static uint16_t rd16(const uint8_t* p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Inspect a remote zip's central directory via Range requests and
// collect entry names. Returns entry count or -1 (caller falls back
// to a conservative allow prefix).
static int fetch_zip_entry_names(const char* url, long long total_size,
                                 char names[][512], int max_names,
                                 char* err, size_t err_size) {
    // Tail: end-of-central-directory record lives in the last 64KiB.
    MemSink tail = { .max = 70000 };
    long long tail_start = total_size > 66000 ? total_size - 66000 : 0;
    long long r = total_size > 0
        ? https_get_range(url, tail_start, total_size - 1, &tail,
                          err, err_size)
        : https_get_range(url, -66000, -1, &tail, err, err_size);
    if (r < 22 || !tail.buf) {
        free(tail.buf);
        return -1;
    }
    const uint8_t* eocd = NULL;
    for (long long i = r - 22; i >= 0; i--) {
        if (rd32((const uint8_t*)tail.buf + i) == 0x06054b50) {
            eocd = (const uint8_t*)tail.buf + i;
            break;
        }
    }
    if (!eocd) {
        free(tail.buf);
        snprintf(err, err_size, "zip directory not found");
        return -1;
    }
    uint32_t cd_size = rd32(eocd + 12);
    uint32_t cd_offset = rd32(eocd + 16);
    free(tail.buf);
    if (cd_size == 0 || cd_size > 4 * 1024 * 1024 ||
        cd_offset == 0xffffffffu) {
        snprintf(err, err_size, "zip directory too large");
        return -1;
    }
    MemSink cd = { .max = cd_size + 16 };
    r = https_get_range(url, cd_offset, cd_offset + cd_size - 1,
                        &cd, err, err_size);
    if (r < 46 || !cd.buf) {
        free(cd.buf);
        return -1;
    }
    int count = 0;
    const uint8_t* p = (const uint8_t*)cd.buf;
    const uint8_t* end = p + r;
    while (p + 46 <= end && rd32(p) == 0x02014b50 &&
           count < max_names) {
        uint16_t name_len = rd16(p + 28);
        uint16_t extra_len = rd16(p + 30);
        uint16_t comment_len = rd16(p + 32);
        if (p + 46 + name_len > end)
            break;
        size_t copy = name_len < 511 ? name_len : 511;
        memcpy(names[count], p + 46, copy);
        names[count][copy] = '\0';
        count++;
        p += 46 + name_len + extra_len + comment_len;
    }
    free(cd.buf);
    return count;
}

typedef struct {
    char owner[128];
    char repo_name[128];
    char repo[160];
    char tag_hint[96];
    ReleaseInfo releases[MAX_RELEASES_FETCH];
    int release_count;
    int release_index;
} AddContext;

// Fetch releases for a repo into ctx. False + err on failure.
static bool add_fetch_releases(AddContext* ctx, char* err,
                               size_t err_size) {
    char url[512];
    snprintf(url, sizeof(url),
             "https://api.github.com/repos/%s/releases?per_page=%d",
             ctx->repo, MAX_RELEASES_FETCH);
    MemSink mem = { .max = MAX_API_SIZE };
    int status = 0;
    long long r = https_get_ex(url, "application/vnd.github+json",
                               NULL, NULL, 0, &mem, NULL, NULL,
                               &status, err, err_size);
    if (r < 0) {
        free(mem.buf);
        if (status == 403 || status == 429)
            snprintf(err, err_size,
                     T(STR_011),
                     status);
        else if (status == 404)
            snprintf(err, err_size,
                     T(STR_012),
                     ctx->repo);
        return false;
    }
    ctx->release_count = mem.buf
        ? parse_releases_full(mem.buf, mem.len, ctx->releases,
                              MAX_RELEASES_FETCH)
        : 0;
    free(mem.buf);
    if (ctx->release_count == 0) {
        snprintf(err, err_size,
                 T(STR_013), ctx->repo);
        return false;
    }
    // Default release: tag hint, else newest stable, else newest.
    ctx->release_index = 0;
    bool picked = false;
    if (ctx->tag_hint[0]) {
        for (int i = 0; i < ctx->release_count; i++) {
            if (strcmp(ctx->releases[i].tag, ctx->tag_hint) == 0) {
                ctx->release_index = i;
                picked = true;
                break;
            }
        }
    }
    if (!picked) {
        for (int i = 0; i < ctx->release_count; i++) {
            if (!ctx->releases[i].prerelease &&
                ctx->releases[i].asset_count > 0) {
                ctx->release_index = i;
                break;
            }
        }
    }
    return true;
}

// Confirm-and-register screen for one chosen asset. Returns true if
// the tool was added (tools reloaded).
static bool add_confirm_screen(AddContext* ctx, ReleaseAsset* asset) {
    ReleaseInfo* rel = &ctx->releases[ctx->release_index];
    AssetKind kind = infer_asset_kind(asset->name);
    bool is_zip = kind == ASSET_KIND_ZIP;
    char pattern[256];
    generalize_asset_pattern(asset->name, rel->tag, pattern,
                             sizeof(pattern));
    char name[64];
    snprintf(name, sizeof(name), "%s", ctx->repo_name);
    char allow_csv[1024] = "";
    char require[512] = "";
    char target[512] = "";
    char zip_note[512] = "";
    if (is_zip) {
        gui_busy(T(STR_014),
                 T(STR_015));
        static char names[256][512];
        char err[512] = {0};
        int n = fetch_zip_entry_names(asset->url, asset->size,
                                      names, 256, err, sizeof(err));
        char allow[MAX_ALLOW][256];
        int allow_count = n > 0
            ? derive_allow_prefixes(names, n, allow, MAX_ALLOW) : 0;
        if (allow_count > 0) {
            for (int i = 0; i < allow_count; i++) {
                strncat(allow_csv, i ? "," : "",
                        sizeof(allow_csv) - strlen(allow_csv) - 1);
                strncat(allow_csv, allow[i],
                        sizeof(allow_csv) - strlen(allow_csv) - 1);
            }
            // require: first .nro entry under an allowed prefix.
            for (int i = 0; i < n && !require[0]; i++) {
                size_t len = strlen(names[i]);
                if (len > 4 && strcasecmp(names[i] + len - 4,
                                          ".nro") == 0 &&
                    path_safe(names[i])) {
                    for (int a = 0; a < allow_count; a++) {
                        if (strncmp(names[i], allow[a],
                                    strlen(allow[a])) == 0) {
                            snprintf(require, sizeof(require), "%s",
                                     names[i]);
                            break;
                        }
                    }
                }
            }
            snprintf(zip_note, sizeof(zip_note),
                     T(STR_016));
        } else {
            // Conservative fallback: only switch/<repo>/.
            char slug[64];
            slugify(ctx->repo_name, slug, sizeof(slug));
            snprintf(allow_csv, sizeof(allow_csv), "switch/%s/",
                     slug);
            snprintf(zip_note, sizeof(zip_note),
                     T(STR_017),
                     slug);
            log_line("add: zip directory inspect failed (%s); "
                     "fallback allow=%s", err, allow_csv);
        }
    } else {
        propose_nro_target(ctx->repo_name, asset->name,
                           target, sizeof(target));
    }

    char entry[4096];
    if (!build_tool_entry(name, ctx->repo, pattern, is_zip,
                          allow_csv, require, target,
                          rel->prerelease, entry, sizeof(entry))) {
        gui_message(T(STR_018),
                    T(STR_019));
        return false;
    }
    // Validate through the real config parser before writing.
    static Tool probe[MAX_TOOLS];
    int probe_errors = 0;
    if (parse_config(entry, probe, MAX_TOOLS, &probe_errors) != 1) {
        gui_message(T(STR_018),
                    T(STR_020));
        log_line("add: generated entry failed validation:\n%s", entry);
        return false;
    }

    for (;;) {
        if (!appletMainLoop())
            return false;
        GuiInput in = gui_poll();
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus))
            return false;
        bool add = (in.down & HidNpadButton_A) != 0;
        bool add_bookmark = (in.down & HidNpadButton_Y) != 0;
        if (add || add_bookmark) {
            FILE* f = fopen(CONFIG_PATH, "a");
            if (!f) {
                gui_message(T(STR_018),
                            T(STR_021));
                return false;
            }
            fprintf(f, "\n# Added from the GitHub browser.\n%s",
                    entry);
            fclose(f);
            log_line("add: registered %s (%s) asset=%s type=%s",
                     name, ctx->repo, pattern,
                     is_zip ? "zip" : "nro");
            if (add_bookmark)
                bookmark_add(name, ctx->repo);
            reload_tools();
            char body[512];
            snprintf(body, sizeof(body),
                     T(STR_022),
                     name);
            gui_message(T(STR_023), body);
            return true;
        }
        if (!gui_begin())
            continue;
        gui_topbar(0);
        gui_text(72, 272, 42, COL_TEXT, T(STR_024));
        int px = 72, py = 356, pw = GUI_W - 144, ph = 560;
        gui_round_rect(px, py, pw, ph, 26, COL_CARD);
        gui_round_outline(px, py, pw, ph, 26, COL_LINE);
        int tx = px + 52, ty = py + 40;
        gui_text(tx, ty, 42, COL_TEXT, name);
        int bx = tx + gui_text_width(name, 42) + 28;
        bx += gui_badge(bx, ty + 2,
                        rel->prerelease ? T(STR_025) : T(STR_026),
                        rel->prerelease ? COL_AMBER : COL_GREEN,
                        COL_BLACK);
        ty += 76;
        char line[1024];
        snprintf(line, sizeof(line), "%s  /  %s", ctx->repo,
                 rel->tag);
        gui_text(tx, ty, 28, COL_SUB, line);
        ty += 58;
        snprintf(line, sizeof(line), T(STR_027), asset->name);
        gui_text_clip(tx, ty, 28, COL_TEXT, line, pw - 104);
        ty += 58;
        if (is_zip) {
            snprintf(line, sizeof(line), T(STR_028),
                     allow_csv);
            gui_text_clip(tx, ty, 28, COL_TEXT, line, pw - 104);
            ty += 58;
            if (require[0]) {
                snprintf(line, sizeof(line), T(STR_029),
                         require);
                gui_text_clip(tx, ty, 28, COL_SUB, line, pw - 104);
                ty += 54;
            }
            gui_text_wrap(tx, ty, 28, COL_AMBER, zip_note,
                          pw - 104, 42, 3);
        } else {
            snprintf(line, sizeof(line), T(STR_030),
                     target);
            gui_text_clip(tx, ty, 28, COL_TEXT, line, pw - 104);
        }
        const char* hints[][2] = {
            { "A", T(STR_031) }, { "Y", T(STR_032) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 3);
        gui_end();
    }
}

// Asset picker for ctx's current release. L/R cycles releases.
static bool add_asset_screen(AddContext* ctx) {
    ListView view;
    list_view_init(&view);
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    for (;;) {
        ReleaseInfo* rel = &ctx->releases[ctx->release_index];
        if (!appletMainLoop())
            return false;
        GuiInput in = gui_poll();
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus))
            return false;
        if (in.down & HidNpadButton_L) {
            ctx->release_index =
                (ctx->release_index + ctx->release_count - 1) %
                ctx->release_count;
            list_view_init(&view);
            continue;
        }
        if (in.down & HidNpadButton_R) {
            ctx->release_index =
                (ctx->release_index + 1) % ctx->release_count;
            list_view_init(&view);
            continue;
        }
        if (rel->asset_count > 0) {
            list_view_clamp(&view, rel->asset_count, 6);
            if (in.nav_dir)
                list_view_move(&view, rel->asset_count, 6,
                               in.nav_dir);
            // Touch rows map to the visible window.
            const int list_y = 470, row_h = 92;
            if (in.tapped) {
                int row = (in.tap_y - list_y) / row_h;
                int idx = view.top + row;
                if (in.tap_y >= list_y && row >= 0 && row < 6 &&
                    idx >= 0 && idx < rel->asset_count) {
                    if (idx == view.sel)
                        in.down |= HidNpadButton_A;
                    else
                        view.sel = idx;
                }
            }
            list_view_clamp(&view, rel->asset_count, 6);
            if (in.down & HidNpadButton_A) {
                ReleaseAsset* asset = &rel->assets[view.sel];
                if (infer_asset_kind(asset->name) ==
                    ASSET_KIND_OTHER) {
                    gui_message(T(STR_034),
                                T(STR_035));
                } else if (add_confirm_screen(ctx, asset)) {
                    return true;
                }
                continue;
            }
        }
        if (!gui_begin())
            continue;
        gui_topbar(0);
        gui_text(72, 272, 42, COL_TEXT, T(STR_036));
        char sub[512];
        snprintf(sub, sizeof(sub), "%s  /  %s%s", ctx->repo,
                 rel->tag, rel->prerelease ? T(STR_037) : "");
        gui_text(72, 336, 28, COL_SUB, sub);
        char relpos[128];
        snprintf(relpos, sizeof(relpos), T(STR_038),
                 ctx->release_index + 1, ctx->release_count);
        gui_text(GUI_W - 72 - gui_text_width(relpos, 24), 340, 24,
                 COL_FAINT, relpos);
        const int list_y = 470, row_h = 92;
        list_view_clamp(&view, rel->asset_count, 6);
        long long elapsed = rel->asset_count > 0
            ? marquee_clock_ms(&clock, view.sel,
                               rel->assets[view.sel].name)
            : 0;
        gui_list_position(GUI_W - 72, 420, rel->asset_count,
                          view.sel);
        for (int i = view.top;
             i < rel->asset_count && i < view.top + 6; i++) {
            ReleaseAsset* asset = &rel->assets[i];
            int y = list_y + (i - view.top) * row_h;
            bool focus = i == view.sel;
            AssetKind kind = infer_asset_kind(asset->name);
            gui_round_rect(72, y, GUI_W - 144, row_h - 14, 20,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144, row_h - 14,
                                  20, COL_ACCENT2);
            gui_text_marquee(116, y + 20, 32,
                             kind == ASSET_KIND_OTHER ? COL_FAINT
                                                      : COL_TEXT,
                             asset->name, 1180, focus, elapsed);
            const char* kind_label = kind == ASSET_KIND_NRO ? "nro" :
                                     kind == ASSET_KIND_ZIP ? "zip" :
                                                              T(STR_039);
            int bx = GUI_W - 72 - 420;
            gui_badge(bx, y + 18, kind_label,
                      kind == ASSET_KIND_OTHER ? COL_LINE : COL_BLUE,
                      kind == ASSET_KIND_OTHER ? COL_SUB : COL_BLACK);
            char size[64];
            if (asset->size > 0)
                snprintf(size, sizeof(size), "%.1f MB",
                         asset->size / 1048576.0);
            else
                snprintf(size, sizeof(size), "-");
            gui_text(GUI_W - 72 - 200, y + 24, 28, COL_SUB, size);
        }
        gui_list_scrollbar(list_y, 6 * row_h - 14,
                           rel->asset_count, 6, view.top);
        if (rel->asset_count == 0)
            gui_text(72, list_y + 20, 32, COL_SUB,
                     T(STR_040));
        const char* hints[][2] = {
            { "A", T(STR_041) }, { "L/R", T(STR_042) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 3);
        gui_end();
    }
}

// Full add flow for one repo reference. Returns true if registered.
static bool add_flow(const char* owner, const char* repo_name,
                     const char* tag_hint) {
    char repo[160];
    snprintf(repo, sizeof(repo), "%s/%s", owner, repo_name);
    int existing = find_tool_by_repo(repo);
    if (existing >= 0) {
        char body[512];
        snprintf(body, sizeof(body),
                 T(STR_043), repo);
        gui_message(T(STR_044), body);
        return false;
    }
    AddContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    snprintf(ctx.owner, sizeof(ctx.owner), "%s", owner);
    snprintf(ctx.repo_name, sizeof(ctx.repo_name), "%s", repo_name);
    snprintf(ctx.repo, sizeof(ctx.repo), "%s", repo);
    snprintf(ctx.tag_hint, sizeof(ctx.tag_hint), "%s",
             tag_hint ? tag_hint : "");
    char busy[256];
    snprintf(busy, sizeof(busy), T(STR_045),
             repo);
    gui_busy(T(STR_046), busy);
    char err[1024] = {0};
    if (!add_fetch_releases(&ctx, err, sizeof(err))) {
        gui_message(T(STR_047), err);
        return false;
    }
    return add_asset_screen(&ctx);
}

static bool add_by_url_flow(void) {
    char input[512] = {0};
    if (!gui_text_input("GitHub URL / owner/repo",
                        T(STR_048),
                        "", input, sizeof(input)))
        return false;
    char owner[128], repo_name[128], tag[96];
    if (!parse_github_ref(input, owner, sizeof(owner),
                          repo_name, sizeof(repo_name),
                          tag, sizeof(tag))) {
        gui_message(T(STR_049),
                    T(STR_050));
        return false;
    }
    return add_flow(owner, repo_name, tag);
}

// ------------------------------------------------------------- search

static bool search_flow(void) {
    char query[256] = {0};
    if (!gui_text_input(T(STR_051),
                        T(STR_052),
                        "", query, sizeof(query)))
        return false;
    static SearchRepo results[MAX_SEARCH_RESULTS];
    int result_count = 0;
    for (;;) {
        char enc[768];
        url_encode(query, enc, sizeof(enc));
        char url[1400];
        snprintf(url, sizeof(url),
                 "https://api.github.com/search/repositories"
                 "?q=%s&sort=stars&order=desc&per_page=%d",
                 enc, MAX_SEARCH_RESULTS);
        char busy[512];
        snprintf(busy, sizeof(busy), T(STR_053),
                 query);
        gui_busy(T(STR_051), busy);
        MemSink mem = { .max = MAX_API_SIZE };
        int status = 0;
        char err[1024] = {0};
        long long r = https_get_ex(url,
                                   "application/vnd.github+json",
                                   NULL, NULL, 0, &mem, NULL, NULL,
                                   &status, err, sizeof(err));
        if (r < 0) {
            free(mem.buf);
            if (status == 403 || status == 429)
                snprintf(err, sizeof(err),
                         T(STR_054), status);
            gui_message(T(STR_055), err);
            return false;
        }
        result_count = mem.buf
            ? parse_search_repos(mem.buf, mem.len, results,
                                 MAX_SEARCH_RESULTS)
            : 0;
        free(mem.buf);
        log_line("search \"%s\": %d result(s)", query, result_count);

        ListView view;
        list_view_init(&view);
        MarqueeClock clock;
        marquee_clock_reset(&clock);
        bool research = false;
        for (;;) {
            if (!appletMainLoop())
                return false;
            GuiInput in = gui_poll();
            if (in.down & (HidNpadButton_B | HidNpadButton_Plus))
                return false;
            if (in.down & HidNpadButton_X) {
                char next[256] = {0};
                if (gui_text_input(T(STR_051), T(STR_056),
                                   query, next, sizeof(next))) {
                    snprintf(query, sizeof(query), "%s", next);
                    research = true;
                }
                break;
            }
            if (result_count > 0) {
                list_view_clamp(&view, result_count, 5);
                if (in.nav_dir)
                    list_view_move(&view, result_count, 5,
                                   in.nav_dir);
                const int list_y = 430, row_h = 104;
                if (in.tapped) {
                    int row = (in.tap_y - list_y) / row_h;
                    int idx = view.top + row;
                    if (in.tap_y >= list_y && row >= 0 && row < 5 &&
                        idx >= 0 && idx < result_count) {
                        if (idx == view.sel)
                            in.down |= HidNpadButton_A;
                        else
                            view.sel = idx;
                    }
                }
                list_view_clamp(&view, result_count, 5);
                SearchRepo* sel = &results[view.sel];
                if (in.down & HidNpadButton_Y) {
                    if (bookmark_exists(g_bookmarks,
                                        g_bookmark_count,
                                        sel->full_name)) {
                        gui_message(T(STR_057),
                                    sel->full_name);
                    } else {
                        const char* slash = strchr(sel->full_name,
                                                   '/');
                        bookmark_add(slash ? slash + 1
                                           : sel->full_name,
                                     sel->full_name);
                        gui_message(T(STR_058),
                                    sel->full_name);
                    }
                    continue;
                }
                if (in.down & HidNpadButton_A) {
                    char owner[128], repo_name[128], tag[96];
                    if (parse_github_ref(sel->full_name, owner,
                                         sizeof(owner), repo_name,
                                         sizeof(repo_name), tag,
                                         sizeof(tag)) &&
                        add_flow(owner, repo_name, ""))
                        return true;
                    continue;
                }
            }
            if (!gui_begin())
                continue;
            gui_topbar(0);
            char title[512];
            snprintf(title, sizeof(title), T(STR_059), query);
            gui_text_clip(72, 272, 42, COL_TEXT, title,
                          GUI_W - 144);
            char sub[128];
            snprintf(sub, sizeof(sub), T(STR_060),
                     result_count);
            gui_text(72, 340, 28, COL_SUB, sub);
            const int list_y = 430, row_h = 104;
            list_view_clamp(&view, result_count, 5);
            long long elapsed = result_count > 0
                ? marquee_clock_ms(&clock, view.sel,
                                   results[view.sel].full_name)
                : 0;
            gui_list_position(GUI_W - 72, 340, result_count,
                              view.sel);
            for (int i = view.top;
                 i < result_count && i < view.top + 5; i++) {
                SearchRepo* repo = &results[i];
                int y = list_y + (i - view.top) * row_h;
                bool focus = i == view.sel;
                gui_round_rect(72, y, GUI_W - 144, row_h - 14, 20,
                               focus ? COL_CARD_HI : COL_CARD);
                if (focus)
                    gui_round_outline(72, y, GUI_W - 144,
                                      row_h - 14, 20, COL_ACCENT2);
                gui_text_marquee(116, y + 14, 32, COL_TEXT,
                                 repo->full_name, 1050, focus,
                                 elapsed);
                char meta[256];
                snprintf(meta, sizeof(meta), "★ %ld%s%s",
                         repo->stars,
                         repo->language[0] ? "  " : "",
                         repo->language);
                gui_text(GUI_W - 72 - 44 -
                         gui_text_width(meta, 28), y + 18, 28,
                         COL_AMBER, meta);
                if (repo->description[0])
                    gui_text_marquee(116, y + 58, 24, COL_SUB,
                                     repo->description,
                                     GUI_W - 144 - 88, focus,
                                     elapsed);
                if (find_tool_by_repo(repo->full_name) >= 0)
                    gui_badge(GUI_W - 72 - 300, y + 52, T(STR_061),
                              COL_GREEN, COL_BLACK);
                else if (bookmark_exists(g_bookmarks,
                                         g_bookmark_count,
                                         repo->full_name))
                    gui_badge(GUI_W - 72 - 340, y + 52,
                              T(STR_062), COL_BLUE,
                              COL_BLACK);
            }
            gui_list_scrollbar(list_y, 5 * row_h - 14,
                               result_count, 5, view.top);
            if (result_count == 0)
                gui_text(72, list_y + 20, 32, COL_SUB,
                         T(STR_063));
            const char* hints[][2] = {
                { "A", T(STR_024) },
                { "Y", T(STR_003) },
                { "X", T(STR_064) },
                { "B", T(STR_033) },
            };
            gui_footer(hints, 4);
            gui_end();
        }
        if (!research)
            return false;
    }
}

// --------------------------------------------------------- bookmarks UI

// Returns: 0 back, 1 go tools, 2 go home. Sets *open_tool when a
// registered tool should be opened (index or -1).
static int bookmarks_screen(int* open_tool) {
    *open_tool = -1;
    ListView view;
    list_view_init(&view);
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    for (;;) {
        if (!appletMainLoop())
            return 0;
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_L)
            return 2;
        if (in.down & HidNpadButton_R)
            return 1;
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus))
            return 0;
        if (in.down & HidNpadButton_X) {
            if (add_by_url_flow())
                return 1;
            continue;
        }
        if (g_bookmark_count > 0) {
            list_view_clamp(&view, g_bookmark_count, 5);
            if (in.nav_dir)
                list_view_move(&view, g_bookmark_count, 5,
                               in.nav_dir);
            const int list_y = 430, row_h = 104;
            if (in.tapped) {
                int row = (in.tap_y - list_y) / row_h;
                int idx = view.top + row;
                if (in.tap_y >= list_y && row >= 0 && row < 5 &&
                    idx >= 0 && idx < g_bookmark_count) {
                    if (idx == view.sel)
                        in.down |= HidNpadButton_A;
                    else
                        view.sel = idx;
                }
            }
            list_view_clamp(&view, g_bookmark_count, 5);
            Bookmark* sel = &g_bookmarks[view.sel];
            if (in.down & HidNpadButton_Y) {
                char body[512];
                snprintf(body, sizeof(body),
                         T(STR_065),
                         sel->name, sel->repo);
                if (gui_confirm(T(STR_066), body, T(STR_067))) {
                    bookmark_remove(view.sel);
                    list_view_clamp(&view, g_bookmark_count, 5);
                }
                continue;
            }
            if (in.down & HidNpadButton_A) {
                int existing = find_tool_by_repo(sel->repo);
                if (existing >= 0) {
                    *open_tool = existing;
                    return 1;
                }
                char owner[128], repo_name[128], tag[96];
                if (parse_github_ref(sel->repo, owner,
                                     sizeof(owner), repo_name,
                                     sizeof(repo_name), tag,
                                     sizeof(tag)) &&
                    add_flow(owner, repo_name, ""))
                    return 1;
                continue;
            }
        }
        if (!gui_begin())
            continue;
        gui_topbar(2);
        gui_text(72, 272, 42, COL_TEXT, T(STR_003));
        char sub[128];
        snprintf(sub, sizeof(sub), T(STR_068), g_bookmark_count);
        gui_text(72, 340, 28, COL_SUB, sub);
        const int list_y = 430, row_h = 104;
        list_view_clamp(&view, g_bookmark_count, 5);
        long long elapsed = g_bookmark_count > 0
            ? marquee_clock_ms(&clock, view.sel,
                               g_bookmarks[view.sel].repo)
            : 0;
        gui_list_position(GUI_W - 72, 340, g_bookmark_count,
                          view.sel);
        for (int i = view.top;
             i < g_bookmark_count && i < view.top + 5; i++) {
            Bookmark* bm = &g_bookmarks[i];
            int y = list_y + (i - view.top) * row_h;
            bool focus = i == view.sel;
            gui_round_rect(72, y, GUI_W - 144, row_h - 14, 20,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144, row_h - 14,
                                  20, COL_ACCENT2);
            gui_text(116, y + 14, 32, COL_AMBER, "★");
            gui_text_marquee(176, y + 14, 32, COL_TEXT, bm->name,
                             1000, focus, elapsed);
            gui_text_marquee(176, y + 58, 24, COL_SUB, bm->repo,
                             1000, focus, elapsed);
            if (find_tool_by_repo(bm->repo) >= 0)
                gui_badge(GUI_W - 72 - 300, y + 26, T(STR_061),
                          COL_GREEN, COL_BLACK);
            else
                gui_badge(GUI_W - 72 - 340, y + 26, T(STR_069),
                          COL_LINE, COL_SUB);
        }
        gui_list_scrollbar(list_y, 5 * row_h - 14,
                           g_bookmark_count, 5, view.top);
        if (g_bookmark_count == 0) {
            gui_text(72, list_y + 20, 32, COL_SUB,
                     T(STR_070));
        }
        const char* hints[][2] = {
            { "A", T(STR_071) },
            { "Y", T(STR_067) },
            { "X", T(STR_072) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 4);
        gui_end();
    }
}


// ------------------------------------------------------------ font picker
//
// Bundled Noto Sans CJK JP plus an optional user-supplied custom font
// (font.ttf/.otf/.ttc next to tools.txt, rendered at runtime with
// stb_truetype; proprietary fonts are never bundled).  Moving the
// selection applies the font immediately as a live preview; A
// confirms and persists "# gh-updater: font=<id>" in tools.txt,
// B reverts to the font in use when the picker opened.
static void font_picker_screen(void) {
    const char* names[FONT_ID_COUNT] = {
        "Noto Sans CJK JP", T(STR_073),
    };
    const char* subs[FONT_ID_COUNT] = {
        T(STR_074), T(STR_078),
    };
    int original = g_font_index;
    int selected = original;
    bool custom_present = gui_custom_font_present();
    for (;;) {
        if (!appletMainLoop())
            return;
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_B) {
            if (g_font_index != original)
                gui_font_select(original);
            return;
        }
        if (in.down & HidNpadButton_Plus) {
            if (g_font_index != original)
                gui_font_select(original);
            return;
        }
        int move = in.nav_dir;
        const int list_y = 340, row_h = 104;
        if (in.tapped) {
            int idx = (in.tap_y - list_y) / row_h;
            if (idx >= 0 && idx < FONT_ID_COUNT) {
                if (idx == selected)
                    in.down |= HidNpadButton_A;
                else
                    move = idx - selected;
            }
        }
        if (move) {
            selected = (selected + move + FONT_ID_COUNT) %
                       FONT_ID_COUNT;
            // Live preview: apply immediately (custom only when the
            // file is actually there).
            if (selected != GUI_FONT_CUSTOM || custom_present)
                gui_font_select(selected);
        }
        if (in.down & HidNpadButton_A) {
            if (selected == GUI_FONT_CUSTOM && !custom_present) {
                gui_message(
                    T(STR_079),
                    T(STR_080));
                continue;
            }
            if (g_font_index != selected)
                gui_font_select(selected);
            FILE* f = fopen(CONFIG_PATH, "a");
            if (f) {
                fprintf(f, "# gh-updater: font=%s\n",
                        FONT_IDS[g_font_index]);
                fclose(f);
            }
            log_line("font set to %s", FONT_IDS[g_font_index]);
            snprintf(g_notice, sizeof(g_notice),
                     T(STR_081),
                     names[g_font_index]);
            return;
        }
        if (!gui_begin())
            continue;
        gui_topbar(0);
        gui_text(72, 228, 42, COL_TEXT, T(STR_082));
        gui_text(72, 292, 28, COL_SUB,
                 T(STR_083));
        for (int i = 0; i < FONT_ID_COUNT; i++) {
            int y = list_y + i * row_h;
            bool focus = i == selected;
            bool unavailable =
                i == GUI_FONT_CUSTOM && !custom_present;
            gui_round_rect(72, y, GUI_W - 144, row_h - 14, 20,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144, row_h - 14,
                                  20, COL_ACCENT2);
            gui_text(116, y + 12, 32,
                     unavailable ? COL_FAINT : COL_TEXT, names[i]);
            gui_text(116, y + 54, 24, COL_SUB,
                     unavailable
                         ? T(STR_084)
                         : subs[i]);
            gui_text(GUI_W - 72 - 720, y + 26, 32,
                     unavailable ? COL_FAINT : COL_SUB,
                     T(STR_085));
            if (i == original)
                gui_badge(GUI_W - 72 - 220, y + 24, T(STR_086),
                          COL_GREEN, COL_BLACK);
        }
        const char* hints[][2] = {
            { "A", T(STR_008) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 2);
        gui_end();
    }
}


// ------------------------------------------------------- language picker
//
// Japanese / English UI toggle. Moving the selection applies the
// language immediately as a live preview; A confirms and persists
// "# gh-updater: lang=<ja|en>" in tools.txt, B reverts.
static void language_picker_screen(void) {
    static const char* ids[2] = { "ja", "en" };
    int original = g_lang;
    int selected = original;
    for (;;) {
        if (!appletMainLoop())
            return;
        GuiInput in = gui_poll();
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus)) {
            g_lang = original;
            return;
        }
        int move = in.nav_dir;
        const int list_y = 340, row_h = 104;
        if (in.tapped) {
            int idx = (in.tap_y - list_y) / row_h;
            if (idx >= 0 && idx < 2) {
                if (idx == selected)
                    in.down |= HidNpadButton_A;
                else
                    move = idx - selected;
            }
        }
        if (move) {
            selected = (selected + move + 2) % 2;
            g_lang = selected;  // live preview
        }
        if (in.down & HidNpadButton_A) {
            g_lang = selected;
            FILE* f = fopen(CONFIG_PATH, "a");
            if (f) {
                fprintf(f, "# gh-updater: lang=%s\n", ids[g_lang]);
                fclose(f);
            }
            log_line("language set to %s", ids[g_lang]);
            snprintf(g_notice, sizeof(g_notice), T(STR_160),
                     g_lang ? "English" : T(STR_158));
            return;
        }
        if (!gui_begin())
            continue;
        gui_topbar(0);
        gui_text(72, 228, 42, COL_TEXT, T(STR_155));
        gui_text(72, 292, 28, COL_SUB, T(STR_157));
        const char* names[2] = { T(STR_158), T(STR_159) };
        for (int i = 0; i < 2; i++) {
            int y = list_y + i * row_h;
            bool focus = i == selected;
            gui_round_rect(72, y, GUI_W - 144, row_h - 14, 20,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144, row_h - 14,
                                  20, COL_ACCENT2);
            gui_text(116, y + 12, 32, COL_TEXT, names[i]);
            gui_text(116, y + 54, 24, COL_SUB,
                     i == 0 ? T(STR_090) : "Search GitHub");
            if (i == original)
                gui_badge(GUI_W - 72 - 220, y + 24, T(STR_086),
                          COL_GREEN, COL_BLACK);
        }
        const char* hints[][2] = {
            { "A", T(STR_008) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 2);
        gui_end();
    }
}

// ------------------------------------------------------------ home

// GitHub browser home: the startup screen. Returns next screen:
// 0 exit, 1 tools, 2 bookmarks, 3 tool detail (*open_tool set).
static int home_screen(int* open_tool) {
    *open_tool = -1;
    // Focus rows: 0 search, 1 URL, 2 tools, 3 bookmarks,
    // 4 backup manager, 5 file manager, 6 font picker,
    // 7 language picker, then bookmark shortcuts. All eight
    // actions fit on screen (compact rows), so no scrolling is
    // needed here; the full bookmark list scrolls in its tab.
    int selected = 0;
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    for (;;) {
        int rows = 8 + (g_bookmark_count < 4 ? g_bookmark_count : 4);
        if (selected >= rows)
            selected = rows - 1;
        if (!appletMainLoop())
            return 0;
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_R)
            return 1;
        if (in.down & (HidNpadButton_Plus))
            return 0;
        if (in.down & HidNpadButton_Minus) {
            g_start_on_tools = !g_start_on_tools;
            FILE* f = fopen(CONFIG_PATH, "a");
            if (f) {
                fprintf(f, "# gh-updater: start=%s\n",
                        g_start_on_tools ? "tools" : "github");
                fclose(f);
            }
            log_line("start screen set to %s",
                     g_start_on_tools ? "tools" : "github");
            gui_message(T(STR_087),
                        g_start_on_tools
                            ? T(STR_088)
                            : T(STR_089));
            continue;
        }
        if (in.nav_dir)
            selected = (selected + in.nav_dir + rows) % rows;
        if (in.down & HidNpadButton_X) {
            // Check all from home too.
            check_all_gui();
            continue;
        }
        const int list_y = 252, row_h = 78;
        if (in.tapped) {
            if (in.tap_x < 1180) {
                int idx = (in.tap_y - list_y) / row_h;
                if (in.tap_y >= list_y && idx >= 0 && idx < 8) {
                    if (idx == selected)
                        in.down |= HidNpadButton_A;
                    else
                        selected = idx;
                }
            } else {
                // Bookmark shortcuts (right column).
                int shown = g_bookmark_count < 4
                                ? g_bookmark_count : 4;
                int idx = (in.tap_y - (list_y + 48)) / row_h;
                if (in.tap_y >= list_y + 48 && idx >= 0 &&
                    idx < shown) {
                    if (8 + idx == selected)
                        in.down |= HidNpadButton_A;
                    else
                        selected = 8 + idx;
                }
            }
        }
        if (in.down & HidNpadButton_A) {
            if (selected == 0) {
                if (search_flow())
                    return 1;
            } else if (selected == 1) {
                if (add_by_url_flow())
                    return 1;
            } else if (selected == 2) {
                return 1;
            } else if (selected == 3) {
                return 2;
            } else if (selected == 4) {
                backups_screen();
            } else if (selected == 5) {
                filer_screen();
            } else if (selected == 6) {
                font_picker_screen();
            } else if (selected == 7) {
                language_picker_screen();
            } else {
                Bookmark* bm = &g_bookmarks[selected - 8];
                int existing = find_tool_by_repo(bm->repo);
                if (existing >= 0) {
                    *open_tool = existing;
                    return 3;
                }
                char owner[128], repo_name[128], tag[96];
                if (parse_github_ref(bm->repo, owner, sizeof(owner),
                                     repo_name, sizeof(repo_name),
                                     tag, sizeof(tag)) &&
                    add_flow(owner, repo_name, ""))
                    return 1;
            }
            continue;
        }
        if (!gui_begin())
            continue;
        gui_topbar(0);
        // Left column: actions.
        struct { const char* title; const char* sub; } actions[8] = {
            { T(STR_090), T(STR_091) },
            { T(STR_092), T(STR_093) },
            { T(STR_002), T(STR_094) },
            { T(STR_003), T(STR_095) },
            { T(STR_161), T(STR_163) },
            { T(STR_162), T(STR_164) },
            { T(STR_082), T(STR_096) },
            { T(STR_155), T(STR_156) },
        };
        for (int i = 0; i < 8; i++) {
            int y = list_y + i * row_h;
            bool focus = selected == i;
            gui_round_rect(72, y, 1080, row_h - 14, 24,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, 1080, row_h - 14, 24,
                                  COL_ACCENT2);
            gui_text(124, y + 5, 32, COL_TEXT, actions[i].title);
            gui_text_clip(124, y + 40, 24, COL_SUB, actions[i].sub,
                          900);
            if (i == 2) {
                int updates = gui_updates_known();
                char badge[96];
                if (updates > 0)
                    snprintf(badge, sizeof(badge), T(STR_097),
                             updates);
                else if (gui_any_checked())
                    snprintf(badge, sizeof(badge), T(STR_098));
                else
                    snprintf(badge, sizeof(badge), T(STR_099),
                             g_tool_count);
                int bw = gui_text_width(badge, 24) + 36;
                gui_badge(72 + 1080 - bw - 28, y + 12, badge,
                          updates > 0 ? COL_GREEN : COL_LINE,
                          updates > 0 ? COL_BLACK : COL_SUB);
            }
            if (i == 3) {
                char badge[64];
                snprintf(badge, sizeof(badge), T(STR_068),
                         g_bookmark_count);
                int bw = gui_text_width(badge, 24) + 36;
                gui_badge(72 + 1080 - bw - 28, y + 12, badge,
                          COL_LINE, COL_SUB);
            }
        }
        // Right column: bookmark shortcuts / guide.
        int rx = 1212, rw = GUI_W - 72 - rx;
        gui_text(rx, list_y - 6, 28, COL_SUB, T(STR_003));
        if (g_bookmark_count == 0) {
            gui_round_rect(rx, list_y + 48, rw, 300, 26, COL_CARD);
            gui_text_wrap(rx + 36, list_y + 84, 28, COL_SUB,
                          T(STR_100),
                          rw - 72, 46, 6);
        } else {
            int shown = g_bookmark_count < 4 ? g_bookmark_count : 4;
            for (int i = 0; i < shown; i++) {
                Bookmark* bm = &g_bookmarks[i];
                int y = list_y + 48 + i * row_h;
                bool focus = selected == 8 + i;
                gui_round_rect(rx, y, rw, row_h - 14, 24,
                               focus ? COL_CARD_HI : COL_CARD);
                if (focus)
                    gui_round_outline(rx, y, rw, row_h - 14, 24,
                                      COL_ACCENT2);
                long long elapsed = marquee_clock_ms(
                    &clock, selected,
                    selected >= 8
                        ? g_bookmarks[selected - 8].repo : "");
                gui_text(rx + 36, y + 5, 32, COL_AMBER, "★");
                gui_text_marquee(rx + 92, y + 5, 32, COL_TEXT,
                                 bm->name, rw - 130, focus,
                                 elapsed);
                gui_text_marquee(rx + 92, y + 40, 24, COL_SUB,
                                 bm->repo, rw - 130, focus,
                                 elapsed);
            }
        }
        if (g_notice[0])
            gui_text_clip(72, GUI_H - 176, 28, COL_AMBER, g_notice,
                          GUI_W - 144);
        const char* hints[][2] = {
            { "A", T(STR_101) },
            { "X", T(STR_102) },
            { "−", T(STR_103) },
            { "+", T(STR_104) },
        };
        gui_footer(hints, 4);
        gui_end();
    }
}

// ------------------------------------------------------------ tools

static void check_all_gui(void) {
    int failures = 0;
    for (int i = 0; i < g_tool_count; i++) {
        Tool* tool = &g_tools[i];
        if (current_target(tool)->known)
            continue;
        if (tool->is_self && !tool->self_configured)
            continue; // not set up yet; not a failure
        char busy[512];
        snprintf(busy, sizeof(busy), T(STR_105),
                 tool->name, i + 1, g_tool_count);
        gui_busy(T(STR_106), busy);
        char err[1024] = {0};
        if (!ensure_target(tool, err, sizeof(err))) {
            failures++;
            log_line("check-all: %s failed: %s", tool->name, err);
        }
    }
    int updates = gui_updates_known();
    snprintf(g_notice, sizeof(g_notice),
             T(STR_107), updates,
             failures ? T(STR_108) : "");
    log_line("check-all done: %d update(s), %d failure(s)",
             updates, failures);
}

static void tool_badges(const Tool* tool, int x, int y) {
    const Target* target = current_target(tool);
    if (tool->channel_pre)
        x += gui_badge(x, y, T(STR_025), COL_AMBER, COL_BLACK) + 14;
    if (tool->is_self && !tool->self_configured)
        gui_badge(x, y, T(STR_109), COL_AMBER, COL_BLACK);
    else if (!target->known)
        gui_badge(x, y, T(STR_110), COL_LINE, COL_SUB);
    else if (!target->found)
        gui_badge(x, y, T(STR_111), COL_LINE, COL_SUB);
    else if (!tool->installed[0])
        gui_badge(x, y, T(STR_112), COL_BLUE, COL_BLACK);
    else if (version_cmp(target->ver, tool->installed) > 0)
        gui_badge(x, y, T(STR_113), COL_GREEN, COL_BLACK);
    else if (version_cmp(target->ver, tool->installed) < 0)
        gui_badge(x, y, T(STR_114), COL_AMBER, COL_BLACK);
    else
        gui_badge(x, y, T(STR_098), COL_LINE, COL_SUB);
}

// Tool list. Returns 0 exit, 1 home, 2 bookmarks, 3 detail.
static int tools_screen(int* selected_io, int* open_tool) {
    ListView view;
    list_view_init(&view);
    view.sel = *selected_io;
    list_view_clamp(&view, g_tool_count, 5);
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    *open_tool = -1;
    for (;;) {
        list_view_clamp(&view, g_tool_count, 5);
        if (!appletMainLoop())
            return 0;
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_L)
            return 1;
        if (in.down & HidNpadButton_R)
            return 2;
        if (in.down & HidNpadButton_Plus)
            return 0;
        if (in.down & HidNpadButton_B) {
            *selected_io = view.sel;
            return 1;
        }
        if (g_tool_count > 0) {
            if (in.nav_dir)
                list_view_move(&view, g_tool_count, 5, in.nav_dir);
            const int list_y = 300, row_h = 118;
            if (in.tapped) {
                int row = (in.tap_y - list_y) / row_h;
                int idx = view.top + row;
                if (in.tap_y >= list_y && row >= 0 && row < 5 &&
                    idx >= 0 && idx < g_tool_count) {
                    if (idx == view.sel)
                        in.down |= HidNpadButton_A;
                    else
                        view.sel = idx;
                }
            }
            list_view_clamp(&view, g_tool_count, 5);
            if (in.down & HidNpadButton_A) {
                *selected_io = view.sel;
                *open_tool = view.sel;
                return 3;
            }
        }
        if (in.down & HidNpadButton_X) {
            check_all_gui();
            continue;
        }
        if (in.down & HidNpadButton_Y) {
            if (add_by_url_flow()) {
                view.sel = g_tool_count - 1;
                *selected_io = view.sel;
                list_view_clamp(&view, g_tool_count, 5);
            }
            continue;
        }
        if (!gui_begin())
            continue;
        gui_topbar(1);
        gui_text(72, 272 - 44, 28, COL_FAINT, ""); // spacing anchor
        const int list_y = 300, row_h = 118;
        list_view_clamp(&view, g_tool_count, 5);
        long long elapsed = g_tool_count > 0
            ? marquee_clock_ms(&clock, view.sel,
                               g_tools[view.sel].repo)
            : 0;
        gui_list_position(GUI_W - 72, 256, g_tool_count, view.sel);
        for (int i = view.top;
             i < g_tool_count && i < view.top + 5; i++) {
            Tool* tool = &g_tools[i];
            const Target* target = current_target(tool);
            int y = list_y + (i - view.top) * row_h;
            bool focus = i == view.sel;
            gui_round_rect(72, y, GUI_W - 144, row_h - 16, 24,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144, row_h - 16,
                                  24, COL_ACCENT2);
            // Initial-letter avatar.
            gui_round_rect(104, y + 18, 66, 66, 18,
                           focus ? COL_ACCENT : COL_LINE);
            char initial[8] = {0};
            const char* p = tool->name;
            uint32_t cp = utf8_next(&p);
            (void)cp;
            snprintf(initial, sizeof(initial), "%.*s",
                     (int)(p - tool->name), tool->name);
            int iw = gui_text_width(initial, 32);
            gui_text(104 + (66 - iw) / 2, y + 30, 32, COL_WHITE,
                     initial);
            gui_text_marquee(204, y + 14, 36, COL_TEXT, tool->name,
                             620, focus, elapsed);
            gui_text_marquee(204, y + 60, 24, COL_FAINT, tool->repo,
                             620, focus, elapsed);
            char vers[256];
            snprintf(vers, sizeof(vers), "%s  →  %s",
                     tool->installed[0] ? tool->installed : "?",
                     target->found ? target->ver
                                   : target->known ? T(STR_115) : "?");
            gui_text(880, y + 30, 32, COL_TEXT, vers);
            tool_badges(tool, 1330, y + 30);
        }
        gui_list_scrollbar(list_y, 5 * row_h - 16, g_tool_count, 5,
                           view.top);
        if (g_notice[0])
            gui_text_clip(72, GUI_H - 176, 28, COL_AMBER, g_notice,
                          GUI_W - 144);
        const char* hints[][2] = {
            { "A", T(STR_101) },
            { "X", T(STR_102) },
            { "Y", T(STR_072) },
            { "B", T(STR_116) },
            { "+", T(STR_104) },
        };
        gui_footer(hints, 5);
        gui_end();
    }
}

// ------------------------------------------------------- tool detail

// Returns false when the applet is closing.
static bool tool_detail_gui(Tool* tool) {
    char err[1024] = {0};
    refresh_installed(tool);
    refresh_backup(tool);
    if (!current_target(tool)->known &&
        !(tool->is_self && !tool->self_configured)) {
        char busy[512];
        snprintf(busy, sizeof(busy),
                 T(STR_117),
                 tool->name);
        gui_busy(T(STR_046), busy);
        if (!ensure_target(tool, err, sizeof(err)))
            snprintf(g_notice, sizeof(g_notice),
                     T(STR_118), err);
    }
    for (;;) {
        if (!appletMainLoop())
            return false;
        GuiInput in = gui_poll();
        const Target* target = current_target(tool);
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus))
            return true;
        if (in.down & HidNpadButton_Minus) {
            if (bookmark_exists(g_bookmarks, g_bookmark_count,
                                tool->repo)) {
                gui_message(T(STR_057), tool->repo);
            } else {
                bookmark_add(tool->name, tool->repo);
                snprintf(g_notice, sizeof(g_notice),
                         T(STR_119), tool->repo);
            }
            continue;
        }
        if (in.down & HidNpadButton_X) {
            if (tool->is_self && !tool->self_configured) {
                gui_message(T(STR_120),
                            T(STR_121));
                continue;
            }
            tool->channel_pre = !tool->channel_pre;
            log_line("%s channel switched to %s", tool->name,
                     tool->channel_pre ? "prerelease" : "stable");
            g_notice[0] = '\0';
            if (!current_target(tool)->known) {
                gui_busy(T(STR_046),
                         T(STR_122));
                if (!ensure_target(tool, err, sizeof(err))) {
                    tool->channel_pre = !tool->channel_pre;
                    snprintf(g_notice, sizeof(g_notice),
                             T(STR_123), err);
                }
            }
            continue;
        }
        if (in.down & HidNpadButton_Y) {
            if (!tool->backup_ver[0]) {
                gui_message(T(STR_124),
                            T(STR_125));
                continue;
            }
            char body[640];
            snprintf(body, sizeof(body),
                     T(STR_126),
                     tool->backup_ver);
            if (!gui_confirm(T(STR_127), body, T(STR_128))) {
                log_line("restore cancelled by user");
                continue;
            }
            g_progress_done = -1;
            g_progress_total = -1;
            snprintf(g_status_text, sizeof(g_status_text),
                     T(STR_129),
                     tool->backup_ver);
            gui_render_status();
            char restore_ver[128];
            snprintf(restore_ver, sizeof(restore_ver), "%s",
                     tool->backup_ver);
            if (restore_backup(tool, err, sizeof(err)) < 0) {
                log_line("ERROR: %s", err);
                char msg[1200];
                snprintf(msg, sizeof(msg), T(STR_130),
                         err);
                gui_message(T(STR_131), msg);
            } else {
                snprintf(tool->state_tag, sizeof(tool->state_tag),
                         "%s", restore_ver);
                save_state();
                snprintf(g_notice, sizeof(g_notice),
                         T(STR_132),
                         restore_ver,
                         tool->is_self
                             ? T(STR_133)
                             : "");
            }
            refresh_installed(tool);
            refresh_backup(tool);
            continue;
        }
        if (in.down & HidNpadButton_A) {
            if (tool->is_self && !tool->self_configured) {
                gui_message(T(STR_120),
                            T(STR_134));
                continue;
            }
            if (!target->found) {
                gui_message(T(STR_135),
                            T(STR_136));
                continue;
            }
            bool downgrade = tool->installed[0] &&
                version_cmp(target->ver, tool->installed) < 0;
            if (tool->channel_pre || downgrade) {
                char body[1024];
                snprintf(body, sizeof(body),
                         T(STR_137),
                         tool->channel_pre
                             ? T(STR_138)
                             : "",
                         downgrade
                             ? T(STR_139)
                             : "",
                         target->ver);
                if (!gui_confirm(T(STR_140), body, T(STR_141))) {
                    log_line("install of %s %s cancelled at "
                             "confirm screen",
                             tool->name, target->ver);
                    continue;
                }
            }
            g_notice[0] = '\0';
            if (!install_target(tool, err, sizeof(err))) {
                log_line("ERROR: %s", err);
                char msg[1400];
                snprintf(msg, sizeof(msg), T(STR_142),
                         err, LOG_PATH);
                gui_message(T(STR_131), msg);
            }
            continue;
        }
        if (!gui_begin())
            continue;
        gui_topbar(1);
        // Header card.
        int px = 72, py = 300, pw = GUI_W - 144;
        gui_round_rect(px, py, pw, 300, 26, COL_CARD);
        gui_round_outline(px, py, pw, 300, 26, COL_LINE);
        gui_text(px + 52, py + 36, 46, COL_TEXT, tool->name);
        tool_badges(tool, px + 52 +
                    gui_text_width(tool->name, 46) + 36, py + 48);
        gui_text(px + 52, py + 116, 28, COL_SUB, tool->repo);
        // Version columns.
        struct { const char* label; const char* value; } cols[3];
        char installed_buf[128], target_buf[128];
        snprintf(installed_buf, sizeof(installed_buf), "%s",
                 tool->installed[0] ? tool->installed : T(STR_143));
        snprintf(target_buf, sizeof(target_buf), "%s",
                 target->found ? target->ver
                               : target->known ? T(STR_115) : T(STR_110));
        cols[0].label = T(STR_144);
        cols[0].value = installed_buf;
        cols[1].label = tool->channel_pre ? T(STR_145)
                                          : T(STR_146);
        cols[1].value = target_buf;
        cols[2].label = T(STR_147);
        cols[2].value = tool->backup_ver[0] ? tool->backup_ver
                                            : T(STR_115);
        for (int i = 0; i < 3; i++) {
            int cx = px + 52 + i * 560;
            gui_text(cx, py + 180, 24, COL_FAINT, cols[i].label);
            gui_text_clip(cx, py + 220, 42, COL_TEXT, cols[i].value,
                          520);
        }
        int ty = py + 340;
        if (tool->is_self && !tool->self_configured) {
            gui_text_wrap(px + 8, ty, 28, COL_AMBER,
                          T(STR_148),
                          pw - 16, 46, 4);
            ty += 200;
        } else if (target->found) {
            char line[640];
            snprintf(line, sizeof(line), T(STR_027),
                     target->asset_name);
            gui_text_clip(px + 8, ty, 28, COL_SUB, line, pw - 16);
            ty += 56;
            if (tool->channel_pre)
                gui_text(px + 8, ty, 28, COL_AMBER,
                         T(STR_149));
            else if (tool->installed[0] &&
                     version_cmp(target->ver, tool->installed) < 0)
                gui_text(px + 8, ty, 28, COL_AMBER,
                         T(STR_150));
            else if (tool->installed[0] &&
                     strcmp(tool->installed, target->ver) == 0)
                gui_text(px + 8, ty, 28, COL_SUB,
                         T(STR_151));
            ty += 56;
        } else if (target->known) {
            gui_text(px + 8, ty, 28, COL_SUB,
                     tool->channel_pre
                         ? T(STR_152)
                         : T(STR_153));
            ty += 56;
        }
        if (g_notice[0])
            gui_text_wrap(px + 8, ty + 8, 28, COL_AMBER, g_notice,
                          pw - 16, 42, 3);
        const char* hints[][2] = {
            { "A", T(STR_141) },
            { "X", T(STR_154) },
            { "Y", T(STR_127) },
            { "−", T(STR_003) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 5);
        gui_end();
    }
}

// ------------------------------------------------------------ GUI main

static void gui_main_loop(void) {
    bookmarks_load();
    int screen = g_start_on_tools ? 1 : 0; // 0 home 1 tools 2 bookmarks
    int tools_selected = 0;
    log_line("gui: starting on %s screen",
             screen == 0 ? "github home" : "tool list");
    while (appletMainLoop()) {
        int open_tool = -1;
        int next;
        if (screen == 0) {
            next = home_screen(&open_tool);
            if (next == 0)
                break;
            if (next == 3 && open_tool >= 0) {
                if (!tool_detail_gui(&g_tools[open_tool]))
                    break;
                screen = 0;
            } else {
                screen = next == 2 ? 2 : 1;
            }
        } else if (screen == 1) {
            next = tools_screen(&tools_selected, &open_tool);
            if (next == 0)
                break;
            if (next == 3 && open_tool >= 0) {
                if (!tool_detail_gui(&g_tools[open_tool]))
                    break;
                screen = 1;
            } else {
                screen = next == 2 ? 2 : 0;
            }
        } else {
            next = bookmarks_screen(&open_tool);
            if (next == 0) {
                screen = 0;
            } else if (next == 1) {
                if (open_tool >= 0) {
                    if (!tool_detail_gui(&g_tools[open_tool]))
                        break;
                    screen = 2;
                } else {
                    screen = 1;
                }
            } else {
                screen = 0;
            }
        }
    }
}

int main(void) {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);

    mkdir("sdmc:/switch", 0777);
    mkdir(CONFIG_DIR, 0777);
    g_log = fopen(LOG_PATH, "a");
    log_line("==== gh-updater %s started ====", UPDATER_VERSION);

    // Load or create the tool registry.
    size_t config_len = 0;
    char* config = read_whole_file(CONFIG_PATH, MAX_CONFIG_SIZE, &config_len);
    bool config_existed = config != NULL;
    if (!config) {
        FILE* f = fopen(CONFIG_PATH, "w");
        if (f) {
            fputs(DEFAULT_CONFIG, f);
            fclose(f);
            log_line("wrote default config to %s", CONFIG_PATH);
            snprintf(g_notice, sizeof(g_notice),
                     "First run: wrote the default tool list to\n%s\n"
                     "(nx2-flow, S2-Loader, SeedSwap, HEN Switcher).",
                     CONFIG_PATH);
        }
        config = strdup(DEFAULT_CONFIG);
        config_len = strlen(config);
    }
    int config_errors = 0;
    g_tool_count = parse_config(config, g_tools, MAX_TOOLS, &config_errors);
    if (config_existed && g_tool_count > 0) {
        // Merge built-in presets this config predates (append-only;
        // see plan_preset_merge). Skipped when nothing parsed, so a
        // broken file is left exactly as the user wrote it.
        static Tool presets[MAX_TOOLS];
        int preset_count = parse_config(DEFAULT_CONFIG, presets,
                                        MAX_TOOLS, NULL);
        int add_idx[MAX_TOOLS];
        char record_ids[MAX_TOOLS][64];
        int record_count = 0;
        int adds = plan_preset_merge(config, presets, preset_count,
                                     g_tools, g_tool_count,
                                     add_idx, MAX_TOOLS,
                                     record_ids, &record_count,
                                     MAX_TOOLS);
        if (record_count > 0) {
            char append[8192];
            size_t used = 0;
            append[0] = '\0';
            if (adds > 0)
                used += (size_t)snprintf(
                    append + used, sizeof(append) - used,
                    "\n# Added by gh-updater %s: new built-in "
                    "preset(s).\n", UPDATER_VERSION);
            bool build_ok = true;
            for (int i = 0; i < adds && build_ok; i++) {
                char block[2048];
                build_ok = extract_tool_block(DEFAULT_CONFIG,
                                              presets[add_idx[i]].name,
                                              block, sizeof(block));
                if (build_ok)
                    used += (size_t)snprintf(append + used,
                                             sizeof(append) - used,
                                             "\n%s", block);
                build_ok = build_ok && used < sizeof(append);
            }
            if (build_ok) {
                used += (size_t)snprintf(append + used,
                                         sizeof(append) - used,
                                         "\n%s", OFFERED_MARKER);
                for (int i = 0; i < record_count; i++)
                    used += (size_t)snprintf(append + used,
                                             sizeof(append) - used,
                                             "%s%s", i ? "," : "",
                                             record_ids[i]);
                used += (size_t)snprintf(append + used,
                                         sizeof(append) - used, "\n");
                build_ok = used < sizeof(append);
            }
            FILE* f = build_ok ? fopen(CONFIG_PATH, "a") : NULL;
            if (f && fputs(append, f) >= 0 && fclose(f) == 0) {
                for (int i = 0; i < adds; i++)
                    log_line("config: merged new preset %s (%s)",
                             presets[add_idx[i]].name,
                             presets[add_idx[i]].repo);
                if (adds > 0) {
                    char names[512] = "";
                    for (int i = 0; i < adds; i++) {
                        strncat(names, i ? ", " : "",
                                sizeof(names) - strlen(names) - 1);
                        strncat(names, presets[add_idx[i]].name,
                                sizeof(names) - strlen(names) - 1);
                    }
                    snprintf(g_notice, sizeof(g_notice),
                             "Added new preset(s) to the tool list:\n%s",
                             names);
                    // Re-parse with the appended text included.
                    char* merged = malloc(config_len + used + 1);
                    if (merged) {
                        memcpy(merged, config, config_len);
                        memcpy(merged + config_len, append, used + 1);
                        free(config);
                        config = merged;
                        config_len += used;
                        g_tool_count = parse_config(config, g_tools,
                                                    MAX_TOOLS, NULL);
                    }
                }
            } else {
                if (f)
                    fclose(f);
                log_line("config: could not append new presets to %s",
                         CONFIG_PATH);
            }
        }
    }
    // Start-screen setting: last "# gh-updater: start=" line wins.
    {
        const char* scan = config;
        const char* hit;
        while ((hit = strstr(scan, "# gh-updater: start=")) != NULL) {
            const char* value = hit + strlen("# gh-updater: start=");
            if (strncmp(value, "tools", 5) == 0)
                g_start_on_tools = true;
            else if (strncmp(value, "github", 6) == 0)
                g_start_on_tools = false;
            scan = value;
        }
    }
    // Font setting: "# gh-updater: font=<id>" (last line wins).
    int font_index = parse_font_setting(config);
    // Language: explicit lang line wins; otherwise auto-detect
    // from the console language (Japanese -> ja, else en).
    {
        int lang = parse_lang_setting(config);
        if (lang >= 0) {
            g_lang = lang;
        } else if (R_SUCCEEDED(setInitialize())) {
            u64 code = 0;
            SetLanguage sys_lang = SetLanguage_JA;
            if (R_SUCCEEDED(setGetSystemLanguage(&code)) &&
                R_SUCCEEDED(setMakeLanguage(code, &sys_lang)))
                g_lang = sys_lang == SetLanguage_JA ? 0 : 1;
            setExit();
        }
        log_line("language: %s", g_lang ? "en" : "ja");
    }
    // Backup cap + file-manager protection settings (last valid
    // line wins; defaults unlimited / protection ON).
    g_backup_cap = parse_backup_cap_setting(config);
    g_filer_protect = parse_filer_protect_setting(config);
    log_line("backup cap: %d (0 = unlimited), filer protection: %s",
             g_backup_cap, g_filer_protect ? "on" : "off");
    // Self-update setting: "# gh-updater: self_repo=owner/repo".
    char self_repo[160] = {0};
    int self_state = parse_self_repo(config, self_repo,
                                     sizeof(self_repo));
    if (self_state < 0 && config_existed && g_tool_count > 0) {
        // Older config: append the template (append-only, like the
        // preset merge; a config that parsed to nothing is untouched).
        FILE* f = fopen(CONFIG_PATH, "a");
        if (f) {
            fprintf(f,
                    "\n# Self-update: gh-updater updates itself from "
                    "its official\n"
                    "# GitHub releases (asset: gh-updater.nro). Forks: "
                    "point\n"
                    "# self_repo at your own owner/repo.\n"
                    "# gh-updater: self_repo=%s\n",
                    SELF_REPO_DEFAULT);
            fclose(f);
            log_line("config: appended self_repo line (%s)",
                     SELF_REPO_DEFAULT);
            self_state = 1;
            snprintf(self_repo, sizeof(self_repo), "%s",
                     SELF_REPO_DEFAULT);
        }
    }
    free(config);
    if (config_errors)
        log_line("config: %d invalid tool entr%s skipped",
                 config_errors, config_errors == 1 ? "y" : "ies");
    if (g_tool_count == 0) {
        log_line("config had no valid tools; using built-in defaults");
        g_tool_count = parse_config(DEFAULT_CONFIG, g_tools, MAX_TOOLS, NULL);
        snprintf(g_notice, sizeof(g_notice),
                 "No valid tools in %s;\nusing the built-in defaults.",
                 CONFIG_PATH);
    }

    // Inject gh-updater's own self-update entry (unless the user
    // already registered it by hand under the same id or repo).
    {
        int self_idx = -1;
        for (int i = 0; i < g_tool_count; i++) {
            if (strcmp(g_tools[i].id, "gh-updater") == 0 ||
                (self_state == 1 &&
                 strcasecmp(g_tools[i].repo, self_repo) == 0))
                self_idx = i;
        }
        if (self_idx >= 0) {
            g_tools[self_idx].is_self = true;
            g_tools[self_idx].self_configured =
                self_state == 1 ||
                (repo_name_valid(g_tools[self_idx].repo) &&
                 !self_repo_is_placeholder(g_tools[self_idx].repo));
            log_line("self-update: using existing entry %s (%s)",
                     g_tools[self_idx].name, g_tools[self_idx].repo);
        } else if (g_tool_count < MAX_TOOLS) {
            const char* effective =
                resolve_self_repo(self_state, self_repo);
            self_tool_init(&g_tools[g_tool_count], effective);
            g_tool_count++;
            log_line("self-update: %s",
                     effective ? effective
                               : "not configured (self_repo invalid)");
        } else {
            log_line("self-update: tool list full, entry skipped");
        }
    }

    size_t state_len = 0;
    char* state = read_whole_file(STATE_PATH, MAX_CONFIG_SIZE, &state_len);
    if (state) {
        parse_state(state, g_tools, g_tool_count);
        free(state);
    }
    for (int i = 0; i < g_tool_count; i++) {
        refresh_installed(&g_tools[i]);
        refresh_backup(&g_tools[i]);
        log_line("tool %s (%s): installed %s, channel %s, backup %s",
                 g_tools[i].name, g_tools[i].repo,
                 g_tools[i].installed[0] ? g_tools[i].installed : "(unknown)",
                 g_tools[i].channel_pre ? "prerelease" : "stable",
                 g_tools[i].backup_ver[0] ? g_tools[i].backup_ver : "(none)");
    }

    // Graphical UI first; text UI is the fallback.
    g_gui_active = gui_init();
    if (g_gui_active)
        gui_font_select(font_index);
    if (!g_gui_active) {
        consoleInit(NULL);
        log_line("gui unavailable; using text UI");
    }

    char err[1024] = {0};
    Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) {
        snprintf(err, sizeof(err),
                 "socketInitialize failed (0x%x). Is Wi-Fi connected?", rc);
        screen_set("gh-updater %s\n\nError:\n%s\n\nPress B or + to exit.\n",
                   UPDATER_VERSION, err);
        wait_buttons(HidNpadButton_B | HidNpadButton_Plus);
        if (g_gui_active) gui_exit(); else consoleExit(NULL);
        if (g_log) fclose(g_log);
        return 1;
    }
    rc = sslInitialize(1);
    if (R_FAILED(rc)) {
        snprintf(err, sizeof(err), "sslInitialize failed (0x%x).", rc);
        screen_set("gh-updater %s\n\nError:\n%s\n\nPress B or + to exit.\n",
                   UPDATER_VERSION, err);
        wait_buttons(HidNpadButton_B | HidNpadButton_Plus);
        socketExit();
        if (g_gui_active) gui_exit(); else consoleExit(NULL);
        if (g_log) fclose(g_log);
        return 1;
    }

    if (g_gui_active) {
        gui_main_loop();
        log_line("exited");
        sslExit();
        socketExit();
        gui_exit();
        if (g_log)
            fclose(g_log);
        return 0;
    }

    int selected = 0;
    bool running = true;
    while (running) {
        draw_list(selected);
        u64 pressed = wait_buttons(HidNpadButton_A | HidNpadButton_B |
                                   HidNpadButton_Plus | HidNpadButton_X |
                                   HidNpadButton_Up | HidNpadButton_Down);
        g_notice[0] = '\0';
        if (!pressed || (pressed & (HidNpadButton_B | HidNpadButton_Plus)))
            break;
        if (pressed & HidNpadButton_Up)
            selected = (selected + g_tool_count - 1) % g_tool_count;
        else if (pressed & HidNpadButton_Down)
            selected = (selected + 1) % g_tool_count;
        else if (pressed & HidNpadButton_X) {
            // Check all: fetch each tool's current-channel target.
            int updates = 0, failures = 0;
            for (int i = 0; i < g_tool_count; i++) {
                Tool* tool = &g_tools[i];
                if (current_target(tool)->known)
                    continue;
                if (tool->is_self && !tool->self_configured)
                    continue; // not set up yet; not a failure
                screen_set("gh-updater %s\n\nChecking %s (%d/%d)...\n",
                           UPDATER_VERSION, tool->name, i + 1, g_tool_count);
                if (!ensure_target(tool, err, sizeof(err))) {
                    failures++;
                    log_line("check-all: %s failed: %s", tool->name, err);
                }
            }
            for (int i = 0; i < g_tool_count; i++) {
                const Target* target = current_target(&g_tools[i]);
                if (target->found && g_tools[i].installed[0] &&
                    version_cmp(target->ver, g_tools[i].installed) > 0)
                    updates++;
            }
            snprintf(g_notice, sizeof(g_notice),
                     "Check complete: %d update(s) available%s.",
                     updates,
                     failures ? ", some checks failed (see log)" : "");
            log_line("check-all done: %d update(s), %d failure(s)",
                     updates, failures);
        } else if (pressed & HidNpadButton_A) {
            running = tool_screen(&g_tools[selected]);
        }
    }

    log_line("exited");
    sslExit();
    socketExit();
    consoleExit(NULL);
    if (g_log)
        fclose(g_log);
    return 0;
}
