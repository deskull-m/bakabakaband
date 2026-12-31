/*!
 * @brief 全てのアイテムを捕食できる種族 (ALL_EAT) の栄養・経験値・満腹度の上限を検証する
 */

#include "cmd-item/cmd-eat.h"
#include "monster-race/race-misc-flags.h"
#include "object-enchant/trc-types.h"
#include "object/object-stack.h"
#include "object/object-value.h"
#include "object/tval-types.h"
#include "player/digestion-processor.h"
#include "player/player-status-flags.h"
#include "sv-definition/sv-other-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/player-type-definition.h"
#include "test/scoped-vector-wrapper.h"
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

TEST_CASE("devouring a cursed item gives no experience even if its real value is positive")
{
    test::ScopedVectorWrapper<BaseitemList> saved_items{ BaseitemList::get_instance() };
    auto &items = BaseitemList::get_instance();
    items.resize(2);
    auto &base = items.get_baseitem(1);
    base.bi_key = BaseitemKey(ItemKindType::RING, 1);
    base.cost = 1000;
    ItemEntity ring;
    ring.bi_id = 1;
    ring.bi_key = base.bi_key;
    CHECK(calc_devour_exp(ring, 10) == 100);
    ring.curse_flags.set(CurseTraitType::CURSED);
    CHECK(object_value_real(&ring) == 1000);
    CHECK(calc_devour_exp(ring, 10) == 0);
}

TEST_CASE("reducing a stack of charging rods limits the timeout to the remaining rods")
{
    ItemEntity rods;
    rods.bi_key = BaseitemKey(ItemKindType::ROD, 1);
    rods.number = 2;
    rods.pval = 200;
    rods.timeout = 200;
    reduce_charges(&rods, 1);
    CHECK(rods.pval == 100);
    CHECK(rods.timeout == 100);

    // 残りの本数で収まる充填待ちは変えない
    rods.number = 2;
    rods.pval = 200;
    rods.timeout = 60;
    reduce_charges(&rods, 1);
    CHECK(rods.timeout == 60);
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

    // 食料には重さによる栄養も下限も適用しない
    food.weight = 50;
    food.pval = 3;
    CHECK(calc_devour_nutrition(food) == 3);
    food.pval = 0;
    CHECK(calc_devour_nutrition(food) == 0);

    ItemEntity corpse;
    corpse.bi_key = BaseitemKey(ItemKindType::MONSTER_REMAINS, SV_CORPSE);
    corpse.weight = 10000;
    CHECK(calc_devour_nutrition(corpse) == 5000);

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
