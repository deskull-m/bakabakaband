/*!
 * @brief 種族変化の履歴 (CreatureEntity::old_races) のテスト
 */

#include "player-info/race-types.h"
#include "system/player-type-definition.h"
#include "util/enum-converter.h"
#include <doctest/doctest.h>

TEST_CASE("CreatureEntity records every race in the race-change history")
{
    // 旧実装は 32 ビット 2 つで種族 0〜63 しか記録できなかった
    PlayerType player;
    CHECK_FALSE(player.has_any_old_race());

    for (auto i = 0; i < MAX_RACES; ++i) {
        player.add_old_race(i2enum<PlayerRaceType>(i));
    }

    for (auto i = 0; i < MAX_RACES; ++i) {
        CHECK(player.has_old_race(i2enum<PlayerRaceType>(i)));
    }
}

TEST_CASE("CreatureEntity keeps races 64 and above apart from the others")
{
    PlayerType player;
    player.add_old_race(PlayerRaceType::AIRCRAFT);
    CHECK(player.has_any_old_race());
    CHECK(player.has_old_race(PlayerRaceType::AIRCRAFT));
    CHECK_FALSE(player.has_old_race(i2enum<PlayerRaceType>(enum2i(PlayerRaceType::AIRCRAFT) - 64)));
    CHECK_FALSE(player.has_old_race(PlayerRaceType::HUMAN));
}

TEST_CASE("CreatureEntity ignores races outside the race table")
{
    PlayerType player;
    player.add_old_race(PlayerRaceType::NONE);
    CHECK_FALSE(player.has_any_old_race());
    CHECK_FALSE(player.has_old_race(PlayerRaceType::NONE));
}

TEST_CASE("CreatureEntity clears the race-change history")
{
    PlayerType player;
    player.add_old_race(PlayerRaceType::BEEBLE);
    player.set_old_races({});
    CHECK_FALSE(player.has_any_old_race());
}
