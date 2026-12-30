/*!
 * @brief 全てのアイテムを捕食できる種族 (ALL_EAT) の栄養・経験値・満腹度の上限を検証する
 */

#include "cmd-item/cmd-eat.h"
#include "monster-race/race-misc-flags.h"
#include "object/tval-types.h"
#include "player/digestion-processor.h"
#include "player/player-status-flags.h"
#include "sv-definition/sv-other-types.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/player-type-definition.h"
#include "test/system/monrace-list-test-access.h"
#include <doctest/doctest.h>

TEST_CASE("devouring gives experience in proportion to the value")
{
    CHECK(calc_devour_exp(0, 1) == 0);
    CHECK(calc_devour_exp(-1, 1) == 0);
    CHECK(calc_devour_exp(1, 50) == 1);
    CHECK(calc_devour_exp(1000, 1) == 1000);
    CHECK(calc_devour_exp(1000, 20) == 50);
    CHECK(calc_devour_exp(1000, 0) == 1000);
}

TEST_CASE("devouring gives nutrition by weight, and by the food itself for foods and corpses")
{
    ItemEntity sword;
    sword.bi_key = BaseitemKey(ItemKindType::SWORD, 1);
    sword.weight = 0;
    CHECK(calc_devour_nutrition(sword) == 100);
    sword.weight = 50;
    CHECK(calc_devour_nutrition(sword) == 2500);
    sword.weight = 10000;
    CHECK(calc_devour_nutrition(sword) == 5000);

    ItemEntity food;
    food.bi_key = BaseitemKey(ItemKindType::FOOD, 1);
    food.weight = 1;
    food.pval = 7500;
    CHECK(calc_devour_nutrition(food) == 7500);

    // 死体以外の遺物の pval は種族 ID なので、栄養として読まない
    ItemEntity soul;
    soul.bi_key = BaseitemKey(ItemKindType::MONSTER_REMAINS, SV_SOUL);
    soul.weight = 0;
    soul.pval = 2000;
    CHECK(calc_devour_nutrition(soul) == 100);
}

TEST_CASE("only the player of an ALL_EAT monrace can devour everything")
{
    test::MonraceListTestAccess monraces_guard;
    auto &monraces = MonraceList::get_instance();
    monraces.emplace(MonraceId::PLAYER);
    constexpr auto monrace_id = i2enum<MonraceId>(1);
    auto &monrace = monraces.emplace(monrace_id);
    monrace.idx = monrace_id;

    PlayerType player;
    CHECK_FALSE(can_eat_all_items_as_player(player));
    player.set_r_idx(monrace_id);
    CHECK_FALSE(can_eat_all_items_as_player(player));
    monrace.misc_flags.set(MonsterMiscType::ALL_EAT);
    CHECK(can_eat_all_items_as_player(player));

    // 満腹のうちは段階が変わらないので、上限で止まることだけを確かめられる
    player.set_food(PY_FOOD_MAX - 100);
    set_food(player, 20000);
    CHECK(player.get_food() == PY_FOOD_MAX - 1);
}
