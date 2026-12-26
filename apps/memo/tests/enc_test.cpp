// textenc.h の試験(ホスト)。  ./enc_test
#include "../textenc.h"
#include <cstdio>
#include <cstring>
static int fails = 0;
static void chk(bool ok, const char *w) { std::printf("%s %s\n", ok ? "OK  " : "NG  ", w); if (!ok) fails++; }
static std::string utf8(const char *s) { return s; }
int main() {
    const char *nm;
    std::string want = "日本語のメモ ABC\n二行目";
    // UTF-8(BOM つき・なし)、CRLF
    chk(tenc::toUtf8(want, &nm) == want && !strcmp(nm, "UTF-8"), "UTF-8");
    chk(tenc::toUtf8(std::string("\xEF\xBB\xBF") + want, &nm) == want, "UTF-8 BOM を除く");
    chk(tenc::toUtf8("a\r\nb\rc", &nm) == "a\nb\nc" && !strcmp(nm, "ASCII"), "ASCII と改行の統一");
    // 各コードで作って戻す(iconv で作る)
    const char *cs[] = { "SHIFT_JIS", "EUC-JP", "ISO-2022-JP" };
    for (const char *c : cs) {
        iconv_t cd = iconv_open(c, "UTF-8");
        std::string in = want, out(in.size() * 4, 0);
        char *ip = &in[0]; size_t il = in.size(); char *op = &out[0]; size_t ol = out.size();
        iconv(cd, &ip, &il, &op, &ol);
        // ISO-2022-JP は最後に ASCII へ戻すエスケープ
        iconv(cd, nullptr, nullptr, &op, &ol);
        iconv_close(cd);
        out.resize(out.size() - ol);
        const char *got;
        std::string back = tenc::toUtf8(out, &got);
        char msg[64]; std::snprintf(msg, sizeof msg, "%s → UTF-8(判定 %s)", c, got);
        chk(back == want && !strcmp(got, c), msg);
    }
    // 不正なバイト列は UNKNOWN で、そのまま
    std::string bad = "\xFF\xFE\xFD";
    chk(tenc::toUtf8(bad, &nm) == bad && !strcmp(nm, "UNKNOWN"), "変換できないものは UNKNOWN");
    std::printf(fails ? "[MEMO-ENC] FAILED\n" : "[MEMO-ENC] ALL PASS\n");
    return fails ? 1 : 0;
}
