# ポインティングデバイス（TM040040 / EM03 PAW3212）組み込み

取り付けと配線の記録は[ハードウェア](../build-guide/customizations/hardware.md)、調整は[DYA Studioガイド](dya-studio.md)を参照してください。この文書では配線とドライバー実装を扱います。

対象はCLEAVE HHJPの左右XIAO nRF52840 Plusです。現行構成では、**左側にCirque TM040040-2024-302（トラックパッド）**、**右側にEM03センサーボード（PixArt PAW3212DB-TJDT、トラックボール）** を接続し、右側をセントラル（親機）としています。現行は固定リビジョンのcormoran ZMK／Zephyr 4.1構成で、詳細は[ファームウェア設計](firmware_design.md)に記載します。

## ドライバーと入力経路

- 右側（PAW3212）：`src/paw3212/` にGPIOビットバング（半二重2線SPI）ドライバー `input_paw3212.c` と向き・CPI設定 `trackball_orientation.c` を実装しています。定義は `cleave_hhjp_trackball_paw3212.dtsi`。右セントラル上でローカル `trackball_local_listener` → `&trackpad_speed` → USB／BLEマウスへ直接出力するため、高頻度のポインタ移動をBLEのsplitリンク経由で転送しません。Fn中もカーソル移動を継続し、`&tb_scroll`（`src/trackball_scroll.c`）を押し続けている間は優勢軸ロック付き（または縦専用）スクロールへ切り替わります。ディープスリープ後のPower-Down状態やリセット直後の3線初期状態からの確実な2線SPI同期（クリーン読出し優先＋最大16ステップ位相探索）と動作中セルフヒーリングを備えています。
- 左側（Cirque TM040040）：`src/pinnacle/` はpetejohanson/cirque-input-moduleの固定版を基に取り込んだドライバーです（出典・ローカル変更は同ディレクトリの `UPSTREAM.md` を参照）。ハードウェアSPI（1MHz）で接続し、`trackpad_split` → BLE → 右側セントラルの `trackpad_listener` → `&trackpad_local_control` で縦横スクロールとFn中の左右スワイプ（戻る／進む）を処理します。
- Fn＋F／S／Dは左／右／中クリックです。
- 右側をTM040040へ戻す場合は、`cleave_hhjp_right.overlay` で `cleave_hhjp_trackball_paw3212.dtsi` の代わりに `cleave_hhjp_trackpad_spi.dtsi` を読み込み、`&trackpad { native-scroll; };` を復元して `trackball_local_listener` の参照先を `&trackpad` に切り替えます。
- TM040040側は感度1x、`sleep`、`y-invert` を使用し、Sleep Intervalは50です。左右の速度・端数状態を分離し、設定の計算・適用・保存は右側（セントラル）で一括管理します。
- TM040040を右側に使う場合は、通常のタップクリック、チップ内蔵の右下端右クリック領域、チップ内蔵の右端スクロール（2本指スクロールではない）を利用できます。
- 調整はDYA詳細設定の `cleave_left_scroll`／`cleave_right_trackpad`（右ホールドスクロール用の `scroll_percent`、`scroll_vertical_only`、PAW3212用の `rotation_deg`、`mirror_x`、`cpi_x`、`cpi_y` を含む）。旧Windows設定用のFeature 7は廃止しました。

通常入力、右トラックボール（向き・CPI調整・USB／Bluetooth低遅延応答・ディープスリープ復帰含む）、左パッド、設定保存、スリープからの左右キー復帰、DYAのマクロ割り当て、BLE Studio併用時の安定動作はユーザー確認済みです。消費電流の実測は行っていません。


## 配線

### 右側：EM03（PAW3212DB-TJDT）

既存のトラックパッド用SPI配線のうち必要なGPIOを再利用し、ビットバングで通信します。EM03のNCSはセンサー基板上のR11でGND固定されているため、`ncs-gpios` は不要です。CON5の2〜5番（RGB LED用）は未接続です。

| EM03 CON5 | 信号 | XIAO | GPIO |
|---|---|---|---|
| 1, 9 | GND | GND | — |
| 10 | VDD | 3V3 | — |
| 6 | SCLK | D17 | P1.03 |
| 7 | SDIO | D19 | P1.07 |
| 8 | MOTION | D12 | P0.19 |

### 左側（および右側にTM040040を使う場合）：Cirque TM040040

左右とも同じ端子割り当て（D11＝CS、D12＝DR、D17＝SCK、D18＝MISO、D19＝MOSI、SPI 1MHz）で接続します。次の色は右側にTM040040を使っていたときの配色です。

| 色 | パッドのランド | XIAO | GPIO |
|---|---|---|---|
| 黒 | GND | GND | — |
| 赤 | VDD | 3V3 | — |
| 茶 | SS | D11 | P0.15 |
| 橙 | DR | D12 | P0.19 |
| 黄 | SCK | D17 | P1.03 |
| 緑 | SO / MISO | D18 | P1.05 |
| 青 | SI / MOSI | D19 | P1.07 |

左側のケーブル色は以下です。

| 色 | パッド端子 | 左XIAO |
|---|---|---|
| 黒 | GND | GND |
| 白 | VDD | 3V3 |
| 灰 | SS / CS | D11 |
| 紫 | DR | D12 |
| 黄 | SCK | D17 |
| 緑 | SO / MISO | D18 |
| 青 | SI / MOSI | D19 |

VDDは2.5～3.6V仕様。5V/VBUSやBAT+には接続しません。TM040040のSPI用R1は外しません。B1/B2/B3、SCL/SDA、FFCコネクタは使いません。

USB端子を上、シールド面を手前にしたXIAOの表面では、左側D0/D1間がD11、D1/D2間がD12、右側D10/D9間がD19、D9/D8間がD18、D8/D7間がD17です。右側の大きな端子の上から2番目がGND、3番目が3V3。下端の2列×3個の長方形パッドは今回のGPIOではありません。裏面への配線やXIAOの取り外しは不要です。

- [Cirque仕様書](https://www.mouser.com/pdfdocs/TM040040_SPI-I2C-PINNTrackpad_SPEC1-21.pdf)
- [Seeed端子表](https://wiki.seeedstudio.com/XIAO_BLE/)
