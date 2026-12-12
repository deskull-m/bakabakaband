/*!
 * @brief path_build() のテスト
 *
 * Windows 日本語版ではファイル名が Shift_JIS のため、std::filesystem::path へ
 * 渡す前に CP932 → UTF-16 へ変換する。相対パスだけでなく、'\\' 始まりの
 * 早期 return 経路でも同じ変換が必要なことを検証する。
 *
 * 2バイト文字のテストデータは必ず16進エスケープで書くこと。
 *
 * open_ofstream() は、既定では既存のファイルを切り詰め、std::ios::app なら追記することを検証する。
 *
 * open_ifstream() は、テキストのファイルを読めることを検証する。
 *
 * open_ofstream_to_append_lines() は、改行で終わらないファイルにだけ改行を補ってから追記することを検証する。
 *
 * AppendRollback は、追記した分を取り消し、追記で作ったファイルは消すことを検証する。
 *
 * angband_fgets() は、'\0' を含む行をその '\0' で切った1行として返すことと、タブや表示できない文字を整形することを検証する。
 */

#include "test/temporary-json-files.h"
#include "util/angband-files.h"
#include <doctest/doctest.h>
#include <filesystem>
#include <fmt/format.h>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <tl/optional.hpp>
#include <vector>

#if defined(_WIN32) && defined(JP) && defined(SJIS)
namespace {
template <typename... Args>
std::string cat(const Args &...args)
{
    std::string result;
    (result.append(args), ...);
    return result;
}

constexpr std::string_view KANJI_NI = "\x93\xfa"; //!< 日
constexpr std::string_view KANJI_HON = "\x96\x7b"; //!< 本
constexpr std::string_view DAME_SO = "\x83\x5c"; //!< ソ (後半バイトが 0x5c)
constexpr std::string_view UTF8_LOOKALIKE = "\xe0\xa0\x81\xe3\x82\x81"; //!< 燿√ａ

}

TEST_CASE("path_build appends a Shift_JIS file name as UTF-16 on Windows")
{
    const auto file = cat(KANJI_NI, KANJI_HON);
    const auto built = path_build(std::filesystem::path(L"pref"), file);
    CHECK(built.filename().wstring() == L"\u65e5\u672c");
}

TEST_CASE("path_build converts a root-relative Shift_JIS path on the early-return path")
{
    const auto file = cat("\\", KANJI_NI, KANJI_HON, "\\file.prf");
    const auto built = path_build(std::filesystem::path(L"ignored"), file);
    CHECK(built.wstring() == L"\\\u65e5\u672c\\file.prf");
}

TEST_CASE("path_build converts a Shift_JIS path whose second byte is 0x5c")
{
    const auto file = cat(DAME_SO, ".prf");
    const auto built = path_build(std::filesystem::path(L"pref"), file);
    CHECK(built.filename().wstring() == L"\u30bd.prf");
}

TEST_CASE("path_build converts a Shift_JIS path that is also valid UTF-8")
{
    const auto built = path_build(std::filesystem::path(L"pref"), std::string(UTF8_LOOKALIKE));
    CHECK(built.filename().wstring() == L"\u71ff\u221a\uff41");
}

TEST_CASE("path_build converts a Shift_JIS path when the directory argument is empty")
{
    const auto file = cat(KANJI_NI, KANJI_HON, ".prf");
    const auto built = path_build({}, file);
    CHECK(built.wstring() == L"\u65e5\u672c.prf");
}

#endif

using namespace std::literals;

namespace {
/*!
 * @brief \u30b9\u30c8\u30ea\u30fc\u30e0\u304b\u3089\u8aad\u3080 angband_fgets() \u3067\u3001\u5185\u5bb9\u306e\u7d42\u7aef\u307e\u3067\u8aad\u3093\u3060\u884c\u3092\u8fd4\u3059
 * @param content \u30b9\u30c8\u30ea\u30fc\u30e0\u306e\u5185\u5bb9
 * @return \u8aad\u3093\u3060\u884c\u306e\u4e26\u3073
 */
std::vector<std::string> read_all_lines(std::string_view content)
{
    std::istringstream iss{ std::string(content) };
    std::vector<std::string> lines;
    for (auto line = angband_fgets(iss); line; line = angband_fgets(iss)) {
        lines.push_back(std::move(*line));
    }

    return lines;
}
}

TEST_CASE("angband_fgets returns an empty line for a line starting with NUL")
{
    CHECK(read_all_lines("\0abc\nxyz\n"sv) == std::vector<std::string>{ "", "xyz" });

    // \u6539\u884c\u306e\u7121\u3044\u6700\u5f8c\u306e\u884c\u3067\u3082\u3001\u8aad\u307f\u53d6\u3063\u305f\u884c\u3068\u3057\u3066\u7a7a\u306e\u884c\u3092\u8fd4\u3059
    CHECK(read_all_lines("\0abc"sv) == std::vector<std::string>{ "" });
}

TEST_CASE("angband_fgets returns an empty line for a long line starting with NUL")
{
    // \u8aad\u307f\u53d6\u308a\u306e\u30d0\u30c3\u30d5\u30a1\u306e\u5927\u304d\u3055\u306b\u95a2\u308f\u3089\u305a\u3001\u884c\u5168\u4f53\u30921\u884c\u3068\u3057\u3066\u6271\u3046
    std::string content(1, '\0');
    content.append(1023, 'f').append("\nxyz\n");
    CHECK(read_all_lines(content) == std::vector<std::string>{ "", "xyz" });
}

TEST_CASE("angband_fgets cuts a line at NUL without joining it with the next line")
{
    CHECK(read_all_lines("ab\0cd\nxyz\n"sv) == std::vector<std::string>{ "ab", "xyz" });
}

TEST_CASE("angband_fgets keeps empty lines and the last line without a newline")
{
    CHECK(read_all_lines("abc\n\nxyz") == std::vector<std::string>{ "abc", "", "xyz" });
    CHECK(read_all_lines("").empty());
}

TEST_CASE("angband_fgets expands tabs and replaces characters that cannot be displayed")
{
    CHECK(read_all_lines("a\tb\r\n\x01\n") == std::vector<std::string>{ "a       b?", "?" });
}

namespace {
// テキストモードで書いた改行は、Windows では CRLF になる
#ifdef _WIN32
constexpr std::string_view text_newline = "\r\n";
#else
constexpr std::string_view text_newline = "\n";
#endif

/*!
 * @brief ファイルの中身をそのまま読む
 * @param path ファイルのパス
 * @return ファイルの中身
 */
std::string read_text_file(const std::filesystem::path &path)
{
    std::ifstream ifs(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
}
}

TEST_CASE("open_ofstream truncates the file by default and appends with std::ios::app")
{
    const test::TemporaryJsonFiles dir;
    const auto path = dir.directory / "output.txt";
    dir.write_raw(path.filename(), "old");

    {
        auto ofs = open_ofstream(path);
        REQUIRE(ofs.is_open());
        ofs << "first";
    }
    CHECK(read_text_file(path) == "first");

    {
        auto ofs = open_ofstream(path, std::ios::app);
        REQUIRE(ofs.is_open());
        ofs << "second";
    }
    CHECK(read_text_file(path) == "firstsecond");
}

TEST_CASE("open_ifstream reads lines of a text file with angband_fgets")
{
    const test::TemporaryJsonFiles dir;
    const auto path = dir.directory / "input.txt";
    dir.write_raw(path.filename(), "abc\n\txyz\n");

    auto ifs = open_ifstream(path);
    REQUIRE(ifs.is_open());
    const auto first = angband_fgets(ifs);
    REQUIRE_UNARY(first.has_value());
    CHECK_EQ(*first, "abc");
    const auto second = angband_fgets(ifs);
    REQUIRE_UNARY(second.has_value());
    CHECK_EQ(*second, "        xyz");
    CHECK_UNARY_FALSE(angband_fgets(ifs).has_value());
}

TEST_CASE("open_ofstream_to_append_lines adds a newline only when the file does not end with one")
{
    const test::TemporaryJsonFiles dir;
    const auto append = [&dir](std::string_view name, tl::optional<std::string_view> contents) {
        const auto path = dir.directory / name;
        if (contents) {
            dir.write_raw(name, *contents);
        }
        {
            auto ofs = open_ofstream_to_append_lines(path);
            REQUIRE_UNARY(ofs.is_open());
            ofs << "added";
        }
        return read_text_file(path);
    };

    CHECK_EQ(append("no-newline.txt", "last"), fmt::format("last{}added", text_newline));
    CHECK_EQ(append("newline.txt", "last\n"), "last\nadded");
    CHECK_EQ(append("crlf.txt", "last\r\n"), "last\r\nadded");
    CHECK_EQ(append("empty.txt", ""), "added");
    CHECK_EQ(append("new.txt", tl::nullopt), "added");
}

TEST_CASE("AppendRollback also removes the newline added by open_ofstream_to_append_lines")
{
    const test::TemporaryJsonFiles dir;
    const auto path = dir.directory / "no-newline.txt";
    dir.write_raw(path.filename(), "last");

    const AppendRollback rollback(path);
    {
        auto ofs = open_ofstream_to_append_lines(path);
        REQUIRE_UNARY(ofs.is_open());
        ofs << "half";
    }
    REQUIRE_EQ(read_text_file(path), fmt::format("last{}half", text_newline));

    rollback.rollback();
    CHECK_EQ(read_text_file(path), "last");
}

TEST_CASE("AppendRollback truncates the file to the size before the append")
{
    const test::TemporaryJsonFiles dir;
    const auto path = dir.directory / "append.txt";
    dir.write_raw(path.filename(), "old\n");

    const AppendRollback rollback(path);
    {
        auto ofs = open_ofstream(path, std::ios::app);
        REQUIRE_UNARY(ofs.is_open());
        ofs << "half";
    }
    REQUIRE_EQ(read_text_file(path), "old\nhalf");

    rollback.rollback();
    CHECK_EQ(read_text_file(path), "old\n");
}

TEST_CASE("AppendRollback removes the file created by the append")
{
    const test::TemporaryJsonFiles dir;
    const auto path = dir.directory / "new.txt";

    const AppendRollback rollback(path);
    {
        auto ofs = open_ofstream(path, std::ios::app);
        REQUIRE_UNARY(ofs.is_open());
        ofs << "half";
    }
    REQUIRE_UNARY(std::filesystem::exists(path));

    rollback.rollback();
    CHECK_UNARY_FALSE(std::filesystem::exists(path));
}

#ifndef _WIN32
TEST_CASE("AppendRollback removes the file created through a dangling symlink and keeps the symlink")
{
    const test::TemporaryJsonFiles dir;
    const auto target = dir.directory / "target.txt";
    const auto link = dir.directory / "link.txt";
    std::filesystem::create_symlink(target, link);

    const AppendRollback rollback(link);
    {
        auto ofs = open_ofstream(link, std::ios::app);
        REQUIRE_UNARY(ofs.is_open());
        ofs << "half";
    }
    REQUIRE_UNARY(std::filesystem::exists(target));

    rollback.rollback();
    CHECK_UNARY_FALSE(std::filesystem::exists(target));
    CHECK_UNARY(std::filesystem::is_symlink(std::filesystem::symlink_status(link)));
}
#endif
