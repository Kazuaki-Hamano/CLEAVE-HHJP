# ZMKファームウェア設計書

現在のファームウェアはDYA Studioに対応し、右側をセントラル（親機）、左側をペリフェラル（子機）とした構成です。操作は[DYA Studioガイド](dya-studio.md)、配線・ポインティング実装は[ポインティング組み込み](cirque-trackpad-integration.md)、組み立ては[ビルドガイド](../build-guide/README.md)を参照してください。

## 構成と依存先

| 項目 | 現在の構成 |
|---|---|
| マイコン | 左右各1個のXIAO nRF52840 Plus |
| ビルドboard | `xiao_ble//zmk` |
| キー数 | 70（左31、右39） |
| 右側 | セントラル。USB／BluetoothでPCへ接続し、左側の入力を集約。EM03 PAW3212トラックボールをローカル接続 |
| 左側 | ペリフェラル。右側へBLE接続。`CONFIG_BT_MAX_CONN=1`。Cirque TM040040トラックパッドをSPI接続 |
| ZMK | cormoran/zmk `e5c9b6915b56801193e359dd9bad4a167ce0d1b8` |
| Zephyr | cormoran/zephyr `63363d92c475ad203b35e9047cef7ecd8706a6fc`（4.1系） |
| RGB LED | caksoylar/zmk-rgbled-widget `e6b467792a1dabef8cfa5c9fd26bfefc9c16662b` |
| 配布物 | 左右のUF2とsettings_reset。通常の更新は左右UF2のみ |

完全な依存一覧は [`config/west.yml`](../config/west.yml)。ローカル修正は `modules/` の各 `UPSTREAM.md`、`src/pinnacle/UPSTREAM.md`、`src/studio/UPSTREAM.md`、`src/status_led/UPSTREAM.md` に出典を記録しています。

## 設定・実装の読み込み

- 左側は `config/boards/shields/cleave_hhjp/cleave_hhjp_left.conf`、右側は同ディレクトリの `cleave_hhjp_right.conf` を読み込みます。共通名の `.conf` の内容だけで実効値を判断しません。
- ビルド定義は [`build.yaml`](../build.yaml)。右側に `studio-rpc-usb-uart` を指定します。DYAのホストRPCは右側（セントラル）だけに組み込みます。
- 右側のUSB HIDデバイス数は2。標準キーボード／マウスと独自の残量・更新機能を併用します。
- split relayのデータ長は240バイト。左右のsplit用スタックは2048バイト。システムworkqueueは4096バイトです。
- BLEコントローラは左右とも `CONFIG_BT_CTLR_ADVANCED_FEATURES=y` と `CONFIG_BT_CTLR_ASSERT_OVERHEAD_START=n` を設定し、CPU負荷で無線イベントが遅延した場合にassert停止せずスキップします。さらに `CMakeLists.txt` の遅延処理で、Zephyr 4.1 BLEコントローラへ上流修正3件（ZMK #3480 相当：`lll_conn.c` の `-EBUSY`→`-ECANCELED`、`radio.c` の `radio_disable()` 内 `radio_tmr_status_reset()`、および `b2aee46d1685` / upstream `c4171be9bd10`：`ull_conn.c` の `latency_upd` `DIV_ROUND_UP` 化）を左右へ適用し、右側（セントラル）のZMK本体へZMK #3522 / PR #3556 相当の修正（`split/bluetooth/central.c` で非ペリフェラル切断を除外し、`split/central.c` で `peripheral_battery_levels[]` の境界チェックを追加）を適用して、prepare-pipeline溢れ・接続更新タイミング違反・ホスト切断時のRAM境界外書き込みを防止しています。
- 右側（セントラル）はBluetooth接続時のトラックボール応答性確保のため、ホスト向け接続パラメータを7.5ms（`CONFIG_BT_PERIPHERAL_PREF_MIN_INT=6`／`MAX_INT=6`）・`CONFIG_BT_PERIPHERAL_PREF_LATENCY=0` とし、送信バッファ（`BT_BUF_ACL_TX_COUNT=10`、`BT_BUF_EVT_RX_COUNT=12`、`BT_L2CAP_TX_BUF_COUNT=10`）を拡張しています。さらにHFP/eSCOヘッドセット併用時の遅延・キュー詰まり対策として、`CONFIG_BT_CTLR_PHY_2M=n`・`CONFIG_BT_AUTO_PHY_UPDATE=n` で1M PHY固定とし、`CMakeLists.txt` から `app/src/hog.c` へパッチ（`src/hog_mouse_coalesce.h`）を当てて、BLE通知の送信完了（ACK）を待つ間に届いた同一ボタン状態の移動・スクロールを1パケットへ合算します。
- スリープは左右とも有効、初期値30分。各マトリックスがwake sourceで、トラックボールやパッドへの接触は復帰条件ではありません。DYAで保存した待機時間が初期値より優先されます。
- GATTトランスポートは `src/studio/gatt_rpc_transport.c` を中央側（右側）だけに組み込み、ATT MTUに従った分割と接続参照の解放を補正しています。

実効値はActionsの左右それぞれのKconfig／Devicetreeログで確認します。UF2と一緒に保存した `build-logs.zip` が確認資料です。また、ローカル再利用ワークフロー `.github/workflows/build-user-config.yml` により、クラッシュ解析用のELF／mapファイルもシンボル成果物としてアーカイブします。

## キーマップとレイアウト

[`config/cleave_hhjp.keymap`](../config/cleave_hhjp.keymap) の `default_layer` と `fn_layer` は各70 bindingです。追加用の4レイヤー枠は初期状態では無効です。

左右の専用Fnは `&mo 1`。旧LANG2位置は `&lt 1 INT5`、旧LANG1位置は `&lt 1 INT4`、独立Kanaは `&kp LANG1`。左最下段（位置58、旧2つ目の `LGUI`）はトラックボールホールドスクロールの `&tb_scroll`（`cleave,behavior-trackball-scroll`、DYA表示名 `Trackball Scroll`）。hold-tapは200ms、`tap-preferred`。Fn＋Ctrl＋1～5でBluetoothプロファイルを選択し（切替前に旧ホストへ `LCTRL` 解放を送るマクロ `bt_sel_rel0`〜`bt_sel_rel4` 経由）、Fn＋Ctrl＋Backspaceで現在のペアリングを消去します。Fn＋\|はDYAのBLE検出、Fn＋Z／\_は左右のUF2モード移行です。

70位置のtransform、物理レイアウトとkscanは `cleave_hhjp.dtsi`、行列GPIOは左右overlayに定義します。右側は `col-offset=7` を維持しています。右側1～4段目の表示には実物と同じ段ずれを付けています。DYAに保存したキー配置はコンパイル時の初期配置より優先されます。

Runtime Macroは `<behaviors/runtime_macro.dtsi>` から `&rmacro <slot>` を公開します。マクロ本文とキー割り当ては別々に保存します。コンボと押下表示、接続先・OS別レイヤーも有効です。

## トラックパッド

右側はEM03センサーボード（PixArt PAW3212DB-TJDT）を追加GPIOへビットバング接続（半二重2線SPI、`src/paw3212/`）し、ローカルの `trackball_local_listener` → `&trackpad_speed` で直接カーソル移動を処理します（BLE転送なし、Fn中もカーソル移動を継続）。`&tb_scroll`（`src/trackball_scroll.c`）を押し続けている間は右トラックボールの移動をスクロールへ切り替え、優勢軸ロック（縦やや優先、約180msの停止でロック解除）または縦スクロール専用モードで出力します。PAW3212ドライバーはディープスリープ後のPower-Down状態やリセット直後の3線初期状態からの確実な同期（クリーン読出し優先＋16ステップ位相探索）、転送中のスケジューラロック、バックグラウンド再試行・動作中セルフヒーリングを備えています。左側はCirque TM040040を追加GPIOへSPI接続（`src/pinnacle/`）し、`trackpad_split` からBLE経由で右側の `trackpad_listener` → `&trackpad_local_control` へ送り、縦横スクロールとFn中の戻る／進むを処理します。Fn＋F／S／Dは左／右／中クリックです。

右側をCirque TM040040へ戻す場合は、`cleave_hhjp_right.overlay` で `cleave_hhjp_trackball_paw3212.dtsi` の代わりに `cleave_hhjp_trackpad_spi.dtsi` を読み込み、`trackball_local_listener` の参照先を `&trackpad` へ切り替えられます。

速度、加速、最大倍率、左右それぞれのスクロール量に加え、右トラックボールのホールドスクロール量（`scroll_percent`）・縦専用切替（`scroll_vertical_only`）、PAW3212用の回転角（`rotation_deg`）、X反転（`mirror_x`）、X/Y CPI（`cpi_x`、`cpi_y`）をDYAのカスタム設定へ統合しています。旧USB Feature 7の設定version 3は廃止し、Windowsアプリからは変更しません。中央側（右側）で設定を一括管理・直接適用し、左右の速度・端数状態を分離して、左スクロールが右カーソルの加速に影響しないようにしています。

`trackpad_scroll` は互換用の定義として残っていますが、右listenerでFnスクロールへ切り替える処理には使いません。左TM040040の感度は1x、Sleep Intervalは50です。右端スクロール（`native_scroll_percent`）はTM040040使用時向けのPinnacle内蔵機能で、2本指スクロールの実装ではありません。

## DYA設定・診断

BLE管理、活動設定の永続同期、接続先・OS別レイヤー、キースキャン、ウォッチドッグ、スタック使用量に対応しています。同期の保存完了応答や表示範囲、BLE再接続の運用は[DYA Studioガイド](dya-studio.md)を参照してください。

## ビルドと検証

確認済みのソースは `28c67d14`（[Actions Run 48888756149](https://github.com/Kazuaki-Hamano/CLEAVE-HHJP/actions/runs/48888756149)）。オートマウスレイヤー（Layer 2、`src/auto_mouse.c`、0=OFF / 1=800ms自動解除 / 2=タイムアウトなし）、起動時 NVS ロード時のランタイムコンボ `BEHAVIOR` 復元修正、および左 TM040040 トラックパッド関連の削除を含みます。成果物の場所と戻し用は[生成物一覧](generated-output.md)に記載します。ドキュメント整理のコミットはファームウェアの内容を変えません。以後のソースビルドでは識別子が変わるため、検証済みUF2と新規ビルドを区別します。

Actionsはローカルの再利用ワークフロー `.github/workflows/build-user-config.yml`（固定リビジョン `e5c9b691` ベース＋ELF/mapシンボル出力追加）を呼び出します。`tools/battery/verify_firmware.py` でUF2／HID、`tools/dya-studio/verify_build.py` で実効設定とDYA機能、`tools/battery/dev/verify_current.py` でキーマップを確認します。構成変更後は該当する実機確認も行います。


## 7. USB残量・充電状態・更新プロトコル

`src/usb_battery.c` は中央側（右側）でvendor usage page `0xff60`、usage `1` の `HID_1` を登録します。標準のキーボード・マウスHID、Studioとは別の用途です。読取専用の状態レポートに加え、更新開始用SET_FEATUREを受け付けます。コンパイル条件は残量fetching有効かつUSB HIDデバイス数が2以上です。

| Feature ID | 長さ（ID込み） | 内容 |
|---|---|---|
| 1 | 7 | ID、version=1、親機（右）%、子機（左）%、子機valid、子機通知経過秒（uint16 LE） |
| 2 | 6 | ID、version=1、親機（右）電源状態、子機（左）電源状態、子機状態経過秒（uint16 LE） |
| 3 | 32 | 親機（右）の更新対応情報 |
| 4 | 8（Windows送信時32） | ID=4、version=1、対象側、ASCII `BOOT`、ゼロ埋め |
| 5 | 32 | 子機（左）の更新対応情報キャッシュ |
| 6 | 16 | 親機（右）の診断情報：残量・電源状態・センサーのキャッシュ電圧/残量・valid flags・uptime・最終残量変化イベントからの経過秒 |

Windowsではcollection最大長32バイトでFeature Reportを読み、ID1/2は有効な7/6バイトを取り出します。ID4は8または32バイトを受け付け、余白はゼロのみです。
診断用ID6も32バイトで読み、先頭16バイトを取り出します。`sensor_channel_get` で既存センサーのキャッシュを取得し、追加のADCサンプリングは行いません。取得できない値はflagsでunknownを表します。残量変化イベントの経過時間はADC計測の経過時間とは異なります。記録ツールは[診断手順](../tools/battery/README.md#sudden-battery-percentage-changes-diagnostics)を参照してください。

子機（左）の残量はsource=0の通知で更新し、未取得・切断時はunknownです。0%はunknownと区別します。値が変わらない間は通知が来ないことがあるため、残量には時間だけによる失効を設定していません。

電源状態は0=unknown、1=バッテリー、2=USB給電（充電信号なし）、3=充電中。`src/charge_status.c` はP0.17のactive-low CHGを入力として読み、VBUSを別に検出します。USBありの場合のみpull-upを使います。充電電流の設定変更は行いません。子機（左）の暗号化GATT値を5秒ごとに取得し、切断または最終取得から約20秒超でunknownになります。
USB給電やCHG解除だけでは満充電とは判定しません。残量%はZMKの電圧による推定値です。
USB接続中のマイコンは電源スイッチOFF/ONにより測定電圧と残量が変わることを確認しました。USB接続で残量を確認する際は電源スイッチONを使用します。経緯・測定値・確認範囲は[調査結果](battery-measurement.md)を参照してください。

ID3/5は `[ID, version, side, flags, build8, CHHP, chipID8, reserved]`。`src/app_update.c` の物理側識別（side: 0=左、1=右）はセントラル／ペリフェラルの役割ではなく `CONFIG_SHIELD_CLEAVE_HHJP_LEFT` で決定するため、右セントラル構成でも右UF2は `RIGHT`（side=1）、左UF2は `LEFT`（side=0）を維持します。flagsはbit0=更新対応、bit1=USB給電です。子機GATTは先頭16バイトのみで、親機キャッシュのchipIDはゼロです。子機情報は5秒ごとに取得し、切断または20秒超で失効します。

## 8. UF2検証と手動更新

独自WindowsアプリとPC側の更新処理は廃止しました。`tools/battery/firmware_update.py`は既存スクリプトとの互換のため名前を維持し、オフラインの`validate_firmware`だけを残しています。UF2 magic、family、payload、ブロックの欠落・重複・連続性、アプリ領域、左右とビルド識別子を確認し、デバイス操作や書き込みはしません。

`CMakeLists.txt`が生成する識別子はUF2内の`CLEAVE_HHJP_UPDATE1|LEFT|<build8>`または`RIGHT`へ格納されます。検証ツールは引き続きこの識別子を読み取ります。

更新は[キー操作によるUF2モード移行](bootloader-keys.md)後、対象側のUF2をドライブへコピーします。設定変更は[DYA Studio](dya-studio.md)を使用します。旧アプリ向けHID Feature 1～6は中央側（右側）へ移行し、`src/app_update.c` の物理側識別を役割から分離して維持しています。

## 起床状態のLED表示

左右のRGB LEDはACTIVE・IDLE中、自分側の残量の色で点灯します。80%以上は緑、20〜79%は黄、20%未満は赤。起動時と同じ関数を使い、未取得／0%時のマゼンタも維持します。既存の通知表示後は残量の色へ戻り、SLEEPでは即時消灯します。追加のADC測定はありません。常時点灯はPWM1の3チャンネル（赤P0.26・緑P0.30・青P0.06、1kHz、active-low）で調光し、DYAの `cleave_led.brightness_percent` を使います。起動と通知の表示は100%を維持します。CHG入力P0.17を指すボード標準PWM0と旧GPIO LEDドライバーは無効にします。

固定LEDモジュールの `src/widget.c` だけをCMakeの遅延処理で `src/status_led/widget.c` に置換します。左右それぞれで元の翻訳単位が1個であることを要求し、settings_resetには適用しません。通知中のスリープに備え、PWM書き込みの排他と消灯ゲートを設けています。[出典・変更点](../src/status_led/UPSTREAM.md)、[利用記録](../build-guide/customizations/system.md)を参照してください。右セントラル移行後も左右の明るさ変更・同期を実機確認済みです。電池持ちは未測定です。

`src/status_led/brightness.c` は中央側（右側）でDYAカスタム設定（0〜100%、初期値100%）を公開します。左右へ現在値と保存値の組を送り、子機（左側）は現在値を表示へ適用し、保存値だけを `cleave_led/saved` に保存して応答します。右側（中央）の既存カスタム設定が保存値の基準で、再起動・再接続時に再送します。保留中だけ5秒間隔で再試行し、同じ保存値は重複書き込みしません。送受信・子機側の保存はpeer work queueで行い、入力処理やsystem work queueでflashを待ちません。保存済みデータのACKだけで保留を解除し、古いACKは新しい変更を解除しません。

同期イベントは `lc` を識別子とし、`ZMK_RELAY_EVENT_HANDLE` に加え、中央→子機と子機→中央の送信リスナーも登録します。固定したZMKのBluetooth受信処理は中央からの生の送信元を0にし、HANDLEが1加算するため、子機側（左側）は受信後の送信元1を受け付けます。送信登録漏れと、この番号を0としていた判定ミスを修正済みです。`test_led_settings.py` は固定版の実際のリレーマクロとBluetooth受信コールバックを使い、旧判定では失敗することも確認しています。
