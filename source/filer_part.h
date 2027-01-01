// filer_part.h - SD file manager (v1.0.5), included once from
// main.c after the GUI helpers. Browse sdmc:/, rename / copy /
// move / delete / create folder. Ported from hen-switcher
// v0.1.8's filer, adapted to gh-updater's GUI (top bar, footer
// hints, marquee rows, string table) and protection set.
//
// Safety: paths are confined to sdmc:/ (logic.h filer_* checks).
// The live /kaihen tree, /hbmenu.nro and /switch/gh-updater
// itself are protected: with protection ON (default, tools.txt
// "# gh-updater: filer_protect=on") delete/move/rename of those
// and copy/move/rename/new-folder destinations inside them are
// refused; with it OFF each such operation still needs a strong
// confirmation naming the path. Copying *from* a protected path
// is always allowed. /switch and kaihen-adjacent paths always
// warn. Overwrites always confirm. Copy checks free space.
// The updater's own install logic is separate and still never
// writes kaihen/ or nx2-flow/compat/; this screen only does
// what the user explicitly picks here.
#ifndef GH_UPDATER_FILER_PART_H
#define GH_UPDATER_FILER_PART_H

#define FILER_MAX_ENTRIES 2048
#define FILER_PATH_MAX 512
#define FILER_PAGE 6
#define FILER_LIST_Y 392
#define FILER_ROW_H 88

typedef struct {
    char name[256];
    bool is_dir;
    unsigned long long size;
    time_t mtime;
} FilerEntry;

static bool filer_path_exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static bool filer_path_is_dir(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool filer_free_space_bytes(unsigned long long* out) {
    FsFileSystem* fs = fsdevGetDeviceFileSystem("sdmc");
    if (!fs)
        return false;
    s64 free_bytes = 0;
    Result rc = fsFsGetFreeSpace(fs, "/", &free_bytes);
    if (R_FAILED(rc) || free_bytes < 0) {
        log_line("filer: free space query failed rc=0x%x", rc);
        return false;
    }
    *out = (unsigned long long)free_bytes;
    return true;
}

static int filer_entry_cmp(const void* a, const void* b) {
    const FilerEntry* ea = (const FilerEntry*)a;
    const FilerEntry* eb = (const FilerEntry*)b;
    return filer_sort_cmp(ea->is_dir, ea->name, eb->is_dir, eb->name);
}

// List one folder, folders first then name. Returns count, or -1
// when the folder cannot be opened. *truncated: more entries
// existed than FILER_MAX_ENTRIES.
static int filer_scan(const char* dir, FilerEntry* out,
                      bool* truncated) {
    *truncated = false;
    DIR* d = opendir(dir);
    if (!d)
        return -1;
    int count = 0;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 ||
            strcmp(e->d_name, "..") == 0)
            continue;
        if (count >= FILER_MAX_ENTRIES) {
            *truncated = true;
            break;
        }
        char full[FILER_PATH_MAX];
        if (snprintf(full, sizeof(full), "%s%s%s", dir,
                     strcmp(dir, "sdmc:/") == 0 ? "" : "/",
                     e->d_name) >= (int)sizeof(full))
            continue;
        struct stat st;
        if (stat(full, &st) != 0)
            continue;
        FilerEntry* fe = &out[count];
        memset(fe, 0, sizeof(*fe));
        snprintf(fe->name, sizeof(fe->name), "%s", e->d_name);
        fe->is_dir = S_ISDIR(st.st_mode);
        fe->size = fe->is_dir ? 0 : (unsigned long long)st.st_size;
        fe->mtime = st.st_mtime;
        count++;
    }
    closedir(d);
    qsort(out, (size_t)count, sizeof(FilerEntry), filer_entry_cmp);
    return count;
}

static void filer_join(char* out, size_t out_size, const char* dir,
                       const char* name) {
    int n = snprintf(out, out_size, "%s%s%s", dir,
                     strcmp(dir, "sdmc:/") == 0 ? "" : "/", name);
    if (n < 0 || n >= (int)out_size)
        out[0] = '\0'; // too long: fails every later path check
}

static void filer_parent(char* out, size_t out_size,
                         const char* dir) {
    snprintf(out, out_size, "%s", dir);
    if (strcmp(out, "sdmc:/") == 0)
        return;
    char* slash = strrchr(out, '/');
    if (!slash || slash == out + 5) // "sdmc:/x" -> root
        snprintf(out, out_size, "sdmc:/");
    else
        *slash = '\0';
}

static void filer_format_size(char* out, size_t out_size,
                              unsigned long long size) {
    if (size < 1024)
        snprintf(out, out_size, "%llu B", size);
    else if (size < 1024ull * 1024)
        snprintf(out, out_size, "%.1f KB", size / 1024.0);
    else if (size < 1024ull * 1024 * 1024)
        snprintf(out, out_size, "%.1f MB", size / 1048576.0);
    else
        snprintf(out, out_size, "%.2f GB", size / 1073741824.0);
}

static void filer_format_date(char* out, size_t out_size,
                              time_t mtime) {
    struct tm tmv;
    localtime_r(&mtime, &tmv);
    snprintf(out, out_size, "%04d-%02d-%02d %02d:%02d",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min);
}

// Total size + file count under a path (file or folder).
static void filer_tree_stats(const char* path,
                             unsigned long long* bytes, int* files) {
    struct stat st;
    if (stat(path, &st) != 0)
        return;
    if (!S_ISDIR(st.st_mode)) {
        *bytes += (unsigned long long)st.st_size;
        (*files)++;
        return;
    }
    DIR* d = opendir(path);
    if (!d)
        return;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 ||
            strcmp(e->d_name, "..") == 0)
            continue;
        char full[FILER_PATH_MAX];
        filer_join(full, sizeof(full), path, e->d_name);
        if (full[0])
            filer_tree_stats(full, bytes, files);
    }
    closedir(d);
}

// Recursive delete confined to sdmc:/; refuses the root itself.
// Caller has already done protection/warn/confirm checks (the
// backup manager additionally validates backup_path_ok first).
static bool filer_delete_tree(const char* path) {
    if (!filer_path_ok(path) || strcmp(path, "sdmc:/") == 0)
        return false;
    struct stat st;
    if (stat(path, &st) != 0)
        return false;
    if (!S_ISDIR(st.st_mode))
        return unlink(path) == 0;
    DIR* d = opendir(path);
    if (!d)
        return false;
    bool ok = true;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 ||
            strcmp(e->d_name, "..") == 0)
            continue;
        if (strchr(e->d_name, '/') || strchr(e->d_name, '\\')) {
            ok = false;
            continue;
        }
        char full[FILER_PATH_MAX];
        filer_join(full, sizeof(full), path, e->d_name);
        if (!full[0] || !filer_delete_tree(full))
            ok = false;
    }
    closedir(d);
    if (rmdir(path) != 0)
        ok = false;
    return ok;
}

static unsigned long long g_filer_copy_done, g_filer_copy_total;

static void filer_progress_draw(void) {
    g_progress_done = (long long)g_filer_copy_done;
    g_progress_total = (long long)g_filer_copy_total;
    gui_render_status();
}

static bool filer_copy_file(const char* src, const char* dest) {
    FILE* in = fopen(src, "rb");
    if (!in)
        return false;
    char tmp[FILER_PATH_MAX + 16];
    snprintf(tmp, sizeof(tmp), "%s.ghtmp", dest);
    FILE* out = fopen(tmp, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    static unsigned char buf[IO_BUF_SIZE];
    size_t n;
    bool ok = true;
    unsigned long long last_draw = 0;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
        g_filer_copy_done += n;
        if (g_filer_copy_done - last_draw >= 4ull * 1024 * 1024) {
            last_draw = g_filer_copy_done;
            filer_progress_draw();
        }
    }
    if (ferror(in))
        ok = false;
    fclose(in);
    if (fclose(out) != 0)
        ok = false;
    if (!ok) {
        unlink(tmp);
        return false;
    }
    // Destination existence was confirmed by the caller.
    if (filer_path_exists(dest) && !filer_delete_tree(dest)) {
        unlink(tmp);
        return false;
    }
    if (rename(tmp, dest) != 0) {
        unlink(tmp);
        return false;
    }
    return true;
}

static bool filer_copy_tree(const char* src, const char* dest) {
    struct stat st;
    if (stat(src, &st) != 0)
        return false;
    if (!S_ISDIR(st.st_mode))
        return filer_copy_file(src, dest);
    if (mkdir(dest, 0777) != 0 && errno != EEXIST)
        return false;
    DIR* d = opendir(src);
    if (!d)
        return false;
    bool ok = true;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 ||
            strcmp(e->d_name, "..") == 0)
            continue;
        char s[FILER_PATH_MAX], t[FILER_PATH_MAX];
        filer_join(s, sizeof(s), src, e->d_name);
        filer_join(t, sizeof(t), dest, e->d_name);
        if (!s[0] || !t[0] || !filer_copy_tree(s, t))
            ok = false;
    }
    closedir(d);
    return ok;
}

// Gate for delete/move/rename of `path`. Returns true when the
// operation may proceed (after any needed confirmation).
static bool filer_gate(const char* path) {
    if (!filer_path_ok(path) || strcmp(path, "sdmc:/") == 0)
        return false;
    if (filer_protected(path)) {
        if (g_filer_protect) {
            gui_message(T(STR_162), T(STR_183));
            return false;
        }
        char body[1024];
        snprintf(body, sizeof(body), "%s\n\n%s", path, T(STR_198));
        return gui_confirm(T(STR_162), body, T(STR_041));
    }
    if (filer_warn_path(path)) {
        char body[1024];
        snprintf(body, sizeof(body), "%s\n\n%s", path, T(STR_184));
        return gui_confirm(T(STR_162), body, T(STR_041));
    }
    return true;
}

// Gate for a destination path (copy/move/rename target, new
// folder). Protected destinations are refused while protection
// is ON and strongly confirmed (naming the path) while OFF.
static bool filer_gate_dest(const char* dest) {
    if (!filer_path_ok(dest) || strcmp(dest, "sdmc:/") == 0)
        return false;
    if (!filer_protected(dest))
        return true;
    if (g_filer_protect) {
        gui_message(T(STR_162), T(STR_183));
        return false;
    }
    char body[1024];
    snprintf(body, sizeof(body), "%s\n\n%s", dest, T(STR_198));
    return gui_confirm(T(STR_162), body, T(STR_041));
}

// Destination folder picker for copy/move. Starts at `start`;
// A opens a folder, X chooses the current folder, B goes up /
// cancels at the root. Returns false on cancel.
static bool filer_pick_dest(const char* start, char* out,
                            size_t out_size) {
    static FilerEntry entries[FILER_MAX_ENTRIES];
    char dir[FILER_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", start);
    ListView view;
    list_view_init(&view);
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    for (;;) {
        if (!appletMainLoop())
            return false;
        bool truncated = false;
        int count = filer_scan(dir, entries, &truncated);
        if (count < 0)
            count = 0;
        // Folders only in the picker.
        int dirs = 0;
        for (int i = 0; i < count; i++)
            if (entries[i].is_dir)
                entries[dirs++] = entries[i];
        count = dirs;
        list_view_clamp(&view, count, FILER_PAGE);
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_B) {
            if (strcmp(dir, "sdmc:/") == 0)
                return false;
            char parent[FILER_PATH_MAX];
            filer_parent(parent, sizeof(parent), dir);
            snprintf(dir, sizeof(dir), "%s", parent);
            list_view_init(&view);
            continue;
        }
        if (in.nav_dir)
            list_view_move(&view, count, FILER_PAGE, in.nav_dir);
        if (in.down & HidNpadButton_X) {
            snprintf(out, out_size, "%s", dir);
            return true;
        }
        int chosen = -1;
        if ((in.down & HidNpadButton_A) && count > 0)
            chosen = view.sel;
        if (in.tapped) {
            int row = (in.tap_y - FILER_LIST_Y) / FILER_ROW_H;
            int idx = view.top + row;
            if (in.tap_y >= FILER_LIST_Y && row >= 0 &&
                row < FILER_PAGE && idx >= 0 && idx < count) {
                if (idx == view.sel)
                    chosen = idx;
                else
                    view.sel = idx;
            }
        }
        list_view_clamp(&view, count, FILER_PAGE);
        long long elapsed = count > 0
            ? marquee_clock_ms(&clock, view.sel,
                               entries[view.sel].name)
            : 0;
        if (!gui_begin())
            continue;
        gui_topbar(-1);
        gui_text(72, 272, 42, COL_TEXT, T(STR_181));
        gui_text_clip(72, 336, 28, COL_SUB, dir, 1400);
        gui_list_position(GUI_W - 72, 336, count, view.sel);
        if (count == 0)
            gui_text(72, FILER_LIST_Y + 20, 32, COL_SUB,
                     T(STR_193));
        for (int i = view.top;
             i < count && i < view.top + FILER_PAGE; i++) {
            int y = FILER_LIST_Y + (i - view.top) * FILER_ROW_H;
            bool focus = i == view.sel;
            gui_round_rect(72, y, GUI_W - 144, FILER_ROW_H - 14,
                           20, focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144,
                                  FILER_ROW_H - 14, 20,
                                  COL_ACCENT2);
            gui_text_marquee(116, y + 20, 32, COL_TEXT,
                             entries[i].name, 1300, focus, elapsed);
            gui_badge(GUI_W - 72 - 300, y + 18, T(STR_192),
                      COL_BLUE, COL_BLACK);
        }
        gui_list_scrollbar(FILER_LIST_Y,
                           FILER_PAGE * FILER_ROW_H - 14, count,
                           FILER_PAGE, view.top);
        const char* hints[][2] = {
            { "A", T(STR_217) }, { "X", T(STR_182) },
            { "B", T(STR_211) },
        };
        gui_footer(hints, 3);
        gui_end();
        if (chosen >= 0 && chosen < count) {
            char next[FILER_PATH_MAX];
            filer_join(next, sizeof(next), dir,
                       entries[chosen].name);
            if (filer_path_ok(next)) {
                snprintf(dir, sizeof(dir), "%s", next);
                list_view_init(&view);
            }
        }
    }
}

// Copy or move src (file or folder) into dest_dir. Handles
// overwrite confirm, free-space check, progress, and
// same-folder / into-itself refusals. The caller has already
// gated the source for move (copy sources need no gate); the
// destination is gated here.
static bool filer_copy_or_move(const char* src, const char* name,
                               const char* dest_dir, bool move) {
    char dest[FILER_PATH_MAX];
    filer_join(dest, sizeof(dest), dest_dir, name);
    if (!dest[0] || strcmp(dest, src) == 0) {
        gui_message(T(STR_162), T(STR_209));
        return false;
    }
    if (filer_path_is_dir(src) && filer_within(src, dest)) {
        gui_message(T(STR_162), T(STR_209));
        log_line("filer: refused move/copy into itself: %s -> %s",
                 src, dest);
        return false;
    }
    if (!filer_gate_dest(dest))
        return false;
    bool dest_exists = filer_path_exists(dest);
    if (dest_exists) {
        char body[1024];
        snprintf(body, sizeof(body), "%s\n\n%s", dest, T(STR_185));
        if (!gui_confirm(T(STR_162), body, T(STR_041)))
            return false;
    }
    unsigned long long bytes = 0;
    int files = 0;
    filer_tree_stats(src, &bytes, &files);
    // Copy always needs the space; move needs it when it cannot
    // be a plain rename (destination exists -> copy + delete).
    if (!move || dest_exists) {
        unsigned long long free_bytes = 0;
        if (filer_free_space_bytes(&free_bytes) &&
            bytes > free_bytes) {
            char body[512], need[64], have[64];
            filer_format_size(need, sizeof(need), bytes);
            filer_format_size(have, sizeof(have), free_bytes);
            snprintf(body, sizeof(body), T(STR_210), need, have);
            gui_message(T(STR_162), body);
            return false;
        }
    }
    log_line("filer: %s %s -> %s (%llu bytes, %d files)",
             move ? "move" : "copy", src, dest, bytes, files);
    // Fast path: rename within the card.
    if (move && !dest_exists && rename(src, dest) == 0)
        return true;
    snprintf(g_status_text, sizeof(g_status_text),
             move ? T(STR_207) : T(STR_206), name);
    g_progress_start_tick = armGetSystemTick();
    g_filer_copy_done = 0;
    g_filer_copy_total = bytes;
    filer_progress_draw();
    bool ok = filer_copy_tree(src, dest);
    if (ok && move)
        ok = filer_delete_tree(src);
    g_progress_done = -1;
    g_progress_total = -1;
    log_line("filer: %s %s", move ? "move" : "copy",
             ok ? "complete" : "FAILED");
    return ok;
}

// Operations menu for one entry. Returns true when the listing
// should be refreshed.
static bool filer_ops(const char* dir, const FilerEntry* e) {
    char path[FILER_PATH_MAX];
    filer_join(path, sizeof(path), dir, e->name);
    static const int op_ids[] = { STR_177, STR_178, STR_179,
                                  STR_067 };
    int sel = 0;
    for (;;) {
        if (!appletMainLoop())
            return false;
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_B)
            return false;
        if (in.nav_dir)
            sel = (sel + in.nav_dir + 4) % 4;
        int chosen = -1;
        if (in.down & HidNpadButton_A)
            chosen = sel;
        if (!gui_begin())
            continue;
        gui_topbar(-1);
        gui_text(72, 272, 42, COL_TEXT, T(STR_176));
        gui_text_clip(72, 336, 28, COL_SUB, path, GUI_W - 144);
        for (int i = 0; i < 4; i++) {
            int y = 400 + i * 96;
            bool focus = i == sel;
            gui_round_rect(72, y, GUI_W - 144, 82, 20,
                           focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144, 82, 20,
                                  COL_ACCENT2);
            gui_text(116, y + 22, 32,
                     i == 3 ? COL_ACCENT2 : COL_TEXT,
                     T(op_ids[i]));
            if (gui_tap_in(&in, 72, y, GUI_W - 144, 82))
                chosen = i;
        }
        const char* hints[][2] = {
            { "A", T(STR_041) }, { "B", T(STR_033) },
        };
        gui_footer(hints, 2);
        gui_end();
        if (chosen < 0)
            continue;
        // Copy may read from protected paths; the other
        // operations are gated on the source.
        if (chosen != 1 && !filer_gate(path))
            return false;
        bool ok = false;
        if (chosen == 0) { // rename (swkbd first, built-in fallback)
            char new_name[256] = {0};
            if (!gui_text_input(T(STR_189), e->name, e->name,
                                new_name, sizeof(new_name)))
                return false;
            if (!filer_name_ok(new_name)) {
                gui_message(T(STR_162), T(STR_208));
                return false;
            }
            if (strcmp(new_name, e->name) == 0)
                return false;
            char dest[FILER_PATH_MAX];
            filer_join(dest, sizeof(dest), dir, new_name);
            if (!filer_gate_dest(dest))
                return false;
            if (filer_path_exists(dest)) {
                gui_message(T(STR_162), T(STR_186));
                return false;
            }
            log_line("filer: rename %s -> %s", path, dest);
            ok = rename(path, dest) == 0;
        } else if (chosen == 1 || chosen == 2) { // copy / move
            char dest_dir[FILER_PATH_MAX];
            if (!filer_pick_dest(dir, dest_dir, sizeof(dest_dir)))
                return false;
            ok = filer_copy_or_move(path, e->name, dest_dir,
                                    chosen == 2);
        } else { // delete
            unsigned long long bytes = 0;
            int files = 0;
            filer_tree_stats(path, &bytes, &files);
            char size[64], files_s[64], body[1200];
            filer_format_size(size, sizeof(size), bytes);
            snprintf(files_s, sizeof(files_s), T(STR_203), files);
            snprintf(body, sizeof(body), "%s\n%s / %s\n\n%s",
                     path, size, files_s, T(STR_205));
            if (!gui_confirm(T(STR_204), body, T(STR_067)))
                return false;
            log_line("filer: delete %s (%llu bytes)", path, bytes);
            ok = filer_delete_tree(path);
        }
        gui_message(T(STR_162), ok ? T(STR_187) : T(STR_188));
        return true;
    }
}

// Protection toggle (Minus in the filer). Turning it OFF needs
// a strong confirm; the choice persists in tools.txt.
static void filer_protect_toggle(void) {
    if (g_filer_protect) {
        if (!gui_confirm(T(STR_194), T(STR_197), T(STR_041)))
            return;
    }
    g_filer_protect = !g_filer_protect;
    persist_setting(g_filer_protect ? "filer_protect=on"
                                    : "filer_protect=off");
    log_line("filer protection set to %s",
             g_filer_protect ? "on" : "off");
}

static void filer_screen(void) {
    static FilerEntry entries[FILER_MAX_ENTRIES];
    char dir[FILER_PATH_MAX] = "sdmc:/";
    ListView view;
    list_view_init(&view);
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    for (;;) {
        if (!appletMainLoop())
            return;
        bool truncated = false;
        int count = filer_scan(dir, entries, &truncated);
        if (count < 0)
            count = 0;
        list_view_clamp(&view, count, FILER_PAGE);
        GuiInput in = gui_poll();
        if (in.down & HidNpadButton_B) {
            if (strcmp(dir, "sdmc:/") == 0)
                return;
            char parent[FILER_PATH_MAX];
            filer_parent(parent, sizeof(parent), dir);
            snprintf(dir, sizeof(dir), "%s", parent);
            list_view_init(&view);
            continue;
        }
        if (in.down & HidNpadButton_Minus) {
            filer_protect_toggle();
            continue;
        }
        if (in.nav_dir)
            list_view_move(&view, count, FILER_PAGE, in.nav_dir);
        int chosen = -1;
        bool ops = false, new_folder = false;
        if ((in.down & HidNpadButton_A) && count > 0)
            chosen = view.sel;
        if ((in.down & HidNpadButton_X) && count > 0)
            ops = true;
        if (in.down & HidNpadButton_Y)
            new_folder = true;
        if (in.tapped) {
            int row = (in.tap_y - FILER_LIST_Y) / FILER_ROW_H;
            int idx = view.top + row;
            if (in.tap_y >= FILER_LIST_Y && row >= 0 &&
                row < FILER_PAGE && idx >= 0 && idx < count) {
                if (idx == view.sel)
                    chosen = idx;
                else
                    view.sel = idx;
            }
        }
        list_view_clamp(&view, count, FILER_PAGE);
        long long elapsed = count > 0
            ? marquee_clock_ms(&clock, view.sel,
                               entries[view.sel].name)
            : 0;
        if (!gui_begin())
            continue;
        gui_topbar(-1);
        gui_text(72, 272, 42, COL_TEXT, T(STR_162));
        // Protection state badge, right of the title.
        const char* prot = g_filer_protect ? T(STR_195)
                                           : T(STR_196);
        int prot_w = gui_text_width(prot, 24) + 36;
        gui_badge(GUI_W - 72 - prot_w, 276, prot,
                  g_filer_protect ? COL_GREEN : COL_ACCENT,
                  g_filer_protect ? COL_BLACK : COL_WHITE);
        gui_text_clip(72, 336, 28, COL_SUB, dir, 1100);
        unsigned long long free_bytes = 0;
        if (filer_free_space_bytes(&free_bytes)) {
            char fbuf[128], fsize[64];
            filer_format_size(fsize, sizeof(fsize), free_bytes);
            snprintf(fbuf, sizeof(fbuf), "%s: %s", T(STR_191),
                     fsize);
            gui_text(GUI_W - 72 - gui_text_width(fbuf, 24) - 140,
                     340, 24, COL_FAINT, fbuf);
        }
        gui_list_position(GUI_W - 72, 336, count, view.sel);
        if (count == 0)
            gui_text(72, FILER_LIST_Y + 20, 32, COL_SUB,
                     T(STR_193));
        for (int i = view.top;
             i < count && i < view.top + FILER_PAGE; i++) {
            const FilerEntry* e = &entries[i];
            char sub[256], size[64], date[64];
            filer_format_date(date, sizeof(date), e->mtime);
            if (e->is_dir) {
                snprintf(sub, sizeof(sub), "%s  %s", T(STR_192),
                         date);
            } else {
                filer_format_size(size, sizeof(size), e->size);
                snprintf(sub, sizeof(sub), "%s  %s", size, date);
            }
            int y = FILER_LIST_Y + (i - view.top) * FILER_ROW_H;
            bool focus = i == view.sel;
            gui_round_rect(72, y, GUI_W - 144, FILER_ROW_H - 14,
                           20, focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144,
                                  FILER_ROW_H - 14, 20,
                                  COL_ACCENT2);
            if (filer_protected(dir) ||
                (strcmp(dir, "sdmc:/") == 0 &&
                 (strcmp(e->name, "kaihen") == 0 ||
                  strcmp(e->name, "hbmenu.nro") == 0)) ||
                (strcmp(dir, "sdmc:/switch") == 0 &&
                 strcmp(e->name, "gh-updater") == 0))
                gui_round_rect(88, y + 14, 10, FILER_ROW_H - 42,
                               5, COL_AMBER);
            gui_text_marquee(116, y + 10, 32, COL_TEXT, e->name,
                             GUI_W - 144 - 88, focus, elapsed);
            gui_text_clip(116, y + 50, 24, COL_SUB, sub,
                          GUI_W - 144 - 88);
        }
        gui_list_scrollbar(FILER_LIST_Y,
                           FILER_PAGE * FILER_ROW_H - 14, count,
                           FILER_PAGE, view.top);
        if (truncated) {
            char tbuf[128];
            snprintf(tbuf, sizeof(tbuf), T(STR_202),
                     FILER_MAX_ENTRIES);
            gui_text(72, GUI_H - 176, 24, COL_AMBER, tbuf);
        }
        const char* hints[][2] = {
            { "A", T(STR_217) }, { "X", T(STR_199) },
            { "Y", T(STR_200) }, { "−", T(STR_201) },
            { "B", T(STR_211) },
        };
        gui_footer(hints, 5);
        gui_end();

        if (new_folder) {
            char name[256] = {0};
            if (gui_text_input(T(STR_190), T(STR_190), "",
                               name, sizeof(name))) {
                if (!filer_name_ok(name)) {
                    gui_message(T(STR_162), T(STR_208));
                } else {
                    char dest[FILER_PATH_MAX];
                    filer_join(dest, sizeof(dest), dir, name);
                    if (filer_gate_dest(dest)) {
                        if (filer_path_exists(dest))
                            gui_message(T(STR_162), T(STR_186));
                        else if (mkdir(dest, 0777) == 0) {
                            log_line("filer: mkdir %s", dest);
                            gui_message(T(STR_162), T(STR_187));
                        } else
                            gui_message(T(STR_162), T(STR_188));
                    }
                }
            }
            continue;
        }
        if (ops && count > 0) {
            static FilerEntry entry_copy;
            entry_copy = entries[view.sel];
            filer_ops(dir, &entry_copy);
            continue;
        }
        if (chosen >= 0 && chosen < count) {
            if (entries[chosen].is_dir) {
                char next[FILER_PATH_MAX];
                filer_join(next, sizeof(next), dir,
                           entries[chosen].name);
                if (filer_path_ok(next)) {
                    snprintf(dir, sizeof(dir), "%s", next);
                    list_view_init(&view);
                }
            } else {
                // A / tap on a file opens its operations menu.
                static FilerEntry entry_copy;
                entry_copy = entries[chosen];
                filer_ops(dir, &entry_copy);
            }
        }
    }
}

#endif // GH_UPDATER_FILER_PART_H
