# 生成物の保存場所

`output/` はGit管理対象外です。正規の保存場所は `V:\Projects\CLEAVE-HHJP\output` です。

| 場所 | 内容 |
|---|---|
| `output/firmware/28c67d14/` | 現行の右セントラル＋右EM03 PAW3212トラックボール対応UF2。オートマウスレイヤー モード 2（タイムアウトなし）追加・左TM040040トラックパッド関連削除を含み、実機動作を確認済み |
| `output/firmware/e827e1cb/` | 戻し用の右セントラルUF2（左TM040040トラックパッドありの最終版）。起動時 NVS ロード時のランタイムコンボ `BEHAVIOR` 復元修正を含む |
| `output/battery/build-env/` | hidapi依存の診断・検証用Python環境。EXE作成は廃止 |
| `output/battery/` のログ・補助依存 | 既存の測定記録・検証補助。アプリの配布・ビルド成果物は削除済み |
| `output/case-design/`、`output/imagegen/` | ケース・画像の設計素材と生成物。保持 |

現行UF2は [Actions Run 48888756149](https://github.com/Kazuaki-Hamano/CLEAVE-HHJP/actions/runs/48888756149) で生成しました。`settings_reset` は通常の更新には使いません（左右の親機／子機の役割を切り替える初回のみ使用）。

2026年10月20日にDYA試験用チェックアウト、重複UF2、古いDYA成果物を整理しました。ごみ箱へ移したものは空にするまでディスク容量を消費します。ローカルWeb配布物は、復元用ZIPを検証し、ログを使用していた試験サーバーを停止した後でごみ箱へ移しました。試験中に使ったlocalhost:8766のページは今後使用しません。

ファームウェアの取得は[取得・検証手順](../tools/battery/firmware-tools.md)、設定は[DYA Studio](dya-studio.md)、診断CLIは[検証・診断ツール](../tools/battery/README.md)を参照してください。

2026年10月21日に独自Windowsアプリを廃止しました。常駐・診断EXE、退避EXE、アプリ専用ビルドフォルダーと旧GUIテストを削除しました。ローカル成果物はごみ箱へ移しており、空にするまでは復元可能です。測定JSONL、検証画像、ファームウェア成果物、CLI検証用Python環境は保持します。
