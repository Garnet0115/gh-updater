# リリース手順チェックリスト

自己更新は「固定名アセット `gh-updater.nro`」と
「タグ `vX.Y.Z`」を前提にしています。ここを崩すと
本体側の更新チェックが壊れます。

## リリース前

- [ ] `source/main.c` の `UPDATER_VERSION` と `Makefile` の
      `APP_VERSION` を同じ新しいバージョンに上げる
      （NACP・User-Agent・画面表示はここから決まります）
- [ ] ホストテストを通す:
      `cd tests && cc -I../source -o host_test host_test.c && ./host_test`
- [ ] クリーンビルドする: `make clean && make`
- [ ] `gh-updater.nro` のサイズとSHA256を控える
- [ ] CHANGELOG.md に今回の変更を追記する

## GitHubでリリースを作る

- [ ] タグは `vX.Y.Z` 形式（例: 初回は `v1.0.0`）
- [ ] アセットに **`gh-updater.nro` という固定名**で添付する
      （バージョン入りの名前にしない。自己更新が探せなくなります）
- [ ] リリースノートは下のテンプレートを使う
- [ ] プレリリースで試したい場合は「Set as a pre-release」に
      チェック（本体側でXボタンのプレリリースチャンネルに
      出るようになります）

## リリース後

- [ ] 本体でgh-updaterを開き、自己更新エントリに新版が出るか確認
- [ ] 実際に自己更新して、再起動後に新版表示になるか確認
- [ ] Yボタンで前版バックアップに戻せるか確認（任意）

## リリースノート・テンプレート

```markdown
## gh-updater vX.Y.Z

### 変更点
- 

### 入れ方
- 初回: `gh-updater.nro` をSDカードの `/switch/` にコピーして
  hbmenuから起動
- 更新: 本体のgh-updaterで自己更新できます
  （Garnet0115/gh-updater が設定済みです）

### 注意
- 本体をWi-Fiにつなぐ前に90DNSを設定してください
  （優先 163.172.141.219 / 代替 207.246.121.77、IPv6は無効化か ::）
- SHA256: `<ここにSHA256>`
```
