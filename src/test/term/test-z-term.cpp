/*!
 * @brief 端末のキーのキューのテスト
 */

#include "term/z-term.h"

#include "locale/multibyte-char.h"
#include "term/term-char.h"
#include "term/term-color-types.h"
#include "test/scoped-restore.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
term_type make_queue(uint16_t size, uint16_t head, uint16_t tail)
{
    term_type term{};
    term.key_size = size;
    term.key_head = head;
    term.key_tail = tail;
    return term;
}
}

TEST_CASE("term_key_queue_pending counts keys in the circular key queue")
{
    SUBCASE("the queue is empty")
    {
        CHECK(term_key_queue_pending(make_queue(64, 0, 0)) == 0);
        CHECK(term_key_queue_pending(make_queue(64, 10, 10)) == 0);
    }

    SUBCASE("the head is after the tail")
    {
        CHECK(term_key_queue_pending(make_queue(64, 5, 2)) == 3);
    }

    SUBCASE("the queue wraps around (keys pushed back onto an empty queue)")
    {
        CHECK(term_key_queue_pending(make_queue(64, 0, 63)) == 1);
        CHECK(term_key_queue_pending(make_queue(64, 3, 60)) == 7);
    }

    SUBCASE("the term has no key queue")
    {
        CHECK(term_key_queue_pending(make_queue(0, 0, 0)) == 0);
    }
}

namespace {
/*!
 * @brief キューから読まれる順にキーを取り出す
 */
std::string pop_keys(term_type &term)
{
    std::string keys;
    while (term.key_tail != term.key_head) {
        keys.push_back(term.key_queue[term.key_tail]);
        if (++term.key_tail == term.key_size) {
            term.key_tail = 0;
        }
    }

    return keys;
}
}

TEST_CASE("term_keys_append appends keys after the pending keys in order")
{
    const auto restore = test::scoped_restore(game_term);
    term_type term{};
    term.key_size = 8;
    term.key_queue.resize(term.key_size);
    game_term = &term;

    SUBCASE("keys are read in the given order after the pending keys")
    {
        REQUIRE(term_keys_append("ab") == 0);
        REQUIRE(term_keys_append("cd") == 0);
        CHECK(pop_keys(term) == "abcd");
    }

    SUBCASE("keys wrap around the end of the queue")
    {
        term.key_head = term.key_tail = 6;
        REQUIRE(term_keys_append("abcd") == 0);
        CHECK(term.key_head == 2);
        CHECK(pop_keys(term) == "abcd");
    }

    SUBCASE("keys pushed to the front are read before the appended keys")
    {
        REQUIRE(term_keys_append("cd") == 0);
        REQUIRE(term_keys_push("ab") == 0);
        CHECK(pop_keys(term) == "abcd");
    }

    SUBCASE("nothing is appended when the keys do not fit")
    {
        REQUIRE(term_keys_append("abcde") == 0);
        CHECK(term_keys_append("fgh") != 0);
        CHECK(pop_keys(term) == "abcde");
        CHECK(term_keys_append("abcdefg") == 0);
        CHECK(term_keys_append("h") != 0);
    }
}

namespace {
//! 全角文字の左のマスの印 (属性のビット。z-term.cpp の AF_KANJI1 と同値)
constexpr auto TEST_AF_KANJI1 = 0x10;
//! 全角文字の右のマスの印 (属性のビット。z-term.cpp の AF_KANJI2 と同値)
constexpr auto TEST_AF_KANJI2 = 0x20;
//! タイルの左のマスの印 (属性のビット。z-term.cpp の AF_TILE1 と同値)
constexpr auto TEST_AF_TILE1 = 0x80;
}

TEST_CASE("term_win::get_cell reads a single-byte character")
{
    auto win = term_win::create(4, 1);
    win->c[0][0] = TermChar::from_byte('a');
    win->a[0][0] = TERM_WHITE;
    win->c[0][1] = TermChar::from_byte('b');
    win->a[0][1] = TERM_WHITE;

    CHECK(win->get_cell(0, 0).character == TermChar::from_byte('a'));
    CHECK(win->get_cell(0, 0).color == TERM_WHITE);
    CHECK(win->get_cell(1, 0).character == TermChar::from_byte('b'));

    // タイルのマス (最上位ビットの立ったバイト) も1バイトの文字として読む
    win->c[0][2] = TermChar::from_byte('\x81');
    win->a[0][2] = TERM_WHITE | TEST_AF_TILE1;
    CHECK(win->get_cell(2, 0).character == TermChar::from_byte('\x81'));
}

TEST_CASE("term_win::append_text concatenates single-byte characters")
{
    auto win = term_win::create(4, 1);
    win->c[0][0] = TermChar::from_byte('a');
    win->a[0][0] = TERM_WHITE;
    win->c[0][1] = TermChar::from_byte('b');
    win->a[0][1] = TERM_WHITE;

    std::string text;
    win->append_text(0, 0, 2, text);
    CHECK(text == "ab");
}

#ifdef JP
namespace {
#ifdef SJIS
constexpr std::string_view KANJI_A = "\x88\x9f"; //!< 亜
#elif defined(UTF8)
constexpr std::string_view KANJI_A = "\xe4\xba\x9c"; //!< 亜
#else
constexpr std::string_view KANJI_A = "\xb0\xa1"; //!< 亜
#endif

//! 現行のストレージの持ち方 (全角文字は左のマスが文字全体・右のマスが続きの印 + 属性の左右の印) で1行に文字を書く
void put_cells(term_win &win, int y, std::string_view s)
{
    auto x = 0;
    for (size_t i = 0; i < s.size();) {
        const auto len = static_cast<size_t>(mb_char_byte_length(s[i]));
        if ((len >= 2) && (i + len <= s.size())) {
            win.c[y][x] = TermChar::wide(s.substr(i, len));
            win.a[y][x] = TERM_WHITE | TEST_AF_KANJI1;
            win.c[y][x + 1] = TermChar::wide_trail();
            win.a[y][x + 1] = TERM_WHITE | TEST_AF_KANJI2;
            x += 2;
            i += len;
        } else {
            win.c[y][x] = TermChar::from_byte(s[i]);
            win.a[y][x] = TERM_WHITE;
            x += 1;
            i += 1;
        }
    }
}
}

TEST_CASE("term_win::get_cell reads a full-width character as the whole character in the lead cell")
{
    auto win = term_win::create(8, 1);
    put_cells(*win, 0, std::string("a").append(KANJI_A).append("b"));

    CHECK(win->get_cell(0, 0).character == TermChar::from_byte('a'));
    CHECK(win->get_cell(1, 0).character == TermChar::wide(KANJI_A));
    CHECK(win->get_cell(1, 0).color == TERM_WHITE); // 色は全角文字の印を除いた属性
    CHECK(win->get_cell(2, 0).character == TermChar::wide_trail());
    CHECK(win->get_cell(3, 0).character == TermChar::from_byte('b'));
}

TEST_CASE("term_win::get_cell reads a half-overwritten full-width character as single-byte characters")
{
    // 全角文字の右のマスだけを1バイトの文字で上書きすると、左のマスに印が残る。
    // 左右の印がそろわないので、左右とも1バイトの文字として読む。
    auto win = term_win::create(4, 1);
    put_cells(*win, 0, KANJI_A);
    win->c[0][1] = TermChar::from_byte('x');
    win->a[0][1] = TERM_WHITE; // 右のマスを上書きして AF_KANJI2 を消す

    CHECK(win->get_cell(0, 0).character == TermChar::from_byte(KANJI_A[0]));
    CHECK(win->get_cell(1, 0).character == TermChar::from_byte('x'));
}

TEST_CASE("term_win::append_text replaces a full-width character split by the range with a space")
{
    auto win = term_win::create(8, 1);
    put_cells(*win, 0, std::string("a").append(KANJI_A).append(KANJI_A));
    const auto append_text = [&win](int x, int n) {
        std::string text;
        win->append_text(x, 0, n, text);
        return text;
    };

    CHECK(append_text(0, 5) == std::string("a").append(KANJI_A).append(KANJI_A));
    CHECK(append_text(2, 3) == std::string(" ").append(KANJI_A));
    CHECK(append_text(0, 4) == std::string("a").append(KANJI_A).append(" "));
    CHECK(append_text(2, 2) == "  ");
}
#endif
