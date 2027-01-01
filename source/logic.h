// logic.h - pure logic for gh-updater: config parsing, version compare,
// asset glob matching, GitHub releases-list parsing, zip entry safety.
// No platform headers, so tests/host_test.c can include this on a PC.
#ifndef GH_UPDATER_LOGIC_H
#define GH_UPDATER_LOGIC_H

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_TOOLS 32
#define MAX_ALLOW 4
#define MAX_BACKUP_FILES 8

typedef struct {
    bool known;  // lookup done (found or definitively none)
    bool found;
    char tag[96];        // e.g. v0.8.2, switch2-v0.5.4
    char ver[96];        // normalized: from first digit, e.g. 0.8.2, 0.5.4
    char asset_name[256];
    char url[2048];      // browser_download_url or constructed URL
} Target;

typedef struct {
    // From config.
    char name[64];
    char id[64];         // slug of name, used for folders/state
    char repo[160];      // owner/repo
    char asset[256];     // glob, may contain {tag} / {version}
    bool is_zip;         // true: zip to SD root; false: single .nro
    char target[512];    // nro install path, relative to SD root
    char version_file[512]; // .nro to read NACP version from (relative)
    char require[512];   // zip entry that must be present (may be empty)
    char allow[MAX_ALLOW][256]; // zip entry prefixes allowed
    int allow_count;
    char backup[MAX_BACKUP_FILES][512]; // relative paths to back up
    int backup_count;
    bool channel_pre;    // current channel (config sets the default)
    bool is_self;        // gh-updater's own self-update entry
    bool self_configured; // is_self only: self_repo is set (not the
                          // placeholder), so downloads may be attempted
    // Runtime.
    char installed[96];  // NACP version or state tag, "" if unknown
    char state_tag[96];
    Target stable;
    Target pre;
    char backup_ver[128];
    bool backup_legacy;  // backup found in the v1.x nx2-flow location
} Tool;

// ------------------------------------------------------------ small helpers

static void trim(char* s) {
    size_t n = strlen(s);
    while (n && (s[n-1] == ' ' || s[n-1] == '\t' || s[n-1] == '\r' || s[n-1] == '\n'))
        s[--n] = '\0';
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (i)
        memmove(s, s + i, strlen(s + i) + 1);
}

static void slugify(const char* name, char* out, size_t out_size) {
    size_t j = 0;
    for (size_t i = 0; name[i] && j + 1 < out_size; i++) {
        char c = name[i];
        if (isalnum((unsigned char)c))
            out[j++] = (char)tolower((unsigned char)c);
        else if (j && out[j-1] != '-')
            out[j++] = '-';
    }
    while (j && out[j-1] == '-')
        j--;
    out[j] = '\0';
    if (!j)
        snprintf(out, out_size, "tool");
}

// Normalized version: from the first digit ("switch2-v0.5.4" -> "0.5.4",
// "v0.7.4-alpha" -> "0.7.4-alpha"). No digit: copy as-is.
static void normalize_version(const char* tag, char* out, size_t out_size) {
    const char* p = tag;
    while (*p && !isdigit((unsigned char)*p))
        p++;
    snprintf(out, out_size, "%s", *p ? p : tag);
}

// Compare dotted numeric versions; "-suffix" sorts below the same core.
static int version_cmp(const char* a, const char* b) {
    char na[96], nb[96];
    normalize_version(a, na, sizeof(na));
    normalize_version(b, nb, sizeof(nb));
    const char* pa = na;
    const char* pb = nb;
    for (;;) {
        long va = strtol(pa, (char**)&pa, 10);
        long vb = strtol(pb, (char**)&pb, 10);
        if (va != vb)
            return va < vb ? -1 : 1;
        bool more_a = (*pa == '.');
        bool more_b = (*pb == '.');
        if (!more_a && !more_b)
            break;
        if (more_a) pa++;
        if (more_b) pb++;
        if (!more_a && *pa != '-' && *pa != '\0') pa = "";
        if (!more_b && *pb != '-' && *pb != '\0') pb = "";
    }
    bool suffix_a = (*pa == '-');
    bool suffix_b = (*pb == '-');
    if (suffix_a == suffix_b)
        return 0;
    return suffix_a ? -1 : 1;
}

// Glob match with '*' (any run) and '?' (one char), case-insensitive.
static bool glob_match(const char* pattern, const char* str) {
    const char* star_p = NULL;
    const char* star_s = NULL;
    while (*str) {
        if (*pattern == '*') {
            star_p = ++pattern;
            star_s = str;
        } else if (*pattern == '?' ||
                   tolower((unsigned char)*pattern) ==
                       tolower((unsigned char)*str)) {
            pattern++;
            str++;
        } else if (star_p) {
            pattern = star_p;
            str = ++star_s;
        } else {
            return false;
        }
    }
    while (*pattern == '*')
        pattern++;
    return *pattern == '\0';
}

// Asset pattern with {tag}/{version} placeholders -> glob for API matching.
static void asset_pattern_to_glob(const char* pattern, char* out, size_t out_size) {
    size_t j = 0;
    for (size_t i = 0; pattern[i] && j + 1 < out_size; i++) {
        if (strncmp(pattern + i, "{tag}", 5) == 0) {
            out[j++] = '*';
            i += 4;
        } else if (strncmp(pattern + i, "{version}", 9) == 0) {
            out[j++] = '*';
            i += 8;
        } else {
            out[j++] = pattern[i];
        }
    }
    out[j] = '\0';
}

// Can the download URL be constructed from a tag alone (no API)? True
// when the pattern has placeholders or is a fixed name (no '*').
static bool asset_constructible(const char* pattern) {
    return strchr(pattern, '*') == NULL;
}

static bool construct_asset_name(const char* pattern, const char* tag,
                                 char* out, size_t out_size) {
    char ver[96];
    normalize_version(tag, ver, sizeof(ver));
    // {version} for nx2-flow means tag without leading v (0.8.2), which
    // equals the normalized version for its tags. For tags like
    // switch2-v0.5.4 use {tag} in the pattern instead.
    size_t j = 0;
    for (size_t i = 0; pattern[i]; i++) {
        const char* sub = NULL;
        size_t adv = 0;
        if (strncmp(pattern + i, "{tag}", 5) == 0) {
            sub = tag; adv = 4;
        } else if (strncmp(pattern + i, "{version}", 9) == 0) {
            sub = ver; adv = 8;
        }
        if (sub) {
            size_t sl = strlen(sub);
            if (j + sl + 1 > out_size)
                return false;
            memcpy(out + j, sub, sl);
            j += sl;
            i += adv;
        } else {
            if (j + 2 > out_size)
                return false;
            out[j++] = pattern[i];
        }
    }
    out[j] = '\0';
    return j > 0 && strchr(out, '*') == NULL;
}

// ------------------------------------------------------------- path safety

// A relative SD path from config/zip is safe when it has no absolute
// prefix, no drive colon, no backslash and no ".." component, and is
// not inside kaihen/ or nx2-flow/compat/ (hard rules, config cannot
// override them).
static bool path_safe(const char* path) {
    if (!path[0] || path[0] == '/' || strchr(path, '\\') || strchr(path, ':'))
        return false;
    if (strncmp(path, "../", 3) == 0 || strcmp(path, "..") == 0 ||
        strstr(path, "/../") || (strlen(path) >= 3 &&
        strcmp(path + strlen(path) - 3, "/..") == 0))
        return false;
    if (strncmp(path, "kaihen/", 7) == 0 || strcmp(path, "kaihen") == 0)
        return false;
    if (strncmp(path, "nx2-flow/compat/", 16) == 0 ||
        strcmp(path, "nx2-flow/compat") == 0)
        return false;
    return true;
}

// Zip entry allowed for this tool: safe path under one of its configured
// allow prefixes. Allow prefixes were validated at config load.
static bool entry_allowed(const Tool* tool, const char* name) {
    if (!path_safe(name))
        return false;
    for (int i = 0; i < tool->allow_count; i++) {
        size_t n = strlen(tool->allow[i]);
        if (strncmp(name, tool->allow[i], n) == 0)
            return true;
    }
    return false;
}

// Validate an allow prefix from config: must be a folder prefix under
// switch/ or a single top-level tool folder, never kaihen/compat/root.
static bool allow_prefix_valid(const char* prefix) {
    size_t n = strlen(prefix);
    if (n < 2 || prefix[n-1] != '/')
        return false;
    if (!path_safe(prefix))
        return false;
    // Reject bare "switch/" (too broad) and anything with no folder part.
    if (strcmp(prefix, "switch/") == 0)
        return false;
    return strchr(prefix, '/') != NULL;
}

// ------------------------------------------------------------ config parse

static void split_list(const char* value, char items[][512], int* count,
                       int max_items, size_t item_size) {
    *count = 0;
    char buf[4096];
    snprintf(buf, sizeof(buf), "%s", value);
    char* save = NULL;
    for (char* tok = strtok_r(buf, ",", &save); tok && *count < max_items;
         tok = strtok_r(NULL, ",", &save)) {
        trim(tok);
        if (tok[0])
            snprintf(items[*count], item_size, "%s", tok), (*count)++;
    }
}

// Parse tools.txt content. Returns number of valid tools; *errors (if
// given) counts skipped invalid entries. Format:
//
//   [tool]
//   name=nx2-flow
//   repo=Olmectron/nx2-flow
//   asset=nx2-flow-{version}.zip   (glob; {tag}/{version} allowed)
//   type=zip                       (zip | nro)
//   allow=switch/nx2-flow/,nx2-flow/
//   require=switch/nx2-flow/nx2-flow.nro
//   version_file=switch/nx2-flow/nx2-flow.nro
//   backup=switch/nx2-flow/nx2-flow.nro,...
//   channel=stable                 (stable | prerelease)
//   # for type=nro instead of allow/require:
//   target=switch/s2loader.nro
static int parse_config(const char* text, Tool* tools, int max_tools,
                        int* errors) {
    int count = 0;
    if (errors) *errors = 0;
    Tool cur;
    bool in_tool = false;
    memset(&cur, 0, sizeof(cur));

    // Validate + store the finished entry. Returns via count/errors.
    #define FLUSH_TOOL() do { \
        if (in_tool) { \
            bool ok = cur.name[0] && strchr(cur.repo, '/') && cur.asset[0]; \
            if (ok && cur.is_zip) { \
                ok = cur.allow_count > 0; \
                for (int i = 0; ok && i < cur.allow_count; i++) \
                    ok = allow_prefix_valid(cur.allow[i]); \
                if (ok && cur.require[0]) ok = path_safe(cur.require); \
            } \
            if (ok && !cur.is_zip) \
                ok = cur.target[0] && path_safe(cur.target) && \
                     strncmp(cur.target, "switch/", 7) == 0; \
            if (ok && cur.version_file[0]) ok = path_safe(cur.version_file); \
            for (int i = 0; ok && i < cur.backup_count; i++) \
                ok = path_safe(cur.backup[i]); \
            if (ok && count < max_tools) { \
                slugify(cur.name, cur.id, sizeof(cur.id)); \
                if (!cur.version_file[0] && !cur.is_zip) \
                    snprintf(cur.version_file, sizeof(cur.version_file), \
                             "%s", cur.target); \
                if (!cur.backup_count) { \
                    const char* dflt = cur.is_zip ? cur.version_file \
                                                  : cur.target; \
                    if (dflt[0]) { \
                        snprintf(cur.backup[0], sizeof(cur.backup[0]), \
                                 "%s", dflt); \
                        cur.backup_count = 1; \
                    } \
                } \
                tools[count++] = cur; \
            } else if (errors) { \
                (*errors)++; \
            } \
        } \
        memset(&cur, 0, sizeof(cur)); \
        in_tool = false; \
    } while (0)

    const char* p = text;
    while (*p) {
        char line[4096];
        size_t li = 0;
        while (*p && *p != '\n' && li + 1 < sizeof(line))
            line[li++] = *p++;
        if (*p == '\n') p++;
        line[li] = '\0';
        trim(line);
        if (!line[0] || line[0] == '#')
            continue;
        if (strcmp(line, "[tool]") == 0) {
            FLUSH_TOOL();
            in_tool = true;
            continue;
        }
        if (!in_tool)
            continue;
        char* eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char* key = line;
        char* value = eq + 1;
        trim(key);
        trim(value);
        if (strcmp(key, "name") == 0)
            snprintf(cur.name, sizeof(cur.name), "%s", value);
        else if (strcmp(key, "repo") == 0)
            snprintf(cur.repo, sizeof(cur.repo), "%s", value);
        else if (strcmp(key, "asset") == 0)
            snprintf(cur.asset, sizeof(cur.asset), "%s", value);
        else if (strcmp(key, "type") == 0)
            cur.is_zip = strcmp(value, "zip") == 0;
        else if (strcmp(key, "target") == 0)
            snprintf(cur.target, sizeof(cur.target), "%s", value);
        else if (strcmp(key, "version_file") == 0)
            snprintf(cur.version_file, sizeof(cur.version_file), "%s", value);
        else if (strcmp(key, "require") == 0)
            snprintf(cur.require, sizeof(cur.require), "%s", value);
        else if (strcmp(key, "channel") == 0)
            cur.channel_pre = strcmp(value, "prerelease") == 0 ||
                              strcmp(value, "pre") == 0;
        else if (strcmp(key, "allow") == 0) {
            char items[MAX_ALLOW][512];
            int n = 0;
            split_list(value, items, &n, MAX_ALLOW, sizeof(items[0]));
            cur.allow_count = 0;
            for (int i = 0; i < n; i++)
                snprintf(cur.allow[cur.allow_count++],
                         sizeof(cur.allow[0]), "%s", items[i]);
        } else if (strcmp(key, "backup") == 0) {
            split_list(value, cur.backup, &cur.backup_count,
                       MAX_BACKUP_FILES, sizeof(cur.backup[0]));
        }
    }
    FLUSH_TOOL();
    #undef FLUSH_TOOL
    return count;
}

// State file: lines "id=tag". Fills state_tag for matching tools.
static void parse_state(const char* text, Tool* tools, int count) {
    const char* p = text;
    while (*p) {
        char line[512];
        size_t li = 0;
        while (*p && *p != '\n' && li + 1 < sizeof(line))
            line[li++] = *p++;
        if (*p == '\n') p++;
        line[li] = '\0';
        trim(line);
        char* eq = strchr(line, '=');
        if (!eq || line[0] == '#')
            continue;
        *eq = '\0';
        for (int i = 0; i < count; i++) {
            if (strcmp(tools[i].id, line) == 0)
                snprintf(tools[i].state_tag, sizeof(tools[i].state_tag),
                         "%s", eq + 1);
        }
    }
}

// ------------------------------------------------------- releases parsing

static bool json_string_value(const char* p, const char* limit,
                              char* out, size_t out_size) {
    size_t j = 0;
    while (p < limit && *p && *p != '"') {
        if (*p == '\\')
            return false;
        if (j + 1 >= out_size)
            return false;
        out[j++] = *p++;
    }
    if (p >= limit || *p != '"')
        return false;
    out[j] = '\0';
    return j > 0;
}

static const char* find_in(const char* start, const char* limit,
                           const char* needle) {
    size_t nlen = strlen(needle);
    if (limit - start < (long)nlen)
        return NULL;
    for (const char* p = start; p + nlen <= limit; p++) {
        if (memcmp(p, needle, nlen) == 0)
            return p;
    }
    return NULL;
}

// Parse a GitHub API releases list (newest first). Fills stable/pre with
// the newest non-draft release of each kind that has an asset matching
// the tool's asset pattern. Searches stay before the release-notes
// "body" and asset names are only read under "assets":[ so note text or
// release names cannot produce false matches.
static void parse_releases(const char* json, size_t len, Tool* tool) {
    char glob[256];
    asset_pattern_to_glob(tool->asset, glob, sizeof(glob));
    tool->stable.known = true;
    tool->stable.found = false;
    tool->pre.known = true;
    tool->pre.found = false;

    const char* end = json + len;
    const char* seg = json;
    while ((seg = find_in(seg, end, "\"tag_name\":\"")) != NULL) {
        const char* next = find_in(seg + 12, end, "\"tag_name\":\"");
        const char* seg_end = next ? next : end;
        const char* body = find_in(seg, seg_end, "\"body\":");
        const char* limit = body ? body : seg_end;

        char tag[96];
        bool tag_ok = json_string_value(seg + 12, limit, tag, sizeof(tag));
        const char* pre = find_in(seg, limit, "\"prerelease\":");
        bool is_pre = pre && strncmp(pre + 13, "true", 4) == 0;
        const char* draft = find_in(seg, limit, "\"draft\":");
        bool is_draft = draft && strncmp(draft + 8, "true", 4) == 0;

        Target* slot = is_pre ? &tool->pre : &tool->stable;
        if (tag_ok && !is_draft && !slot->found) {
            const char* assets = find_in(seg, limit, "\"assets\":[");
            const char* p = assets ? assets : limit;
            while ((p = find_in(p, limit, "\"name\":\"")) != NULL) {
                char asset_name[256];
                if (json_string_value(p + 8, limit, asset_name,
                                      sizeof(asset_name)) &&
                    glob_match(glob, asset_name)) {
                    const char* dl = find_in(p, limit,
                                             "\"browser_download_url\":\"");
                    char url[2048];
                    if (dl && json_string_value(dl + 24, limit, url,
                                                sizeof(url)) &&
                        strstr(url, "/releases/download/")) {
                        snprintf(slot->tag, sizeof(slot->tag), "%s", tag);
                        normalize_version(tag, slot->ver, sizeof(slot->ver));
                        snprintf(slot->asset_name, sizeof(slot->asset_name),
                                 "%s", asset_name);
                        snprintf(slot->url, sizeof(slot->url), "%s", url);
                        slot->found = true;
                        break;
                    }
                }
                p += 8;
            }
        }
        if (tool->stable.found && tool->pre.found)
            break;
        if (!next)
            break;
        seg = next;
    }
}

// --------------------------------------------------------- preset merging
//
// New built-in presets are merged into an existing tools.txt by
// appending their [tool] blocks plus a marker comment recording which
// presets have been offered:
//
//   # gh-updater: presets-offered=seedswap
//
// A preset is appended only when no existing entry has its repo (or
// id) and its id is not in any marker line, so a preset the user
// deliberately deleted is never resurrected. Existing entries are
// never modified; the file is only appended to.

#define OFFERED_MARKER "# gh-updater: presets-offered="

// Collect preset ids from all marker lines in config text.
static int parse_offered_presets(const char* text, char ids[][64],
                                 int max_ids) {
    int count = 0;
    const char* p = text;
    while (*p) {
        char line[1024];
        size_t li = 0;
        while (*p && *p != '\n' && li + 1 < sizeof(line))
            line[li++] = *p++;
        if (*p == '\n') p++;
        line[li] = '\0';
        trim(line);
        if (strncmp(line, OFFERED_MARKER, strlen(OFFERED_MARKER)) != 0)
            continue;
        char* save = NULL;
        for (char* tok = strtok_r(line + strlen(OFFERED_MARKER), ",",
                                  &save);
             tok && count < max_ids; tok = strtok_r(NULL, ",", &save)) {
            trim(tok);
            if (tok[0])
                snprintf(ids[count++], 64, "%s", tok);
        }
    }
    return count;
}

static bool id_listed(char ids[][64], int count, const char* id) {
    for (int i = 0; i < count; i++)
        if (strcmp(ids[i], id) == 0)
            return true;
    return false;
}

// Is this preset already in the registry (same repo, or same id)?
static bool preset_present(const Tool* tools, int count,
                           const Tool* preset) {
    for (int i = 0; i < count; i++)
        if (strcasecmp(tools[i].repo, preset->repo) == 0 ||
            strcmp(tools[i].id, preset->id) == 0)
            return true;
    return false;
}

// Decide a preset merge. add_idx receives indices of presets to
// append; record_ids receives ids to write into a new marker line
// (the appended ones, plus already-present presets not yet recorded,
// so deleting those later also sticks). Returns the number to append.
// Nothing is planned for presets already recorded in a marker.
static int plan_preset_merge(const char* config_text,
                             const Tool* presets, int preset_count,
                             const Tool* tools, int tool_count,
                             int* add_idx, int max_add,
                             char record_ids[][64], int* record_count,
                             int max_record) {
    char offered[MAX_TOOLS][64];
    int offered_count = parse_offered_presets(config_text, offered,
                                              MAX_TOOLS);
    int adds = 0;
    *record_count = 0;
    for (int i = 0; i < preset_count; i++) {
        if (id_listed(offered, offered_count, presets[i].id))
            continue;
        if (preset_present(tools, tool_count, &presets[i])) {
            if (*record_count < max_record)
                snprintf(record_ids[(*record_count)++], 64, "%s",
                         presets[i].id);
        } else if (adds < max_add &&
                   tool_count + adds < MAX_TOOLS) {
            add_idx[adds++] = i;
            if (*record_count < max_record)
                snprintf(record_ids[(*record_count)++], 64, "%s",
                         presets[i].id);
        }
        // No room to append: leave unrecorded so a later launch (after
        // the user frees a slot) can still offer it.
    }
    return adds;
}

// Copy the [tool] block whose name= matches out of config text,
// including the [tool] line and a trailing newline.
static bool extract_tool_block(const char* text, const char* name,
                               char* out, size_t out_size) {
    const char* p = text;
    const char* block_start = NULL;
    bool block_match = false;
    while (true) {
        const char* line_start = p;
        while (*p && *p != '\n')
            p++;
        size_t line_len = (size_t)(p - line_start);
        bool at_end = (*p == '\0');
        if (*p == '\n')
            p++;

        char line[1024];
        size_t copy = line_len < sizeof(line) - 1 ? line_len
                                                  : sizeof(line) - 1;
        memcpy(line, line_start, copy);
        line[copy] = '\0';
        trim(line);

        if (strcmp(line, "[tool]") == 0 || at_end) {
            if (block_start && block_match) {
                const char* block_end = at_end ? p : line_start;
                while (block_end > block_start &&
                       (block_end[-1] == '\n' || block_end[-1] == '\r' ||
                        block_end[-1] == ' ' || block_end[-1] == '\t'))
                    block_end--;
                size_t len = (size_t)(block_end - block_start);
                if (len + 2 > out_size)
                    return false;
                memcpy(out, block_start, len);
                out[len++] = '\n';
                out[len] = '\0';
                return true;
            }
            block_start = line_start;
            block_match = false;
            if (at_end)
                break;
            continue;
        }
        if (block_start && strncmp(line, "name=", 5) == 0 &&
            strcmp(line + 5, name) == 0)
            block_match = true;
        if (at_end)
            break;
    }
    return false;
}

// --------------------------------------------------------- self-update
//
// gh-updater updates itself from its own GitHub releases. The
// official repository is baked in as the default, so self-update
// works out of the box; forks point it elsewhere with one setting
// line in tools.txt (last such line wins, like the start= setting):
//
//   # gh-updater: self_repo=owner/gh-updater
//
// A missing line, or a leftover placeholder line from beta builds,
// resolves to the default repository. An explicitly set but invalid
// value stays unconfigured: the self entry then shows setup
// instructions and never attempts a download. The release asset
// must be the fixed name gh-updater.nro.

#define SELF_REPO_MARKER "# gh-updater: self_repo="
#define SELF_REPO_DEFAULT "Garnet0115/gh-updater"
#define SELF_REPO_PLACEHOLDER "YOUR_GITHUB_NAME/gh-updater"
#define SELF_ASSET_NAME "gh-updater.nro"
#define SELF_TARGET_PATH "switch/gh-updater.nro"

// Is s a plausible GitHub owner/repo (exactly one slash, both parts
// non-empty, GitHub-legal characters only)?
static bool repo_name_valid(const char* s) {
    const char* slash = strchr(s, '/');
    if (!slash || slash == s || !slash[1] || strchr(slash + 1, '/'))
        return false;
    for (const char* p = s; *p; p++) {
        char c = *p;
        if (!isalnum((unsigned char)c) && c != '-' && c != '_' &&
            c != '.' && c != '/')
            return false;
    }
    return true;
}

// Is repo the unset placeholder (or empty)? Placeholder values are
// never downloaded from; they resolve to SELF_REPO_DEFAULT instead.
static bool self_repo_is_placeholder(const char* repo) {
    return !repo || !repo[0] ||
           strcasecmp(repo, SELF_REPO_PLACEHOLDER) == 0 ||
           strncasecmp(repo, "YOUR_GITHUB_NAME/", 17) == 0;
}

// Read the self_repo setting from config text. Returns:
//   1  configured: out holds the owner/repo to update from
//   0  a self_repo line exists but is still the placeholder/invalid
//  -1  no self_repo line at all (caller may append the template)
static int parse_self_repo(const char* text, char* out, size_t out_size) {
    const char* scan = text;
    const char* hit;
    bool seen = false;
    if (out_size)
        out[0] = '\0';
    while ((hit = strstr(scan, SELF_REPO_MARKER)) != NULL) {
        const char* value = hit + strlen(SELF_REPO_MARKER);
        char line[256];
        size_t li = 0;
        while (value[li] && value[li] != '\n' && li + 1 < sizeof(line)) {
            line[li] = value[li];
            li++;
        }
        line[li] = '\0';
        trim(line);
        seen = true;
        if (out_size)
            snprintf(out, out_size, "%s", line);
        scan = value;
    }
    if (!seen)
        return -1;
    if (!repo_name_valid(out) || self_repo_is_placeholder(out))
        return 0;
    return 1;
}

// Resolve the repository to self-update from, given parse_self_repo's
// result. A configured line wins; a missing line or a leftover
// placeholder resolves to the official default; an explicitly set
// but invalid value returns NULL (unconfigured, never downloaded).
static const char* resolve_self_repo(int state, const char* parsed) {
    if (state == 1)
        return parsed;
    if (state < 0 || self_repo_is_placeholder(parsed))
        return SELF_REPO_DEFAULT;
    return NULL;
}

// Build gh-updater's own tool entry. repo may be NULL (unconfigured).
static void self_tool_init(Tool* tool, const char* repo) {
    memset(tool, 0, sizeof(*tool));
    snprintf(tool->name, sizeof(tool->name), "gh-updater");
    slugify(tool->name, tool->id, sizeof(tool->id));
    snprintf(tool->repo, sizeof(tool->repo), "%s",
             repo && repo[0] ? repo : SELF_REPO_PLACEHOLDER);
    snprintf(tool->asset, sizeof(tool->asset), "%s", SELF_ASSET_NAME);
    tool->is_zip = false;
    snprintf(tool->target, sizeof(tool->target), "%s", SELF_TARGET_PATH);
    snprintf(tool->version_file, sizeof(tool->version_file), "%s",
             SELF_TARGET_PATH);
    snprintf(tool->backup[0], sizeof(tool->backup[0]), "%s",
             SELF_TARGET_PATH);
    tool->backup_count = 1;
    tool->channel_pre = false;
    tool->is_self = true;
    tool->self_configured = repo && repo_name_valid(repo) &&
        !self_repo_is_placeholder(repo);
}

// ---------------------------------------------------------- font choice
//
// The bundled font is Noto Sans CJK JP (OFL, see tools/licenses/);
// a user-supplied custom font (font.ttf/.otf/.ttc next to
// tools.txt) is rendered at runtime and never redistributed.
// The choice persists as one setting line in tools.txt, last
// such line wins:
//
//   # gh-updater: font=custom
//
// Ids: noto, custom.  Unknown or missing values resolve to the
// default (noto) -- this also covers legacy values naming the
// bundled fonts removed in v1.0.4 (mplus1p, bizudp, zenmaru),
// which fall back to noto until the user picks again.

#define FONT_MARKER "# gh-updater: font="
#define FONT_DEFAULT_ID "noto"
#define FONT_CUSTOM_ID "custom"
#define FONT_ID_COUNT 2

static const char* const FONT_IDS[FONT_ID_COUNT] = {
    "noto", "custom",
};

// Index of a font id, or -1 when unknown. Case-insensitive.
static int font_id_index(const char* id) {
    if (!id)
        return -1;
    for (int i = 0; i < FONT_ID_COUNT; i++)
        if (strcasecmp(id, FONT_IDS[i]) == 0)
            return i;
    return -1;
}

// Read the font setting from config text. Returns the font index
// (FONT_IDS order; custom is last), defaulting to 0 (noto) when the
// line is missing or names an unknown font.
static int parse_font_setting(const char* text) {
    const char* scan = text;
    const char* hit;
    int index = 0;
    while ((hit = strstr(scan, FONT_MARKER)) != NULL) {
        const char* value = hit + strlen(FONT_MARKER);
        char line[64];
        size_t li = 0;
        while (value[li] && value[li] != '\n' && li + 1 < sizeof(line)) {
            line[li] = value[li];
            li++;
        }
        line[li] = '\0';
        trim(line);
        int found = font_id_index(line);
        index = found >= 0 ? found : 0;
        scan = value;
    }
    return index;
}

// -------------------------------------------------------- UI language
//
// Japanese / English UI toggle. Persists as one setting line in
// tools.txt, last such line wins:
//
//   # gh-updater: lang=en
//
// Returns 0 (Japanese) or 1 (English) for an explicit setting, or
// -1 when unset/invalid, in which case main.c auto-detects the
// console language (Japanese console -> Japanese, else English).

#define LANG_MARKER "# gh-updater: lang="

static int parse_lang_setting(const char* text) {
    const char* scan = text;
    const char* hit;
    int lang = -1;
    while ((hit = strstr(scan, LANG_MARKER)) != NULL) {
        const char* value = hit + strlen(LANG_MARKER);
        char line[64];
        size_t li = 0;
        while (value[li] && value[li] != '\n' && li + 1 < sizeof(line)) {
            line[li] = value[li];
            li++;
        }
        line[li] = '\0';
        trim(line);
        if (strcasecmp(line, "ja") == 0 ||
            strcasecmp(line, "japanese") == 0)
            lang = 0;
        else if (strcasecmp(line, "en") == 0 ||
                 strcasecmp(line, "english") == 0)
            lang = 1;
        else
            lang = -1;
        scan = value;
    }
    return lang;
}

// ------------------------------------------- GitHub URL/search/bookmarks
//
// Pure helpers for registering tools from a pasted GitHub URL, a
// repository search, or a bookmark list. Same rules as the rest of
// this file: no platform headers, no allocation, caller buffers.

// Append s to out at *pos (NUL-terminated); false on overflow.
static bool gh_append(char* out, size_t out_size, size_t* pos,
                      const char* s) {
    size_t n = strlen(s);
    if (*pos + n + 1 > out_size)
        return false;
    memcpy(out + *pos, s, n + 1);
    *pos += n;
    return true;
}

// Copy in to out, truncating on a UTF-8 boundary (never leaving a
// partial multi-byte sequence at the end).
static void gh_utf8_copy(char* out, size_t out_size, const char* in) {
    if (!out || !out_size)
        return;
    out[0] = '\0';
    if (!in)
        return;
    size_t n = strlen(in);
    if (n >= out_size)
        n = out_size - 1;
    size_t i = n;
    int cont = 0;
    while (i > 0 && ((unsigned char)in[i-1] & 0xC0) == 0x80) {
        i--;
        cont++;
    }
    if (i > 0) {
        unsigned char lead = (unsigned char)in[i-1];
        int need = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 :
                   lead >= 0xC0 ? 1 : 0;
        if (cont < need)
            n = i - 1; // drop the incomplete sequence
    }
    memcpy(out, in, n);
    out[n] = '\0';
}

// ------------------------------------------------------ GitHub ref parse
//
// Accepted forms (after trimming surrounding whitespace):
//   owner/repo
//   github.com/owner/repo            www.github.com/owner/repo
//   https://github.com/owner/repo    https://www.github.com/owner/repo
// with an optional trailing ".git" on repo, one trailing slash, and an
// optional suffix /releases, /releases/latest or /releases/tag/<tag>.
// tag_hint receives <tag> ("" for every other form; a tag may itself
// contain '/'). Other hosts, schemes and suffixes are rejected, as is
// a host-like first segment ("example.com/foo"). Owner/repo characters
// are [A-Za-z0-9._-]; repo may not be "." or "..". On failure all
// outputs are ""; overlong parts fail rather than truncate.

static bool gh_ref_char(char c) {
    return isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-';
}

static bool gh_starts_ci(const char* p, const char* end,
                         const char* prefix) {
    size_t n = strlen(prefix);
    return (size_t)(end - p) >= n && strncasecmp(p, prefix, n) == 0;
}

static bool gh_span_eq(const char* p, size_t n, const char* s) {
    return strlen(s) == n && memcmp(p, s, n) == 0;
}

// "example.com" as an owner is a mistyped host, not a user (GitHub
// user names contain no dot anyway). Dotted owners with a non-TLD
// suffix ("my.user") still pass the character check.
static bool gh_owner_host_like(const char* p, size_t n) {
    static const char* tlds[] = {
        "com", "net", "org", "io", "dev", "co", "jp", "me", "gg",
        "app", "xyz", "site", "online", NULL
    };
    const char* dot = NULL;
    for (size_t i = 0; i < n; i++)
        if (p[i] == '.')
            dot = p + i;
    if (!dot)
        return false;
    size_t tn = n - (size_t)(dot + 1 - p);
    for (int i = 0; tlds[i]; i++)
        if (strlen(tlds[i]) == tn &&
            strncasecmp(dot + 1, tlds[i], tn) == 0)
            return true;
    return false;
}

static bool gh_tag_valid(const char* p, size_t n) {
    if (!n)
        return false;
    size_t comp = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i == n || p[i] == '/') {
            size_t cl = i - comp;
            if (!cl || (cl == 1 && p[comp] == '.') ||
                (cl == 2 && memcmp(p + comp, "..", 2) == 0))
                return false;
            comp = i + 1;
        } else {
            unsigned char c = (unsigned char)p[i];
            if (c <= ' ' || c == '?' || c == '#' || c == '\\' ||
                c == '"' || c == '<' || c == '>' || c == '|')
                return false;
        }
    }
    return true;
}

static bool gh_copy_span(const char* p, size_t n, char* out,
                         size_t out_size) {
    if (n + 1 > out_size)
        return false;
    memcpy(out, p, n);
    out[n] = '\0';
    return true;
}

static bool parse_github_ref(const char* input, char* owner,
                             size_t owner_size, char* repo,
                             size_t repo_size, char* tag_hint,
                             size_t tag_size) {
    if (!input || !owner || !repo || !tag_hint || !owner_size ||
        !repo_size || !tag_size)
        return false;
    owner[0] = repo[0] = tag_hint[0] = '\0';

    const char* start = input;
    const char* end = input + strlen(input);
    while (start < end && isspace((unsigned char)*start))
        start++;
    while (end > start && isspace((unsigned char)end[-1]))
        end--;
    if (start == end)
        return false;
    for (const char* p = start; p < end; p++)
        if (isspace((unsigned char)*p))
            return false;

    bool had_scheme = false;
    if (gh_starts_ci(start, end, "https://")) {
        start += 8;
        had_scheme = true;
    } else if (find_in(start, end, "://")) {
        return false; // http/ftp/ssh/... are not accepted forms
    }
    if (gh_starts_ci(start, end, "www.github.com/"))
        start += 15;
    else if (gh_starts_ci(start, end, "github.com/"))
        start += 11;
    else if (had_scheme)
        return false; // https://<anything but github.com>/...

    if (end > start && end[-1] == '/')
        end--; // one trailing slash
    if (start == end || end[-1] == '/')
        return false;

    const char* s1 = find_in(start, end, "/");
    if (!s1 || s1 == start)
        return false;
    const char* repo_start = s1 + 1;
    const char* s2 = find_in(repo_start, end, "/");
    const char* repo_end = s2 ? s2 : end;
    size_t owner_len = (size_t)(s1 - start);
    size_t repo_len = (size_t)(repo_end - repo_start);

    if (repo_len > 4 &&
        strncasecmp(repo_end - 4, ".git", 4) == 0)
        repo_len -= 4;
    if (!repo_len || gh_span_eq(start, owner_len, ".") ||
        gh_span_eq(start, owner_len, "..") ||
        gh_span_eq(repo_start, repo_len, ".") ||
        gh_span_eq(repo_start, repo_len, "..") ||
        gh_owner_host_like(start, owner_len))
        return false;
    for (size_t i = 0; i < owner_len; i++)
        if (!gh_ref_char(start[i]))
            return false;
    for (size_t i = 0; i < repo_len; i++)
        if (!gh_ref_char(repo_start[i]))
            return false;

    const char* tag = NULL;
    size_t tag_len = 0;
    if (s2) {
        const char* suffix = s2 + 1;
        size_t suffix_len = (size_t)(end - suffix);
        if (gh_span_eq(suffix, suffix_len, "releases") ||
            gh_span_eq(suffix, suffix_len, "releases/latest")) {
            // no tag hint
        } else if (suffix_len > 13 &&
                   memcmp(suffix, "releases/tag/", 13) == 0) {
            tag = suffix + 13;
            tag_len = suffix_len - 13;
            if (!gh_tag_valid(tag, tag_len))
                return false;
        } else {
            return false;
        }
    }

    if (!gh_copy_span(start, owner_len, owner, owner_size) ||
        !gh_copy_span(repo_start, repo_len, repo, repo_size) ||
        (tag && !gh_copy_span(tag, tag_len, tag_hint, tag_size))) {
        owner[0] = repo[0] = tag_hint[0] = '\0';
        return false;
    }
    return true;
}

// ------------------------------------------------- full releases parsing

typedef struct {
    char name[256];
    char url[2048];
    long long size; // bytes; 0 when the API object had no size
} ReleaseAsset;

typedef struct {
    char tag[96];
    bool prerelease;
    ReleaseAsset assets[24]; // further assets are dropped
    int asset_count;
} ReleaseInfo;

// Parse a GitHub API releases LIST (newest first) into out[0..max_out).
// Drafts and releases without a usable tag are skipped; a release with
// no assets is still returned (asset_count 0). Assets are read only
// under "assets":[ and before "body":, and each asset's url/size only
// within its own object span (up to the next asset's "name"), so
// release-note text and neighbouring assets cannot leak fields in.
// Assets without a name or browser_download_url are skipped. Returns
// the number of releases stored.
static int parse_releases_full(const char* json, size_t len,
                               ReleaseInfo* out, int max_out) {
    if (!json || !out || max_out <= 0)
        return 0;
    const char* end = json + len;
    const char* seg = json;
    int count = 0;
    while (count < max_out &&
           (seg = find_in(seg, end, "\"tag_name\":\"")) != NULL) {
        const char* next = find_in(seg + 12, end, "\"tag_name\":\"");
        const char* seg_end = next ? next : end;
        const char* body = find_in(seg, seg_end, "\"body\":");
        const char* limit = body ? body : seg_end;

        char tag[96];
        bool tag_ok = json_string_value(seg + 12, limit, tag, sizeof(tag));
        const char* draft = find_in(seg, limit, "\"draft\":");
        bool is_draft = draft && limit - (draft + 8) >= 4 &&
                        memcmp(draft + 8, "true", 4) == 0;
        const char* pre = find_in(seg, limit, "\"prerelease\":");
        bool is_pre = pre && limit - (pre + 13) >= 4 &&
                      memcmp(pre + 13, "true", 4) == 0;

        if (tag_ok && !is_draft) {
            ReleaseInfo* rel = &out[count];
            memset(rel, 0, sizeof(*rel));
            snprintf(rel->tag, sizeof(rel->tag), "%s", tag);
            rel->prerelease = is_pre;

            const char* assets = find_in(seg, limit, "\"assets\":[");
            const char* p = assets ? assets + 10 : limit;
            while (rel->asset_count < 24 &&
                   (p = find_in(p, limit, "\"name\":\"")) != NULL) {
                const char* next_name = find_in(p + 8, limit,
                                                "\"name\":\"");
                const char* span_end = next_name ? next_name : limit;
                char name[256];
                char url[2048];
                const char* dl = NULL;
                bool ok = json_string_value(p + 8, span_end, name,
                                            sizeof(name));
                if (ok)
                    dl = find_in(p, span_end,
                                 "\"browser_download_url\":\"");
                ok = ok && dl &&
                     json_string_value(dl + 24, span_end, url,
                                       sizeof(url));
                if (ok) {
                    long long size = 0;
                    const char* sz = find_in(p, span_end, "\"size\":");
                    if (sz) {
                        const char* q = sz + 7;
                        while (q < span_end && (*q == ' ' || *q == '\t'))
                            q++;
                        while (q < span_end &&
                               isdigit((unsigned char)*q)) {
                            if (size <= 900000000000000000LL)
                                size = size * 10 + (*q - '0');
                            q++;
                        }
                    }
                    ReleaseAsset* a = &rel->assets[rel->asset_count++];
                    memset(a, 0, sizeof(*a));
                    snprintf(a->name, sizeof(a->name), "%s", name);
                    snprintf(a->url, sizeof(a->url), "%s", url);
                    a->size = size;
                }
                p += 8;
            }
            count++;
        }
        if (!next)
            break;
        seg = next;
    }
    return count;
}

// ------------------------------------------------------ asset kind/target

typedef enum {
    ASSET_KIND_OTHER = 0,
    ASSET_KIND_NRO,
    ASSET_KIND_ZIP
} AssetKind;

// By extension, case-insensitive. A bare ".nro"/".zip" (no stem) and
// NULL are OTHER.
static AssetKind infer_asset_kind(const char* asset_name) {
    if (!asset_name)
        return ASSET_KIND_OTHER;
    size_t n = strlen(asset_name);
    if (n > 4 && strcasecmp(asset_name + n - 4, ".nro") == 0)
        return ASSET_KIND_NRO;
    if (n > 4 && strcasecmp(asset_name + n - 4, ".zip") == 0)
        return ASSET_KIND_ZIP;
    return ASSET_KIND_OTHER;
}

// Proposed install path for a single-.nro asset:
// "switch/<slug(repo_name)>/<asset basename>". An empty asset name
// falls back to "tool.nro" so the result is always a usable path.
// Truncates (NUL-terminated) if out is too small.
static void propose_nro_target(const char* repo_name,
                               const char* asset_name, char* out,
                               size_t out_size) {
    if (!out || !out_size)
        return;
    char slug[256];
    slugify(repo_name ? repo_name : "", slug, sizeof(slug));
    const char* base = asset_name ? asset_name : "";
    for (const char* p = base; *p; p++)
        if (*p == '/' || *p == '\\')
            base = p + 1;
    if (!base[0])
        base = "tool.nro";
    snprintf(out, out_size, "switch/%s/%s", slug, base);
}

// --------------------------------------------------- derive allow prefixes
//
// From a zip's entry names, derive the allow prefixes for a new tool:
// entries under switch/<folder>/... give "switch/<folder>/", entries
// under any other top-level folder give "<folder>/". Directory
// entries count like files (a duplicate prefix is deduped). Unsafe
// entries (path_safe false, which covers kaihen/ and nx2-flow/compat/
// entirely), root-level files, and files directly under switch/
// (whose only prefix would be the too-broad "switch/") are skipped.
// Prefixes are returned in first-seen order and every one passes
// allow_prefix_valid(). Returns the count, or 0 when nothing can be
// derived safely -- including when the distinct prefixes do not fit
// in max_allow, since a truncated allow list would silently reject
// part of the zip at install time.
static int derive_allow_prefixes(char names[][512], int name_count,
                                 char allow[][256], int max_allow) {
    if (!names || !allow || name_count <= 0 || max_allow <= 0)
        return 0;
    int count = 0;
    for (int i = 0; i < name_count; i++) {
        const char* name = names[i];
        size_t nl = strlen(name);
        if (!nl || !path_safe(name) || strstr(name, "//") ||
            strstr(name, "/./") || strncmp(name, "./", 2) == 0 ||
            (nl >= 2 && strcmp(name + nl - 2, "/.") == 0))
            continue;
        const char* s1 = strchr(name, '/');
        if (!s1)
            continue; // root-level file: no folder to allow
        size_t plen;
        if (s1 - name == 6 && memcmp(name, "switch", 6) == 0) {
            const char* s2 = strchr(s1 + 1, '/');
            if (!s2 || s2 == s1 + 1)
                continue; // switch/<file> or bare "switch/"
            plen = (size_t)(s2 - name) + 1;
        } else {
            plen = (size_t)(s1 - name) + 1;
        }
        if (plen >= 256)
            continue;
        char prefix[256];
        memcpy(prefix, name, plen);
        prefix[plen] = '\0';
        if (!allow_prefix_valid(prefix))
            continue;
        bool dup = false;
        for (int j = 0; j < count; j++)
            if (strcmp(allow[j], prefix) == 0)
                dup = true;
        if (dup)
            continue;
        if (count >= max_allow)
            return 0; // cannot represent every folder: derive nothing
        snprintf(allow[count++], 256, "%s", prefix);
    }
    return count;
}

// --------------------------------------------------------- build tool entry
//
// Write one [tool] block for tools.txt:
//   [tool]
//   name=...  repo=...  asset=...  type=zip|nro
//   allow=...            (zip only, normalized comma list)
//   require=...          (zip only, when non-empty)
//   version_file=...     (zip only, when require ends in .nro)
//   target=...           (nro only)
//   channel=stable|prerelease
// allow_csv/require are ignored for nro, target for zip; NULL counts
// as empty. Returns false (out = "") on overflow, empty required
// fields, or anything parse_config would reject or truncate: repo
// must be canonical owner/repo, zip allow prefixes must each pass
// allow_prefix_valid() (at most MAX_ALLOW), require must be
// path_safe, nro target must be path_safe under switch/, and no
// field may contain control characters or leading/trailing blanks.
// A true result always round-trips through parse_config as one
// valid tool with the fields as given.
static bool gh_field_ok(const char* s, size_t max_len) {
    if (!s || !s[0])
        return false;
    size_t n = strlen(s);
    if (n >= max_len || s[0] == ' ' || s[0] == '\t' ||
        s[n-1] == ' ' || s[n-1] == '\t')
        return false;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F)
            return false;
    return true;
}

static bool build_tool_entry(const char* name, const char* repo,
                             const char* asset, bool is_zip,
                             const char* allow_csv, const char* require,
                             const char* target, bool channel_pre,
                             char* out, size_t out_size) {
    if (!out || !out_size)
        return false;
    out[0] = '\0';
    if (!gh_field_ok(name, 64) || !gh_field_ok(repo, 160) ||
        !gh_field_ok(asset, 256))
        return false;
    char owner[160], repo_part[160], tag[96], canonical[160];
    if (!parse_github_ref(repo, owner, sizeof(owner), repo_part,
                          sizeof(repo_part), tag, sizeof(tag)) ||
        snprintf(canonical, sizeof(canonical), "%s/%s", owner,
                 repo_part) >= (int)sizeof(canonical) ||
        strcmp(canonical, repo) != 0)
        return false;

    char allow_norm[1024] = "";
    bool has_require = require && require[0];
    bool version_from_require = false;
    if (is_zip) {
        if (!allow_csv || !allow_csv[0])
            return false;
        size_t pos = 0;
        int allow_n = 0;
        const char* p = allow_csv;
        for (;;) {
            const char* comma = strchr(p, ',');
            size_t len = comma ? (size_t)(comma - p) : strlen(p);
            while (len && (*p == ' ' || *p == '\t')) {
                p++;
                len--;
            }
            while (len && (p[len-1] == ' ' || p[len-1] == '\t'))
                len--;
            if (!len || len >= 256 || ++allow_n > MAX_ALLOW)
                return false;
            char prefix[256];
            memcpy(prefix, p, len);
            prefix[len] = '\0';
            if (!allow_prefix_valid(prefix) ||
                (allow_n > 1 &&
                 !gh_append(allow_norm, sizeof(allow_norm), &pos, ",")) ||
                !gh_append(allow_norm, sizeof(allow_norm), &pos, prefix))
                return false;
            if (!comma)
                break;
            p = comma + 1;
        }
        if (has_require) {
            if (!gh_field_ok(require, 512) || !path_safe(require))
                return false;
            size_t rl = strlen(require);
            version_from_require = rl > 4 &&
                strcasecmp(require + rl - 4, ".nro") == 0;
        }
    } else {
        if (!gh_field_ok(target, 512) || !path_safe(target) ||
            strncmp(target, "switch/", 7) != 0)
            return false;
    }

    size_t pos = 0;
    bool ok = gh_append(out, out_size, &pos, "[tool]\nname=") &&
              gh_append(out, out_size, &pos, name) &&
              gh_append(out, out_size, &pos, "\nrepo=") &&
              gh_append(out, out_size, &pos, repo) &&
              gh_append(out, out_size, &pos, "\nasset=") &&
              gh_append(out, out_size, &pos, asset) &&
              gh_append(out, out_size, &pos,
                        is_zip ? "\ntype=zip\n" : "\ntype=nro\n");
    if (ok && is_zip)
        ok = gh_append(out, out_size, &pos, "allow=") &&
             gh_append(out, out_size, &pos, allow_norm) &&
             gh_append(out, out_size, &pos, "\n");
    if (ok && is_zip && has_require)
        ok = gh_append(out, out_size, &pos, "require=") &&
             gh_append(out, out_size, &pos, require) &&
             gh_append(out, out_size, &pos, "\n");
    if (ok && is_zip && version_from_require)
        ok = gh_append(out, out_size, &pos, "version_file=") &&
             gh_append(out, out_size, &pos, require) &&
             gh_append(out, out_size, &pos, "\n");
    if (ok && !is_zip)
        ok = gh_append(out, out_size, &pos, "target=") &&
             gh_append(out, out_size, &pos, target) &&
             gh_append(out, out_size, &pos, "\n");
    if (ok)
        ok = gh_append(out, out_size, &pos,
                       channel_pre ? "channel=prerelease\n"
                                   : "channel=stable\n");
    if (!ok)
        out[0] = '\0';
    return ok;
}

// --------------------------------------------------------------- bookmarks
//
// File format, one bookmark per line:
//   <name><TAB><owner/repo>
// A bare "<owner/repo>" line (no TAB) is also accepted and its name
// is derived from the repo part; format_bookmark writes that form
// when name is empty, so an empty name round-trips to the derived
// one. Blank lines and lines starting with '#' are ignored, malformed
// lines are skipped, a repo given as a GitHub URL is normalized to
// owner/repo, and duplicate repos (case-insensitive) keep only the
// first line. Names longer than the field are truncated on a UTF-8
// boundary.

typedef struct {
    char name[64];
    char repo[160]; // canonical owner/repo
} Bookmark;

// Case-insensitive repo match; repo may also be a GitHub URL/ref,
// which is normalized before comparing.
static bool bookmark_exists(const Bookmark* list, int count,
                            const char* repo) {
    if (!list || !repo || !repo[0])
        return false;
    char owner[160], repo_part[160], tag[96], canonical[160];
    const char* want = repo;
    if (parse_github_ref(repo, owner, sizeof(owner), repo_part,
                         sizeof(repo_part), tag, sizeof(tag)) &&
        snprintf(canonical, sizeof(canonical), "%s/%s", owner,
                 repo_part) < (int)sizeof(canonical))
        want = canonical;
    for (int i = 0; i < count; i++)
        if (strcasecmp(list[i].repo, want) == 0)
            return true;
    return false;
}

// One line, with trailing newline. False (out = "") when repo is not
// canonical owner/repo, name contains TAB/newline, or out overflows.
static bool format_bookmark(const Bookmark* bm, char* out,
                            size_t out_size) {
    if (!bm || !out || !out_size)
        return false;
    out[0] = '\0';
    if (strchr(bm->name, '\t') || strchr(bm->name, '\n') ||
        strchr(bm->name, '\r'))
        return false;
    char owner[160], repo_part[160], tag[96], canonical[160];
    if (!parse_github_ref(bm->repo, owner, sizeof(owner), repo_part,
                          sizeof(repo_part), tag, sizeof(tag)) ||
        snprintf(canonical, sizeof(canonical), "%s/%s", owner,
                 repo_part) >= (int)sizeof(canonical) ||
        strcmp(canonical, bm->repo) != 0)
        return false;
    int w = bm->name[0]
        ? snprintf(out, out_size, "%s\t%s\n", bm->name, bm->repo)
        : snprintf(out, out_size, "%s\n", bm->repo);
    if (w < 0 || (size_t)w >= out_size) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static int parse_bookmarks(const char* text, Bookmark* out, int max_out) {
    if (!text || !out || max_out <= 0)
        return 0;
    int count = 0;
    const char* p = text;
    while (*p && count < max_out) {
        char line[1024];
        size_t li = 0;
        bool overflow = false;
        while (*p && *p != '\n') {
            if (li + 1 < sizeof(line))
                line[li++] = *p;
            else
                overflow = true;
            p++;
        }
        if (*p == '\n')
            p++;
        line[li] = '\0';
        if (overflow)
            continue;
        trim(line);
        if (!line[0] || line[0] == '#')
            continue;
        char* tab = strchr(line, '\t');
        char* name_part = line;
        char* repo_part = line;
        bool bare = tab == NULL;
        if (tab) {
            *tab = '\0';
            repo_part = tab + 1;
            trim(name_part);
            trim(repo_part);
        }
        char owner[160], repo[160], tag[96], full[160];
        if (!parse_github_ref(repo_part, owner, sizeof(owner), repo,
                              sizeof(repo), tag, sizeof(tag)) ||
            snprintf(full, sizeof(full), "%s/%s", owner, repo) >=
                (int)sizeof(full) ||
            bookmark_exists(out, count, full))
            continue;
        Bookmark* bm = &out[count];
        memset(bm, 0, sizeof(*bm));
        snprintf(bm->repo, sizeof(bm->repo), "%s", full);
        gh_utf8_copy(bm->name, sizeof(bm->name),
                     bare ? repo : name_part);
        count++;
    }
    return count;
}

// ------------------------------------------------------------ search repos

typedef struct {
    char full_name[160];   // owner/repo
    char description[256]; // decoded, "" when null/absent
    long stars;            // stargazers_count, 0 when absent
    char language[32];     // "" when null/absent
} SearchRepo;

static int gh_hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool gh_hex4(const char* p, const char* limit,
                    unsigned long* out) {
    if (limit - p < 4)
        return false;
    unsigned long v = 0;
    for (int i = 0; i < 4; i++) {
        int h = gh_hexval(p[i]);
        if (h < 0)
            return false;
        v = v * 16 + (unsigned long)h;
    }
    *out = v;
    return true;
}

static size_t gh_utf8_encode(unsigned long cp, char* buf) {
    if (!cp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        cp = 0xFFFD;
    if (cp < 0x80) {
        buf[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        buf[0] = (char)(0xC0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        buf[0] = (char)(0xE0 | (cp >> 12));
        buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    buf[0] = (char)(0xF0 | (cp >> 18));
    buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    buf[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

// Decode a JSON string body (p just past the opening quote) into out,
// handling \" \\ \/ \b \f \n \r \t and \uXXXX (surrogate pairs are
// combined; lone surrogates and invalid bytes become U+FFFD). Output
// is truncated on a codepoint boundary: once a codepoint does not
// fit, nothing further is appended, but scanning still runs to the
// closing quote. False when no closing quote exists before limit.
static bool gh_json_decode_string(const char* p, const char* limit,
                                  char* out, size_t out_size) {
    size_t j = 0;
    bool full = false;
    out[0] = '\0';
    while (p < limit && *p && *p != '"') {
        char tmp[4];
        size_t tn;
        unsigned char c = (unsigned char)*p;
        if (c == '\\') {
            if (p + 1 >= limit)
                return false;
            char e = p[1];
            p += 2;
            unsigned long cp;
            switch (e) {
            case '"': case '\\': case '/': cp = (unsigned char)e; break;
            case 'b': cp = '\b'; break;
            case 'f': cp = '\f'; break;
            case 'n': cp = '\n'; break;
            case 'r': cp = '\r'; break;
            case 't': cp = '\t'; break;
            case 'u': {
                if (!gh_hex4(p, limit, &cp)) {
                    cp = 0xFFFD;
                    break;
                }
                p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned long lo;
                    if (limit - p >= 6 && p[0] == '\\' && p[1] == 'u' &&
                        gh_hex4(p + 2, limit, &lo) &&
                        lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) +
                             (lo - 0xDC00);
                        p += 6;
                    } else {
                        cp = 0xFFFD;
                    }
                }
                break;
            }
            default: cp = (unsigned char)e; break;
            }
            tn = gh_utf8_encode(cp, tmp);
        } else if (c < 0x80) {
            tmp[0] = (char)c;
            tn = 1;
            p++;
        } else {
            int need = (c >= 0xC2 && c <= 0xDF) ? 2 :
                       (c >= 0xE0 && c <= 0xEF) ? 3 :
                       (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
            bool valid = need && p + need <= limit;
            for (int i = 1; valid && i < need; i++)
                valid = ((unsigned char)p[i] & 0xC0) == 0x80;
            if (valid) {
                memcpy(tmp, p, (size_t)need);
                tn = (size_t)need;
                p += need;
            } else {
                tn = gh_utf8_encode(0xFFFD, tmp);
                p++;
            }
        }
        if (!full) {
            if (j + tn + 1 > out_size)
                full = true;
            else {
                memcpy(out + j, tmp, tn);
                j += tn;
                out[j] = '\0';
            }
        }
    }
    if (p >= limit || *p != '"')
        return false;
    out[j] = '\0';
    return true;
}

// Parse a GitHub search API response ({"total_count":N,"items":[...]}).
// Each item is read within its own span (up to the next item's
// full_name), so description text cannot supply another item's fields
// (quotes inside it are escaped in JSON and never match the key
// patterns). Null/absent description and language become "". Returns
// the number of repos stored; 0 for an error response with no items.
static int parse_search_repos(const char* json, size_t len,
                              SearchRepo* out, int max_out) {
    if (!json || !out || max_out <= 0)
        return 0;
    const char* end = json + len;
    const char* items = find_in(json, end, "\"items\":[");
    if (!items)
        return 0;
    const char* seg = items + 9;
    int count = 0;
    while (count < max_out &&
           (seg = find_in(seg, end, "\"full_name\":\"")) != NULL) {
        const char* next = find_in(seg + 13, end, "\"full_name\":\"");
        const char* seg_end = next ? next : end;
        char full[160];
        if (json_string_value(seg + 13, seg_end, full, sizeof(full)) &&
            strchr(full, '/')) {
            SearchRepo* r = &out[count];
            memset(r, 0, sizeof(*r));
            snprintf(r->full_name, sizeof(r->full_name), "%s", full);

            const char* d = find_in(seg, seg_end, "\"description\":");
            if (d) {
                const char* q = d + 14;
                while (q < seg_end && (*q == ' ' || *q == '\t'))
                    q++;
                if (q < seg_end && *q == '"' &&
                    !gh_json_decode_string(q + 1, seg_end,
                                           r->description,
                                           sizeof(r->description)))
                    r->description[0] = '\0';
            }
            const char* s = find_in(seg, seg_end,
                                    "\"stargazers_count\":");
            if (s) {
                const char* q = s + 19;
                while (q < seg_end && (*q == ' ' || *q == '\t'))
                    q++;
                bool neg = q < seg_end && *q == '-';
                if (neg)
                    q++;
                long stars = 0;
                bool any = false;
                while (q < seg_end && isdigit((unsigned char)*q)) {
                    any = true;
                    if (stars <= 200000000L)
                        stars = stars * 10 + (*q - '0');
                    q++;
                }
                r->stars = (any && !neg) ? stars : 0;
            }
            const char* l = find_in(seg, seg_end, "\"language\":");
            if (l) {
                const char* q = l + 11;
                while (q < seg_end && (*q == ' ' || *q == '\t'))
                    q++;
                if (q < seg_end && *q == '"' &&
                    !gh_json_decode_string(q + 1, seg_end, r->language,
                                           sizeof(r->language)))
                    r->language[0] = '\0';
            }
            count++;
        }
        if (!next)
            break;
        seg = next;
    }
    return count;
}

// ---------------------------------------------------------------- url encode

// Percent-encode everything except [A-Za-z0-9-._~] (uppercase hex).
// Truncation never splits a %XX triplet; NULL input gives "".
static void url_encode(const char* in, char* out, size_t out_size) {
    if (!out || !out_size)
        return;
    out[0] = '\0';
    if (!in)
        return;
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; in[i]; i++) {
        unsigned char c = (unsigned char)in[i];
        if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            if (j + 2 > out_size)
                break;
            out[j++] = (char)c;
        } else {
            if (j + 4 > out_size)
                break;
            out[j++] = '%';
            out[j++] = hex[c >> 4];
            out[j++] = hex[c & 0x0F];
        }
    }
    out[j] = '\0';
}

// ------------------------------------------------------- list scrolling
//
// Ported from hen-switcher v0.1.6 (logic.h ListView). A selectable
// list longer than the screen: sel is the selected index, top is
// the first visible index, page is how many rows fit. Movement
// wraps around; the window snaps so the selection is visible
// after a wrap.

typedef struct {
    int sel;
    int top;
} ListView;

static inline void list_view_init(ListView* v) {
    v->sel = 0;
    v->top = 0;
}

// Keep sel inside [0, count) and top so sel is visible and the
// window does not scroll past the end. Safe for count <= 0.
static inline void list_view_clamp(ListView* v, int count, int page) {
    if (page < 1)
        page = 1;
    if (count <= 0) {
        v->sel = 0;
        v->top = 0;
        return;
    }
    if (v->sel < 0)
        v->sel = 0;
    if (v->sel >= count)
        v->sel = count - 1;
    if (v->top > v->sel)
        v->top = v->sel;
    if (v->top < v->sel - page + 1)
        v->top = v->sel - page + 1;
    int max_top = count > page ? count - page : 0;
    if (v->top > max_top)
        v->top = max_top;
    if (v->top < 0)
        v->top = 0;
}

// Move the selection by delta (usually +-1), wrapping at both ends.
static inline void list_view_move(ListView* v, int count, int page,
                                  int delta) {
    if (count <= 0) {
        v->sel = 0;
        v->top = 0;
        return;
    }
    int sel = (v->sel + delta) % count;
    if (sel < 0)
        sel += count;
    v->sel = sel;
    list_view_clamp(v, count, page);
}

// Scrollbar thumb geometry inside a track of track_h pixels.
// When everything fits, the thumb fills the track.
static inline void list_scrollbar(int count, int page, int top,
                                  int track_h, int* thumb_y,
                                  int* thumb_h) {
    if (count <= page || count <= 0 || track_h <= 0) {
        *thumb_y = 0;
        *thumb_h = track_h > 0 ? track_h : 0;
        return;
    }
    int h = track_h * page / count;
    if (h < 24)
        h = 24;
    if (h > track_h)
        h = track_h;
    int max_top = count - page;
    if (top < 0)
        top = 0;
    if (top > max_top)
        top = max_top;
    *thumb_h = h;
    *thumb_y = max_top > 0 ? (track_h - h) * top / max_top : 0;
}

// ------------------------------------------------------------- marquee
//
// Horizontal scrolling for the selected list row when its text is
// wider than the row. Pure timing/offset logic: the caller feeds
// elapsed milliseconds since the selection settled plus the text
// and available widths measured with the real font atlas, and
// draws the text shifted left by `offset` pixels, clipped to the
// row. Cycle: rest at the start (ellipsis form, scrolling=false)
// for MARQUEE_DELAY_MS, scroll to the end at
// MARQUEE_SPEED_PX_PER_SEC, pause MARQUEE_PAUSE_MS with the end
// visible, scroll back at the same speed, then rest again.
// Text that fits never scrolls (offset 0, scrolling=false).

#define MARQUEE_DELAY_MS 800
#define MARQUEE_PAUSE_MS 600
#define MARQUEE_SPEED_PX_PER_SEC 110

typedef struct {
    int offset;     // pixels to shift the text left
    bool scrolling; // false during the start rest (draw ellipsis)
} MarqueeState;

static inline int marquee_max_offset(int text_w, int avail_w) {
    return text_w > avail_w ? text_w - avail_w : 0;
}

// Milliseconds for one scroll leg (start->end or end->start).
static inline int marquee_scroll_ms(int text_w, int avail_w) {
    int max_off = marquee_max_offset(text_w, avail_w);
    if (max_off <= 0)
        return 0;
    return (max_off * 1000 + MARQUEE_SPEED_PX_PER_SEC - 1) /
           MARQUEE_SPEED_PX_PER_SEC;
}

// Full cycle length, or 0 when the text fits.
static inline int marquee_cycle_ms(int text_w, int avail_w) {
    int scroll = marquee_scroll_ms(text_w, avail_w);
    if (scroll <= 0)
        return 0;
    return MARQUEE_DELAY_MS + scroll + MARQUEE_PAUSE_MS + scroll;
}

static inline MarqueeState marquee_eval(long long elapsed_ms,
                                        int text_w, int avail_w) {
    MarqueeState st = { 0, false };
    int max_off = marquee_max_offset(text_w, avail_w);
    int scroll = marquee_scroll_ms(text_w, avail_w);
    if (max_off <= 0 || scroll <= 0)
        return st;
    long long cycle = marquee_cycle_ms(text_w, avail_w);
    long long t = elapsed_ms % cycle;
    if (t < 0)
        t += cycle;
    if (t < MARQUEE_DELAY_MS)
        return st; // rest: ellipsis form
    t -= MARQUEE_DELAY_MS;
    st.scrolling = true;
    if (t < scroll) {
        st.offset = (int)((long long)max_off * t / scroll);
        return st;
    }
    t -= scroll;
    if (t < MARQUEE_PAUSE_MS) {
        st.offset = max_off; // end visible
        return st;
    }
    t -= MARQUEE_PAUSE_MS;
    st.offset = max_off - (int)((long long)max_off * t / scroll);
    if (st.offset < 0)
        st.offset = 0;
    return st;
}

// ------------------------------------------------- backup cap / safety
//
// Backups live at sdmc:/switch/gh-updater-backup/<tool-id>/<ver>/
// (legacy nx2-flow backups: sdmc:/switch/nx2-flow-updater-backup/
// <ver>/). The per-tool cap (0 = unlimited, the default) keeps
// the newest backup of each tool exempt and uncounted, plus up
// to `cap` older ones; anything beyond is pruned oldest first.
// An entry flagged exempt (e.g. the backup just used for the
// update that triggered pruning) is likewise never deleted and
// does not count.

#define BACKUP_CAP_MARKER "# gh-updater: backup_cap="

static inline bool backup_cap_value_valid(int cap) {
    return cap == 0 || cap == 3 || cap == 5 || cap == 10;
}

// The cap values the UI cycles through (0 = unlimited).
static inline int backup_cap_next_value(int cap) {
    switch (cap) {
    case 0: return 3;
    case 3: return 5;
    case 5: return 10;
    default: return 0;
    }
}

// Read the cap setting from tools.txt text (last valid line wins;
// missing/invalid = 0 unlimited).
static inline int parse_backup_cap_setting(const char* text) {
    int cap = 0;
    const char* scan = text;
    const char* hit;
    while ((hit = strstr(scan, BACKUP_CAP_MARKER)) != NULL) {
        const char* value = hit + strlen(BACKUP_CAP_MARKER);
        char* end = NULL;
        long v = strtol(value, &end, 10);
        if (end != value && backup_cap_value_valid((int)v))
            cap = (int)v;
        scan = value;
    }
    return cap;
}

typedef struct {
    char tool[64];   // tool id (legacy backups count as nx2-flow)
    long long mtime; // backup folder mtime; larger = newer
    bool exempt;     // caller-flagged: never pruned, not counted
} BackupCapItem;

// Fill delete_flags[i] for each item. Returns how many to delete.
// The newest item of each tool (largest mtime; ties keep the
// earlier-listed one) is exempt and does not count toward cap.
static inline int backup_cap_prune_select(const BackupCapItem* items,
                                          int count, int cap,
                                          bool* delete_flags) {
    for (int i = 0; i < count; i++)
        delete_flags[i] = false;
    if (cap <= 0 || count <= 0)
        return 0;
    // Is item i the newest of its tool?
    // (Computed inline per item; counts are small.)
    int to_delete = 0;
    for (int i = 0; i < count; i++) {
        if (items[i].exempt)
            continue;
        bool newest = true;
        for (int j = 0; j < count; j++) {
            if (j == i || strcmp(items[j].tool, items[i].tool) != 0)
                continue;
            if (items[j].mtime > items[i].mtime ||
                (items[j].mtime == items[i].mtime && j < i)) {
                newest = false;
                break;
            }
        }
        if (newest)
            continue;
        // Rank among counted (non-exempt, non-newest) entries of
        // the same tool, newest first; ties keep earlier-listed.
        int rank = 0;
        for (int j = 0; j < count; j++) {
            if (j == i || items[j].exempt ||
                strcmp(items[j].tool, items[i].tool) != 0)
                continue;
            bool j_newest = true;
            for (int k = 0; k < count; k++) {
                if (k == j ||
                    strcmp(items[k].tool, items[j].tool) != 0)
                    continue;
                if (items[k].mtime > items[j].mtime ||
                    (items[k].mtime == items[j].mtime && k < j)) {
                    j_newest = false;
                    break;
                }
            }
            if (j_newest)
                continue;
            if (items[j].mtime > items[i].mtime ||
                (items[j].mtime == items[i].mtime && j < i))
                rank++;
        }
        if (rank >= cap) {
            delete_flags[i] = true;
            to_delete++;
        }
    }
    return to_delete;
}

// A deletable backup path: exactly one backup folder under one
// of the two backup roots --
//   sdmc:/switch/gh-updater-backup/<tool>/<version>
//   sdmc:/switch/nx2-flow-updater-backup/<version>
// Components must be single, non-empty, not "." / "..", with no
// backslash or extra colon. The roots themselves, deeper paths
// and anything outside are refused.
static inline bool backup_component_ok(const char* p, size_t len) {
    if (len == 0)
        return false;
    if ((len == 1 && p[0] == '.') ||
        (len == 2 && p[0] == '.' && p[1] == '.'))
        return false;
    for (size_t i = 0; i < len; i++)
        if (p[i] == '\\' || p[i] == ':' || p[i] == '/')
            return false;
    return true;
}

static inline bool backup_path_ok(const char* path) {
    if (!path)
        return false;
    static const char* roots[] = {
        "sdmc:/switch/gh-updater-backup/",
        "sdmc:/switch/nx2-flow-updater-backup/",
    };
    static const int depths[] = { 2, 1 }; // components below root
    for (int r = 0; r < 2; r++) {
        size_t root_len = strlen(roots[r]);
        if (strncmp(path, roots[r], root_len) != 0)
            continue;
        const char* p = path + root_len;
        int components = 0;
        while (*p) {
            const char* slash = strchr(p, '/');
            size_t len = slash ? (size_t)(slash - p) : strlen(p);
            if (!backup_component_ok(p, len))
                return false;
            components++;
            if (!slash)
                break;
            p = slash + 1;
            if (!*p)
                return false; // trailing slash
        }
        return components == depths[r];
    }
    return false;
}

// ------------------------------------------------------------ filer
//
// SD file manager path safety, ported from hen-switcher v0.1.8
// with gh-updater's own folder as the protected self path. All
// filer paths are absolute "sdmc:/..." with no trailing slash
// (except the root "sdmc:/" itself). The live kaiHEN set,
// hbmenu.nro and sdmc:/switch/gh-updater are protected: with
// protection ON (default) delete/move/rename of those, and copy
// destinations inside them, are refused; with it OFF each such
// operation needs a strong confirmation naming the path.
// Copying *from* a protected path is always allowed. /switch and
// kaihen-adjacent paths get a strong warning either way.

#define FILER_PROTECT_MARKER "# gh-updater: filer_protect="

// Read the protection setting from tools.txt text (last valid
// line wins; missing/invalid = 1, protection ON).
static inline int parse_filer_protect_setting(const char* text) {
    int protect = 1;
    const char* scan = text;
    const char* hit;
    while ((hit = strstr(scan, FILER_PROTECT_MARKER)) != NULL) {
        const char* value = hit + strlen(FILER_PROTECT_MARKER);
        if (strncasecmp(value, "off", 3) == 0)
            protect = 0;
        else if (strncasecmp(value, "on", 2) == 0)
            protect = 1;
        scan = value;
    }
    return protect;
}

static inline bool filer_path_ok(const char* path) {
    if (!path || strncmp(path, "sdmc:/", 6) != 0)
        return false;
    if (strchr(path, '\\'))
        return false;
    if (strstr(path, "//"))
        return false;
    // No "." or ".." components.
    const char* p = path + 6;
    while (*p) {
        const char* slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if ((len == 1 && p[0] == '.') ||
            (len == 2 && p[0] == '.' && p[1] == '.'))
            return false;
        if (!slash)
            break;
        p = slash + 1;
        if (!*p)
            return false; // trailing slash (root "sdmc:/" ends the
                          // loop before this: p starts at NUL)
    }
    return true;
}

// path == base, or path is under base/ (both filer-normalized).
static inline bool filer_at_or_under(const char* path,
                                     const char* base) {
    size_t blen = strlen(base);
    if (strncmp(path, base, blen) != 0)
        return false;
    return path[blen] == '\0' || path[blen] == '/';
}

static inline bool filer_protected(const char* path) {
    if (!filer_path_ok(path))
        return true; // malformed: treat as untouchable
    if (strcmp(path, "sdmc:/") == 0)
        return true;
    if (filer_at_or_under(path, "sdmc:/kaihen"))
        return true;
    if (strcmp(path, "sdmc:/hbmenu.nro") == 0)
        return true;
    if (filer_at_or_under(path, "sdmc:/switch/gh-updater"))
        return true;
    return false;
}

// Not protected, but touching it can break other homebrew or the
// rollback path: warn strongly before delete/move/rename.
static inline bool filer_warn_path(const char* path) {
    if (!filer_path_ok(path) || filer_protected(path))
        return false;
    if (filer_at_or_under(path, "sdmc:/switch"))
        return true;
    if (strncmp(path, "sdmc:/kaihen.prev-", 18) == 0 ||
        strncmp(path, "sdmc:/hbmenu.prev-", 18) == 0)
        return true;
    if (strncmp(path, "sdmc:/kaihen.", 13) == 0 ||
        strncmp(path, "sdmc:/hbmenu.", 13) == 0)
        return true;
    return false;
}

// A single new name (rename target / new folder): one component,
// FAT-safe characters only.
static inline bool filer_name_ok(const char* name) {
    if (!name || !name[0])
        return false;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return false;
    size_t len = strlen(name);
    if (len > 200)
        return false;
    if (name[len - 1] == '.' || name[len - 1] == ' ')
        return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == '/' || c == '\\' || c == ':' ||
            c == '*' || c == '?' || c == '"' || c == '<' ||
            c == '>' || c == '|')
            return false;
    }
    return true;
}

// True when child is parent itself or inside parent (moving a
// folder into itself must be refused).
static inline bool filer_within(const char* parent,
                                const char* child) {
    return filer_at_or_under(child, parent);
}

// Filer list order: folders first, then name (case-insensitive).
static inline int filer_sort_cmp(bool a_dir, const char* a_name,
                                 bool b_dir, const char* b_name) {
    if (a_dir != b_dir)
        return a_dir ? -1 : 1;
    const char* a = a_name ? a_name : "";
    const char* b = b_name ? b_name : "";
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return ca < cb ? -1 : 1;
        a++;
        b++;
    }
    if (*a == *b)
        return 0;
    return *a ? 1 : -1;
}

#endif
