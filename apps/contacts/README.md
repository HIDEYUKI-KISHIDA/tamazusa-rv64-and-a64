# 連絡先(Tamazusa)

Qt Widgets の連絡先アプリ。データは vCard 3.0(UTF-8)の 1 ファイルで、iPhone・Android とそのまま受け渡しできる。

## 保存先
- 環境変数 `CONTACTS_FILE` があればそこ。無ければ `/data/contacts.vcf`(書き込めるディスクがあるとき)、無ければ `/tmp/contacts.vcf`(メモリ上。電源を切ると消える)。
- 起動時に `QT_CONTACTS_IMPORT=<.vcf のパス>` があれば、そのファイルを取り込む(試験・移行用)。

## 互換(読む)
| 出どころ | 形式 | 扱い |
|---|---|---|
| iPhone | vCard 3.0。`X-PHONETIC-FIRST-NAME` / `X-PHONETIC-LAST-NAME`、`itemN.TEL` + `itemN.X-ABLabel`、`_$!<Mobile>!$_` | ふりがな・ラベルを読む。`X-SOCIALPROFILE` などは解釈せず、そのまま保持して書き戻す |
| Android | vCard 3.0。ふりがなは iPhone と同じ `X-PHONETIC-*`(中間名も) | 同上。`X-ANDROID-CUSTOM` は保持 |
| 旧い日本の携帯 | vCard 2.1。`ENCODING=QUOTED-PRINTABLE`、`CHARSET=SHIFT_JIS`、`SORT-STRING` | 行の継続(`=` 行末)・Shift_JIS・QP を解く。`SORT-STRING` はふりがなとして使う |
| 新しい形式 | vCard 4.0。`TEL;VALUE=uri:tel:…`、`PHOTO:data:image/jpeg;base64,…`、`BDAY:19750303` | 読める |

## 互換(書く)
vCard 3.0・UTF-8・CRLF・75 オクテットで折り返し(UTF-8 の文字は割らない)。N / FN / `X-PHONETIC-*` / NICKNAME / ORG / TITLE / TEL / EMAIL / ADR / URL / BDAY / NOTE / PHOTO / UID。ラベルつきの項目は iPhone と同じ `itemN.` の組で書く。

## 画面
一覧(ふりがな順・検索)、新規・編集・削除、取り込み(.vcf のパスを入れる。同じ UID または同じ氏名+先頭の電話は重複として飛ばす)、書き出し。
並び順は、ふりがな(カタカナはひらがなに揃える)、無ければ姓名。

## 試験
- `vcard_test`(Qt なし): `samples/` の iPhone・Android・旧携帯・4.0 の例を読み、書いて読み直して同じになること、折り返し、五十音順を調べる。別の実装(Python の vobject)でも書き出したファイルが読めることを確認した。
- Tamazusa 上: `make -f Makefile.a64 … run` の M48 が、取り込み・並び順・新規追加・検索を実際の画面操作で調べる。

## 自設計の部分
vCard の読み書きは RFC 2425/2426・RFC 6350 と、iPhone・Android が実際に出すファイルの形に合わせた。種類(TYPE)の画面上の分け方(携帯・自宅・勤務先・FAX・その他)、重複判定、画面の作りは自設計。
