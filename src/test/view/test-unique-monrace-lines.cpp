/*!
 * @brief ユニーク一覧の表示行のテスト
 *
 * 表示行は名前の欄を 40 桁で揃える。日本語版は名前が EUC-JP / Shift_JIS の
 * マルチバイト列なので、桁揃え (fmt::bytes) と折り返し (shape_buffer) はバイト数で
 * 行う。期待値の組み立てはレベルの書式に _() を使い、英語版・日本語版のどちらでも
 * 実装と同じ文字列になるようにする。2バイト文字のテストデータは string-helpers.h の
 * 事前エンコード済み定数 (KANJI_KAN 等) を使う。
 */

#include "view/unique-monrace-lines.h"

#include "locale/language-switcher.h"
#include "system/monrace/monrace-definition.h"
#include "test/string-helpers.h"
#include "test/system/monrace-records-test-access.h"

#include <doctest/doctest.h>
#include <fmt/format.h>

#include <string>
#include <vector>

using namespace test;

namespace {

MonraceDefinition make_monrace(std::string_view name, int level, int defeat_level = 0, REAL_TIME defeat_time = 0)
{
    MonraceDefinition monrace;
    monrace.idx = static_cast<MonraceId>(1);
    const auto name_text = std::string(name);
    monrace.name = LocalizedString(name_text, name_text);
    monrace.level = static_cast<DEPTH>(level);
    monrace.set_defeat_level(static_cast<PLAYER_LEVEL>(defeat_level));
    monrace.set_defeat_time(defeat_time);
    return monrace;
}

//!< レベルの欄 (実装の line_fmt の後半と同じ書式)
std::string level_text(int level)
{
    return fmt::format(_(" (レベル{:3})", " (level {:3})"), level);
}

//!< 名前の欄をバイト数で 40 桁に右詰めする (半角名なら文字数と一致する)
std::string pad_name(std::string_view name)
{
    auto padded = std::string(name);
    if (padded.size() < static_cast<std::size_t>(UniqueMonraceLines::NAME_WIDTH)) {
        padded.append(static_cast<std::size_t>(UniqueMonraceLines::NAME_WIDTH) - padded.size(), ' ');
    }

    return padded;
}

//!< 先頭行を組み立てる
std::string line_of(std::string_view indent, std::string_view name, int level, std::string_view defeat = {})
{
    return cat(indent, pad_name(name), level_text(level), defeat);
}

//!< 撃破時刻の文を組み立てる (実装の defeat_fmt と同じ書式)
std::string defeat_of(int defeat_level, std::string_view clock)
{
    return fmt::format(_(" - レベル{:2} - {}", " - level {:2} - {}"), defeat_level, clock);
}

}

TEST_CASE("UniqueMonraceLines pads a short name and omits the defeat time")
{
    test::MonraceRecordsTestAccess records;
    // 知識コマンドの生存ユニーク一覧は、字下げ 5 桁で撃破時刻を出さない
    const auto lines = UniqueMonraceLines("     ", false, 4).format(make_monrace("Orc", 8, 12, 3723));
    CHECK(lines == std::vector<std::string>{ line_of("     ", "Orc", 8) });
}

TEST_CASE("UniqueMonraceLines appends an unpadded defeat time")
{
    test::MonraceRecordsTestAccess records;
    // 3723 秒は 1:02:03。知識コマンドの撃破済み一覧は「時」を桁揃えしない
    const auto lines = UniqueMonraceLines("     ", true).format(make_monrace("Orc", 8, 15, 3723));
    CHECK(lines == std::vector<std::string>{ line_of("     ", "Orc", 8, defeat_of(15, "1:02:03")) });
}

TEST_CASE("UniqueMonraceLines right-aligns defeat hours to the given width")
{
    test::MonraceRecordsTestAccess records;
    // キャラクターダンプは字下げ 2 桁で、一覧に出す最大の「時」に揃える
    const auto narrow = UniqueMonraceLines("  ", true, 2).format(make_monrace("Orc", 8, 20, 5 * 60 * 60));
    const auto wide = UniqueMonraceLines("  ", true, 3).format(make_monrace("Orc", 8, 20, 10 * 60 * 60));
    CHECK(narrow == std::vector<std::string>{ line_of("  ", "Orc", 8, defeat_of(20, " 5:00:00")) });
    CHECK(wide == std::vector<std::string>{ line_of("  ", "Orc", 8, defeat_of(20, " 10:00:00")) });
}

TEST_CASE("UniqueMonraceLines omits a defeat time that was not recorded")
{
    test::MonraceRecordsTestAccess records;
    SUBCASE("the defeat level is zero")
    {
        const auto lines = UniqueMonraceLines("  ", true, 2).format(make_monrace("Orc", 8, 0, 3723));
        CHECK(lines == std::vector<std::string>{ line_of("  ", "Orc", 8) });
    }

    SUBCASE("the defeat time is zero")
    {
        const auto lines = UniqueMonraceLines("  ", true, 2).format(make_monrace("Orc", 8, 15, 0));
        CHECK(lines == std::vector<std::string>{ line_of("  ", "Orc", 8) });
    }
}

TEST_CASE("UniqueMonraceLines keeps a name that fills the column on one line")
{
    test::MonraceRecordsTestAccess records;
    const auto name = std::string(UniqueMonraceLines::NAME_WIDTH, 'A');
    const auto lines = UniqueMonraceLines("  ", false).format(make_monrace(name, 3));
    CHECK(lines == std::vector<std::string>{ line_of("  ", name, 3) });
}

TEST_CASE("UniqueMonraceLines wraps a name and indents the following lines")
{
    test::MonraceRecordsTestAccess records;
    const auto name = std::string(UniqueMonraceLines::NAME_WIDTH + 1, 'A');
    const auto lines = UniqueMonraceLines("  ", true).format(make_monrace(name, 3, 4, 61));
    const auto head = std::string(name, 0, UniqueMonraceLines::NAME_WIDTH);
    const auto tail = std::string(name, UniqueMonraceLines::NAME_WIDTH);
    CHECK(lines == std::vector<std::string>{
                       line_of("  ", head, 3, defeat_of(4, "0:01:01")),
                       cat("  ", tail),
                   });
}

TEST_CASE("UniqueMonraceLines prints the level for an empty name")
{
    test::MonraceRecordsTestAccess records;
    const auto lines = UniqueMonraceLines("", false).format(make_monrace("", 1));
    CHECK(lines == std::vector<std::string>{ line_of("", "", 1) });
}

#ifdef JP
TEST_CASE("UniqueMonraceLines pads and wraps a multibyte name by byte width")
{
    test::MonraceRecordsTestAccess records;
    // KANJI_KAN は対象エンコーディングで 2 バイト。欄の 40 バイトをバイト数で埋める
    const auto short_lines = UniqueMonraceLines("", true).format(make_monrace(KANJI_KAN, 4, 5, 65));
    // 名前 2 バイト + 空白 38 バイトで欄の 40 バイトを満たす
    const auto short_expected = cat(KANJI_KAN, std::string(UniqueMonraceLines::NAME_WIDTH - KANJI_KAN.size(), ' '), level_text(4), defeat_of(5, "0:01:05"));
    CHECK(short_lines == std::vector<std::string>{ short_expected });

    // 漢字 21 字 = 42 バイトは、欄の 40 バイト (漢字 20 字) と残り 2 バイト (漢字 1 字) に分かれる
    const auto long_lines = UniqueMonraceLines("  ", false).format(make_monrace(repeat(KANJI_KAN, 21), 7));
    CHECK(long_lines == std::vector<std::string>{
                            line_of("  ", repeat(KANJI_KAN, 20), 7),
                            cat("  ", KANJI_KAN),
                        });
}
#endif
