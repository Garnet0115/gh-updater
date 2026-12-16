# gh-updater

Switch 2（kaiHEN環境）本体だけで、GitHubリリースをダウンロードして
ホームブリューツールを更新する汎用アップデーターです。
PCもSDカードの抜き差しも不要です。

*A generic GitHub release updater that runs on the Switch 2 itself
(kaiHEN homebrew). Downloads release assets over HTTPS and installs
them to the SD card, with backup and rollback.*

<!-- スクリーンショットはここに貼ってください（ホーム画面 / 更新候補一覧 / ツール詳細） -->

## 特徴

- 起動するとGitHubブラウザのホーム画面が開きます。
  キーワード検索・URL直接入力・ブックマークから、そのまま
  更新候補に追加できます
- グラフィカルUI（日本語表示、十字キー/スティック/タッチ対応）。
  フレームバッファが使えない環境ではテキストUIにフォールバック
- 安定版 / プレリリース（β・α）のチャンネル切替（Xボタン）
- 全ツールの更新チェック（Xボタン、インストールはしない）
- **自己更新**: gh-updater自身もこのリポジトリのリリースから
  更新できます（下記「自己更新」参照）
- フォント選択: Noto Sans CJK JP / M PLUS 1p / BIZ UDPGothic /
  Zen Maru Gothic（OFL）から選べます。自分のフォントファイル
  （`sdmc:/switch/gh-updater/font.ttf`）も使えます（下記）
- 内蔵プリセットは **brewstoreでインストールできないツールだけ**
  です（nx2-flow / S2-Loader / SeedSwap）。brewstoreにあるものは
  そちらで入れてください。検索・URLから自分で追加する分には
  制限はありません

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

同梱フォントはいずれもOFLライセンスです
（ライセンス文: `tools/licenses/`）:

- `noto` — Noto Sans CJK JP（標準）
- `mplus1p` — M PLUS 1p
- `bizudp` — BIZ UDPGothic（読みやすさ重視）
- `zenmaru` — Zen Maru Gothic（丸ゴシック）

カスタムフォント（`custom`）: 自分のフォントファイルを
`sdmc:/switch/gh-updater/font.ttf`（`font.otf` / `font.ttc` でも可、
TTCは最初のフェイス）に置くと選べるようになります。実行時に
stb_truetypeで描画用データを生成します。ファイルが無い・壊れて
いる場合は同梱フォントにフォールバックします。

ヒラギノやメイリオUIのような商用フォントは同梱・再配布できない
ため入っていません。使いたい場合は自分のコピーを上記の場所に
置いてください（個人利用の範囲で）。

文字はUIで使うサイズ（26/30/34/38/44/48px）ぴったりで焼き込んで
いるので、拡大縮小によるぼやけはありません。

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

M PLUS 1p / BIZ UDPGothic / Zen Maru Gothic は `tools/fonts/` に
無い場合、google/fonts から自動でダウンロードされます。

ホスト側テスト（設定パース、リリース解析、安全判定など）:

```sh
cd tests && cc -I../source -o host_test host_test.c && ./host_test
```

## 履歴

v1.0.0が最初の公開版です（最新はv1.0.1）。それまでの開発ビルド（2026-12-15〜16）は
beta版として [CHANGELOG.md](CHANGELOG.md) に残しています。

## クレジット

- ouncebrew（kaiHEN / libounce / ounce-devkit）
- 同梱フォント: Noto Sans CJK JP、M PLUS 1p、BIZ UDPGothic、
  Zen Maru Gothic（いずれもSIL Open Font License 1.1、
  `tools/licenses/` 参照）
- stb_truetype（Sean Barrett、パブリックドメイン/MIT）
- 更新対象ツールの作者のみなさん（nx2-flow、S2-Loader、SeedSwapほか）

## ライセンス

GPL-3.0-or-later（[LICENSE](LICENSE)）。変更したい場合は
リポジトリ公開前に差し替えてください。
