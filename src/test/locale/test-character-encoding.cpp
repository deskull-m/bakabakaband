/*!
 * @brief 文字コード処理のテスト
 */

#include "locale/character-encoding.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>

#ifdef JP

namespace {

/*
 * 日本語版のビルドでは文字列リテラルの文字コードが変換されるため、2バイト文字はエスケープで書く。
 * 16進エスケープは後続の英数字まで取り込んでしまうため、ASCII は別の文字列として cat() で連結する。
 */
template <typename... Args>
std::string cat(const Args &...args)
{
    std::string result;
    (result.append(args), ...);
    return result;
}

constexpr std::string_view NIHON_EUC = "\xc6\xfc\xcb\xdc"; //!< 日本 (EUC-JP)
constexpr std::string_view NIHON_SJIS = "\x93\xfa\x96\x7b"; //!< 日本 (Shift_JIS)

/*
 * 第2水準漢字 (1バイト目が E0 以上)
 * 燹 の EUC-JP と 爍 の Shift_JIS は同じバイト列 (E0 A1) で、どちらの文字コードとも解釈できる
 */
constexpr std::string_view KANJI_SEN_EUC = "\xe0\xa1"; //!< 燹 (EUC-JP、Shift_JIS とも解釈できる)
constexpr std::string_view KANJI_SEN_SJIS = "\xe0\x9f"; //!< 燹 (Shift_JIS、2バイト目が 80-A0 なので Shift_JIS に限られる)
constexpr std::string_view KANJI_SHAKU_EUC = "\xe0\xa3"; //!< 爍 (EUC-JP、Shift_JIS とも解釈できる)
constexpr std::string_view KANJI_SHAKU_SJIS = "\xe0\xa1"; //!< 爍 (Shift_JIS、EUC-JP とも解釈できる)
constexpr std::string_view KANJI_YOU_EUC = "\xe0\xfe"; //!< 珱 (EUC-JP、2バイト目が FD 以上なので EUC-JP に限られる)
constexpr std::string_view KANJI_YOU_SJIS = "\xe0\xfc"; //!< 珱 (Shift_JIS、EUC-JP とも解釈できる)
constexpr std::string_view KANJI_SEN2_EUC = "\xf0\xa1"; //!< 陝 (EUC-JP、1バイト目が F0 以上なので EUC-JP に限られる)
constexpr std::string_view KANJI_SEN2_SJIS = "\xe8\x9f"; //!< 陝 (Shift_JIS)

constexpr std::string_view NIHON_UTF8 = "\xe6\x97\xa5\xe6\x9c\xac"; //!< 日本 (UTF-8)
constexpr std::string_view KANJI_SEN_UTF8 = "\xe7\x87\xb9"; //!< 燹 (UTF-8)
constexpr std::string_view KANJI_SHAKU_UTF8 = "\xe7\x88\x8d"; //!< 爍 (UTF-8)
constexpr std::string_view KANJI_YOU_UTF8 = "\xe7\x8f\xb1"; //!< 珱 (UTF-8)
constexpr std::string_view KANJI_SEN2_UTF8 = "\xe9\x99\x9d"; //!< 陝 (UTF-8)

#ifdef EUC
constexpr auto NIHON_SYS = NIHON_EUC;
constexpr auto KANJI_SEN_SYS = KANJI_SEN_EUC;
constexpr auto KANJI_SHAKU_SYS = KANJI_SHAKU_EUC;
constexpr auto KANJI_YOU_SYS = KANJI_YOU_EUC;
constexpr auto KANJI_SEN2_SYS = KANJI_SEN2_EUC;
#elif defined(UTF8)
constexpr auto NIHON_SYS = NIHON_UTF8;
constexpr auto KANJI_SEN_SYS = KANJI_SEN_UTF8;
constexpr auto KANJI_SHAKU_SYS = KANJI_SHAKU_UTF8;
constexpr auto KANJI_YOU_SYS = KANJI_YOU_UTF8;
constexpr auto KANJI_SEN2_SYS = KANJI_SEN2_UTF8;
#else
constexpr auto NIHON_SYS = NIHON_SJIS;
constexpr auto KANJI_SEN_SYS = KANJI_SEN_SJIS;
constexpr auto KANJI_SHAKU_SYS = KANJI_SHAKU_SJIS;
constexpr auto KANJI_YOU_SYS = KANJI_YOU_SJIS;
constexpr auto KANJI_SEN2_SYS = KANJI_SEN2_SJIS;
#endif

}

TEST_CASE("guess_legacy_encoding detects EUC-JP followed by ASCII")
{
    const auto str = cat(NIHON_EUC, "abc");
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::EUC_JP);
    CHECK(legacy_to_sys(str, CharacterEncoding::EUC_JP) == cat(NIHON_SYS, "abc"));
}

TEST_CASE("guess_legacy_encoding detects Shift_JIS followed by ASCII")
{
    const auto str = cat(NIHON_SJIS, "abc");
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::SHIFT_JIS);
    CHECK(legacy_to_sys(str, CharacterEncoding::SHIFT_JIS) == cat(NIHON_SYS, "abc"));
}

TEST_CASE("guess_legacy_encoding detects EUC-JP surrounded by ASCII")
{
    const auto str = cat("abc", NIHON_EUC, "def");
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::EUC_JP);
    CHECK(legacy_to_sys(str, CharacterEncoding::EUC_JP) == cat("abc", NIHON_SYS, "def"));
}

TEST_CASE("guess_legacy_encoding rejects EUC-JP and Shift_JIS mixed with ASCII between them")
{
    CHECK(guess_legacy_encoding(cat(NIHON_EUC, "abc", NIHON_SJIS)) == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding detects Shift_JIS whose second byte is 0x80-0xA0 after a lead byte of 0xE0 or above")
{
    const auto str = cat(KANJI_SEN_SJIS, "abc");
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::SHIFT_JIS);
    CHECK(legacy_to_sys(str, CharacterEncoding::SHIFT_JIS) == cat(KANJI_SEN_SYS, "abc"));
}

TEST_CASE("guess_legacy_encoding detects EUC-JP whose second byte is 0xFD or above after a lead byte of 0xE0 or above")
{
    const auto str = cat(KANJI_YOU_EUC, "abc");
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::EUC_JP);
    CHECK(legacy_to_sys(str, CharacterEncoding::EUC_JP) == cat(KANJI_YOU_SYS, "abc"));
}

TEST_CASE("guess_legacy_encoding defers ambiguous characters and decides by a following Shift_JIS character")
{
    const auto str = cat(KANJI_SHAKU_SJIS, KANJI_YOU_SJIS, KANJI_SEN_SJIS);
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::SHIFT_JIS);
    CHECK(legacy_to_sys(str, CharacterEncoding::SHIFT_JIS) == cat(KANJI_SHAKU_SYS, KANJI_YOU_SYS, KANJI_SEN_SYS));
}

TEST_CASE("guess_legacy_encoding defers ambiguous characters and decides by a following EUC-JP character")
{
    const auto str = cat(KANJI_SEN_EUC, KANJI_SHAKU_EUC, NIHON_EUC);
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::EUC_JP);
    CHECK(legacy_to_sys(str, CharacterEncoding::EUC_JP) == cat(KANJI_SEN_SYS, KANJI_SHAKU_SYS, NIHON_SYS));
}

TEST_CASE("guess_legacy_encoding detects EUC-JP whose lead byte is 0xF0 or above")
{
    const auto str = cat(KANJI_SEN2_EUC, "abc");
    CHECK(guess_legacy_encoding(str) == CharacterEncoding::EUC_JP);
    CHECK(legacy_to_sys(str, CharacterEncoding::EUC_JP) == cat(KANJI_SEN2_SYS, "abc"));
}

TEST_CASE("guess_legacy_encoding does not treat Shift_JIS user-defined characters as Shift_JIS")
{
    // 1バイト目が F0 以上の Shift_JIS は sjis2euc() で EUC-JP に変換できないため、Shift_JIS とみなさない
    CHECK(guess_legacy_encoding(cat(NIHON_SJIS, "\xf0\x40")) == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding treats lead byte 0xF0 or above with second byte 0xA1 or above as EUC-JP")
{
    // Shift_JIS のユーザー定義文字とも読めるが EUC-JP とみなすので、後に Shift_JIS が続くと壊れた文字列になる
    CHECK(guess_legacy_encoding(cat(KANJI_SEN2_EUC, KANJI_SEN2_SJIS)) == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding does not treat Shift_JIS IBM extended characters as EUC-JP")
{
    // 髙 (Shift_JIS の IBM 拡張文字 FB FC) の1バイト目は EUC-JP の JIS X 0208 の範囲外なので、EUC-JP とみなさない
    CHECK(guess_legacy_encoding(cat("\xfb\xfc", KANJI_SEN_EUC)) == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding returns UNKNOWN for string with ambiguous characters only")
{
    CHECK(guess_legacy_encoding(cat(KANJI_SEN_EUC, "abc", KANJI_SHAKU_EUC)) == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding returns UNKNOWN for string ending with a lead byte")
{
    CHECK(guess_legacy_encoding(cat(NIHON_EUC, "\xc6")) == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding returns UNKNOWN for ASCII-only string")
{
    CHECK(guess_legacy_encoding("abc") == CharacterEncoding::UNKNOWN);
}

TEST_CASE("guess_legacy_encoding returns UNKNOWN for empty string")
{
    CHECK(guess_legacy_encoding("") == CharacterEncoding::UNKNOWN);
}

#if defined(SJIS) && defined(WINDOWS)
TEST_CASE("utf8_to_sys converts both wave dash and fullwidth tilde to the same CP932 character")
{
    const auto expected = cat("8", "\x81\x60", "17");
    CHECK(utf8_to_sys(cat("8", "\xe3\x80\x9c", "17")) == expected); // U+301C
    CHECK(utf8_to_sys(cat("8", "\xef\xbd\x9e", "17")) == expected); // U+FF5E
}

TEST_CASE("utf8_to_local converts both wave dash and fullwidth tilde to the same CP932 character")
{
    const auto expected = cat("8", "\x81\x60", "17");
    CHECK(utf8_to_local(cat("8", "\xe3\x80\x9c", "17")) == expected); // U+301C
    CHECK(utf8_to_local(cat("8", "\xef\xbd\x9e", "17")) == expected); // U+FF5E
}
#endif

#if defined(EUC) || (defined(SJIS) && defined(WINDOWS))
TEST_CASE("utf8_to_sys_replacing_unconvertible replaces unconvertible characters with question marks")
{
#ifdef EUC
    const auto omega = std::string("\xa6\xd8");
#else
    const auto omega = std::string("\x83\xd6");
#endif
    // U+1559 / U+1557 (カナダ先住民音節文字) はシステムの文字コードに無い。U+03C9 (ω) はある。
    const auto source = cat("\xe1\x95\x99", "('", "\xcf\x89", "')", "\xe1\x95\x97");
    const auto expected = cat("?('", omega, "')?");
    CHECK(utf8_to_sys_replacing_unconvertible(source) == expected);

    std::string buf(source);
    const auto len = guess_convert_to_system_encoding(buf.data(), buf.size() + 1);
    CHECK(std::string_view(buf.data(), len) == expected);
}
#endif

#ifdef EUC
TEST_CASE("utf8_to_sys converts characters whose EUC-JP form is longer than UTF-8")
{
    // U+00A1 (¡) は UTF-8 で 2 バイト、EUC-JP では補助漢字の 3 バイトになる
    const auto inverted_exclamation = std::string("\xc2\xa1");
    const auto euc_inverted_exclamation = std::string("\x8f\xa2\xc2");
    CHECK(utf8_to_sys(inverted_exclamation) == euc_inverted_exclamation);

    // 変換できない文字を含む場合も、表せる文字は '?' にならず変換される
    const auto source = cat("\xe6\x97\xa5", inverted_exclamation, "\xe1\x95\x99"); // 日¡ᕙ
    const auto expected = cat("\xc6\xfc", euc_inverted_exclamation, "?");
    CHECK(utf8_to_sys_replacing_unconvertible(source) == expected);
}
#endif

#endif
