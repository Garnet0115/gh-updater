# gh-updater

**English** | [日本語](#日本語) | [中文](README.zh.md) | [한국어](README.ko.md) | [Español](README.es.md)

A generic GitHub release updater that runs on the Switch 2 itself
(kaiHEN homebrew). It downloads release assets over HTTPS and
installs them to the SD card, with backup and rollback. No PC or
SD-card swapping needed.

## Features

- Opens on a GitHub browser home screen. Keyword search, direct
  URL entry, and bookmarks can all feed straight into the
  update-candidate list
- Graphical UI (Japanese / English display, D-pad / stick / touch
  support). Falls back to a text UI in environments where the
  framebuffer is unavailable
- Stable / prerelease (beta / alpha) channel toggle (X button)
- Check-all for updates across every tool (X button; does not
  install anything)
- **Self-update**: gh-updater itself can be updated from this
  repository's releases (see "Self-update" below)
- Font: bundled Noto Sans CJK JP (OFL). Your own font file
  (`sdmc:/switch/gh-updater/font.ttf`) can also be used (see below)
- **Backup manager** (home screen): list and delete every tool's
  backups, and set a per-tool retention cap (unlimited/3/5/10)
- **File manager** (home screen): browse the SD card, rename,
  copy, move, delete, and create folders. The live environment
  (`/kaihen`, `hbmenu.nro`) and gh-updater's own folder are
  protected
- Every list scrolls (D-pad hold-repeat, stick, scrollbar,
  position indicator). Long names marquee horizontally on the
  selected row so the end can be read
- Built-in presets only cover **tools that are NOT installable via
  brewstore** (nx2-flow / S2-Loader / SeedSwap / HEN Switcher).
  Anything available on brewstore should be installed from there.
  There are no restrictions on tools you add yourself via search
  or URL

## Language settings

Pick Japanese or English from "Language" on the home screen.
Moving up/down previews the choice on the spot; A confirms and B
reverts. The selection is recorded in the
`# gh-updater: lang=<ja|en>` line in `tools.txt` and applied on
the next launch. With no lang line, the console language decides
(Japanese console = Japanese, otherwise English). An explicit
setting always wins.

## Install

1. Download `gh-updater.nro` from the releases and copy it to
   `/switch/` on the SD card
2. Start kaiHEN and open gh-updater from hbmenu
3. On first run, the tool list `/switch/gh-updater/tools.txt` is
   created automatically

## Prerequisites (network connection)

Before connecting the console to Wi-Fi, set up 90DNS.

- Primary DNS: `163.172.141.219`
- Secondary DNS: `207.246.121.77` (for Asia/Oceania)
- Disable IPv6, or block it by entering `::` in both IPv6 DNS
  fields

The only connection targets are github.com / api.github.com and
GitHub's CDN. Even so, connecting the console to the network
carries its own risks (updates, bans). Use at your own risk.

## Self-update

gh-updater itself is included in the update-candidate list. It
ships preconfigured with the official repository
Garnet0115/gh-updater, so self-update works with no extra setup.

`tools.txt` contains the following line from the start:

```
# gh-updater: self_repo=Garnet0115/gh-updater
```

If you fork it and want to update from your own repository,
rewrite this line to your own `owner/repo` and restart
gh-updater (the release must contain an asset with the fixed
name `gh-updater.nro`). Only while `self_repo` holds an invalid
value does it show "自己更新: 要設定" (self-update: needs setup)
and download nothing. Updating follows the same flow as a normal
tool; restart gh-updater when it finishes and you are on the new
version.

## Font

Pick the display font from "Font settings" on the home screen
(live preview with up/down, A to confirm; the selection is saved
as `# gh-updater: font=<id>` in `tools.txt`).

The only bundled font is Noto Sans CJK JP (OFL license; license
text in `tools/licenses/`). Its charset extends beyond ASCII,
kana, and punctuation to all JIS X 0208 level-1 kanji (2965
chars), so external text such as GitHub repository descriptions
renders almost completely.

- `noto` — Noto Sans CJK JP (standard, bundled)
- `custom` — your own font file (see below)

M PLUS 1p / BIZ UDPGothic / Zen Maru Gothic, bundled up to
v1.0.3, were dropped in v1.0.4 to avoid the size increase from
the charset expansion. If an old font name remains in
`tools.txt`, it falls back to Noto automatically. To use UDP or
similar, place that font file as a custom font.

Custom font (`custom`): place your own font file at
`sdmc:/switch/gh-updater/font.ttf` (`font.otf` / `font.ttc` also
work; for TTC, the first face is used) and it becomes
selectable. Glyph data is generated at runtime with
stb_truetype. If the file is missing or corrupt, it falls back
to Noto.

Commercial fonts such as Hiragino or Meiryo UI are not included,
as they cannot be bundled or redistributed. If you want to use
BIZ UDPGothic, Hiragino, Meiryo UI, or similar, place your own
copy at the location above (for personal use only).

Text is baked at exactly the sizes the UI draws
(24/28/32/36/42/46 px), so there is no scaling blur.

## Backup manager

From "Backup manager" on the home screen, you can list every
backup under `/switch/gh-updater-backup/` (including the old
nx2-flow backup location `/switch/nx2-flow-updater-backup/`)
with tool name, date/time, and size. Y (or A) deletes one entry
after you confirm its path and size.

X cycles the per-tool retention cap through unlimited (default)
→ 3 → 5 → 10. **The newest backup of each tool is exempt from
the cap**; the cap only applies to older ones (with a cap of 3,
the newest plus up to 3 older backups remain). Lowering the cap
deletes the old ones after confirming how many will be removed.
The same cleanup also runs right after a successful update (the
backup created by, or relied on for, that update is excluded
from the cleanup). The setting is recorded in the
`# gh-updater: backup_cap=<0|3|5|10>` line in `tools.txt`.
Deletion is strictly limited to backup folders directly under
the two backup locations above. The Y button on the tool detail
screen (restore the most recent backup) works as before.

## File manager

From "File manager" on the home screen, you can browse the SD
card (`sdmc:/`). Folders first, sorted by name, with size,
date/time, and free-space display. A opens a folder (on a file,
the action menu), X opens the action menu (rename / copy / move
/ delete), Y creates a new folder, and B goes up. Copy and move
let you pick the destination folder, with progress display,
free-space check, and overwrite confirmation. Rename and new
folder use the system keyboard (or the built-in keyboard if it
cannot be opened).

**Protection** (default: on): the live environment `/kaihen`,
`hbmenu.nro`, and gh-updater's own folder `/switch/gh-updater`
cannot be deleted, moved, or renamed, and cannot be used as a
copy destination (copying out of a protected location is
allowed). The Minus button toggles protection. Turning it off,
and operating on a protected target while it is off, both bring
up a strong confirmation that spells out the path. The setting
is recorded in the `# gh-updater: filer_protect=<on|off>` line
in `tools.txt`. Other locations related to homebrew apps, such
as under `/switch`, also show a warning confirmation before the
operation. Paths are confined to inside `sdmc:/`, and things
like `..` are rejected.

Note that the updater's own install process still never writes
to `kaihen/` or `nx2-flow/compat/`, as before. The file manager
only performs operations you explicitly select on screen.

## Safety design

- Downloads are fetched in full to a temporary file and verified
  (HTTP 200, size match, the zip opens and contains the required
  files, NRO0 magic for .nro) before extraction. If anything
  fails along the way, your current environment stays as it is
- Before overwriting, the current program files are set aside in
  `/switch/gh-updater-backup/<tool>/<version>/`; if the backup
  fails, the install itself is aborted. The Y button restores
  the most recent backup
- Zip extraction stays inside each tool's allowed folder prefix.
  Paths under `kaihen/`, under `nx2-flow/compat/`, absolute
  paths, and paths containing `..` are always rejected, no
  matter what the configuration says
- Each file is written under a temporary name and renamed after
  a size check. Only its own temporary files are ever deleted
- TLS uses the console's ssl service (the system trust store),
  verifying the CA, hostname, and date
- Stable-release checks basically do not use the GitHub API
  (the releases/latest redirect plus asset URL construction).
  Only prereleases and search use the API
- Logs are appended to `/switch/gh-updater.log`

## Adding tools

Adding via search, URL, or bookmarks is the easy way. To write
one by hand, add a `[tool]` block to
`/switch/gh-updater/tools.txt` and restart. For format details,
see the comments at the top of tools.txt and the distributed
README.

## Build

devkitPro + ounce-devkit (for Switch 2) are required.

```sh
export DEVKITPRO=/opt/devkitpro
make
```

Configuration used during development:

- devkitA64 r29.2, switch-tools, switch-zlib (minizip bundled)
- libounce 20261127 / libkaihen 20261201.1 (official ouncebrew
  packages)

Regenerating the font atlas (not normally needed;
`source/font_data.h` is bundled pre-generated):

```sh
python3 tools/make_font.py
```

Host-side tests (config parsing, release parsing, safety checks,
etc.):

```sh
cd tests && cc -I../source -o host_test host_test.c && ./host_test
```

## History

v1.0.0 was the first public release (the latest is v1.0.5). The
development builds before that (2026-12-15–16) are kept as beta
versions in [CHANGELOG.md](CHANGELOG.md).

## Credits

- ouncebrew (kaiHEN / libounce / ounce-devkit)
- Bundled font: Noto Sans CJK JP (SIL Open Font License 1.1; see
  `tools/licenses/`)
- stb_truetype (Sean Barrett, public domain/MIT)
- The authors of the tools it updates (nx2-flow, S2-Loader,
  SeedSwap, HEN Switcher, and others)

## About the author

I live in Japan and call myself an ideas man. I think I have curiosity and imagination, but I can't program at all, so I leave that side to my reliable partner. Respect to the pioneers around the world. And please, send me your opinions and any edge cases you notice — the more, the better.

## License

GPL-3.0-or-later ([LICENSE](LICENSE)).

## 日本語

Switch 2（kaiHEN環境）本体だけで、GitHubリリースをダウンロードして
ホームブリューツールを更新する汎用アップデーターです。
PCもSDカードの抜き差しも不要です。

### 特徴

- 起動するとGitHubブラウザのホーム画面が開きます。
  キーワード検索・URL直接入力・ブックマークから、そのまま
  更新候補に追加できます
- グラフィカルUI（日本語 / English表示、十字キー/スティック/タッチ対応）。
  フレームバッファが使えない環境ではテキストUIにフォールバック
- 安定版 / プレリリース（β・α）のチャンネル切替（Xボタン）
- 全ツールの更新チェック（Xボタン、インストールはしない）
- **自己更新**: gh-updater自身もこのリポジトリのリリースから
  更新できます（下記「自己更新」参照）
- フォント: 同梱はNoto Sans CJK JP（OFL）。自分のフォントファイル
  （`sdmc:/switch/gh-updater/font.ttf`）も使えます（下記）
- **バックアップ管理**（ホーム画面）: 全ツールのバックアップを
  一覧・削除でき、ツールごとの保持上限（無制限/3/5/10）も設定できます
- **ファイル管理**（ホーム画面）: SDカードのブラウズ、名前変更、
  コピー、移動、削除、新規フォルダ。現在の環境（`/kaihen`、
  `hbmenu.nro`）とgh-updater自身のフォルダは保護されます
- リストはすべてスクロール対応（十字キー長押し・スティック・
  スクロールバー・位置表示）。長い名前は選択行だけ横スクロール
  （マーキー）して末尾まで読めます
- 内蔵プリセットは **brewstoreでインストールできないツールだけ**
  です（nx2-flow / S2-Loader / SeedSwap / HEN Switcher）。
  brewstoreにあるものはそちらで入れてください。検索・URLから自分で追加する分には
  制限はありません

### 言語設定

ホーム画面の「言語設定」から日本語 / English を選べます。
上下でその場でプレビューされ、Aで決定、Bで元に戻ります。
選択は `tools.txt` の `# gh-updater: lang=<ja|en>` 行に記録され、
次回起動時にも反映されます。lang行が無い場合は本体の言語で
決まります（日本語の本体なら日本語、それ以外は英語）。
明示した設定が常に優先されます。

### 入れ方

1. リリースから `gh-updater.nro` をダウンロードし、SDカードの
   `/switch/` にコピーする
2. kaiHENを起動し、hbmenuから gh-updater を開く
3. 初回起動でツール一覧 `/switch/gh-updater/tools.txt` が
   自動で作られます

### 前提（ネット接続）

本体をWi-Fiにつなぐ前に、90DNSを設定してください。

- 優先DNS: `163.172.141.219`
- 代替DNS: `207.246.121.77`（アジア・オセアニア向け）
- IPv6は無効化するか、IPv6のDNS両方に `::` を入れて塞ぐ

接続先は github.com / api.github.com とGitHubのCDNだけです。
ただし本体をネットに接続すること自体のリスク（更新・BAN）は
残ります。自己責任でどうぞ。

### 自己更新

更新候補一覧に gh-updater 自身が入っています。公式リポジトリ
Garnet0115/gh-updater が設定済みの状態で出荷されるので、
追加の設定なしでそのまま自己更新できます。

`tools.txt` には次の行が最初から入っています。

```
# gh-updater: self_repo=Garnet0115/gh-updater
```

forkして自分のリポジトリから更新したい場合は、この行を自分の
`owner/repo` に書き換えてgh-updaterを再起動してください
（リリースには固定名 `gh-updater.nro` のアセットが必要です）。
self_repo が不正な値の間だけ「自己更新: 要設定」と表示され、
何もダウンロードしません。通常のツールと同じ流れで更新でき、
終わったらgh-updaterを再起動すると新版になります。

### フォント

ホーム画面の「フォント設定」から表示フォントを選べます
（上下でライブプレビュー、Aで決定。選択は `tools.txt` の
`# gh-updater: font=<id>` に保存されます）。

同梱フォントはNoto Sans CJK JPのみです（OFLライセンス、
ライセンス文: `tools/licenses/`）。収録文字はASCII・かな・
記号に加えてJIS第一水準漢字（2965字）まで広げてあるので、
GitHubのリポジトリ説明文のような外部テキストの漢字もほぼ
表示できます。

- `noto` — Noto Sans CJK JP（標準・同梱）
- `custom` — 自分のフォントファイル（下記）

v1.0.3まで同梱していたM PLUS 1p / BIZ UDPGothic /
Zen Maru Gothicは、漢字拡張に伴うサイズ増を避けるため
v1.0.4で外しました。`tools.txt` に旧フォント名が残っている
場合は自動でNotoにフォールバックします。UDPなどを使いたい
場合は、そのフォントファイルをカスタムとして置いてください。

カスタムフォント（`custom`）: 自分のフォントファイルを
`sdmc:/switch/gh-updater/font.ttf`（`font.otf` / `font.ttc` でも可、
TTCは最初のフェイス）に置くと選べるようになります。実行時に
stb_truetypeで描画用データを生成します。ファイルが無い・壊れて
いる場合はNotoにフォールバックします。

ヒラギノやメイリオUIのような商用フォントは同梱・再配布できない
ため入っていません。BIZ UDPGothicやヒラギノ、メイリオUIなどを
使いたい場合は自分のコピーを上記の場所に置いてください
（個人利用の範囲で）。

文字はUIで使うサイズ（24/28/32/36/42/46px）ぴったりで焼き込んで
いるので、拡大縮小によるぼやけはありません。

### バックアップ管理

ホーム画面の「バックアップ管理」で、`/switch/gh-updater-backup/`
配下（旧nx2-flow用バックアップの
`/switch/nx2-flow-updater-backup/` も含む）の全バックアップを
ツール名・日時・サイズ付きで一覧できます。Y（またはA）で、
パスとサイズを確認してから1件削除できます。

Xでツールごとの保持上限を 無制限（初期値）→ 3 → 5 → 10 と
切り替えられます。**各ツールの最新バックアップは上限の対象外**
で、上限はそれより古い分にだけ効きます（上限3なら最新＋古い3件
まで残ります）。上限を下げると、削除される件数を確認してから
古いものが削除されます。更新が成功した直後にも同じ整理が走ります
（その更新で作った／頼ったバックアップは整理から除外されます）。
設定は `tools.txt` の `# gh-updater: backup_cap=<0|3|5|10>` 行に
記録されます。削除は上記2つのバックアップ置き場の直下の
バックアップフォルダだけに厳密に限定されます。
ツール詳細のYボタン（直近バックアップへ復元）は従来どおりです。

### ファイル管理

ホーム画面の「ファイル管理」でSDカード（`sdmc:/`）をブラウズ
できます。フォルダ優先・名前順、サイズ・日時・空き容量表示付き。
Aでフォルダを開く（ファイルでは操作メニュー）、Xで操作メニュー
（名前を変更／コピー／移動／削除）、Yで新規フォルダ、Bで上へ。
コピー・移動は保存先フォルダを選んで実行し、進捗表示・空き容量
チェック・上書き確認があります。名前変更と新規フォルダは
システムキーボード（開けない場合は内蔵キーボード）で入力します。

**保護**（初期値: 有効）: 現在の環境 `/kaihen`、`hbmenu.nro` と
gh-updater自身のフォルダ `/switch/gh-updater` は、削除・移動・
名前変更ができず、コピー先にもできません（保護対象から
コピーして持ち出すのは可能です）。−ボタンで保護を切り替えられ
ます。無効にする時と、無効中に保護対象を操作する時は、パスを
明示した強い確認が出ます。設定は `tools.txt` の
`# gh-updater: filer_protect=<on|off>` 行に記録されます。
`/switch` 配下など他の自作アプリに関係する場所も、操作前に
警告確認が出ます。パスは `sdmc:/` の内側だけに限定され、
`..` などは拒否されます。

なお、アップデーター本体のインストール処理が `kaihen/` や
`nx2-flow/compat/` に書かない安全設計は従来どおりです。
ファイル管理は、あなたが画面で明示的に選んだ操作だけを行います。

### 安全設計

- ダウンロードは一時ファイルに全量落として検証（HTTP 200、
  サイズ一致、zipが開けるか・必須ファイルがあるか、.nroは
  NRO0マジック）してから展開します。途中で失敗しても
  今の環境はそのままです
- 上書き前に現在のプログラムファイルを
  `/switch/gh-updater-backup/<ツール>/<バージョン>/` に退避し、
  バックアップに失敗したらインストール自体を中止します。
  Yボタンで直近のバックアップに戻せます
- zipの展開はツールごとの許可フォルダ接頭辞の内側だけ。
  `kaihen/` 配下、`nx2-flow/compat/` 配下、絶対パス、`..` を
  含むパスは設定で何を書いても常に拒否されます
- 各ファイルは一時名に書いてサイズ照合後にrenameします。
  消すのは自分の一時ファイルだけです
- TLSは本体のsslサービス（システムの信頼ストア）で、
  CA・ホスト名・日付を検証します
- 安定版チェックは基本GitHub APIを使いません
  （releases/latestのリダイレクト＋アセットURL組み立て）。
  プレリリースと検索のみAPIを使います
- ログは `/switch/gh-updater.log` に追記されます

### ツールの追加

検索・URL・ブックマークから追加するのが簡単です。手で書く場合は
`/switch/gh-updater/tools.txt` に `[tool]` ブロックを足して
再起動してください。書式の詳細はtools.txt冒頭のコメントと、
配布READMEを参照してください。

### ビルド

devkitPro + ounce-devkit（Switch 2向け）が必要です。

```sh
export DEVKITPRO=/opt/devkitpro
make
```

開発時に使った構成:

- devkitA64 r29.2、switch-tools、switch-zlib（minizip同梱）
- libounce 20261127 / libkaihen 20261201.1（ouncebrew公式パッケージ）

フォントアトラスの再生成（通常は不要。`source/font_data.h` は
生成済みを同梱しています）:

```sh
python3 tools/make_font.py
```

ホスト側テスト（設定パース、リリース解析、安全判定など）:

```sh
cd tests && cc -I../source -o host_test host_test.c && ./host_test
```

### 履歴

v1.0.0が最初の公開版です（最新はv1.0.5）。それまでの開発ビルド（2026-12-15〜16）は
beta版として [CHANGELOG.md](CHANGELOG.md) に残しています。

### クレジット

- ouncebrew（kaiHEN / libounce / ounce-devkit）
- 同梱フォント: Noto Sans CJK JP（SIL Open Font License 1.1、
  `tools/licenses/` 参照）
- stb_truetype（Sean Barrett、パブリックドメイン/MIT）
- 更新対象ツールの作者のみなさん（nx2-flow、S2-Loader、SeedSwap、
  HEN Switcherほか）

### 作者について

日本在住、自称アイデアマンです。興味と発想力はあるのかと思いますが、プログラミングが全然できないので、そっち方面は頼れる相棒に任せてます。世界中の先駆者に敬意を。そしてみんなの意見や、気になるエッジケースはドシドシ連絡ください。

### ライセンス

GPL-3.0-or-later（[LICENSE](LICENSE)）。
