/*!
 * @brief 画面への文字列の書き出しのテスト
 *
 * c_roff() が全角文字を欠かさずに書くことと、端末の右端で折り返す位置を検証する。
 * 多バイト文字のテストデータは16進エスケープで書く (src/test/README.md を参照)。
 */

#include "term/screen-processor.h"

#include "term/gameterm.h"
#include "term/term-color-types.h"
#include "term/z-term.h"
#include "test/scoped-restore.h"
#include "test/string-helpers.h"
#include "util/string-processor.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <utility>

using namespace test;

namespace {
/*!
 * @brief 80桁24行の端末に文字列を書き、画面の先頭の2行を末尾の空白を除いて返す
 */
std::pair<std::string, std::string> roff_lines(std::string_view str)
{
    const auto restore = scoped_restore(game_term);
    term_type term{};
    term_init(&term, 80, 24, 16);
    game_term = &term;
    term_clear();
    c_roff(TERM_WHITE, str);

    const auto read_line = [](int y) {
        std::string line;
        for (auto x = 0; x < 80; x++) {
            // 全角文字は左のマスに文字全体があり、右のマスは文字を持たない
            line.append(term_what_cell(x, y)->character.view());
        }

        return str_rtrim(line);
    };
    return { read_line(0), read_line(1) };
}
}

TEST_CASE("c_roff moves a half-width word at the right edge to the next line")
{
    const auto [first, second] = roff_lines(cat(std::string(70, 'a'), " ", std::string(20, 'b')));
    CHECK(first == std::string(70, 'a'));
    CHECK(second == std::string(20, 'b'));
}

#ifdef JP
TEST_CASE("c_roff writes full-width characters mixed with half-width characters")
{
    const auto str = cat(KANJI_KAN, "(1", KANJI_JI, ")", KANJI_KAN, KANJI_JI);
    const auto [first, second] = roff_lines(str);
    CHECK(first == str);
    CHECK(second.empty());
}

TEST_CASE("c_roff wraps full-width characters at the right edge without losing any")
{
    // 最終桁は空けるので、80桁の端末の1行には全角39文字が入る
    const auto [first, second] = roff_lines(repeat(KANJI_KAN, 45));
    CHECK(first == repeat(KANJI_KAN, 39));
    CHECK(second == repeat(KANJI_KAN, 6));
}

TEST_CASE("c_roff moves a full-width character before a kinsoku character to the next line")
{
    constexpr std::string_view touten = "\xe3\x80\x81"; //!< 、
    const auto [first, second] = roff_lines(cat(repeat(KANJI_KAN, 38), KANJI_JI, touten, KANJI_KAN));
    CHECK(first == repeat(KANJI_KAN, 38));
    CHECK(second == cat(KANJI_JI, touten, KANJI_KAN));
}
#endif
