// Host-side tests for source/logic.h. Build: cc -I../source host_test.c
#include "logic.h"
#include <assert.h>
#include <stdlib.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static const char* CONFIG =
    "# comment\n"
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
    "name=RetroArch\n"
    "repo=NerdsMcGee/retroarch-s2\n"
    "asset=retroarch-{tag}.zip\n"
    "type=zip\n"
    "allow=switch/retroarch/,retroarch/\n"
    "require=switch/retroarch/retroarch_switch.nro\n"
    "version_file=switch/retroarch/retroarch_switch.nro\n"
    "\n"
    "[tool]\n"
    "name=evil\n"
    "repo=x/y\n"
    "asset=*.zip\n"
    "type=zip\n"
    "allow=kaihen/\n"
    "\n"
    "[tool]\n"
    "name=broken\n"
    "repo=noslash\n"
    "asset=*.nro\n"
    "type=nro\n"
    "target=switch/x.nro\n";

static const char* RELEASES_S2 =
    "[{\"tag_name\":\"v0.1\",\"name\":\"S2 Loader 0.1\",\"draft\":false,"
    "\"prerelease\":true,\"assets\":[{\"name\":\"s2loader.nro\","
    "\"browser_download_url\":\"https://github.com/flex36ty/S2-Loader/"
    "releases/download/v0.1/s2loader.nro\"}],\"body\":\"notes "
    "\\\"tag_name\\\":\\\"v9.9\\\" \\\"name\\\":\\\"s2loader.nro\\\"\"}]";

static const char* RELEASES_NX2 =
    "[{\"tag_name\":\"v0.8.2\",\"draft\":false,\"prerelease\":false,"
    "\"assets\":[{\"name\":\"nx2-flow-0.8.2.zip\",\"browser_download_url\":"
    "\"https://github.com/Olmectron/nx2-flow/releases/download/v0.8.2/"
    "nx2-flow-0.8.2.zip\"},{\"name\":\"nx2-compat-extract.nro\","
    "\"browser_download_url\":\"https://github.com/Olmectron/nx2-flow/"
    "releases/download/v0.8.2/nx2-compat-extract.nro\"}],\"body\":\"x\"},"
    "{\"tag_name\":\"v0.7.4-alpha\",\"draft\":false,\"prerelease\":true,"
    "\"assets\":[{\"name\":\"nx2-flow-0.7.4.zip\",\"browser_download_url\":"
    "\"https://github.com/Olmectron/nx2-flow/releases/download/"
    "v0.7.4-alpha/nx2-flow-0.7.4.zip\"}],\"body\":\"y\"}]";

int main(void) {
    Tool tools[MAX_TOOLS];
    int errors = 0;
    int n = parse_config(CONFIG, tools, MAX_TOOLS, &errors);
    CHECK(n == 3);
    CHECK(errors == 2); // kaihen allow + bad repo rejected
    CHECK(strcmp(tools[0].id, "nx2-flow") == 0);
    CHECK(tools[0].is_zip && tools[0].allow_count == 2 &&
          tools[0].backup_count == 4 && !tools[0].channel_pre);
    CHECK(strcmp(tools[1].id, "s2-loader") == 0);
    CHECK(!tools[1].is_zip && tools[1].channel_pre);
    CHECK(strcmp(tools[1].version_file, "switch/s2loader.nro") == 0);
    CHECK(tools[1].backup_count == 1); // default = target
    CHECK(tools[2].backup_count == 1); // default = version_file

    // Entry safety.
    CHECK(entry_allowed(&tools[0], "switch/nx2-flow/nx2-flow.nro"));
    CHECK(entry_allowed(&tools[0], "nx2-flow/standin.nso"));
    CHECK(!entry_allowed(&tools[0], "nx2-flow/compat/sdk.nso"));
    CHECK(!entry_allowed(&tools[0], "kaihen/bin/hen/main"));
    CHECK(!entry_allowed(&tools[0], "switch/nx2-flow/../../kaihen/x"));
    CHECK(!entry_allowed(&tools[0], "/switch/nx2-flow/x"));
    CHECK(!entry_allowed(&tools[0], "switch/other/x.nro"));
    CHECK(entry_allowed(&tools[2], "retroarch/cores/foo_libretro.so"));
    CHECK(!entry_allowed(&tools[2], "retroarch/../kaihen/x"));

    // Versions.
    CHECK(version_cmp("0.8.2", "0.7.4-alpha") > 0);
    CHECK(version_cmp("v0.1", "0.1") == 0);
    CHECK(version_cmp("switch2-v0.5.4", "0.5.3") > 0);
    CHECK(version_cmp("0.8.0", "0.8.0") == 0);

    // Asset construction / glob.
    char buf[256];
    CHECK(asset_constructible("nx2-flow-{version}.zip"));
    CHECK(!asset_constructible("nx2-flow-*.zip"));
    CHECK(construct_asset_name("nx2-flow-{version}.zip", "v0.8.2",
                               buf, sizeof(buf)) &&
          strcmp(buf, "nx2-flow-0.8.2.zip") == 0);
    CHECK(construct_asset_name("retroarch-{tag}.zip", "switch2-v0.5.4",
                               buf, sizeof(buf)) &&
          strcmp(buf, "retroarch-switch2-v0.5.4.zip") == 0);

    // Releases parsing: S2 prerelease-only, body trap ignored.
    parse_releases(RELEASES_S2, strlen(RELEASES_S2), &tools[1]);
    CHECK(!tools[1].stable.found && tools[1].stable.known);
    CHECK(tools[1].pre.found && strcmp(tools[1].pre.ver, "0.1") == 0);
    CHECK(strstr(tools[1].pre.url, "/v0.1/s2loader.nro") != NULL);

    // nx2-flow: stable + prerelease, extra asset not picked.
    parse_releases(RELEASES_NX2, strlen(RELEASES_NX2), &tools[0]);
    CHECK(tools[0].stable.found &&
          strcmp(tools[0].stable.asset_name, "nx2-flow-0.8.2.zip") == 0);
    CHECK(tools[0].pre.found &&
          strcmp(tools[0].pre.ver, "0.7.4-alpha") == 0);

    // State file.
    parse_state("s2-loader=v0.1\nnx2-flow=v0.8.2\n", tools, n);
    CHECK(strcmp(tools[1].state_tag, "v0.1") == 0);
    CHECK(strcmp(tools[0].state_tag, "v0.8.2") == 0);

    // Built-in presets: nx2-flow, S2-Loader, SeedSwap, HEN Switcher
    // (HEN Switcher added in v1.0.3). RetroArch and SW2 NRO Forwarder
    // were removed because both are installable via brewstore;
    // presets are brewstore-missing only (HEN Switcher is not in
    // brewstore).
    static const char* PRESETS =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,seedswap,"
        "hen-switcher\n"
        "[tool]\n"
        "name=nx2-flow\n"
        "repo=Olmectron/nx2-flow\n"
        "asset=nx2-flow-{version}.zip\n"
        "type=zip\n"
        "allow=switch/nx2-flow/,nx2-flow/\n"
        "version_file=switch/nx2-flow/nx2-flow.nro\n"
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
    Tool presets[MAX_TOOLS];
    int preset_count = parse_config(PRESETS, presets, MAX_TOOLS, NULL);
    CHECK(preset_count == 4);
    CHECK(strcmp(presets[0].id, "nx2-flow") == 0);
    CHECK(strcmp(presets[1].id, "s2-loader") == 0);
    CHECK(strcmp(presets[2].id, "seedswap") == 0);
    CHECK(!presets[2].is_zip && !presets[2].channel_pre);
    CHECK(strcmp(presets[2].target, "switch/seedswap.nro") == 0);
    CHECK(strcmp(presets[2].version_file, "switch/seedswap.nro") == 0);
    CHECK(presets[2].backup_count == 1); // default = target
    CHECK(asset_constructible(presets[2].asset));
    CHECK(strcmp(presets[3].id, "hen-switcher") == 0);
    CHECK(strcmp(presets[3].name, "HEN Switcher") == 0);
    CHECK(strcmp(presets[3].repo, "Garnet0115/hen-switcher") == 0);
    CHECK(strcmp(presets[3].asset, "hen-switcher.nro") == 0);
    CHECK(!presets[3].is_zip && !presets[3].channel_pre);
    CHECK(strcmp(presets[3].target,
                 "switch/hen-switcher/hen-switcher.nro") == 0);
    CHECK(strcmp(presets[3].version_file,
                 "switch/hen-switcher/hen-switcher.nro") == 0);
    CHECK(presets[3].backup_count == 1); // default = target
    CHECK(strcmp(presets[3].backup[0],
                 "switch/hen-switcher/hen-switcher.nro") == 0);
    CHECK(asset_constructible(presets[3].asset));

    // Merge into a v2.0-era config (nx2-flow, S2-Loader and a RetroArch
    // entry, no marker): SeedSwap and HEN Switcher are appended; the
    // RetroArch entry is a plain user entry now and is left alone.
    // All four current presets are recorded.
    int add_idx[MAX_TOOLS];
    char record_ids[MAX_TOOLS][64];
    int record_count = 0;
    int adds = plan_preset_merge(CONFIG, presets, preset_count,
                                 tools, n, add_idx, MAX_TOOLS,
                                 record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 2);
    CHECK(strcmp(presets[add_idx[0]].id, "seedswap") == 0);
    CHECK(strcmp(presets[add_idx[1]].id, "hen-switcher") == 0);
    CHECK(record_count == 4);

    // Legacy v2.1.0 config: marker lists the removed presets too, and
    // their entries are still present. Only the newer HEN Switcher
    // preset (not in the marker, no entry) is appended and recorded;
    // the legacy entries still parse (never auto-deleted).
    static const char* LEGACY =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,retroarch,"
        "seedswap,sw2-nro-forwarder\n"
        "[tool]\n"
        "name=nx2-flow\n"
        "repo=Olmectron/nx2-flow\n"
        "asset=nx2-flow-{version}.zip\n"
        "type=zip\n"
        "allow=switch/nx2-flow/,nx2-flow/\n"
        "version_file=switch/nx2-flow/nx2-flow.nro\n"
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
        "name=RetroArch\n"
        "repo=NerdsMcGee/retroarch-s2\n"
        "asset=retroarch-{tag}.zip\n"
        "type=zip\n"
        "allow=switch/retroarch/,retroarch/\n"
        "version_file=switch/retroarch/retroarch_switch.nro\n"
        "\n"
        "[tool]\n"
        "name=SeedSwap\n"
        "repo=Hinoaaaaaf212/SeedSwap\n"
        "asset=seedswap.nro\n"
        "type=nro\n"
        "target=switch/seedswap.nro\n"
        "\n"
        "[tool]\n"
        "name=SW2 NRO Forwarder\n"
        "repo=ImDella/sw2-nro-forwarder\n"
        "asset=sw2-nro-forwarder.nro\n"
        "type=nro\n"
        "target=switch/sw2-nro-forwarder/sw2-nro-forwarder.nro\n";
    Tool legacy_tools[MAX_TOOLS];
    int legacy_n = parse_config(LEGACY, legacy_tools, MAX_TOOLS, NULL);
    CHECK(legacy_n == 5); // removed presets' entries survive untouched
    adds = plan_preset_merge(LEGACY, presets, preset_count,
                             legacy_tools, legacy_n, add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 1 && record_count == 1);
    CHECK(strcmp(presets[add_idx[0]].id, "hen-switcher") == 0);
    CHECK(strcmp(record_ids[0], "hen-switcher") == 0);

    // Legacy marker but the user deleted every entry: the presets in
    // the marker stay deleted and removed presets are not re-added;
    // only HEN Switcher (not yet offered) is appended.
    static const char* LEGACY_MARKER_ONLY =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,retroarch,"
        "seedswap,sw2-nro-forwarder\n";
    adds = plan_preset_merge(LEGACY_MARKER_ONLY, presets, preset_count,
                             legacy_tools, 0, add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 1 && record_count == 1);
    CHECK(strcmp(presets[add_idx[0]].id, "hen-switcher") == 0);

    // A manually added SeedSwap entry (different name, same repo) is
    // not duplicated; it is only recorded so deletion later sticks.
    static const char* MANUAL =
        "[tool]\n"
        "name=my seedswap\n"
        "repo=hinoaaaaaf212/seedswap\n"
        "asset=seedswap.nro\n"
        "type=nro\n"
        "target=switch/seedswap.nro\n";
    Tool manual_tools[MAX_TOOLS];
    int manual_n = parse_config(MANUAL, manual_tools, MAX_TOOLS, NULL);
    CHECK(manual_n == 1);
    adds = plan_preset_merge(MANUAL, presets, preset_count,
                             manual_tools, manual_n, add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 3); // nx2-flow, S2-Loader and HEN Switcher
    CHECK(record_count == 4);

    // v1.0.2-era config (the three old presets, marker without
    // hen-switcher): only HEN Switcher is appended, exactly once.
    // After the merge the marker records it, so the next launch
    // plans nothing; deleting its entry afterwards does not revive
    // it (marker still lists it).
    static const char* V102 =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,seedswap\n"
        "[tool]\n"
        "name=nx2-flow\n"
        "repo=Olmectron/nx2-flow\n"
        "asset=nx2-flow-{version}.zip\n"
        "type=zip\n"
        "allow=switch/nx2-flow/,nx2-flow/\n"
        "version_file=switch/nx2-flow/nx2-flow.nro\n"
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
        "channel=stable\n";
    Tool v102_tools[MAX_TOOLS];
    int v102_n = parse_config(V102, v102_tools, MAX_TOOLS, NULL);
    CHECK(v102_n == 3);
    adds = plan_preset_merge(V102, presets, preset_count,
                             v102_tools, v102_n, add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 1 && record_count == 1);
    CHECK(strcmp(presets[add_idx[0]].id, "hen-switcher") == 0);
    CHECK(strcmp(record_ids[0], "hen-switcher") == 0);

    // Post-merge state: HEN Switcher entry present and recorded.
    // Nothing is appended or recorded again (offered exactly once).
    static const char* V103 =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,seedswap\n"
        "# gh-updater: presets-offered=hen-switcher\n"
        "[tool]\n"
        "name=nx2-flow\n"
        "repo=Olmectron/nx2-flow\n"
        "asset=nx2-flow-{version}.zip\n"
        "type=zip\n"
        "allow=switch/nx2-flow/,nx2-flow/\n"
        "version_file=switch/nx2-flow/nx2-flow.nro\n"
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
    Tool v103_tools[MAX_TOOLS];
    int v103_n = parse_config(V103, v103_tools, MAX_TOOLS, NULL);
    CHECK(v103_n == 4);
    adds = plan_preset_merge(V103, presets, preset_count,
                             v103_tools, v103_n, add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 0 && record_count == 0);

    // Deleted HEN Switcher (recorded in the marker, entry removed):
    // never resurrected.
    static const char* HEN_DELETED =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,seedswap,"
        "hen-switcher\n"
        "[tool]\n"
        "name=nx2-flow\n"
        "repo=Olmectron/nx2-flow\n"
        "asset=nx2-flow-{version}.zip\n"
        "type=zip\n"
        "allow=switch/nx2-flow/,nx2-flow/\n"
        "version_file=switch/nx2-flow/nx2-flow.nro\n";
    Tool hen_deleted_tools[MAX_TOOLS];
    int hen_deleted_n = parse_config(HEN_DELETED, hen_deleted_tools,
                                     MAX_TOOLS, NULL);
    CHECK(hen_deleted_n == 1);
    adds = plan_preset_merge(HEN_DELETED, presets, preset_count,
                             hen_deleted_tools, hen_deleted_n,
                             add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 0 && record_count == 0);

    // A manually added HEN Switcher entry (different name, same repo,
    // different case) is not duplicated; it is only recorded so
    // deleting it later sticks. Other presets are already recorded.
    static const char* MANUAL_HEN =
        "# gh-updater: presets-offered=nx2-flow,s2-loader,seedswap\n"
        "[tool]\n"
        "name=my hen switcher\n"
        "repo=garnet0115/HEN-Switcher\n"
        "asset=hen-switcher.nro\n"
        "type=nro\n"
        "target=switch/hen-switcher/hen-switcher.nro\n";
    Tool manual_hen_tools[MAX_TOOLS];
    int manual_hen_n = parse_config(MANUAL_HEN, manual_hen_tools,
                                    MAX_TOOLS, NULL);
    CHECK(manual_hen_n == 1);
    adds = plan_preset_merge(MANUAL_HEN, presets, preset_count,
                             manual_hen_tools, manual_hen_n,
                             add_idx, MAX_TOOLS,
                             record_ids, &record_count, MAX_TOOLS);
    CHECK(adds == 0 && record_count == 1);
    CHECK(strcmp(record_ids[0], "hen-switcher") == 0);

    // Broken config: parses to zero tools, which is main.c's gate for
    // skipping the preset merge entirely (file left untouched).
    static const char* BROKEN =
        "[tool]\n"
        "name=broken\n"
        "repo=noslash\n"
        "asset=*.nro\n"
        "type=nro\n"
        "target=switch/x.nro\n";
    Tool broken_tools[MAX_TOOLS];
    CHECK(parse_config(BROKEN, broken_tools, MAX_TOOLS, NULL) == 0);

    // Block extraction round-trips through the parser.
    char block[2048];
    CHECK(extract_tool_block(PRESETS, "SeedSwap",
                             block, sizeof(block)));
    Tool one[MAX_TOOLS];
    CHECK(parse_config(block, one, MAX_TOOLS, NULL) == 1);
    CHECK(strcmp(one[0].repo, "Hinoaaaaaf212/SeedSwap") == 0);
    CHECK(extract_tool_block(PRESETS, "HEN Switcher",
                             block, sizeof(block)));
    CHECK(parse_config(block, one, MAX_TOOLS, NULL) == 1);
    CHECK(strcmp(one[0].repo, "Garnet0115/hen-switcher") == 0);
    CHECK(strcmp(one[0].target,
                 "switch/hen-switcher/hen-switcher.nro") == 0);
    CHECK(!one[0].is_zip && !one[0].channel_pre);
    CHECK(!extract_tool_block(PRESETS, "RetroArch",
                              block, sizeof(block)));
    CHECK(!extract_tool_block(PRESETS, "no such tool",
                              block, sizeof(block)));

    // ------------------------------------------------ GitHub ref parsing
    {
        static const struct {
            const char* in; const char* owner; const char* repo;
            const char* tag;
        } good[] = {
            { "owner/repo", "owner", "repo", "" },
            { "github.com/owner/repo", "owner", "repo", "" },
            { "www.github.com/owner/repo", "owner", "repo", "" },
            { "https://github.com/owner/repo", "owner", "repo", "" },
            { "https://www.github.com/owner/repo", "owner", "repo", "" },
            { "HTTPS://GitHub.com/Owner/Repo", "Owner", "Repo", "" },
            { "owner/repo.git", "owner", "repo", "" },
            { "https://github.com/owner/repo.git", "owner", "repo", "" },
            { "owner/repo/", "owner", "repo", "" },
            { "owner/repo/releases", "owner", "repo", "" },
            { "owner/repo/releases/", "owner", "repo", "" },
            { "https://github.com/owner/repo/releases/latest",
              "owner", "repo", "" },
            { "https://github.com/owner/repo/releases/tag/v1.2.3",
              "owner", "repo", "v1.2.3" },
            { "owner/repo/releases/tag/release/1.0",
              "owner", "repo", "release/1.0" },
            { "  owner/repo\t", "owner", "repo", "" },
            { "owner/my.repo_name-1", "owner", "my.repo_name-1", "" },
            { "owner/.github", "owner", ".github", "" },
        };
        for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++) {
            char owner[64], repo[64], tag[96];
            CHECK(parse_github_ref(good[i].in, owner, sizeof(owner),
                                   repo, sizeof(repo), tag, sizeof(tag)));
            CHECK(strcmp(owner, good[i].owner) == 0);
            CHECK(strcmp(repo, good[i].repo) == 0);
            CHECK(strcmp(tag, good[i].tag) == 0);
        }
        static const char* bad[] = {
            "", "owner", "owner/", "/repo", "owner/repo/issues",
            "owner/repo/tree/main", "https://gitlab.com/o/r",
            "gitlab.com/o/r", "example.com/foo",
            "ftp://github.com/o/r", "http://github.com/o/r",
            "owner/repo name", "owner/repo?tab=x", "owner/repo#readme",
            "o/r/releases/tag", "o/r/releases/tag/", "o/r/releases/foo",
            "../repo", "owner/..", "owner/.", "git@github.com:o/r",
            "https://github.com/owner", "o//r", "o/r//", "o/r/.git",
            "own er/repo", "owner/repo/releases/tag/../x",
        };
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            char owner[64] = "x", repo[64] = "y", tag[96] = "z";
            CHECK(!parse_github_ref(bad[i], owner, sizeof(owner), repo,
                                    sizeof(repo), tag, sizeof(tag)));
            CHECK(owner[0] == '\0' && repo[0] == '\0' && tag[0] == '\0');
        }
        // Overlong parts fail instead of truncating.
        char tiny[4], repo64[64], tag96[96];
        CHECK(!parse_github_ref("longowner/repo", tiny, sizeof(tiny),
                                repo64, sizeof(repo64), tag96,
                                sizeof(tag96)));
    }

    // -------------------------------------------- full releases parsing
    {
        static const char* FULL =
            "[{\"tag_name\":\"v2.0\",\"draft\":false,\"prerelease\":false,"
            "\"assets\":["
            "{\"name\":\"app.nro\",\"label\":\"\",\"uploader\":"
            "{\"login\":\"owner\",\"id\":1},\"content_type\":"
            "\"application/octet-stream\",\"state\":\"uploaded\","
            "\"size\":12345,\"download_count\":9,"
            "\"browser_download_url\":\"https://github.com/o/r/"
            "releases/download/v2.0/app.nro\"},"
            "{\"name\":\"pack.zip\",\"size\":9876543210,"
            "\"browser_download_url\":\"https://github.com/o/r/"
            "releases/download/v2.0/pack.zip\"}],"
            "\"body\":\"trap \\\"name\\\":\\\"trap.nro\\\" "
            "\\\"browser_download_url\\\":\\\"https://x/trap.nro\\\" "
            "\\\"size\\\":1 \\\"tag_name\\\":\\\"v9.9\\\"\"},"
            "{\"tag_name\":\"v3.0-draft\",\"draft\":true,"
            "\"prerelease\":false,\"assets\":[{\"name\":\"draft.nro\","
            "\"size\":5,\"browser_download_url\":\"https://github.com/"
            "o/r/releases/download/v3.0-draft/draft.nro\"}],"
            "\"body\":\"x\"},"
            "{\"tag_name\":\"v2.1-beta\",\"draft\":false,"
            "\"prerelease\":true,\"assets\":["
            "{\"name\":\"broken.nro\",\"size\":111},"
            "{\"name\":\"beta.nro\",\"size\":222,"
            "\"browser_download_url\":\"https://github.com/o/r/"
            "releases/download/v2.1-beta/beta.nro\"}],\"body\":\"y\"},"
            "{\"tag_name\":\"v1.0\",\"draft\":false,\"prerelease\":false,"
            "\"assets\":[],\"body\":\"z\"}]";
        static ReleaseInfo rels[8];
        int rn = parse_releases_full(FULL, strlen(FULL), rels, 8);
        CHECK(rn == 3); // draft skipped, order preserved
        CHECK(strcmp(rels[0].tag, "v2.0") == 0 && !rels[0].prerelease);
        CHECK(rels[0].asset_count == 2); // body trap made no asset
        CHECK(strcmp(rels[0].assets[0].name, "app.nro") == 0);
        CHECK(rels[0].assets[0].size == 12345);
        CHECK(strstr(rels[0].assets[0].url, "/v2.0/app.nro") != NULL);
        CHECK(strcmp(rels[0].assets[1].name, "pack.zip") == 0);
        CHECK(rels[0].assets[1].size == 9876543210LL);
        CHECK(strcmp(rels[1].tag, "v2.1-beta") == 0 && rels[1].prerelease);
        // Asset without a URL is skipped and its size is not stolen.
        CHECK(rels[1].asset_count == 1);
        CHECK(strcmp(rels[1].assets[0].name, "beta.nro") == 0);
        CHECK(rels[1].assets[0].size == 222);
        CHECK(strcmp(rels[2].tag, "v1.0") == 0);
        CHECK(rels[2].asset_count == 0);
        CHECK(parse_releases_full(FULL, strlen(FULL), rels, 2) == 2);
        CHECK(parse_releases_full("[]", 2, rels, 8) == 0);
        CHECK(parse_releases_full(NULL, 0, rels, 8) == 0);
    }

    // ------------------------------------------------ asset kind/target
    CHECK(infer_asset_kind("tool.nro") == ASSET_KIND_NRO);
    CHECK(infer_asset_kind("TOOL.NRO") == ASSET_KIND_NRO);
    CHECK(infer_asset_kind("pack.zip") == ASSET_KIND_ZIP);
    CHECK(infer_asset_kind("pack.ZIP") == ASSET_KIND_ZIP);
    CHECK(infer_asset_kind("pack.tar.gz") == ASSET_KIND_OTHER);
    CHECK(infer_asset_kind("README") == ASSET_KIND_OTHER);
    CHECK(infer_asset_kind(".nro") == ASSET_KIND_OTHER);
    CHECK(infer_asset_kind(NULL) == ASSET_KIND_OTHER);
    {
        char target[512];
        propose_nro_target("nx2-flow", "nx2-flow.nro",
                           target, sizeof(target));
        CHECK(strcmp(target, "switch/nx2-flow/nx2-flow.nro") == 0);
        propose_nro_target("My Cool Tool!", "sub/dir/tool.nro",
                           target, sizeof(target));
        CHECK(strcmp(target, "switch/my-cool-tool/tool.nro") == 0);
        propose_nro_target("repo", "sub\\tool.nro",
                           target, sizeof(target));
        CHECK(strcmp(target, "switch/repo/tool.nro") == 0);
        propose_nro_target("repo", "", target, sizeof(target));
        CHECK(strcmp(target, "switch/repo/tool.nro") == 0);
    }

    // ------------------------------------------------ derive allow list
    {
        char allow[8][256];
        char nx2_names[][512] = {
            "switch/nx2-flow/nx2-flow.nro",
            "nx2-flow/standin.nso",
            "nx2-flow/compat/sdk.nso", // excluded entirely
            "README.md",               // root file skipped
            "switch/nx2-flow/licenses.txt",
        };
        int an = derive_allow_prefixes(nx2_names, 5, allow, 8);
        CHECK(an == 2);
        CHECK(strcmp(allow[0], "switch/nx2-flow/") == 0);
        CHECK(strcmp(allow[1], "nx2-flow/") == 0);
        for (int i = 0; i < an; i++)
            CHECK(allow_prefix_valid(allow[i]));

        char switch_only[][512] = {
            "switch/foo/foo.nro", "switch/foo/data.bin",
        };
        CHECK(derive_allow_prefixes(switch_only, 2, allow, 8) == 1);
        CHECK(strcmp(allow[0], "switch/foo/") == 0);

        char with_kaihen[][512] = {
            "kaihen/bin/hen/main", "switch/bar/bar.nro",
        };
        CHECK(derive_allow_prefixes(with_kaihen, 2, allow, 8) == 1);
        CHECK(strcmp(allow[0], "switch/bar/") == 0);

        char kaihen_only[][512] = { "kaihen/bin/hen/main" };
        CHECK(derive_allow_prefixes(kaihen_only, 1, allow, 8) == 0);

        char root_only[][512] = { "README.md", "tool.nro" };
        CHECK(derive_allow_prefixes(root_only, 2, allow, 8) == 0);

        char loose[][512] = { "switch/loose.nro" };
        CHECK(derive_allow_prefixes(loose, 1, allow, 8) == 0);

        char dirs[][512] = {
            "switch/", "switch/baz/", "baz-data/", "switch/baz/baz.nro",
        };
        CHECK(derive_allow_prefixes(dirs, 4, allow, 8) == 2);
        CHECK(strcmp(allow[0], "switch/baz/") == 0);
        CHECK(strcmp(allow[1], "baz-data/") == 0);

        char unsafe[][512] = {
            "../evil/x", "/abs/x", "switch/foo/../../kaihen/x",
        };
        CHECK(derive_allow_prefixes(unsafe, 3, allow, 8) == 0);

        // More distinct folders than max_allow: derive nothing.
        char many[][512] = { "a/x", "b/x", "c/x" };
        CHECK(derive_allow_prefixes(many, 3, allow, 2) == 0);
        CHECK(derive_allow_prefixes(many, 3, allow, 3) == 3);
    }

    // ------------------------------------------- build tool entry blocks
    {
        char entry[2048];
        Tool built[MAX_TOOLS];
        CHECK(build_tool_entry("MyTool", "owner/mytool",
                               "mytool-{version}.zip", true,
                               "switch/mytool/, mytool/",
                               "switch/mytool/mytool.nro", NULL, false,
                               entry, sizeof(entry)));
        CHECK(strncmp(entry, "[tool]\nname=MyTool\nrepo=owner/mytool\n"
                             "asset=mytool-{version}.zip\ntype=zip\n",
                      strlen("[tool]\nname=MyTool\nrepo=owner/mytool\n"
                             "asset=mytool-{version}.zip\ntype=zip\n"))
              == 0);
        CHECK(strstr(entry, "allow=switch/mytool/,mytool/\n") != NULL);
        CHECK(strstr(entry,
                     "version_file=switch/mytool/mytool.nro\n") != NULL);
        CHECK(strstr(entry, "channel=stable\n") != NULL);
        CHECK(parse_config(entry, built, MAX_TOOLS, NULL) == 1);
        CHECK(built[0].is_zip && built[0].allow_count == 2);
        CHECK(strcmp(built[0].name, "MyTool") == 0);
        CHECK(strcmp(built[0].repo, "owner/mytool") == 0);
        CHECK(strcmp(built[0].require, "switch/mytool/mytool.nro") == 0);
        CHECK(strcmp(built[0].version_file,
                     "switch/mytool/mytool.nro") == 0);
        CHECK(!built[0].channel_pre);

        // Zip whose require is not an .nro: no version_file line.
        CHECK(build_tool_entry("DataTool", "owner/datatool", "*.zip",
                               true, "datatool/", "datatool/data.bin",
                               NULL, true, entry, sizeof(entry)));
        CHECK(strstr(entry, "version_file=") == NULL);
        CHECK(strstr(entry, "channel=prerelease\n") != NULL);
        CHECK(parse_config(entry, built, MAX_TOOLS, NULL) == 1);
        CHECK(built[0].channel_pre && built[0].version_file[0] == '\0');

        // NRO entry round-trips; version_file defaults to target.
        char nro_entry[2048];
        CHECK(build_tool_entry("SeedSwap", "Hinoaaaaaf212/SeedSwap",
                               "seedswap.nro", false, NULL, NULL,
                               "switch/seedswap.nro", true,
                               nro_entry, sizeof(nro_entry)));
        CHECK(strstr(nro_entry, "type=nro\n") != NULL);
        CHECK(strstr(nro_entry, "target=switch/seedswap.nro\n") != NULL);
        CHECK(strstr(nro_entry, "allow=") == NULL);
        CHECK(parse_config(nro_entry, built, MAX_TOOLS, NULL) == 1);
        CHECK(!built[0].is_zip && built[0].channel_pre);
        CHECK(strcmp(built[0].target, "switch/seedswap.nro") == 0);
        CHECK(strcmp(built[0].version_file, "switch/seedswap.nro") == 0);

        // Two built blocks concatenated parse as two tools.
        char both[4096];
        CHECK(build_tool_entry("MyTool", "owner/mytool", "*.zip", true,
                               "switch/mytool/", NULL, NULL, false,
                               entry, sizeof(entry)));
        snprintf(both, sizeof(both), "%s\n%s", entry, nro_entry);
        CHECK(parse_config(both, built, MAX_TOOLS, NULL) == 2);

        // Rejections: anything parse_config would drop or truncate.
        CHECK(!build_tool_entry("", "o/r", "a.zip", true, "a/", NULL,
                                NULL, false, entry, sizeof(entry)));
        CHECK(!build_tool_entry("X", "noslash", "a.zip", true, "a/",
                                NULL, NULL, false, entry, sizeof(entry)));
        CHECK(!build_tool_entry("X", "https://github.com/o/r", "a.zip",
                                true, "a/", NULL, NULL, false, entry,
                                sizeof(entry)));
        CHECK(!build_tool_entry("X", "o/r", "a.zip", true, "", NULL,
                                NULL, false, entry, sizeof(entry)));
        CHECK(!build_tool_entry("X", "o/r", "a.zip", true, "kaihen/",
                                NULL, NULL, false, entry, sizeof(entry)));
        CHECK(!build_tool_entry("X", "o/r", "a.zip", true,
                                "a/,b/,c/,d/,e/", NULL, NULL, false,
                                entry, sizeof(entry)));
        CHECK(!build_tool_entry("X", "o/r", "a.nro", false, NULL, NULL,
                                "", false, entry, sizeof(entry)));
        CHECK(!build_tool_entry("X", "o/r", "a.nro", false, NULL, NULL,
                                "foo/bar.nro", false, entry,
                                sizeof(entry)));
        CHECK(!build_tool_entry("bad\nname", "o/r", "a.nro", false,
                                NULL, NULL, "switch/a.nro", false,
                                entry, sizeof(entry)));
        char tiny_entry[16];
        CHECK(!build_tool_entry("MyTool", "owner/mytool", "*.zip", true,
                                "switch/mytool/", NULL, NULL, false,
                                tiny_entry, sizeof(tiny_entry)));
        CHECK(tiny_entry[0] == '\0');
    }

    // -------------------------------------------------------- bookmarks
    {
        Bookmark bm[8];
        char line1[256], line2[256], text[1024];
        Bookmark a = { "My Tool", "owner/mytool" };
        Bookmark b = { "Other", "Owner/Other" };
        CHECK(format_bookmark(&a, line1, sizeof(line1)));
        CHECK(strcmp(line1, "My Tool\towner/mytool\n") == 0);
        CHECK(format_bookmark(&b, line2, sizeof(line2)));
        snprintf(text, sizeof(text),
                 "# comment\n\n%s%sbadlinewithoutslash\n"
                 "duplicate\tOWNER/MYTOOL\nbare/repo\n"
                 "url form\thttps://github.com/owner/urlrepo\n",
                 line1, line2);
        int bn = parse_bookmarks(text, bm, 8);
        CHECK(bn == 4); // malformed skipped, duplicate deduped
        CHECK(strcmp(bm[0].name, "My Tool") == 0);
        CHECK(strcmp(bm[0].repo, "owner/mytool") == 0);
        CHECK(strcmp(bm[1].name, "Other") == 0);
        CHECK(strcmp(bm[1].repo, "Owner/Other") == 0);
        CHECK(strcmp(bm[2].name, "repo") == 0); // bare line: derived
        CHECK(strcmp(bm[2].repo, "bare/repo") == 0);
        CHECK(strcmp(bm[3].repo, "owner/urlrepo") == 0); // normalized
        CHECK(bookmark_exists(bm, bn, "OWNER/mytool"));
        CHECK(bookmark_exists(bm, bn, "https://github.com/owner/mytool"));
        CHECK(!bookmark_exists(bm, bn, "owner/nope"));
        CHECK(!bookmark_exists(bm, bn, NULL));
        // Format/parse round-trip is exact for named bookmarks.
        char again[256];
        CHECK(format_bookmark(&bm[0], again, sizeof(again)));
        CHECK(strcmp(again, line1) == 0);
        // Empty name writes the bare form; parsing derives the name.
        Bookmark unnamed = { "", "owner/x" };
        CHECK(format_bookmark(&unnamed, again, sizeof(again)));
        CHECK(strcmp(again, "owner/x\n") == 0);
        CHECK(parse_bookmarks(again, bm, 8) == 1);
        CHECK(strcmp(bm[0].name, "x") == 0);
        Bookmark bad_bm = { "has\ttab", "owner/x" };
        CHECK(!format_bookmark(&bad_bm, again, sizeof(again)));
        Bookmark bad_repo = { "X", "https://github.com/owner/x" };
        CHECK(!format_bookmark(&bad_repo, again, sizeof(again)));
    }

    // ----------------------------------------------------- search repos
    {
        static const char* SEARCH =
            "{\"total_count\":3,\"incomplete_results\":false,\"items\":["
            "{\"id\":1,\"name\":\"tool\",\"full_name\":\"owner/tool\","
            "\"owner\":{\"login\":\"owner\"},\"html_url\":"
            "\"https://github.com/owner/tool\",\"description\":"
            "\"A \\\"quoted\\\" tool\\nline2\\ttab \\\\ slash \\/ "
            "\\u30c6\\u30b9\\u30c8 caf\\u00e9 \\ud83d\\ude00\","
            "\"fork\":false,\"stargazers_count\":1234,"
            "\"language\":\"C\"},"
            "{\"id\":2,\"name\":\"nodesc\",\"full_name\":\"owner/nodesc\","
            "\"description\":null,\"stargazers_count\":0,"
            "\"language\":null},"
            "{\"id\":3,\"name\":\"trap\",\"full_name\":\"owner/trap\","
            "\"description\":\"trap \\\"stargazers_count\\\":99999 "
            "\\\"language\\\":\\\"Rust\\\"\",\"stargazers_count\":7,"
            "\"language\":\"C++\"}]}";
        static SearchRepo repos[8];
        int sn = parse_search_repos(SEARCH, strlen(SEARCH), repos, 8);
        CHECK(sn == 3);
        CHECK(strcmp(repos[0].full_name, "owner/tool") == 0);
        CHECK(strcmp(repos[0].description,
                     "A \"quoted\" tool\nline2\ttab \\ slash / "
                     "\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88 caf\xc3\xa9 "
                     "\xf0\x9f\x98\x80") == 0);
        CHECK(repos[0].stars == 1234);
        CHECK(strcmp(repos[0].language, "C") == 0);
        CHECK(strcmp(repos[1].full_name, "owner/nodesc") == 0);
        CHECK(repos[1].description[0] == '\0');
        CHECK(repos[1].stars == 0);
        CHECK(repos[1].language[0] == '\0');
        CHECK(repos[2].stars == 7); // description trap ignored
        CHECK(strcmp(repos[2].language, "C++") == 0);
        CHECK(parse_search_repos(SEARCH, strlen(SEARCH), repos, 1) == 1);
        static const char* ERR = "{\"message\":\"Not Found\"}";
        CHECK(parse_search_repos(ERR, strlen(ERR), repos, 8) == 0);

        // Long description truncates on a UTF-8 boundary: 254 ASCII
        // bytes then a 3-byte character that cannot fit in 255.
        char big[1024];
        int pos = snprintf(big, sizeof(big),
                           "{\"items\":[{\"full_name\":\"o/r\","
                           "\"description\":\"");
        for (int i = 0; i < 254; i++)
            big[pos++] = 'a';
        pos += snprintf(big + pos, sizeof(big) - (size_t)pos,
                        "\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88 tail\","
                        "\"stargazers_count\":1,\"language\":\"C\"}]}");
        CHECK(parse_search_repos(big, strlen(big), repos, 8) == 1);
        CHECK(strlen(repos[0].description) == 254);
        CHECK(repos[0].stars == 1);
    }

    // -------------------------------------------------------- url encode
    {
        char enc[128];
        url_encode("hello world", enc, sizeof(enc));
        CHECK(strcmp(enc, "hello%20world") == 0);
        url_encode("a+b&c=d", enc, sizeof(enc));
        CHECK(strcmp(enc, "a%2Bb%26c%3Dd") == 0);
        url_encode("Az09-._~", enc, sizeof(enc));
        CHECK(strcmp(enc, "Az09-._~") == 0);
        url_encode("switch 2 \xe3\x83\x86", enc, sizeof(enc));
        CHECK(strcmp(enc, "switch%202%20%E3%83%86") == 0);
        char small[5];
        url_encode("ab cd", small, sizeof(small));
        CHECK(strcmp(small, "ab") == 0); // never splits a %XX triplet
        url_encode(NULL, enc, sizeof(enc));
        CHECK(enc[0] == '\0');
    }

    // ------------------------------------------------------ self-update
    {
        char repo[160];
        // No line at all.
        CHECK(parse_self_repo(CONFIG, repo, sizeof(repo)) == -1);
        // Placeholder (as shipped in the default config).
        CHECK(parse_self_repo(
                  "# gh-updater: self_repo=YOUR_GITHUB_NAME/gh-updater\n",
                  repo, sizeof(repo)) == 0);
        // Placeholder owner with another repo name is still unset.
        CHECK(parse_self_repo(
                  "# gh-updater: self_repo=YOUR_GITHUB_NAME/other\n",
                  repo, sizeof(repo)) == 0);
        // Configured, with surrounding noise and CRLF.
        CHECK(parse_self_repo(
                  "[tool]\nname=x\n"
                  "# gh-updater: self_repo=someone/gh-updater\r\n",
                  repo, sizeof(repo)) == 1);
        CHECK(strcmp(repo, "someone/gh-updater") == 0);
        // Last line wins (template appended, then edited below it).
        CHECK(parse_self_repo(
                  "# gh-updater: self_repo=YOUR_GITHUB_NAME/gh-updater\n"
                  "# gh-updater: self_repo=me/gh-updater\n",
                  repo, sizeof(repo)) == 1);
        CHECK(strcmp(repo, "me/gh-updater") == 0);
        // Invalid values are unconfigured, never downloaded from.
        CHECK(parse_self_repo("# gh-updater: self_repo=noslash\n",
                              repo, sizeof(repo)) == 0);
        CHECK(parse_self_repo("# gh-updater: self_repo=a/b/c\n",
                              repo, sizeof(repo)) == 0);
        CHECK(parse_self_repo("# gh-updater: self_repo=\n",
                              repo, sizeof(repo)) == 0);
        CHECK(parse_self_repo(
                  "# gh-updater: self_repo=https://github.com/a/b\n",
                  repo, sizeof(repo)) == 0);
        // A repo name other than gh-updater is fine.
        CHECK(parse_self_repo("# gh-updater: self_repo=me/my-updater\n",
                              repo, sizeof(repo)) == 1);

        // Self entry shape, unconfigured and configured.
        Tool self;
        self_tool_init(&self, NULL);
        CHECK(self.is_self && !self.self_configured);
        CHECK(strcmp(self.name, "gh-updater") == 0);
        CHECK(strcmp(self.id, "gh-updater") == 0);
        CHECK(strcmp(self.asset, "gh-updater.nro") == 0);
        CHECK(!self.is_zip && !self.channel_pre);
        CHECK(strcmp(self.target, "switch/gh-updater.nro") == 0);
        CHECK(strcmp(self.version_file, "switch/gh-updater.nro") == 0);
        CHECK(self.backup_count == 1 &&
              strcmp(self.backup[0], "switch/gh-updater.nro") == 0);
        self_tool_init(&self, "me/gh-updater");
        CHECK(self.is_self && self.self_configured);
        CHECK(strcmp(self.repo, "me/gh-updater") == 0);
        self_tool_init(&self, "YOUR_GITHUB_NAME/gh-updater");
        CHECK(!self.self_configured);

        // Default self_repo is baked in (Garnet0115/gh-updater):
        // missing line and leftover placeholder resolve to it, a
        // configured line wins, an invalid explicit value does not.
        CHECK(strcmp(SELF_REPO_DEFAULT, "Garnet0115/gh-updater") == 0);
        CHECK(repo_name_valid(SELF_REPO_DEFAULT));
        CHECK(strcmp(resolve_self_repo(-1, ""), SELF_REPO_DEFAULT) == 0);
        CHECK(strcmp(resolve_self_repo(
                         0, "YOUR_GITHUB_NAME/gh-updater"),
                     SELF_REPO_DEFAULT) == 0);
        CHECK(strcmp(resolve_self_repo(0, "YOUR_GITHUB_NAME/other"),
                     SELF_REPO_DEFAULT) == 0);
        CHECK(strcmp(resolve_self_repo(1, "me/gh-updater"),
                     "me/gh-updater") == 0);
        CHECK(resolve_self_repo(0, "noslash") == NULL);
        CHECK(resolve_self_repo(0, "a/b/c") == NULL);
        // The shipped default config carries the preconfigured line.
        CHECK(parse_self_repo(
                  "# gh-updater: self_repo=Garnet0115/gh-updater\n",
                  repo, sizeof(repo)) == 1);
        CHECK(strcmp(repo, "Garnet0115/gh-updater") == 0);
        self_tool_init(&self, resolve_self_repo(-1, ""));
        CHECK(self.self_configured);
        CHECK(strcmp(self.repo, "Garnet0115/gh-updater") == 0);


        // Font setting: ids, last line wins, unknown/missing -> noto.
        // Legacy bundled-font ids (removed in v1.0.4) fall back to noto.
        CHECK(font_id_index("noto") == 0);
        CHECK(font_id_index("custom") == 1);
        CHECK(font_id_index("CUSTOM") == 1);
        CHECK(font_id_index("mplus1p") == -1);
        CHECK(font_id_index("bizudp") == -1);
        CHECK(font_id_index("zenmaru") == -1);
        CHECK(font_id_index("hiragino") == -1);
        CHECK(font_id_index("") == -1);
        CHECK(font_id_index(NULL) == -1);
        CHECK(parse_font_setting("") == 0);
        CHECK(parse_font_setting("# gh-updater: font=noto\n") == 0);
        CHECK(parse_font_setting("# gh-updater: font=custom\n") == 1);
        CHECK(parse_font_setting(
                  "# gh-updater: font=custom\n"
                  "# gh-updater: font=noto\n") == 0);
        CHECK(parse_font_setting("# gh-updater: font=bizudp\n") == 0);
        CHECK(parse_font_setting("# gh-updater: font=mplus1p\n") == 0);
        CHECK(parse_font_setting("# gh-updater: font=zenmaru\n") == 0);
        CHECK(parse_font_setting(
                  "# gh-updater: font=custom\n"
                  "# gh-updater: font=bizudp\n") == 0);
        CHECK(parse_font_setting("# gh-updater: font=bogus\n") == 0);
        CHECK(parse_font_setting("# gh-updater: font= custom \n") == 1);
        CHECK(parse_lang_setting("") == -1);
        CHECK(parse_lang_setting("# gh-updater: lang=ja\n") == 0);
        CHECK(parse_lang_setting("# gh-updater: lang=en\n") == 1);
        CHECK(parse_lang_setting("# gh-updater: lang=EN\n") == 1);
        CHECK(parse_lang_setting("# gh-updater: lang= english \n") == 1);
        CHECK(parse_lang_setting("# gh-updater: lang=bogus\n") == -1);
        CHECK(parse_lang_setting("# gh-updater: lang=en\n"
                                 "# gh-updater: lang=ja\n") == 0);

        // Version comparison across the public 1.0.0 boundary:
        // future tags must sort above the installed 1.0.0.
        CHECK(version_cmp("1.0.1", "1.0.0") > 0);
        CHECK(version_cmp("1.0.3", "1.0.2") > 0);
        CHECK(version_cmp("1.1.0", "1.0.0") > 0);
        CHECK(version_cmp("2.0.0", "1.0.0") > 0);
        CHECK(version_cmp("1.0.0", "1.0.0") == 0);
        CHECK(version_cmp("1.0.0-beta", "1.0.0") < 0);
    }

    // ---- v1.0.5: list scrolling window (hen-switcher ListView).
    {
        ListView v;
        list_view_init(&v);
        CHECK(v.sel == 0 && v.top == 0);
        for (int i = 0; i < 6; i++)
            list_view_move(&v, 12, 5, 1);
        CHECK(v.sel == 6 && v.top == 2); // window follows
        list_view_move(&v, 12, 5, -1);
        CHECK(v.sel == 5 && v.top == 2);
        list_view_init(&v);
        list_view_move(&v, 12, 5, -1); // wrap to the end
        CHECK(v.sel == 11 && v.top == 7);
        list_view_move(&v, 12, 5, 1); // wrap back to the start
        CHECK(v.sel == 0 && v.top == 0);
        v.sel = 11;
        v.top = 7;
        list_view_clamp(&v, 3, 5); // list shrank under selection
        CHECK(v.sel == 2 && v.top == 0);
        list_view_clamp(&v, 0, 5);
        CHECK(v.sel == 0 && v.top == 0);
        list_view_move(&v, 0, 5, 1);
        CHECK(v.sel == 0 && v.top == 0);
        int ty = -1, th = -1;
        list_scrollbar(12, 5, 0, 500, &ty, &th);
        CHECK(ty == 0 && th == 208);
        list_scrollbar(12, 5, 7, 500, &ty, &th);
        CHECK(ty == 292 && th == 208);
        list_scrollbar(5, 5, 0, 500, &ty, &th); // fits: full track
        CHECK(ty == 0 && th == 500);
        list_scrollbar(100, 5, 95, 500, &ty, &th); // min thumb
        CHECK(th == 25 && ty == 475);
    }

    // ---- v1.0.5: marquee timing / offset.
    {
        // Fits: never scrolls.
        CHECK(marquee_max_offset(400, 400) == 0);
        CHECK(marquee_max_offset(300, 400) == 0);
        CHECK(marquee_cycle_ms(300, 400) == 0);
        MarqueeState ms = marquee_eval(5000, 300, 400);
        CHECK(ms.offset == 0 && !ms.scrolling);
        // Overflow 600px at 110px/s: leg = ceil(600000/110) ms.
        CHECK(marquee_max_offset(1000, 400) == 600);
        CHECK(marquee_scroll_ms(1000, 400) == 5455);
        CHECK(marquee_cycle_ms(1000, 400) ==
              MARQUEE_DELAY_MS + 5455 + MARQUEE_PAUSE_MS + 5455);
        ms = marquee_eval(0, 1000, 400); // start rest (ellipsis)
        CHECK(ms.offset == 0 && !ms.scrolling);
        ms = marquee_eval(MARQUEE_DELAY_MS - 1, 1000, 400);
        CHECK(ms.offset == 0 && !ms.scrolling);
        ms = marquee_eval(MARQUEE_DELAY_MS, 1000, 400);
        CHECK(ms.offset == 0 && ms.scrolling);
        // ~110px after one second of scrolling.
        ms = marquee_eval(MARQUEE_DELAY_MS + 1000, 1000, 400);
        CHECK(ms.scrolling && ms.offset >= 105 && ms.offset <= 115);
        // End of the leg + pause: end fully revealed.
        ms = marquee_eval(MARQUEE_DELAY_MS + 5455, 1000, 400);
        CHECK(ms.offset == 600 && ms.scrolling);
        ms = marquee_eval(MARQUEE_DELAY_MS + 5455 +
                              MARQUEE_PAUSE_MS - 1,
                          1000, 400);
        CHECK(ms.offset == 600 && ms.scrolling);
        // Scrolling back.
        ms = marquee_eval(MARQUEE_DELAY_MS + 5455 +
                              MARQUEE_PAUSE_MS + 2727,
                          1000, 400);
        CHECK(ms.scrolling && ms.offset > 250 && ms.offset < 350);
        // Cycle wraps to the rest phase.
        ms = marquee_eval(marquee_cycle_ms(1000, 400), 1000, 400);
        CHECK(ms.offset == 0 && !ms.scrolling);
        ms = marquee_eval(marquee_cycle_ms(1000, 400) +
                              MARQUEE_DELAY_MS + 1000,
                          1000, 400);
        CHECK(ms.scrolling && ms.offset >= 105 && ms.offset <= 115);
    }

    // ---- v1.0.5: backup cap pruning (per tool, newest exempt).
    {
        BackupCapItem items[] = {
            { "tool-a", 100, false }, { "tool-a", 90, false },
            { "tool-a", 80, false },  { "tool-a", 70, false },
            { "tool-a", 60, false },  { "tool-b", 50, false },
            { "tool-b", 40, false },  { "tool-b", 30, false },
            { "tool-b", 20, false },
        };
        bool flags[9];
        // Unlimited: nothing pruned.
        CHECK(backup_cap_prune_select(items, 9, 0, flags) == 0);
        // Cap 3: A keeps newest(100, exempt) + 90/80/70, deletes
        // 60. B keeps newest(50) + 40/30/20, deletes nothing.
        CHECK(backup_cap_prune_select(items, 9, 3, flags) == 1);
        CHECK(flags[4] && !flags[0] && !flags[1] && !flags[8]);
        // Cap 1: newest + 1 older per tool.
        CHECK(backup_cap_prune_select(items, 9, 1, flags) == 5);
        CHECK(!flags[0] && !flags[1] && flags[2] && flags[3] &&
              flags[4]);
        CHECK(!flags[5] && !flags[6] && flags[7] && flags[8]);
        // Caller-exempt oldest (the backup an update relied on)
        // is kept and does not count: cap 3 now deletes nothing.
        items[4].exempt = true;
        CHECK(backup_cap_prune_select(items, 9, 3, flags) == 0);
        items[4].exempt = false;
        // A single backup is always the newest: never pruned.
        BackupCapItem one[] = { { "solo", 10, false } };
        bool one_flag[1];
        CHECK(backup_cap_prune_select(one, 1, 3, one_flag) == 0);
        CHECK(!one_flag[0]);
        // Equal mtimes: earlier-listed is the newest.
        BackupCapItem ties[] = {
            { "t", 10, false }, { "t", 10, false },
            { "t", 10, false },
        };
        bool tie_flags[3];
        CHECK(backup_cap_prune_select(ties, 3, 1, tie_flags) == 1);
        CHECK(!tie_flags[0] && !tie_flags[1] && tie_flags[2]);
        // Cap values / cycling / setting parse.
        CHECK(backup_cap_value_valid(0) && backup_cap_value_valid(3) &&
              backup_cap_value_valid(5) &&
              backup_cap_value_valid(10));
        CHECK(!backup_cap_value_valid(1) &&
              !backup_cap_value_valid(-3));
        CHECK(backup_cap_next_value(0) == 3);
        CHECK(backup_cap_next_value(3) == 5);
        CHECK(backup_cap_next_value(5) == 10);
        CHECK(backup_cap_next_value(10) == 0);
        CHECK(parse_backup_cap_setting("") == 0);
        CHECK(parse_backup_cap_setting(
                  "# gh-updater: backup_cap=3\n") == 3);
        CHECK(parse_backup_cap_setting(
                  "# gh-updater: backup_cap=3\n"
                  "# gh-updater: backup_cap=10\n") == 10);
        CHECK(parse_backup_cap_setting(
                  "# gh-updater: backup_cap=7\n") == 0);
        CHECK(parse_backup_cap_setting(
                  "# gh-updater: backup_cap=5\n"
                  "# gh-updater: backup_cap=bogus\n") == 5);
    }

    // ---- v1.0.5: backup deletion path safety.
    {
        CHECK(backup_path_ok(
            "sdmc:/switch/gh-updater-backup/nx2-flow/0.8.2"));
        CHECK(backup_path_ok(
            "sdmc:/switch/nx2-flow-updater-backup/0.7.4"));
        // Roots themselves and tool folders are not deletable.
        CHECK(!backup_path_ok("sdmc:/switch/gh-updater-backup"));
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup/nx2-flow"));
        CHECK(!backup_path_ok(
            "sdmc:/switch/nx2-flow-updater-backup"));
        // Deeper paths, traversal, trailing slash, outside.
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup/nx2-flow/0.8.2/x"));
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup/../kaihen"));
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup/nx2-flow/.."));
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup/nx2-flow/."));
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup/nx2-flow/0.8.2/"));
        CHECK(!backup_path_ok("sdmc:/kaihen"));
        CHECK(!backup_path_ok("sdmc:/switch/gh-updater/tools.txt"));
        CHECK(!backup_path_ok(
            "sdmc:/switch/gh-updater-backup2/nx2-flow/0.8.2"));
        CHECK(!backup_path_ok(NULL));
        CHECK(!backup_path_ok(""));
    }

    // ---- v1.0.5: filer path safety / protection.
    {
        CHECK(filer_path_ok("sdmc:/"));
        CHECK(filer_path_ok("sdmc:/switch/gh-updater/tools.txt"));
        CHECK(!filer_path_ok("sdmc:/switch/../kaihen"));
        CHECK(!filer_path_ok("sdmc:/switch/./x"));
        CHECK(!filer_path_ok("sdmc:/switch//x"));
        CHECK(!filer_path_ok("sdmc:/switch/"));
        CHECK(!filer_path_ok("/switch/x"));
        CHECK(!filer_path_ok("sdmc:\\switch\\x"));
        CHECK(!filer_path_ok(NULL));
        // Protected: live set, hbmenu, own folder (and inside).
        CHECK(filer_protected("sdmc:/"));
        CHECK(filer_protected("sdmc:/kaihen"));
        CHECK(filer_protected("sdmc:/kaihen/hen/main"));
        CHECK(filer_protected("sdmc:/hbmenu.nro"));
        CHECK(filer_protected("sdmc:/switch/gh-updater"));
        CHECK(filer_protected("sdmc:/switch/gh-updater/tools.txt"));
        CHECK(filer_protected("sdmc:/switch/../kaihen"));
        // Not protected: lookalikes and other tools.
        CHECK(!filer_protected("sdmc:/kaihen2"));
        CHECK(!filer_protected("sdmc:/hbmenu.nro.bak"));
        CHECK(!filer_protected("sdmc:/switch/gh-updater2"));
        CHECK(!filer_protected("sdmc:/switch/hen-switcher"));
        CHECK(!filer_protected("sdmc:/switch/gh-updater-backup"));
        CHECK(!filer_protected("sdmc:/games/x.nro"));
        // Warn paths.
        CHECK(filer_warn_path("sdmc:/switch/other-tool/x.nro"));
        CHECK(filer_warn_path("sdmc:/kaihen.prev-20270101-000000"));
        CHECK(!filer_warn_path("sdmc:/kaihen")); // protected, not warn
        CHECK(!filer_warn_path("sdmc:/games/x.nro"));
        // Names.
        CHECK(filer_name_ok("new folder"));
        CHECK(filer_name_ok("game.nro"));
        CHECK(!filer_name_ok(""));
        CHECK(!filer_name_ok("."));
        CHECK(!filer_name_ok(".."));
        CHECK(!filer_name_ok("a/b"));
        CHECK(!filer_name_ok("a:b"));
        CHECK(!filer_name_ok("trailing."));
        CHECK(!filer_name_ok("trailing "));
        // Into-itself and sort order.
        CHECK(filer_within("sdmc:/a", "sdmc:/a"));
        CHECK(filer_within("sdmc:/a", "sdmc:/a/b/c"));
        CHECK(!filer_within("sdmc:/a", "sdmc:/ab"));
        CHECK(filer_sort_cmp(true, "zzz", false, "aaa") < 0);
        CHECK(filer_sort_cmp(false, "aaa", true, "zzz") > 0);
        CHECK(filer_sort_cmp(false, "Apple", false, "banana") < 0);
        CHECK(filer_sort_cmp(false, "same", false, "SAME") == 0);
        // Protection setting parse (default ON).
        CHECK(parse_filer_protect_setting("") == 1);
        CHECK(parse_filer_protect_setting(
                  "# gh-updater: filer_protect=off\n") == 0);
        CHECK(parse_filer_protect_setting(
                  "# gh-updater: filer_protect=off\n"
                  "# gh-updater: filer_protect=on\n") == 1);
        CHECK(parse_filer_protect_setting(
                  "# gh-updater: filer_protect=bogus\n") == 1);
    }

    printf(failures ? "%d FAILURES\n" : "all host tests passed\n", failures);
    return failures ? 1 : 0;
}
