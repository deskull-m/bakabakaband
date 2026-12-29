/*!
 * @brief プレイヤーの能力のフラグの判定のテスト
 *
 * player/player-status-flags.h の発光 (has_lite()) が、忍者ではマンチキンの性格の分だけを除き、吸血鬼 (種族・変身) には付かないことを確かめる。
 * 暗視 (has_see_nocto()) が、忍者の職業、モンスター種族、吸血鬼 (種族・変身) から決まることを確かめる。
 */

#include "inventory/inventory-slot-types.h"
#include "mutation/mutation-flag-types.h"
#include "object-enchant/tr-types.h"
#include "player-info/class-types.h"
#include "player-info/race-info.h"
#include "player-info/race-types.h"
#include "player/player-personality-types.h"
#include "player/player-status-flags.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/creature-timed-effect-types.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/player-type-definition.h"
#include "test/scoped-vector-wrapper.h"
#include <doctest/doctest.h>

TEST_CASE("has_lite excludes only the munchkin light for ninjas and gives no light to vampires")
{
    test::ScopedVectorWrapper<BaseitemList> saved_items{ BaseitemList::get_instance() };
    BaseitemList::get_instance().resize(2);
    PlayerType player;
    player.set_level(1);

    SUBCASE("munchkin")
    {
        player.ppersonality = PERSONALITY_MUNCHKIN;
        player.pclass = PlayerClassType::WARRIOR;
        CHECK(has_lite(player) == FLAG_CAUSE_PERSONALITY);
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_lite(player) == 0);
        // 除くのはこの理由の発光だけで、ほかの理由の発光は残る
        player.set_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE, 1);
        CHECK(has_lite(player) == FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    SUBCASE("vampire race")
    {
        player.prace = PlayerRaceType::VAMPIRE;
        player.pclass = PlayerClassType::WARRIOR;
        CHECK(has_lite(player) == 0);
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_lite(player) == 0);
        // 吸血鬼でも、ほかの理由の発光は付く
        player.set_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE, 1);
        CHECK(has_lite(player) == FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    SUBCASE("vampire form")
    {
        player.set_mimic_form(MimicKindType::VAMPIRE);
        player.pclass = PlayerClassType::WARRIOR;
        CHECK(has_lite(player) == 0);
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_lite(player) == 0);
        // 吸血鬼に変身していても、ほかの理由の発光は付く
        player.set_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE, 1);
        CHECK(has_lite(player) == FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    SUBCASE("fire body mutation")
    {
        player.pclass = PlayerClassType::NINJA;
        player.add_mutation(PlayerMutationType::FIRE_BODY);
        CHECK(has_lite(player) == FLAG_CAUSE_MUTATION);
    }

    SUBCASE("temporary fire aura")
    {
        player.pclass = PlayerClassType::NINJA;
        player.set_timed_effect(CreatureTimedEffect::TIM_SH_FIRE, 1);
        CHECK(has_lite(player) == FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    SUBCASE("fire aura of equipment")
    {
        player.pclass = PlayerClassType::NINJA;
        auto &helm = *player.inventory[INVEN_HEAD];
        helm.bi_id = 1;
        helm.art_flags.set(TR_SH_FIRE);
        CHECK(has_lite(player) == FLAG_CAUSE_INVEN_HEAD);
    }
}

TEST_CASE("has_see_nocto is granted to ninjas and to monster species")
{
    PlayerType player;
    player.set_level(1);

    SUBCASE("an ordinary player has no noctovision")
    {
        player.pclass = PlayerClassType::WARRIOR;
        CHECK(has_see_nocto(player) == FLAG_CAUSE_NONE);
    }

    SUBCASE("a ninja has noctovision by class")
    {
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_see_nocto(player) == FLAG_CAUSE_CLASS);
    }

    SUBCASE("a player playing as a monster species has noctovision by race")
    {
        player.pclass = PlayerClassType::WARRIOR;
        player.set_r_idx(static_cast<MonraceId>(21));
        CHECK(has_see_nocto(player) == FLAG_CAUSE_RACE);
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_see_nocto(player) == (FLAG_CAUSE_RACE | FLAG_CAUSE_CLASS));
    }

    SUBCASE("the timed night sight grants noctovision")
    {
        player.pclass = PlayerClassType::WARRIOR;
        player.set_timed_effect(CreatureTimedEffect::TIM_NIGHT_SIGHT, 1);
        CHECK(has_see_nocto(player) == FLAG_CAUSE_MAGIC_TIME_EFFECT);
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_see_nocto(player) == (FLAG_CAUSE_CLASS | FLAG_CAUSE_MAGIC_TIME_EFFECT));
    }

    SUBCASE("the vampire race has noctovision")
    {
        player.pclass = PlayerClassType::WARRIOR;
        player.prace = PlayerRaceType::VAMPIRE;
        CHECK(has_see_nocto(player) == FLAG_CAUSE_RACE);
        player.pclass = PlayerClassType::NINJA;
        CHECK(has_see_nocto(player) == (FLAG_CAUSE_RACE | FLAG_CAUSE_CLASS));
    }

    SUBCASE("the vampire form has noctovision")
    {
        player.pclass = PlayerClassType::WARRIOR;
        player.set_mimic_form(MimicKindType::VAMPIRE);
        CHECK(has_see_nocto(player) == FLAG_CAUSE_RACE);
        // 人間が吸血鬼に変身していても付く
        player.prace = PlayerRaceType::HUMAN;
        CHECK(has_see_nocto(player) == FLAG_CAUSE_RACE);
    }

    SUBCASE("a vampire in another form uses the abilities of that form")
    {
        player.pclass = PlayerClassType::WARRIOR;
        player.prace = PlayerRaceType::VAMPIRE;
        player.set_mimic_form(MimicKindType::DEMON);
        CHECK(has_see_nocto(player) == FLAG_CAUSE_NONE);
    }
}
