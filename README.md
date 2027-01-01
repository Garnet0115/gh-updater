# gh-updater

Switch 2（kaiHEN環境）本体だけで、GitHubリリースをダウンロードして
ホームブリューツールを更新する汎用アップデーターです。
PCもSDカードの抜き差しも不要です。

*A generic GitHub release updater that runs on the Switch 2 itself
(kaiHEN homebrew). Downloads release assets over HTTPS and installs
them to the SD card, with backup and rollback.*

## 特徴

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

## 言語設定

ホーム画面の「言語設定」から日本語 / English を選べます。
上下でその場でプレビューされ、Aで決定、Bで元に戻ります。
選択は `tools.txt` の `# gh-updater: lang=<ja|en>` 行に記録され、
次回起動時にも反映されます。lang行が無い場合は本体の言語で
決まります（日本語の本体なら日本語、それ以外は英語）。
明示した設定が常に優先されます。

## 入れ方

1. リリースから `gh-updater.nro` をダウンロードし、SDカードの
   `/switch/` にコピーする
2. kaiHENを起動し、hbmenuから gh-updater を開く
3. 初回起動でツール一覧 `/switch/gh-updater/tools.txt` が
   自動で作られます

## 前提（ネット接続）

本体をWi-Fiにつなぐ前に、90DNSを設定してください。

- 優先DNS: `163.172.141.219`
- 代替DNS: `207.246.121.77`（アジア・オセアニア向け）
- IPv6は無効化するか、IPv6のDNS両方に `::` を入れて塞ぐ

接続先は github.com / api.github.com とGitHubのCDNだけです。
ただし本体をネットに接続すること自体のリスク（更新・BAN）は
残ります。自己責任でどうぞ。

## 自己更新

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

## フォント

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

## バックアップ管理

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

## ファイル管理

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

## 安全設計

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

## ツールの追加

検索・URL・ブックマークから追加するのが簡単です。手で書く場合は
`/switch/gh-updater/tools.txt` に `[tool]` ブロックを足して
再起動してください。書式の詳細はtools.txt冒頭のコメントと、
配布READMEを参照してください。

## ビルド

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

## 履歴

v1.0.0が最初の公開版です（最新はv1.0.5）。それまでの開発ビルド（2026-12-15〜16）は
beta版として [CHANGELOG.md](CHANGELOG.md) に残しています。

## クレジット

- ouncebrew（kaiHEN / libounce / ounce-devkit）
- 同梱フォント: Noto Sans CJK JP（SIL Open Font License 1.1、
  `tools/licenses/` 参照）
- stb_truetype（Sean Barrett、パブリックドメイン/MIT）
- 更新対象ツールの作者のみなさん（nx2-flow、S2-Loader、SeedSwap、
  HEN Switcherほか）

## 作者について

日本在住、自称アイデアマンです。
興味と発想力はあるのかと思いますが、プログラミングが全然できないので、そっち方面は頼れる相棒に任せてます。
世界中の先駆者に敬意を。
そしてみんなの意見や、気になるエッジケースはドシドシ連絡ください。

## ライセンス

GPL-3.0-or-later（[LICENSE](LICENSE)）。

## English

gh-updater is a generic GitHub release updater that runs on the
Switch 2 itself (kaiHEN homebrew). It downloads release assets
over HTTPS and installs them to the SD card, with backup and
rollback. No PC or SD-card swapping needed.

Features:

- Opens on a GitHub browser home screen: keyword search, direct
  URL entry, and bookmarks, all feeding the update-candidate list
- Graphical UI in Japanese or English (D-pad / stick / touch),
  with a text-UI fallback if the framebuffer is unavailable
- Stable / prerelease channel toggle (X), check-all (X)
- Self-update from this repository's releases
- Font: bundled Noto Sans CJK JP (OFL), plus your own custom
  font file
- Backup manager (home screen): list and delete every tool's
  backups, with a per-tool retention cap (unlimited/3/5/10;
  the newest backup of each tool is always exempt)
- File manager (home screen): browse the SD card, rename, copy,
  move, delete, create folders. The live set (/kaihen,
  hbmenu.nro) and gh-updater's own folder are protected
  (protection toggle with the Minus button; persisted as
  `# gh-updater: filer_protect=<on|off>` in tools.txt, the cap
  as `# gh-updater: backup_cap=<0|3|5|10>`)
- Every list scrolls (D-pad hold-repeat, stick, scrollbar,
  position indicator), and long names marquee horizontally on
  the selected row so the end can be read
- Built-in presets only cover tools that are NOT installable via
  brewstore (nx2-flow / S2-Loader / SeedSwap / HEN Switcher);
  anything you add yourself via search/URL is unrestricted

Install:

1. Download `gh-updater.nro` from the releases and copy it to
   `/switch/` on the SD card
2. Start kaiHEN and open gh-updater from hbmenu
3. On first run, `/switch/gh-updater/tools.txt` is created

Before connecting the console to Wi-Fi, set 90DNS (primary
`163.172.141.219`, secondary `207.246.121.77` for Asia/Oceania;
disable IPv6 or set both IPv6 DNS fields to `::`).

Language: pick Japanese or English from "Language" on the home
screen (live preview, A to confirm). The choice is stored as
`# gh-updater: lang=<ja|en>` in tools.txt. With no lang line, the
console language decides (Japanese console = Japanese, otherwise
English); an explicit setting always wins.

Font: pick from "Font settings" on the home screen. The bundled
font is Noto Sans CJK JP (OFL; license in `tools/licenses/`).
For a custom font, place your own file at
`sdmc:/switch/gh-updater/font.ttf` (`.otf` / `.ttc` also work;
first face for TTC) and select "Custom" — glyphs are rendered at
runtime. Other typefaces (e.g. BIZ UDPGothic, Hiragino, Meiryo
UI) are not bundled; supply your own copy for personal use.
(The M PLUS 1p / BIZ UDPGothic / Zen Maru Gothic bundles were
dropped in v1.0.4 to keep the .nro small after the charset
expansion; legacy `font=` values fall back to Noto.) The bundled
charset covers ASCII, kana, punctuation and all JIS X 0208
level-1 kanji (2965 chars), so external text such as GitHub
repository descriptions renders almost completely. Text is baked
at exactly the sizes the UI draws (24/28/32/36/42/46 px), so
there is no scaling blur.

## About the author

I live in Japan and call myself an ideas man. I think I have curiosity and imagination, but I can't program at all, so I leave that side to my reliable partner. Respect to the pioneers around the world. And please, send me your opinions and any edge cases you notice — the more, the better.
