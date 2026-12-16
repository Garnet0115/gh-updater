# 公開までの手順（あなた用メモ）

このフォルダの中身が、そのままGitHubリポジトリ
`Garnet0115/gh-updater` の
中身になります。`gh-updater.nro` だけはコミットせず、
リリースのアセットとして添付します（.gitignore済み）。

## 1. GitHubにリポジトリを作る

1. GitHubで「New repository」
2. 名前は `gh-updater`、Public、READMEやLICENSEの自動生成は
   **なし**（このフォルダに既に入っているため）

## 2. このフォルダをpushする

PCにこのフォルダを展開して、その中で:

```sh
git init
git add .
git commit -m "gh-updater v1.0.0"
git branch -M main
git remote add origin https://github.com/Garnet0115/gh-updater.git
git push -u origin main
```

## 3. 最初のリリースを作る

1. GitHubのリポジトリ → Releases →「Draft a new release」
2. タグ: `v1.0.0`（新規作成）
3. アセットに、このフォルダの **`gh-updater.nro`** を添付
   （名前は固定。変えないでください）
4. リリースノートは RELEASE_CHECKLIST.md のテンプレートを流用
5. Publish release

## 4. 本体側の自己更新（設定済み）

自己更新先は `Garnet0115/gh-updater` がデフォルトで
焼き込まれているので、本体側の設定は不要です。
SDカードの `/switch/gh-updater/tools.txt` にも次の行が
最初から入っています（既存の tools.txt には起動時に
自動で追記されます。旧betaのプレースホルダ行が残っていても
公式リポジトリがデフォルトとして使われます）。

```
# gh-updater: self_repo=Garnet0115/gh-updater
```

リリースを公開したら、更新候補一覧の gh-updater エントリで
最新版チェックとインストールができます。次回以降のリリースは、
本体だけで自己更新できます。

## 補足

- ライセンスはGPL-3.0-or-laterを入れてあります。
  変えたい場合は公開前にLICENSEとREADMEを差し替えてください
- Makefileの `APP_AUTHOR` は現在 "Muse" です。
  NACP（本体での表示）に使われるので、変えたい場合は
  ここを書き換えて再ビルドしてください
- READMEのスクリーンショット欄はプレースホルダです。
  本体で撮った画面を貼ると分かりやすくなります
- 次のリリースからは RELEASE_CHECKLIST.md の手順でどうぞ
