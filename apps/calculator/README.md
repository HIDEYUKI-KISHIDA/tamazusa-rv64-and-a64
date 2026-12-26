# Tamazusa 電卓(OPIE 電卓からの移植)

- 元: OPIE `noncore/tools/calculator`(Qtopia 由来, Copyright (C) 2000 Trolltech AS, GNU GPL version 2)
- 変更: 計算部分を Qt 非依存の `calc_engine` に分離。画面は Qt5/Qt6 Widgets で作り直し(元の .ui は Qt2 形式のため流用不可)。
- 単位変換(重さ・長さ・面積・温度・体積)も移植。データ(unit_data.h)は元の unit_conversion.dat を UTF-8 化して埋め込み。種類名の日本語表示は追加。
- 状態: 標準モードは動作確認済み。単位変換の画面は未確認。
- 注意: 元データはポンドを 453.6 g として計算(実際は 453.59237 g)。元のまま。
- ライセンス: GPL v2。元の著作権表示を保持して配布すること。

## Tamazusa(linuxfb・静的 Qt)での動作(M47)
- `-DTAMAZUSA_FB=ON` でビルドすると、日本語フォント(/ipag.ttf)の読み込み・全画面表示・試験用の出力(各ボタンの位置、表示の値)が入る。画面は 640×400 の試験画面に収まるよう、ボタンの高さを 28 に下げる。
- `main.cpp` の変更は `#ifdef TAMAZUSA_FB` の中だけ。元の動作は変えていない。
- 試験(M47): 「1 2 + 3 =」をポインタで押して 15 になること、キーボードの 7 で数字が入ることを確かめる。
