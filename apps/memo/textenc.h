// textenc.h — 文字コードの判定と UTF-8 への変換(メモ用)。
// ザウルスの内蔵メモ帳が JIS・EUC・UTF-8 を扱えたこと(PC Watch の SL-C700 レビュー)に合わせた自前の設計。
// 判定の手順(自設計): BOM を除く → 正しい UTF-8 ならそのまま → ESC を含めば ISO-2022-JP →
//   EUC-JP と Shift_JIS の両方で変換できれば、半角カナが少ない方 → 片方だけなら、その方。
#pragma once
#include <iconv.h>
#include <cerrno>
#include <string>

namespace tenc {

// 厳密な UTF-8 の検査(過長表現・サロゲート・範囲外は不正)
inline bool validUtf8(const std::string &s) {
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { i++; continue; }
        int len; unsigned cp;
        if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
        else return false;
        if (i + len > n) return false;
        for (int k = 1; k < len; k++) {
            unsigned char d = (unsigned char)s[i + k];
            if ((d & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (d & 0x3F);
        }
        if (len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) return false;
        if (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) return false;
        i += len;
    }
    return true;
}

// from から UTF-8 へ。1 バイトでも変換できなければ ok=false
inline std::string convert(const std::string &in, const char *from, bool *ok) {
    *ok = false;
    iconv_t cd = iconv_open("UTF-8", from);
    if (cd == (iconv_t)-1) return std::string();
    std::string out;
    out.resize(in.size() * 4 + 16);
    char *ip = const_cast<char *>(in.data());
    size_t il = in.size();
    char *op = &out[0];
    size_t ol = out.size();
    size_t r = iconv(cd, &ip, &il, &op, &ol);
    iconv_close(cd);
    if (r == (size_t)-1 || il != 0) return std::string();
    out.resize(out.size() - ol);
    *ok = true;
    return out;
}

// 半角カナ(U+FF61〜U+FF9F。UTF-8 では EF BD A1〜EF BE 9F)の数
inline int halfKana(const std::string &u) {
    int n = 0;
    for (size_t i = 0; i + 2 < u.size(); i++) {
        unsigned char a = (unsigned char)u[i], b = (unsigned char)u[i + 1], c = (unsigned char)u[i + 2];
        if (a == 0xEF && ((b == 0xBD && c >= 0xA1) || (b == 0xBE && c <= 0x9F))) n++;
    }
    return n;
}

// 判定した名前を name に返す("UTF-8"・"ISO-2022-JP"・"EUC-JP"・"SHIFT_JIS"・"ASCII"・"UNKNOWN")
inline std::string toUtf8(const std::string &raw, const char **name = nullptr) {
    const char *nm = "UTF-8";
    std::string s = raw;
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s.erase(0, 3);
    bool ascii = true, hasEsc = false, high = false;
    for (unsigned char c : s) { if (c >= 0x80) { ascii = false; high = true; } if (c == 0x1B) hasEsc = true; }
    std::string out;
    if (ascii && !hasEsc) { nm = "ASCII"; out = s; }
    else if (!hasEsc && validUtf8(s)) { nm = "UTF-8"; out = s; }
    else if (hasEsc && !high) {
        bool ok; std::string r = convert(s, "ISO-2022-JP", &ok);
        if (ok) { nm = "ISO-2022-JP"; out = r; } else { nm = "UNKNOWN"; out = s; }
    } else {
        bool oe, os;
        std::string re = convert(s, "EUC-JP", &oe);
        std::string rs = convert(s, "SHIFT_JIS", &os);
        if (oe && os) {
            if (halfKana(re) < halfKana(rs)) { nm = "EUC-JP"; out = re; } else { nm = "SHIFT_JIS"; out = rs; }
        } else if (oe) { nm = "EUC-JP"; out = re; }
        else if (os) { nm = "SHIFT_JIS"; out = rs; }
        else { nm = "UNKNOWN"; out = s; }
    }
    if (name) *name = nm;
    // 改行は \n に統一(CRLF・CR → LF)
    std::string t;
    t.reserve(out.size());
    for (size_t i = 0; i < out.size(); i++) {
        if (out[i] == '\r') { if (i + 1 < out.size() && out[i + 1] == '\n') continue; t += '\n'; }
        else t += out[i];
    }
    return t;
}

}  // namespace tenc
