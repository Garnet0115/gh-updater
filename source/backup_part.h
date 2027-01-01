// backup_part.h - backup management screen (v1.0.5), included
// once from main.c after filer_part.h (it reuses the filer's
// tree stats / recursive delete / size formatting).
//
// Lists every backup under BACKUP_ROOT
// (sdmc:/switch/gh-updater-backup/<tool-id>/<version>/) and the
// legacy nx2-flow root (LEGACY_BACKUP_ROOT/<version>/), with
// tool name, date and size. Y/A deletes one backup after a
// confirmation naming its path and size. X cycles the per-tool
// cap (unlimited/3/5/10, default unlimited, persisted in
// tools.txt as "# gh-updater: backup_cap=<n>"); lowering the
// cap first confirms how many old backups will be deleted.
// The newest backup of each tool is always exempt from cap
// pruning and does not count toward the cap (logic.h
// backup_cap_prune_select). Pruning also runs after a
// successful update, with the backup that update just made /
// relied on additionally exempt. Deletion is strictly scoped:
// every path must pass backup_path_ok (exactly one backup
// folder under one of the two roots) before the recursive
// delete runs. Y-restore in the tool detail is unchanged.
#ifndef GH_UPDATER_BACKUP_PART_H
#define GH_UPDATER_BACKUP_PART_H

#define MAX_BACKUPS 512
#define BACKUP_PAGE 6
#define BACKUP_LIST_Y 400
#define BACKUP_ROW_H 88

typedef struct {
    char tool_id[64];
    char tool_name[128];
    char version[128];
    char path[700];
    long long mtime;
    unsigned long long size;
    bool legacy;
    bool is_newest; // newest of its tool (cap-exempt)
} BackupEntry;

static int backup_entry_cmp(const void* a, const void* b) {
    const BackupEntry* ea = (const BackupEntry*)a;
    const BackupEntry* eb = (const BackupEntry*)b;
    int c = strcasecmp(ea->tool_name, eb->tool_name);
    if (c)
        return c;
    if (ea->mtime != eb->mtime)
        return ea->mtime > eb->mtime ? -1 : 1; // newest first
    return strcmp(eb->version, ea->version);
}

static void backup_add_entry(BackupEntry* out, int* count,
                             const char* tool_id,
                             const char* version,
                             const char* path, bool legacy) {
    if (*count >= MAX_BACKUPS)
        return;
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
        return;
    BackupEntry* e = &out[*count];
    memset(e, 0, sizeof(*e));
    snprintf(e->tool_id, sizeof(e->tool_id), "%s", tool_id);
    snprintf(e->tool_name, sizeof(e->tool_name), "%s", tool_id);
    for (int i = 0; i < g_tool_count; i++) {
        if (strcmp(g_tools[i].id, tool_id) == 0) {
            snprintf(e->tool_name, sizeof(e->tool_name), "%s",
                     g_tools[i].name);
            break;
        }
    }
    snprintf(e->version, sizeof(e->version), "%s", version);
    snprintf(e->path, sizeof(e->path), "%s", path);
    e->mtime = (long long)st.st_mtime;
    e->legacy = legacy;
    unsigned long long bytes = 0;
    int files = 0;
    filer_tree_stats(path, &bytes, &files);
    e->size = bytes;
    (*count)++;
}

// Scan both backup roots. Returns the entry count (sorted by
// tool, then newest first; is_newest marked per tool).
static int backup_scan(BackupEntry* out) {
    int count = 0;
    DIR* root = opendir(BACKUP_ROOT);
    if (root) {
        struct dirent* tool_ent;
        while ((tool_ent = readdir(root)) != NULL) {
            if (tool_ent->d_name[0] == '.')
                continue;
            char tool_dir[700];
            if (snprintf(tool_dir, sizeof(tool_dir), "%s/%s",
                         BACKUP_ROOT, tool_ent->d_name) >=
                (int)sizeof(tool_dir))
                continue;
            if (!filer_path_is_dir(tool_dir))
                continue;
            DIR* dir = opendir(tool_dir);
            if (!dir)
                continue;
            struct dirent* ver_ent;
            while ((ver_ent = readdir(dir)) != NULL) {
                if (ver_ent->d_name[0] == '.')
                    continue;
                char path[700];
                if (snprintf(path, sizeof(path), "%s/%s", tool_dir,
                             ver_ent->d_name) >=
                    (int)sizeof(path))
                    continue;
                backup_add_entry(out, &count, tool_ent->d_name,
                                 ver_ent->d_name, path, false);
            }
            closedir(dir);
        }
        closedir(root);
    }
    // Legacy root: nx2-flow backups from the beta updater,
    // one folder per version directly under the root.
    DIR* legacy = opendir(LEGACY_BACKUP_ROOT);
    if (legacy) {
        struct dirent* ver_ent;
        while ((ver_ent = readdir(legacy)) != NULL) {
            if (ver_ent->d_name[0] == '.')
                continue;
            char path[700];
            if (snprintf(path, sizeof(path), "%s/%s",
                         LEGACY_BACKUP_ROOT, ver_ent->d_name) >=
                (int)sizeof(path))
                continue;
            backup_add_entry(out, &count, "nx2-flow",
                             ver_ent->d_name, path, true);
        }
        closedir(legacy);
    }
    qsort(out, (size_t)count, sizeof(BackupEntry),
          backup_entry_cmp);
    for (int i = 0; i < count; i++) {
        bool newest = true;
        for (int j = 0; j < count; j++) {
            if (j == i ||
                strcmp(out[j].tool_id, out[i].tool_id) != 0)
                continue;
            if (out[j].mtime > out[i].mtime ||
                (out[j].mtime == out[i].mtime && j < i)) {
                newest = false;
                break;
            }
        }
        out[i].is_newest = newest;
    }
    return count;
}

// How many backups cap `cap` would prune right now (dry run).
static int backup_prune_count(int cap, const char* exempt_path) {
    static BackupEntry entries[MAX_BACKUPS];
    static BackupCapItem items[MAX_BACKUPS];
    static bool flags[MAX_BACKUPS];
    int count = backup_scan(entries);
    for (int i = 0; i < count; i++) {
        snprintf(items[i].tool, sizeof(items[i].tool), "%.63s",
                 entries[i].tool_id);
        items[i].mtime = entries[i].mtime;
        items[i].exempt = exempt_path &&
                          strcmp(entries[i].path, exempt_path) == 0;
    }
    return backup_cap_prune_select(items, count, cap, flags);
}

// Prune oldest backups beyond the current cap. exempt_path (the
// backup an update just made/relied on) is never deleted and
// does not count. Returns how many were deleted.
static int backup_prune(const char* exempt_path) {
    if (g_backup_cap <= 0)
        return 0;
    static BackupEntry entries[MAX_BACKUPS];
    static BackupCapItem items[MAX_BACKUPS];
    static bool flags[MAX_BACKUPS];
    int count = backup_scan(entries);
    for (int i = 0; i < count; i++) {
        snprintf(items[i].tool, sizeof(items[i].tool), "%.63s",
                 entries[i].tool_id);
        items[i].mtime = entries[i].mtime;
        items[i].exempt = exempt_path &&
                          strcmp(entries[i].path, exempt_path) == 0;
    }
    int want = backup_cap_prune_select(items, count, g_backup_cap,
                                       flags);
    int deleted = 0;
    for (int i = 0; i < count; i++) {
        if (!flags[i])
            continue;
        if (!backup_path_ok(entries[i].path)) {
            log_line("backup prune: refused out-of-scope path %s",
                     entries[i].path);
            continue;
        }
        log_line("backup prune (cap %d): deleting %s",
                 g_backup_cap, entries[i].path);
        if (filer_delete_tree(entries[i].path))
            deleted++;
        else
            log_line("backup prune: FAILED to delete %s",
                     entries[i].path);
    }
    if (deleted > 0) {
        log_line("backup prune: deleted %d of %d selected",
                 deleted, want);
        for (int i = 0; i < g_tool_count; i++)
            refresh_backup(&g_tools[i]);
    }
    return deleted;
}

// Called after a successful update/backup creation.
static void backup_prune_after_update(const char* exempt_path) {
    backup_prune(exempt_path);
}

static void backup_cap_label(int cap, char* out, size_t out_size) {
    if (cap <= 0)
        snprintf(out, out_size, "%s", T(STR_167));
    else
        snprintf(out, out_size, T(STR_068), cap);
}

// X in the backup screen: cycle the cap. Lowering it (finite
// below the current value, or unlimited -> finite) confirms the
// number of backups that will be deleted before applying.
static void backup_cap_cycle(void) {
    int next = backup_cap_next_value(g_backup_cap);
    bool lowering = next > 0 &&
                    (g_backup_cap == 0 || next < g_backup_cap);
    if (lowering) {
        int count = backup_prune_count(next, NULL);
        if (count > 0) {
            char label[64], body[640];
            backup_cap_label(next, label, sizeof(label));
            snprintf(body, sizeof(body), T(STR_174), label, count);
            if (!gui_confirm(T(STR_173), body, T(STR_067)))
                return;
        }
    }
    g_backup_cap = next;
    char setting[64];
    snprintf(setting, sizeof(setting), "backup_cap=%d",
             g_backup_cap);
    persist_setting(setting);
    log_line("backup cap set to %d (0 = unlimited)", g_backup_cap);
    if (lowering) {
        int deleted = backup_prune(NULL);
        if (deleted > 0) {
            char body[256];
            snprintf(body, sizeof(body), T(STR_215), deleted);
            gui_message(T(STR_161), body);
        }
    }
}

static void backups_screen(void) {
    static BackupEntry entries[MAX_BACKUPS];
    ListView view;
    list_view_init(&view);
    MarqueeClock clock;
    marquee_clock_reset(&clock);
    // Scan once (recursive size walk); rescanned after a delete
    // or a cap change, not every frame.
    int count = backup_scan(entries);
    for (;;) {
        if (!appletMainLoop())
            return;
        list_view_clamp(&view, count, BACKUP_PAGE);
        GuiInput in = gui_poll();
        if (in.down & (HidNpadButton_B | HidNpadButton_Plus))
            return;
        if (in.down & HidNpadButton_X) {
            backup_cap_cycle();
            count = backup_scan(entries);
            continue;
        }
        if (in.nav_dir)
            list_view_move(&view, count, BACKUP_PAGE, in.nav_dir);
        bool do_delete = false;
        if (count > 0 &&
            (in.down & (HidNpadButton_A | HidNpadButton_Y)))
            do_delete = true;
        if (in.tapped) {
            int row = (in.tap_y - BACKUP_LIST_Y) / BACKUP_ROW_H;
            int idx = view.top + row;
            if (in.tap_y >= BACKUP_LIST_Y && row >= 0 &&
                row < BACKUP_PAGE && idx >= 0 && idx < count) {
                if (idx == view.sel)
                    do_delete = true;
                else
                    view.sel = idx;
            }
        }
        list_view_clamp(&view, count, BACKUP_PAGE);
        char row_title[256] = "";
        if (count > 0)
            snprintf(row_title, sizeof(row_title), "%s  %s",
                     entries[view.sel].tool_name,
                     entries[view.sel].version);
        long long elapsed = count > 0
            ? marquee_clock_ms(&clock, view.sel, row_title) : 0;
        if (do_delete && count > 0) {
            BackupEntry entry = entries[view.sel];
            char size[64], body[1200];
            filer_format_size(size, sizeof(size), entry.size);
            snprintf(body, sizeof(body), T(STR_172), entry.path,
                     size);
            if (gui_confirm(T(STR_171), body, T(STR_067))) {
                bool ok = backup_path_ok(entry.path) &&
                          filer_delete_tree(entry.path);
                log_line("backup delete %s: %s", entry.path,
                         ok ? "done" : "FAILED/refused");
                if (ok) {
                    for (int i = 0; i < g_tool_count; i++)
                        refresh_backup(&g_tools[i]);
                }
                gui_message(T(STR_161),
                            ok ? T(STR_214) : T(STR_188));
                count = backup_scan(entries);
            }
            continue;
        }
        if (!gui_begin())
            continue;
        gui_topbar(-1);
        gui_text(72, 272, 42, COL_TEXT, T(STR_161));
        char cap_label[64], sub[256];
        backup_cap_label(g_backup_cap, cap_label,
                         sizeof(cap_label));
        snprintf(sub, sizeof(sub), T(STR_166), cap_label);
        gui_text(72, 336, 28, COL_SUB, sub);
        unsigned long long total = 0;
        for (int i = 0; i < count; i++)
            total += entries[i].size;
        char total_s[64], total_line[256];
        filer_format_size(total_s, sizeof(total_s), total);
        snprintf(total_line, sizeof(total_line), T(STR_168),
                 count, total_s);
        gui_text(GUI_W - 72 - gui_text_width(total_line, 24) - 140,
                 340, 24, COL_FAINT, total_line);
        gui_list_position(GUI_W - 72, 336, count, view.sel);
        if (count == 0)
            gui_text_wrap(72, BACKUP_LIST_Y + 20, 32, COL_SUB,
                          T(STR_165), GUI_W - 144, 46, 3);
        for (int i = view.top;
             i < count && i < view.top + BACKUP_PAGE; i++) {
            const BackupEntry* e = &entries[i];
            int y = BACKUP_LIST_Y + (i - view.top) * BACKUP_ROW_H;
            bool focus = i == view.sel;
            gui_round_rect(72, y, GUI_W - 144, BACKUP_ROW_H - 14,
                           20, focus ? COL_CARD_HI : COL_CARD);
            if (focus)
                gui_round_outline(72, y, GUI_W - 144,
                                  BACKUP_ROW_H - 14, 20,
                                  COL_ACCENT2);
            char title[256];
            snprintf(title, sizeof(title), "%s  %s", e->tool_name,
                     e->version);
            gui_text_marquee(116, y + 10, 32, COL_TEXT, title,
                             1100, focus, elapsed);
            char date[64], size[64], line[256];
            filer_format_date(date, sizeof(date),
                              (time_t)e->mtime);
            filer_format_size(size, sizeof(size), e->size);
            snprintf(line, sizeof(line), "%s  %s", date, size);
            gui_text_clip(116, y + 50, 24, COL_SUB, line, 1100);
            int bx = GUI_W - 72 - 44;
            if (e->legacy) {
                int w = gui_text_width(T(STR_170), 24) + 36;
                bx -= w;
                gui_badge(bx, y + 18, T(STR_170), COL_LINE,
                          COL_SUB);
                bx -= 14;
            }
            if (e->is_newest) {
                int w = gui_text_width(T(STR_169), 24) + 36;
                bx -= w;
                gui_badge(bx, y + 18, T(STR_169), COL_GREEN,
                          COL_BLACK);
            }
        }
        gui_list_scrollbar(BACKUP_LIST_Y,
                           BACKUP_PAGE * BACKUP_ROW_H - 14, count,
                           BACKUP_PAGE, view.top);
        const char* hints[][2] = {
            { "Y", T(STR_067) }, { "X", T(STR_175) },
            { "B", T(STR_033) },
        };
        gui_footer(hints, 3);
        gui_end();
    }
}

#endif // GH_UPDATER_BACKUP_PART_H
