# トラックボール・タッチパッド設定

現行ファームウェアは[DYA Studio](https://studio.dya.cormoran.works/)で調整します。Windowsアプリの旧トレイメニュー・USB Feature 7による設定は使用しません。独自Windowsアプリは廃止・削除しました。

1. 右側（親機）をUSB接続、またはFn＋\|からBluetooth接続します。
2. DYAの「設定」→詳細設定を開きます。
3. `cleave_left_scroll` の `scroll_percent` で左パッド（TM040040）のスクロール量を調整します。
4. `cleave_right_trackpad` で右トラックボール（EM03 PAW3212）の基本速度（`speed_percent`）、加速の強さ（`acceleration_percent`）、加速上限（`max_gain_percent`）、ホールドスクロール量（`scroll_percent`）、縦スクロール専用切替（`scroll_vertical_only`）、回転角（`rotation_deg`）、X軸反転（`mirror_x`）、X/Y CPI（`cpi_x` / `cpi_y`）を調整します（`native_scroll_percent` は右側にTM040040を使う場合のみ有効）。
5. 各グループを保存します。電源再投入後にも値が残ることを確認します。

倍率項目は100が1倍です。左は縦横スクロールとFn中の戻る／進む、右はFn中もカーソル移動（`Trackball Scroll` 保持中はスクロール）です。左パッドの感度は1x固定。右の加速を0にすると、加速上限の設定は効きません。

項目の初期値・設定範囲・保存と再接続の扱いは[DYA Studioガイド](../../docs/dya-studio.md)を参照してください。BLEの再接続が進まない場合はタブを閉じて開き直します。取り付けの記録は[ハードウェア](../../build-guide/customizations/hardware.md)、配線・実装は[ポインティング組み込み](../../docs/cirque-trackpad-integration.md)、現行UF2は[生成物一覧](../../docs/generated-output.md)に記載しています。
