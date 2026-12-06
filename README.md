# CLEAVE HHJP
日本語配列互換 / 完全無線 / Choc MX両対応のキーボード自作キット「CLEAVE HHJP」のドキュメントリポジトリです。

<p align="center">
  <img src="build-guide/images/visual/cleave-hhjp-build-variations.png" alt="CLEAVE HHJPの複数作例" width="100%">
</p>

<p align="center">
  <img src="build-guide/images/visual/cleave-hhjp-white-transparent-build.png" alt="白い透明ケースのCLEAVE HHJP作例" width="49%">
  <img src="build-guide/images/visual/cleave-hhjp-black-trackpad-setup.png" alt="黒いCLEAVE HHJPとトラックパッドの作例" width="49%">
</p>

購入先：[BOOTH販売ページ](https://rimebeck.booth.pm/items/8395519)

## ドキュメント

- [ビルドガイド](build-guide/README.md)
  組み立て、ファームウェア書き込み、ケース作成、完成後の使い方、カスタマイズ方法をまとめています。
- [現在のファームウェア設計](docs/firmware_design.md)
  このフォークの右セントラル構成、キーマップ、実効設定の確認方法、USB残量・充電状態・更新機能をまとめています。
- [DYA Studioでの設定](docs/dya-studio.md)
  キー配置、Runtime Macro、コンボ、右トラックボール・左トラックパッド設定、接続先別レイヤーと診断を扱います。
- [ファームウェア検証・診断ツール](tools/battery/README.md)
- [キー操作によるUF2モード移行](docs/bootloader-keys.md)
- [トラックボール・タッチパッド設定](tools/battery/trackpad-settings.md)
- [独自カスタマイズの記録](build-guide/customizations/README.md)
- [生成物の保存場所](docs/generated-output.md)
- [ケース設計ツール](tools/case-design/README.md)

このフォークでは右側をセントラル（親機）・左側をペリフェラル（子機）とし、左のCirque TM040040トラックパッド（縦横スクロール・Fn中の戻る／進む）、右のEM03 PAW3212トラックボール（Fn中もカーソル移動）、LANG2・旧LANG1位置の長押しFn、DYA Studioでのキー・マクロ・速度・加速・向き・CPI・スクロール量・LED明るさ設定、左右のバッテリー・充電状態表示を追加しています。独自Windowsアプリは廃止しました。キー・マクロ・ポインティング設定はDYA Studio（右側にUSB接続、またはBLE接続）、UF2更新はキー操作とドライブへのコピーを使用します。
以下の標準配布元のReleaseが、このフォークの追加機能を含むとは限りません。
追加機能を使う場合は、このリポジトリのActionsで生成した左右用UF2を使用してください。

## 関連リンク

- [ファームウェア配布ページ](https://github.com/Rimebeck/Cleave-HHJP/releases)
- [ケースの3Dモデル・PCB 3Dデータ](https://github.com/Rimebeck/Cleave-HHJP/tree/main/models)

## 問い合わせ・不具合報告

ご不明な点はビルドガイドリポジトリの[Issues](https://github.com/Rimebeck/Cleave-HHJP/issues)またはBOOTHの購入者問合せからご連絡ください。

----
QRコードは株式会社デンソーウェーブの登録商標です
