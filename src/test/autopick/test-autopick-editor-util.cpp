/*!
 * @brief 自動拾いエディタの編集操作のテスト
 */

#include "autopick/autopick-editor-util.h"

#include "autopick/autopick-commands-table.h"
#include "autopick/autopick-dirty-flags.h"
#include "autopick/autopick-editor-command.h"
#include "autopick/autopick-inserter-killer.h"
#include "autopick/autopick-util.h"
#include "system/item-entity.h"
#include "system/player-type-definition.h"

#include "test/scoped-restore.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <string_view>

namespace {

//! is_greater_autopick_max_line() が偽になる最大の行数
constexpr auto MAX_EDITABLE_LINES = MAX_LINES - 2;

/*!
 * @brief 空でない行を指定の行数だけ持つエディタの状態を作る
 * @param num_lines 行数
 * @return エディタの状態
 */
AutopickTextBody make_text_body(int num_lines)
{
    AutopickTextBody tb(0, 0);
    tb.lines_list.resize(MAX_LINES);
    for (auto y = 0; y < num_lines; y++) {
        tb.lines_list[y] = std::make_unique<std::string>("a");
    }

    return tb;
}

/*!
 * @brief 1行だけを持ち、カーソルがその行にあるエディタの状態を作る
 * @param line 行の内容
 * @param cx カーソルの位置 (バイト)
 * @return エディタの状態
 */
AutopickTextBody make_text_body_with_line(std::string_view line, int cx)
{
    auto tb = make_text_body(1);
    *tb.lines_list[0] = line;
    tb.cx = cx;
    return tb;
}

#if defined(JP) && defined(SJIS)
constexpr std::string_view KANJI_KAN = "\x8a\xbf"; //!< 漢
constexpr std::string_view KANJI_JI = "\x8e\x9a"; //!< 字
#elif defined(UTF8)
constexpr std::string_view KANJI_KAN = "\xe6\xbc\xa2"; //!< 漢 (UTF-8)
constexpr std::string_view KANJI_JI = "\xe5\xad\x97"; //!< 字 (UTF-8)
#elif defined(JP)
constexpr std::string_view KANJI_KAN = "\xb4\xc1"; //!< 漢
constexpr std::string_view KANJI_JI = "\xbb\xfa"; //!< 字
#endif

#ifdef JP
/*!
 * @brief 文字列を指定した回数だけ繰り返した文字列を作る
 * @param str 繰り返す文字列
 * @param count 繰り返す回数
 * @return 繰り返した文字列
 */
std::string repeat(std::string_view str, int count)
{
    std::string result;
    for (auto i = 0; i < count; ++i) {
        result.append(str);
    }

    return result;
}

//! 行末に2バイト文字の1バイト目だけが残った行
const std::string LINE_WITH_LONE_LEAD_BYTE = std::string("ab") + std::string(KANJI_KAN.substr(0, 1));
#endif

}

TEST_CASE("add_empty_line appends an empty line below the line limit")
{
    auto tb = make_text_body(MAX_EDITABLE_LINES - 1);

    CHECK(add_empty_line(&tb));
    CHECK(tb.count_line() == MAX_EDITABLE_LINES);
    REQUIRE(tb.lines_list[MAX_EDITABLE_LINES - 1] != nullptr);
    CHECK(tb.lines_list[MAX_EDITABLE_LINES - 1]->empty());
    CHECK((tb.dirty_flags & DIRTY_EXPRESSION) != 0);
    CHECK(tb.changed);
}

TEST_CASE("add_empty_line does not append a line at the line limit")
{
    auto tb = make_text_body(MAX_EDITABLE_LINES);

    CHECK_FALSE(add_empty_line(&tb));
    CHECK(tb.count_line() == MAX_EDITABLE_LINES);
    CHECK(tb.lines_list[MAX_EDITABLE_LINES] == nullptr);
    CHECK(tb.dirty_flags == 0);
    CHECK_FALSE(tb.changed);
}

TEST_CASE("add_empty_line does not append a line when the last line is empty")
{
    auto tb = make_text_body(1);
    *tb.lines_list[0] = "";

    CHECK_FALSE(add_empty_line(&tb));
    CHECK(tb.count_line() == 1);
    CHECK_FALSE(tb.changed);
}

TEST_CASE("is_second_byte_of_kanji is false for single-byte characters")
{
    for (auto pos = 0; pos <= 3; pos++) {
        CAPTURE(pos);
        CHECK_FALSE(is_second_byte_of_kanji("abc", pos));
    }
}

TEST_CASE("insert_return_code splits the line at the cursor")
{
    auto tb = make_text_body_with_line("abcd", 2);

    REQUIRE(insert_return_code(&tb));
    CHECK(*tb.lines_list[0] == "ab");
    REQUIRE(tb.lines_list[1] != nullptr);
    CHECK(*tb.lines_list[1] == "cd");
}

TEST_CASE("auto_inscribe_item returns false for invalid index or empty insc")
{
    const auto restore = test::scoped_restore(autopick_list);
    autopick_list.clear();
    autopick_list.emplace_back(); // insc空のエントリを用意

    ItemEntity item;
    // idx < 0
    CHECK_FALSE(auto_inscribe_item(item, -1));
    CHECK_FALSE(item.is_inscribed());

    // insc空
    CHECK_FALSE(auto_inscribe_item(item, 0));
    CHECK_FALSE(item.is_inscribed());
}

TEST_CASE("auto_inscribe_item does not overwrite existing inscription and returns false")
{
    const auto restore = test::scoped_restore(autopick_list);
    autopick_list.clear();
    autopick_type entry;
    entry.insc = "test-insc";
    autopick_list.push_back(entry);

    ItemEntity item;
    item.inscription = "existing";
    REQUIRE(item.is_inscribed());

    CHECK_FALSE(auto_inscribe_item(item, 0));
    CHECK(item.inscription == "existing"); // 上書きされない
}

TEST_CASE("auto_inscribe_item sets inscription when empty and returns true")
{
    const auto restore = test::scoped_restore(autopick_list);
    autopick_list.clear();
    autopick_type entry;
    entry.insc = "new-insc";
    autopick_list.push_back(entry);

    ItemEntity item;
    REQUIRE_FALSE(item.is_inscribed());

    CHECK(auto_inscribe_item(item, 0));
    CHECK(item.inscription == "new-insc");
}

TEST_CASE("EC_CUT of lines followed by EC_PASTE restores them and leaves an empty line")
{
    // 複数行の CUT はヤンクの末尾に空要素を足し、yank_eol は false のままにする。
    // その直後の PASTE が、元の行と最後の空行を戻す。
    auto tb = make_text_body(3);
    *tb.lines_list[0] = "a";
    *tb.lines_list[1] = "b";
    *tb.lines_list[2] = "c";
    tb.cx = 1;
    tb.cy = 2;
    tb.mark = MARK_MARK;
    tb.my = 1;
    tb.mx = 0;

    do_editor_command(PlayerType::get_instance(), &tb, EC_CUT);
    do_editor_command(PlayerType::get_instance(), &tb, EC_PASTE);

    CHECK(tb.count_line() == 4);
    REQUIRE(tb.lines_list[0] != nullptr);
    CHECK(*tb.lines_list[0] == "a");
    REQUIRE(tb.lines_list[1] != nullptr);
    CHECK(*tb.lines_list[1] == "b");
    REQUIRE(tb.lines_list[2] != nullptr);
    CHECK(*tb.lines_list[2] == "c");
    REQUIRE(tb.lines_list[3] != nullptr);
    CHECK(tb.lines_list[3]->empty());
    CHECK(tb.cy == 3);
    CHECK(tb.cx == 0);
}

#ifdef JP
TEST_CASE("is_second_byte_of_kanji detects the second byte of a double-byte character")
{
    const auto line = std::string(KANJI_KAN) + "a";

    CHECK_FALSE(is_second_byte_of_kanji(line, 0));
    CHECK(is_second_byte_of_kanji(line, 1));
    CHECK_FALSE(is_second_byte_of_kanji(line, 2));
}

TEST_CASE("is_second_byte_of_kanji does not treat the end of a line after a lone lead byte as the second byte")
{
    CHECK_FALSE(is_second_byte_of_kanji(LINE_WITH_LONE_LEAD_BYTE, 3));
}

TEST_CASE("is_cursor_on_second_byte_of_kanji checks the cursor position on the cursor line")
{
    const auto line = std::string(KANJI_KAN) + "a";

    CHECK_FALSE(make_text_body_with_line(line, 0).is_cursor_on_second_byte_of_kanji());
    CHECK(make_text_body_with_line(line, 1).is_cursor_on_second_byte_of_kanji());
    CHECK_FALSE(make_text_body_with_line(line, 2).is_cursor_on_second_byte_of_kanji());
    CHECK_FALSE(make_text_body_with_line(line, 10).is_cursor_on_second_byte_of_kanji());
}

TEST_CASE("insert_return_code does not split a double-byte character")
{
    auto tb = make_text_body_with_line(std::string(KANJI_KAN) + std::string(KANJI_JI), 1);

    REQUIRE(insert_return_code(&tb));
    CHECK(*tb.lines_list[0] == KANJI_KAN);
    REQUIRE(tb.lines_list[1] != nullptr);
    CHECK(*tb.lines_list[1] == KANJI_JI);
}

TEST_CASE("insert_return_code splits a line ending with a lone lead byte at its end")
{
    auto tb = make_text_body_with_line(LINE_WITH_LONE_LEAD_BYTE, 3);

    REQUIRE(insert_return_code(&tb));
    CHECK(*tb.lines_list[0] == LINE_WITH_LONE_LEAD_BYTE);
    REQUIRE(tb.lines_list[1] != nullptr);
    CHECK(tb.lines_list[1]->empty());
}

TEST_CASE("EC_LEFT moves back one double-byte character at a time")
{
    const auto kan_len = static_cast<int>(KANJI_KAN.length());
    const auto ji_len = static_cast<int>(KANJI_JI.length());
    auto tb = make_text_body_with_line(std::string(KANJI_KAN) + std::string(KANJI_JI), kan_len + ji_len);

    do_editor_command(PlayerType::get_instance(), &tb, EC_LEFT);
    CHECK(tb.cx == kan_len);
    do_editor_command(PlayerType::get_instance(), &tb, EC_LEFT);
    CHECK(tb.cx == 0);
}

TEST_CASE("insert_single_letter does not split a double-byte character pushed past the line limit")
{
    // 行の上限 (MAX_LINELEN - 1 バイト) ちょうどで末尾が「漢」の行の先頭に1文字入れると、末尾の「漢」は丸ごと押し出される
    const auto kan_len = KANJI_KAN.length();
    const auto pad = (MAX_LINELEN - 1) % kan_len; // 先頭の ascii パディング (行末を「漢」で埋めるための端数)
    const auto kanji_count = static_cast<int>((MAX_LINELEN - 1 - pad) / kan_len);
    const auto line = std::string(pad, 'a') + repeat(KANJI_KAN, kanji_count);
    REQUIRE(line.length() == MAX_LINELEN - 1);
    auto tb = make_text_body_with_line(line, 0);

    insert_single_letter(&tb, 'x');
    CHECK(*tb.lines_list[0] == "x" + std::string(pad, 'a') + repeat(KANJI_KAN, kanji_count - 1));
}

TEST_CASE("EC_PASTE does not split a double-byte character pushed past the line limit")
{
    // "xyz" を貼ると行が上限を超え、末尾の「漢」が丸ごと押し出される長さ (MAX_LINELEN - 3 バイト) の行を作る
    const auto kan_len = KANJI_KAN.length();
    const auto pad = (MAX_LINELEN - 3) % kan_len;
    const auto kanji_count = static_cast<int>((MAX_LINELEN - 3 - pad) / kan_len);
    const auto line = std::string(pad, 'a') + repeat(KANJI_KAN, kanji_count);
    REQUIRE(line.length() == MAX_LINELEN - 3);
    auto tb = make_text_body_with_line(line, 0);
    tb.yank = { "xyz" };

    do_editor_command(PlayerType::get_instance(), &tb, EC_PASTE);
    CHECK(*tb.lines_list[0] == "xyz" + std::string(pad, 'a') + repeat(KANJI_KAN, kanji_count - 1));
    CHECK(tb.cx == 3);
}

TEST_CASE("EC_LEFT moves back one byte over a lone lead byte at the end of a line")
{
    auto tb = make_text_body_with_line(LINE_WITH_LONE_LEAD_BYTE, 3);

    do_editor_command(PlayerType::get_instance(), &tb, EC_LEFT);
    CHECK(tb.cx == 2);
}

TEST_CASE("adjust_cursor_column puts the cursor at the recorded display column")
{
    const auto line = std::string("a") + std::string(KANJI_KAN) + "b";
    auto tb = make_text_body_with_line(line, 0);

    SUBCASE("the column is on a character boundary")
    {
        tb.rec_cx = 3;
        tb.adjust_cursor_column();
        CHECK(tb.cx == static_cast<int>(1 + KANJI_KAN.length()));
    }

    SUBCASE("the column is the right half of a double-byte character on an even column")
    {
        tb.rec_cx = 2;
        tb.adjust_cursor_column();
        CHECK(tb.cx == static_cast<int>(1 + KANJI_KAN.length()));
    }

    SUBCASE("the column is the right half of a double-byte character on an odd column")
    {
        *tb.lines_list[0] = std::string("ab") + std::string(KANJI_KAN);
        tb.rec_cx = 3;
        tb.adjust_cursor_column();
        CHECK(tb.cx == 2);
    }
}

TEST_CASE("get_cursor_column counts the display width before the cursor")
{
    const auto line = std::string("a") + std::string(KANJI_KAN) + "b";
    CHECK(make_text_body_with_line(line, 0).get_cursor_column() == 0);
    CHECK(make_text_body_with_line(line, static_cast<int>(1 + KANJI_KAN.length())).get_cursor_column() == 3);
    CHECK(make_text_body_with_line(line, 100).get_cursor_column() == 4);
}
#endif
