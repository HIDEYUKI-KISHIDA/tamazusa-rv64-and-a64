// vcard.h - Qt非依存の vCard 読み書き(2.1 / 3.0 / 4.0 を読み、3.0 UTF-8 を書く)
// iPhone・Android が実際に出す形式に合わせる:
//   ふりがな: X-PHONETIC-FIRST-NAME / X-PHONETIC-MIDDLE-NAME / X-PHONETIC-LAST-NAME
//   iPhone の項目ラベル: itemN.TEL + itemN.X-ABLabel
//   旧い日本の携帯: vCard 2.1, ENCODING=QUOTED-PRINTABLE, CHARSET=SHIFT_JIS, SORT-STRING
// 分類(TEL の TYPE 名など)の整理は自設計。
#pragma once
#include <string>
#include <vector>
#include <utility>

namespace vc {

struct Typed { std::vector<std::string> types; std::string value; std::string label; };
struct Address { std::vector<std::string> types; std::string label;
                 std::string pobox, ext, street, city, region, zip, country; };

struct Contact {
    std::string family, given, middle, prefix, suffix;
    std::string pfamily, pgiven, pmiddle;          // ふりがな
    std::string fn, nick, org, title, note, bday, rev, uid;
    std::vector<Typed> tels, emails, urls;
    std::vector<Address> adrs;
    std::string photo_b64, photo_type;             // 例 "JPEG"
    std::vector<std::string> extra;                // 解釈しない行(往復で保持)

    std::string display() const;                   // 表示名
    std::string sortKey() const;                   // 五十音順用: ふりがな優先
    bool empty() const;
};

std::vector<Contact> parse(const std::string &text);
std::string write(const std::vector<Contact> &v);
std::string write(const Contact &c);

// 補助(テスト用に公開)
std::string qpDecode(const std::string &s);
std::string toUtf8(const std::string &s, const std::string &charset);
std::string base64Decode(const std::string &s);

} // namespace vc
