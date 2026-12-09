# 生成物の保存場所

`output/` はGit管理対象外です。正規の保存場所は `V:\Projects\CLEAVE-HHJP\output` です。

| 場所 | 内容 |
|---|---|
| `output/firmware/2fd740dd/` | 現行の右セントラル＋右EM03 PAW3212トラックボール＋左TM040040トラックパッド対応UF2。`940127e3` の全機能に加え、オートマウスレイヤー（Layer 2、`src/auto_mouse.c`、DYA Studio ON/OFF・非透過バインディング自動維持）を含み、実機動作を確認済み |
| `output/firmware/da41bb8d/` | 過去の実機確認済み右セントラルUF2（BLEマウス送信中合算・1M PHY固定追加前）。右トラックボールのホールドスクロール（`&tb_scroll`、軸ロック／縦専用切替、DYAスクロール設定）を含む。埋込ビルドID `4d469171` |
| `output/firmware/13c2bf7e/` | 過去の実機確認済み右セントラルUF2（トラックボールホールドスクロール追加前）。Zephyr BLEコントローラ3パッチ（ZMK #3480＋`b2aee46d1685` `ull_conn.c`）、ZMK #3522 split central境界チェック修正、低遅延ホストBLE設定（7.5ms／latency 0）、PAW3212スリープ復帰SPI同期修正を含む。埋込ビルドID `dcfe1294` |
| `output/firmware/ab81ec7b/` | 過去の実機確認済み右セントラルUF2（ZMK #3522・`ull_conn.c` 修正前）。USB／Bluetooth・ディープスリープ復帰の実機安定動作を確認済み。埋込ビルドID `3a990f06` |
| `output/firmware/cb7e8241/` | 右セントラル移行初期のUF2（BLEコントローラパッチ・PAW3212復帰修正前）。埋込ビルドID `d41563a4` |
| `output/firmware/648c54f4/` | 過去の実機確認済みUF2（左セントラル＋左右TM040040）。LEDのPWM調光・左右同期を含む。埋込ビルドID `c94fa28a` |
| `output/firmware/9b4ba539/` | 過去の実機確認済みDYA対応UF2。Runtime Macro割り当てを含む。埋込ビルドID `e377a35a` |
| `output/firmware/025d2c68/` | 過去のmain由来UF2。埋込ビルドID `d76ea2d0`。Runtime Macro割り当て追加前 |
| `output/battery/build-env/` | hidapi依存の診断・検証用Python環境。EXE作成は廃止 |
| `output/battery/` のログ・補助依存 | 既存の測定記録・検証補助。アプリの配布・ビルド成果物は削除済み |
| `output/case-design/`、`output/imagegen/` | ケース・画像の設計素材と生成物。保持 |
| `output/dya-investigation-archive.zip` | 中止したクライアント再接続修正の未コミット差分。回復用で、現行ファームウェアには含めない |
| `output/dya-local-web-archive.zip` | 不要になったローカルDYA試験配布物の復元用ZIP |
| `output/cleanup-dya-20261020.json` | 整理対象と結果の記録 |

現行UF2は [Actions Run 47868765412](https://github.com/Kazuaki-Hamano/CLEAVE-HHJP/actions/runs/47868765412) で生成しました。左右UF2、settings_reset、左右の完全なビルドログ、チェックサム、検証結果を同じフォルダに保持します。`settings_reset` は通常の更新には使いません（左右の親機／子機の役割を切り替える初回のみ使用）。

2026年10月20日にDYA試験用チェックアウト、重複UF2、古いDYA成果物を整理しました。ごみ箱へ移したものは空にするまでディスク容量を消費します。ローカルWeb配布物は、復元用ZIPを検証し、ログを使用していた試験サーバーを停止した後でごみ箱へ移しました。試験中に使ったlocalhost:8766のページは今後使用しません。

ファームウェアの取得は[取得・検証手順](../tools/battery/firmware-tools.md)、設定は[DYA Studio](dya-studio.md)、診断CLIは[検証・診断ツール](../tools/battery/README.md)を参照してください。

2026年10月21日に独自Windowsアプリを廃止しました。常駐・診断EXE、退避EXE、アプリ専用ビルドフォルダーと旧GUIテストを削除しました。ローカル成果物はごみ箱へ移しており、空にするまでは復元可能です。測定JSONL、検証画像、ファームウェア成果物、CLI検証用Python環境は保持します。
