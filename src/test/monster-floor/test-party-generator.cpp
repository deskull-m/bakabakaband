/*!
 * @brief パーティ生成のダンジョンバイアス補正のテスト
 */

#include "monster-floor/party-generator.h"
#include <doctest/doctest.h>

TEST_CASE("calc_party_dungeon_bias_weight keeps weight when the party fits the dungeon bias")
{
    // バイアスに合うパーティは normal_monster_rate に関わらず重みが変わらない。
    CHECK(calc_party_dungeon_bias_weight(50, true, 0) == 50);
    CHECK(calc_party_dungeon_bias_weight(50, true, 100) == 50);
    CHECK(calc_party_dungeon_bias_weight(1, true, 0) == 1);
}

TEST_CASE("calc_party_dungeon_bias_weight scales weight by normal_monster_rate when the party does not fit")
{
    // 既定の normal_monster_rate = 0 のバイアス持ちダンジョンでは重み 0 (= 除外)。
    CHECK(calc_party_dungeon_bias_weight(50, false, 0) == 0);
    CHECK(calc_party_dungeon_bias_weight(100, false, 0) == 0);
    // normal_monster_rate が 100 なら実質バイアス無しで重みは不変。
    CHECK(calc_party_dungeon_bias_weight(50, false, 100) == 50);
    // 中間のレートでは比例して減る (端数は切り捨て)。
    CHECK(calc_party_dungeon_bias_weight(100, false, 20) == 20);
    CHECK(calc_party_dungeon_bias_weight(100, false, 50) == 50);
    CHECK(calc_party_dungeon_bias_weight(1, false, 50) == 0); // 1 * 50 / 100 = 0
}

TEST_CASE("calc_party_dungeon_bias_weight is monotonic in normal_monster_rate when the party does not fit")
{
    CHECK(calc_party_dungeon_bias_weight(100, false, 10) <= calc_party_dungeon_bias_weight(100, false, 20));
    CHECK(calc_party_dungeon_bias_weight(100, false, 20) <= calc_party_dungeon_bias_weight(100, false, 80));
    CHECK(calc_party_dungeon_bias_weight(100, false, 80) <= calc_party_dungeon_bias_weight(100, false, 100));
}
