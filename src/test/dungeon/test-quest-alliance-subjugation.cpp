/*!
 * @brief アライアンス討伐クエスト (KILL_ANY_LEVEL) の判定・戦力削りロジックのテスト
 */

#include "dungeon/quest-completion-checker.h"

#include "alliance/alliance.h"
#include "system/dungeon/quest-definition.h"

#include <doctest/doctest.h>

#include <cstdint>

TEST_CASE("alliance subjugation quest kill counting")
{
    SUBCASE("標的アライアンスの構成員を倒した撃破だけを数える")
    {
        CHECK(quest_counts_alliance_kill(QuestKindType::KILL_ANY_LEVEL, AllianceType::AMBER, AllianceType::AMBER));
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::KILL_ANY_LEVEL, AllianceType::AMBER, AllianceType::JURAL));
    }

    SUBCASE("標的が無所属(NONE)なら決して数えない")
    {
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::KILL_ANY_LEVEL, AllianceType::NONE, AllianceType::NONE));
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::KILL_ANY_LEVEL, AllianceType::NONE, AllianceType::AMBER));
    }

    SUBCASE("種別が KILL_ANY_LEVEL 以外なら数えない")
    {
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::RANDOM, AllianceType::AMBER, AllianceType::AMBER));
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::KILL_ALL, AllianceType::AMBER, AllianceType::AMBER));
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::KILL_LEVEL, AllianceType::AMBER, AllianceType::AMBER));
        CHECK_FALSE(quest_counts_alliance_kill(QuestKindType::NONE, AllianceType::AMBER, AllianceType::AMBER));
    }
}

TEST_CASE("alliance base power reduction")
{
    SUBCASE("撃破ぶんを基本勢力指数から差し引く")
    {
        CHECK(reduce_alliance_power(1000, 300) == 700);
        CHECK(reduce_alliance_power(500, 0) == 500);
    }

    SUBCASE("負にはならず 0 で下げ止まる")
    {
        CHECK(reduce_alliance_power(100, 300) == 0);
        CHECK(reduce_alliance_power(0, 50) == 0);
        CHECK(reduce_alliance_power(300, 300) == 0);
    }

    SUBCASE("int64 の大きな値でも桁あふれしない")
    {
        const int64_t base = 5'000'000'000LL;
        CHECK(reduce_alliance_power(base, 1) == base - 1);
    }
}
