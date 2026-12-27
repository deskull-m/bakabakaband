/*!
 * @brief スレイ・ブランドの倍率のテスト
 */

#include "combat/slaying.h"
#include "monster-race/race-kind-flags.h"
#include "object-enchant/tr-flags.h"
#include "object-enchant/tr-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "test/scoped-vector-wrapper.h"
#include "test/system/monrace-list-test-access.h"
#include <doctest/doctest.h>

TEST_CASE("get_slay_multiplier returns melee and shot multipliers")
{
    TrFlags flags;
    flags.set(TR_SLAY_ANIMAL);
    CHECK_EQ(get_slay_multiplier(flags, MonsterKindType::ANIMAL, SlayingAttackType::MELEE), MULTIPLY{ 25 });
    CHECK_EQ(get_slay_multiplier(flags, MonsterKindType::ANIMAL, SlayingAttackType::SHOT), MULTIPLY{ 17 });

    flags.set(TR_KILL_UNDEAD);
    CHECK_EQ(get_slay_multiplier(flags, MonsterKindType::UNDEAD, SlayingAttackType::MELEE), MULTIPLY{ 50 });
    CHECK_EQ(get_slay_multiplier(flags, MonsterKindType::UNDEAD, SlayingAttackType::SHOT), MULTIPLY{ 30 });
}

TEST_CASE("get_slay_multiplier prefers the kill flag over the slay flag")
{
    TrFlags flags;
    flags.set(TR_SLAY_EVIL);
    flags.set(TR_KILL_EVIL);
    CHECK_EQ(get_slay_multiplier(flags, MonsterKindType::EVIL, SlayingAttackType::MELEE), MULTIPLY{ 35 });
    CHECK_EQ(get_slay_multiplier(flags, MonsterKindType::EVIL, SlayingAttackType::SHOT), MULTIPLY{ 25 });
}

TEST_CASE("get_slay_multiplier returns nullopt without a slay for the kind")
{
    TrFlags flags;
    flags.set(TR_SLAY_DRAGON);
    flags.set(TR_BRAND_FIRE);
    CHECK_UNARY_FALSE(get_slay_multiplier(flags, MonsterKindType::ORC, SlayingAttackType::MELEE).has_value());
    CHECK_UNARY_FALSE(get_slay_multiplier(TrFlags{}, MonsterKindType::DRAGON, SlayingAttackType::MELEE).has_value());
}

TEST_CASE("brand multipliers depend on the attack type and the weakness")
{
    CHECK_EQ(get_brand_multiplier(SlayingAttackType::MELEE), MULTIPLY{ 25 });
    CHECK_EQ(get_brand_multiplier(SlayingAttackType::SHOT), MULTIPLY{ 17 });
    CHECK_EQ(get_hurt_brand_multiplier(SlayingAttackType::MELEE), MULTIPLY{ 50 });
    CHECK_EQ(get_hurt_brand_multiplier(SlayingAttackType::SHOT), MULTIPLY{ 25 });
}

TEST_CASE("estimate_max_weapon_melee_damage uses the maximum roll without consuming MP")
{
    test::ScopedVectorWrapper<BaseitemList> saved_items{ BaseitemList::get_instance() };
    BaseitemList::get_instance().resize(2);
    test::MonraceListTestAccess monraces_guard;
    constexpr auto ORC_ID = static_cast<MonraceId>(1);
    MonraceList::get_instance().emplace(ORC_ID).kind_flags.set(MonsterKindType::ORC);

    CreatureEntity attacker;
    CreatureEntity target;
    target.set_r_idx(ORC_ID);
    ItemEntity weapon;
    weapon.damage_dice = Dice(3, 4);
    weapon.to_d = 5;
    CHECK(estimate_max_weapon_melee_damage(attacker, weapon, target) == 17);

    weapon.art_flags.set(TR_SLAY_ORC);
    CHECK(estimate_max_weapon_melee_damage(attacker, weapon, target) == 41);

    weapon.art_flags.set(TR_FORCE_WEAPON);
    attacker.set_max_mp(10);
    attacker.set_current_mp(10);
    CHECK(estimate_max_weapon_melee_damage(attacker, weapon, target) == 83);
    CHECK(attacker.get_current_mp() == 10);
}
