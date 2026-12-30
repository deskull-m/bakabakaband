/*!
 * @file cmd-eat.cpp
 * @brief プレイヤーの食べるコマンド実装
 */

#include "cmd-item/cmd-eat.h"
#include "avatar/avatar.h"
#include "core/asking-player.h"
#include "core/window-redrawer.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/floor-object.h"
#include "floor/geometry.h"
#include "hpmp/hp-mp-processor.h"
#include "inventory/inventory-object.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "monster-floor/monster-corpse-leaver.h"
#include "object-enchant/item-feeling.h"
#include "object-enchant/special-object-flags.h"
#include "object-hook/hook-expendable.h"
#include "object/item-tester-hooker.h"
#include "object/item-use-flags.h"
#include "object/object-info.h"
#include "object/object-stack.h"
#include "object/object-value.h"
#include "perception/object-perception.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/mimic-info-table.h"
#include "player-info/samurai-data-type.h"
#include "player-status/player-energy.h"
#include "player/attack-defense-types.h"
#include "player/digestion-processor.h"
#include "player/eldritch-horror.h"
#include "player/player-damage.h"
#include "player/player-skill.h"
#include "player/player-status-flags.h"
#include "player/special-defense-types.h"
#include "spell-kind/spells-launcher.h"
#include "spell-realm/spells-hex.h"
#include "spell-realm/spells-song.h"
#include "spell/spell-types.h"
#include "spell/spells-status.h"
#include "status/action-setter.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "status/buff-setter.h"
#include "status/element-resistance.h"
#include "status/experience.h"
#include "status/poison-resistance-checker.h"
#include "status/shape-changer.h"
#include "sv-definition/sv-food-types.h"
#include "sv-definition/sv-junk-types.h"
#include "sv-definition/sv-other-types.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "util/dice.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "view/object-describer.h"
#include <algorithm>

/*!
 * @brief ゴミみてえなものを食べたときの効果を発動
 * @param creature クリーチャーへの参照
 * @param o_ptr 食べるオブジェクト
 * @return 鑑定されるならTRUE、されないならFALSE
 */
static bool exe_eat_junk_type_object(CreatureEntity &creature, ItemEntity *o_ptr)
{
    if (o_ptr->bi_key.tval() != ItemKindType::JUNK) {
        return false;
    }

    if (o_ptr->bi_key.sval() == SV_JUNK_FECES || o_ptr->bi_key.sval() == SV_KMR_CURRY) {
        msg_print("ワーォ！貴方は糞を喰った！");
        msg_print("『涙が出るほどうめぇ……』");
        if (!PoisonResistanceChecker::has_resistance(creature)) {
            (void)BadStatusSetter(creature).mod_poison(10 + randint1(10));
        }
        creature.plus_incident_tree("EAT_FECES", 1);
        PlayerSkill(creature).gain_riding_skill_exp_on_gross_eating();
        return true;
    }
    if (o_ptr->bi_key.sval() == SV_JUNK_VOMITTING) {
        msg_print("ワーォ！貴方はゲロを喰った！");
        msg_print("『涙が出るほどうめぇ……』");
        if (!PoisonResistanceChecker::has_resistance(creature)) {
            (void)BadStatusSetter(creature).mod_poison(10 + randint1(10));
        }
        creature.plus_incident_tree("EAT_FECES", 1);
        PlayerSkill(creature).gain_riding_skill_exp_on_gross_eating();
        return true;
    }
    return false;
}

/*!
 * @brief 死体 1 つを食べたときの栄養 (食料 1 つ分)
 */
constexpr auto CORPSE_NUTRITION = 5000;

/*!
 * @brief アイテムが持つ栄養を返す
 * @param item 食べるアイテム
 * @return 栄養。食料は pval、死体は CORPSE_NUTRITION、それ以外は 0
 * @details 死体などモンスターの遺物の pval はモンスター種族 ID なので、栄養として読んではならない
 */
static int calc_item_nutrition(const ItemEntity &item)
{
    if (item.bi_key.tval() == ItemKindType::FOOD) {
        return item.pval;
    }

    if (item.is_corpse()) {
        return CORPSE_NUTRITION;
    }

    return 0;
}

/*!
 * @brief ソウルを食べたときの効果を発動
 * @param creature クリーチャーへの参照
 * @param o_ptr 食べるオブジェクト
 * @return 鑑定されるならTRUE、されないならFALSE
 */
static bool exe_eat_soul(CreatureEntity &creature, ItemEntity *o_ptr)
{
    if (!(o_ptr->bi_key.tval() == ItemKindType::MONSTER_REMAINS && o_ptr->bi_key.sval() == SV_SOUL)) {
        return false;
    }

    if (creature.prace == PlayerRaceType::ANDROID) {
        return false;
    }

    const auto &monrace = MonraceList::get_instance().get_monrace(i2enum<MonraceId, int>(o_ptr->pval));
    EXP max_exp = monrace.level * monrace.level * 5;

    chg_virtue(creature, Virtue::ENLIGHTEN, 1);
    if (creature.get_exp() < PY_MAX_EXP) {
        EXP ee = (creature.get_exp() / 2) + 10;
        ee = std::min(ee, max_exp);
        msg_print(_("更に経験を積んだような気がする。", "You feel more experienced."));
        gain_exp(creature, ee);
    }
    return true;
}

/*!
 * @brief 死体を食べたときの効果を発動
 * @param creature クリーチャーへの参照
 * @param o_ptr 食べるオブジェクト
 * @return 鑑定されるならTRUE、されないならFALSE
 */
static bool exe_eat_corpse_type_object(CreatureEntity &creature, ItemEntity *o_ptr)
{
    if (!(o_ptr->bi_key.tval() == ItemKindType::MONSTER_REMAINS && o_ptr->bi_key.sval() == SV_CORPSE)) {
        return false;
    }

    const auto &monrace = MonraceList::get_instance().get_monrace(i2enum<MonraceId, int>(o_ptr->pval));

    if (monrace.meat_feed_flags.has(MonsterFeedType::BLIND)) {
        BadStatusSetter(creature).mod_blindness(200 + randint1(200));
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::CONF)) {
        BadStatusSetter(creature).mod_confusion(200 + randint1(200));
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::MANA)) {
        restore_mana(creature, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::NEXUS)) {
        do_poly_self(creature);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::SLEEP)) {
        if (!creature.has_free_act()) {
            BadStatusSetter(creature).set_paralysis(10 + randint1(10));
        }
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::BERSERKER)) {
        set_berserk(creature, creature.get_timed_effect(CreatureTimedEffect::BERSERK) + randint1(10) + 10, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::ACIDIC)) {
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::SPEED)) {
        (void)set_acceleration(creature, randint1(20) + 20, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::CURE)) {
        true_healing(creature, 50);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::FIRE_RES)) {
        set_oppose_fire(creature, randint1(20) + 20, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::COLD_RES)) {
        set_oppose_cold(creature, randint1(20) + 20, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::ELEC_RES)) {
        set_oppose_elec(creature, randint1(20) + 20, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::POIS_RES)) {
        set_oppose_pois(creature, randint1(20) + 20, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::INSANITY)) {
        sanity_blast(creature, tl::nullopt, false);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::DRAIN_EXP)) {
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::POISONOUS)) {
        if (!PoisonResistanceChecker::has_resistance(creature)) {
            (void)BadStatusSetter(creature).mod_poison(10 + randint1(15));
        }
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::GIVE_STR)) {
        do_inc_stat(creature, A_STR);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::GIVE_INT)) {
        do_inc_stat(creature, A_INT);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::GIVE_WIS)) {
        do_inc_stat(creature, A_WIS);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::GIVE_DEX)) {
        do_inc_stat(creature, A_DEX);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::GIVE_CON)) {
        do_inc_stat(creature, A_CON);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::GIVE_CHR)) {
        do_inc_stat(creature, A_CHR);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::LOSE_STR)) {
        do_dec_stat(creature, A_STR);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::LOSE_INT)) {
        do_dec_stat(creature, A_INT);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::LOSE_WIS)) {
        do_dec_stat(creature, A_WIS);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::LOSE_DEX)) {
        do_dec_stat(creature, A_DEX);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::LOSE_CON)) {
        do_dec_stat(creature, A_CON);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::LOSE_CHR)) {
        do_dec_stat(creature, A_CHR);
    }

    if (monrace.meat_feed_flags.has(MonsterFeedType::DRAIN_MANA)) {
        creature.sub_current_mp(30);
        if (creature.get_current_mp() < 0) {
            creature.set_current_mp(0);
            creature.current_mp_frac = 0;
        }
    }

    return true;
}

/*!
 * @brief 食料タイプの食料を食べたときの効果を発動
 * @param creature クリーチャーへの参照
 * @param o_ptr 食べるオブジェクト
 * @return 鑑定されるならTRUE、されないならFALSE
 */
static bool exe_eat_food_type_object(CreatureEntity &creature, const BaseitemKey &bi_key)
{
    if (bi_key.tval() != ItemKindType::FOOD) {
        return false;
    }

    BadStatusSetter bss(creature);
    switch (bi_key.sval().value()) {
    case SV_FOOD_POISON:
        if (!PoisonResistanceChecker::has_resistance(creature)) {
            if (bss.mod_poison(randint0(10) + 10)) {
                creature.plus_incident_tree("EAT_POISON", 1);
                return true;
            }
        }
        break;
    case SV_FOOD_BLINDNESS:
        if (!creature.has_resist_blind()) {
            if (bss.mod_blindness(randint0(200) + 200)) {
                creature.plus_incident_tree("EAT_POISON", 1);
                return true;
            }
        }
        break;
    case SV_FOOD_PARANOIA:
        if (!creature.has_resist_fear()) {
            if (bss.mod_fear(randint0(10) + 10)) {
                creature.plus_incident_tree("EAT_POISON", 1);
                return true;
            }
        }
        break;
    case SV_FOOD_CONFUSION:
        if (!creature.has_resist_conf()) {
            if (bss.mod_confusion(randint0(10) + 10)) {
                creature.plus_incident_tree("EAT_POISON", 1);
                return true;
            }
        }
        break;
    case SV_FOOD_HALLUCINATION:
        if (!creature.has_resist_chaos()) {
            if (bss.mod_hallucination(randint0(250) + 250)) {
                creature.plus_incident_tree("EAT_POISON", 1);
                return true;
            }
        }
        break;
    case SV_FOOD_PARALYSIS:
        if (!creature.has_free_act()) {
            if (bss.set_paralysis(10 + randint1(10))) {
                creature.plus_incident_tree("EAT_POISON", 1);
                return true;
            }
        }
        break;
    case SV_FOOD_WEAKNESS:
        take_hit(creature, DAMAGE_NOESCAPE, Dice::roll(6, 6), _("毒入り食料", "poisonous food"));
        (void)do_dec_stat(creature, A_STR);
        return true;
    case SV_FOOD_SICKNESS:
        take_hit(creature, DAMAGE_NOESCAPE, Dice::roll(6, 6), _("毒入り食料", "poisonous food"));
        (void)do_dec_stat(creature, A_CON);
        return true;
    case SV_FOOD_STUPIDITY:
        take_hit(creature, DAMAGE_NOESCAPE, Dice::roll(8, 8), _("毒入り食料", "poisonous food"));
        (void)do_dec_stat(creature, A_INT);
        return true;
    case SV_FOOD_NAIVETY:
        take_hit(creature, DAMAGE_NOESCAPE, Dice::roll(8, 8), _("毒入り食料", "poisonous food"));
        (void)do_dec_stat(creature, A_WIS);
        return true;
    case SV_FOOD_UNHEALTH:
        take_hit(creature, DAMAGE_NOESCAPE, Dice::roll(10, 10), _("毒入り食料", "poisonous food"));
        (void)do_dec_stat(creature, A_CON);
        return true;
    case SV_FOOD_DISEASE:
        take_hit(creature, DAMAGE_NOESCAPE, Dice::roll(10, 10), _("毒入り食料", "poisonous food"));
        (void)do_dec_stat(creature, A_STR);
        return true;
    case SV_FOOD_CURE_POISON:
        return bss.set_poison(0);
    case SV_FOOD_CURE_BLINDNESS:
        return bss.set_blindness(0);
    case SV_FOOD_CURE_PARANOIA:
        return bss.set_fear(0);
    case SV_FOOD_CURE_CONFUSION:
        return bss.set_confusion(0);
    case SV_FOOD_CURE_SERIOUS:
        return cure_serious_wounds(creature, Dice::roll(4, 8));
    case SV_FOOD_RESTORE_STR:
        return do_res_stat(creature, A_STR);
    case SV_FOOD_RESTORE_CON:
        return do_res_stat(creature, A_CON);
    case SV_FOOD_RESTORING:
        return restore_all_status(creature);
    case SV_FOOD_BISCUIT:
        msg_print(_("甘くてサクサクしてとてもおいしい。", "That is sweet, crispy, and very delicious."));
        return true;
    case SV_FOOD_JERKY:
        msg_print(_("歯ごたえがあっておいしい。", "That is chewy and delicious."));
        return true;
    case SV_FOOD_SLIME_MOLD:
        msg_print(_("これはなんとも形容しがたい味だ。", "That is an indescribable taste."));
        return true;
    case SV_FOOD_BROWNIW_OF_ALC:
        msg_print("実際に美味で「しっとりとしていて、それでいてべたつかないスッキリとした甘さ」ではあった。");
        return true;
    case SV_FOOD_RATION:
        msg_print(_("これはおいしい。", "That tastes good."));
        return true;
    case SV_FOOD_WAYBREAD:
        msg_print(_("これはひじょうに美味だ。", "That tastes very good."));
        (void)bss.set_poison(0);
        (void)hp_player(creature, Dice::roll(4, 8));
        return true;
    case SV_FOOD_PINT_OF_ALE:
    case SV_FOOD_PINT_OF_WINE:
        msg_print(_("のどごし爽やかだ。", "That is refreshing and warms the innards."));
        return true;
    case SV_FOOD_WELCOME_DRINK_OF_ARE:
    case SV_FOOD_ABA_TEA:
        creature.plus_incident_tree("EAT_POISON", 1);
        (void)BadStatusSetter(creature).mod_poison(10);
        msg_print("「非常に新鮮で……非常においしい……」");
        creature.plus_incident_tree("EAT_FECES", 1);
        return true;
    case SV_FOOD_SEED_FEA:
        msg_print("脱穀して炊いた方が良かったかもしれないが、多少空腹は収まった。");
        return true;
    case SV_FOOD_HIP:
        creature.plus_incident_tree("EAT_POISON", 1);
        msg_print("ヴォエ！食ったら尻の肉だった！");
        msg_erase();
        (void)BadStatusSetter(creature).mod_poison(10);
        msg_print("「作者は広告で収入得てないけど、こんな卑猥なアイテム放置するなよ」");
        msg_erase();
        creature.plus_incident_tree("EAT_FECES", 1);
        return true;
    case SV_FOOD_SURSTROMMING:
        msg_print("悪臭が周囲を取り巻いた！");
        msg_erase();
        fire_ball(creature, AttributeType::POIS, Direction::self(), 30, 4);
        (void)BadStatusSetter(creature).mod_poison(10);
        return true;
    case SV_FOOD_HOMOTEA:
        (void)BadStatusSetter(creature).mod_stun(200);
        msg_print("「お、大丈夫か？大丈夫か？……」");
        return true;
    case SV_FOOD_GOLDEN_EGG:
        (void)do_inc_stat(creature, randint0(6));
        return true;
    case SV_FOOD_ABESHI:
        gain_exp(creature, creature.get_level() * 50);
        (void)set_hero(creature, randint1(10) + 10, false);
        if (one_in_(300)) {
            (void)do_inc_stat(creature, A_STR);
        }
        if (one_in_(300)) {
            (void)do_inc_stat(creature, A_DEX);
        }
        if (one_in_(300)) {
            (void)do_inc_stat(creature, A_CON);
        }
        return true;
    case SV_FOOD_HIDEBU:
        gain_exp(creature, creature.get_level() * 100);
        (void)set_hero(creature, randint1(25) + 25, false);
        if (one_in_(100)) {
            (void)do_inc_stat(creature, A_STR);
        }
        if (one_in_(100)) {
            (void)do_inc_stat(creature, A_DEX);
        }
        if (one_in_(100)) {
            (void)do_inc_stat(creature, A_CON);
        }
        return true;
    case SV_FOOD_BASILISK_TIME:
        gain_exp(creature, creature.get_level() * 100);
        msg_print("あなたは突如狂ったように踊り始めた！");
        msg_print("「みずのよーうにのようにやさしく！はなのよーうにはげしく！ふーるえ……」");
        (void)BadStatusSetter(creature).mod_stun(25 + randint1(25));
        (void)set_hero(creature, randint1(25) + 25, false);
        (void)set_berserk(creature, randint1(25) + 25, false);
        if (one_in_(100)) {
            (void)do_inc_stat(creature, A_STR);
        }
        if (one_in_(100)) {
            (void)do_inc_stat(creature, A_DEX);
        }
        if (one_in_(100)) {
            (void)do_inc_stat(creature, A_CON);
        }
        return true;
    default:
        return true;
    }
    return false;
}

/*!
 * @brief 魔法道具のチャージをの食料として食べたときの効果を発動
 * @param creature クリーチャーへの参照
 * @param o_ptr 食べるオブジェクト
 * @param i_idx オブジェクトのインベントリ番号
 * @return 食べようとしたらTRUE、しなかったらFALSE
 */
static bool exe_eat_charge_of_magic_device(CreatureEntity &creature, ItemEntity *o_ptr, short i_idx)
{
    if (!o_ptr->is_wand_staff() || (CreatureRace(&creature).food() != PlayerRaceFoodType::MANA)) {
        return false;
    }

    const auto is_staff = o_ptr->bi_key.tval() == ItemKindType::STAFF;
    if (is_staff && (i_idx < 0) && (o_ptr->number > 1)) {
        msg_print(_("まずは杖を拾わなければ。", "You must first pick up the staffs."));
        return true;
    }

    const auto staff = is_staff ? _("杖", "staff") : _("魔法棒", "wand");

    auto &dur = DeferredUpdateRequests::get_instance();
    if (o_ptr->pval == 0) {
        msg_print(_("この{}にはもう魔力が残っていない。", "The {} has no charges left."), staff);
        o_ptr->ident.set(IdentificationFlag::EMPTY);
        dur.set_item_related_sub_window_flags();
        return true;
    }

    msg_print(_("あなたは{}の魔力をエネルギー源として吸収した。", "You absorb mana of the {} as your energy."), staff);

    /* Use a single charge */
    o_ptr->pval--;

    /* Eat a charge */
    set_food(creature, creature.get_food() + 5000);

    /* XXX Hack -- unstack if necessary */
    if (is_staff && (i_idx >= 0) && (o_ptr->number > 1)) {
        auto item = o_ptr->clone();
        item.number = 1;

        /* Restore the charges */
        o_ptr->pval++;

        /* Unstack the used item */
        o_ptr->number--;
        i_idx = creature.store_item(item);
        msg_print(_("杖をまとめなおした。", "You unstack your staff."));
    }

    if (i_idx >= 0) {
        inven_item_charges(*creature.inventory[i_idx]);
    } else {
        floor_item_charges(*creature.get_floor(), 0 - i_idx);
    }

    // 充填が変わったので、足元の品も含めてアイテムの一覧の描き直しを予約する。
    // 呼び出し元での予約は、充填を変える前のメッセージの表示で使われることがあるので当てにしない
    dur.set_item_related_sub_window_flags();
    return true;
}

/*!
 * @brief 食事のインシデントを記録する
 * @param creature クリーチャーへの参照
 * @param item 食べたオブジェクト
 */
static void record_eating_incident(CreatureEntity &creature, const ItemEntity &item)
{
    creature.plus_incident_tree("EAT", 1);

    // 死体を食べた場合は詳細情報を記録
    if (item.bi_key.tval() == ItemKindType::MONSTER_REMAINS && item.bi_key.sval() == SV_CORPSE) {
        const auto incident_key = fmt::format("EAT/CORPSE/{}/{}/{}",
            static_cast<int>(item.bi_key.tval()),
            item.bi_key.sval().value_or(0),
            item.pval);
        creature.plus_incident_tree(incident_key, 1);
    }
}

/*!
 * @brief 全てのアイテムを捕食できる種族が、アイテム 1 つを捕食して得る栄養を返す
 * @param item 捕食するアイテム
 * @return 栄養。食料と死体は本来の栄養、それ以外は重さに比例し、100 以上食料 1 つ分以下
 */
int calc_devour_nutrition(const ItemEntity &item)
{
    const auto is_corpse = item.bi_key == BaseitemKey(ItemKindType::MONSTER_REMAINS, SV_CORPSE);
    if ((item.bi_key.tval() == ItemKindType::FOOD) || is_corpse) {
        return calc_item_nutrition(item);
    }

    constexpr auto nutrition_per_weight = 50;
    constexpr auto min_nutrition = 100;
    constexpr auto max_nutrition = 5000;
    const auto weight = std::clamp(item.weight, 0, max_nutrition / nutrition_per_weight);
    return std::max(weight * nutrition_per_weight, min_nutrition);
}

/*!
 * @brief 全てのアイテムを捕食できる種族が、アイテム 1 つを捕食して得る経験値を返す
 * @param value アイテムの真の価値
 * @param level プレイヤーのレベル
 * @return 経験値。価値をレベルで割った値 (価値があれば 1 以上)。無価値なら 0
 */
int calc_devour_exp(PRICE value, int level)
{
    if (value <= 0) {
        return 0;
    }

    return std::max<int>(1, std::min<int>(value, PY_MAX_EXP) / std::max(1, level));
}

/*!
 * @brief 全てのアイテムを捕食できる種族が、アイテム 1 つを捕食して得る経験値を返す
 * @param item 捕食するアイテム
 * @param level プレイヤーのレベル
 * @return 経験値。呪われている品は、真の価値が正でも 0
 */
int calc_devour_exp(const ItemEntity &item, int level)
{
    if (item.is_cursed()) {
        return 0;
    }

    return calc_devour_exp(object_value_real(&item), level);
}

/*!
 * @brief 全てのアイテムを捕食できる種族としてアイテムを捕食する
 * @param creature クリーチャーへの参照
 * @param item 捕食するアイテム (束なら 1 つだけ捕食する)
 * @param i_idx オブジェクトの所持品ID
 */
static void devour_item(CreatureEntity &creature, ItemEntity &item, INVENTORY_IDX i_idx)
{
    const auto item_name = describe_flavor(creature, item, (OD_OMIT_PREFIX | OD_NAME_ONLY));
    msg_print(_("{}を取り込んで消化した。", "You engulf and digest {}."), item_name);

    // ソウルは専用の経験値を既に得ているので、価値による経験値は得ない
    const auto is_soul = item.bi_key == BaseitemKey(ItemKindType::MONSTER_REMAINS, SV_SOUL);
    const auto exp = is_soul ? 0 : calc_devour_exp(item, creature.get_level());
    (void)set_food(creature, creature.get_food() + calc_devour_nutrition(item));
    record_eating_incident(creature, item);

    // 魔法棒・ロッドの束は充填を共有しているので、捕食する 1 本分を減らす
    reduce_charges(&item, 1);
    vary_item(creature, i_idx, -1);
    if (exp > 0) {
        gain_exp(creature, exp);
    }
}

/*!
 * @brief 捕食してよいかを確かめる
 * @details アーティファクトは失うと取り返しがつかないので、それと分かっている品だけ確認する
 */
static bool confirm_devouring(CreatureEntity &creature, const ItemEntity &item)
{
    const auto is_noticed = item.is_known() || (item.feeling == FEEL_SPECIAL) || (item.feeling == FEEL_TERRIBLE);
    if (!item.is_fixed_or_random_artifact() || !is_noticed) {
        return true;
    }

    const auto item_name = describe_flavor(creature, item, OD_OMIT_PREFIX);
    return input_check(fmt::format(_("本当に{}を捕食しますか？ ", "Really devour {}? "), item_name));
}

/*!
 * @brief 食料を食べるコマンドのサブルーチン
 * @param i_idx 食べるオブジェクトの所持品ID
 */
void exe_eat_food(CreatureEntity &creature, INVENTORY_IDX i_idx)
{
    const auto can_eat_all = can_eat_all_items_as_player(creature);
    if (can_eat_all && !confirm_devouring(creature, *ref_item(creature, i_idx))) {
        return;
    }

    PlayerDancer(creature).reset_beat();

    if (music_singing_any(creature)) {
        stop_singing(creature);
    }

    SpellHex spell_hex(creature);
    if (spell_hex.is_spelling_any()) {
        (void)spell_hex.stop_all_spells();
    }

    auto item = ref_item(creature, i_idx);

    sound(SoundKind::EAT);

    PlayerEnergy(creature).set_player_turn_energy(100);
    const auto level = item->get_baseitem_level();

    /* 基本食い物でないものを喰う判定 */
    bool ate = false;

    ate = exe_eat_soul(creature, item.get());

    if (!ate) {
        ate = exe_eat_corpse_type_object(creature, item.get());
    }

    if (!ate) {
        ate = exe_eat_junk_type_object(creature, item.get());
    }

    /* Identity not known yet */
    const auto &bi_key = item->bi_key;
    const auto ident = exe_eat_food_type_object(creature, bi_key);

    if (!(item->is_aware())) {
        chg_virtue(creature, Virtue::KNOWLEDGE, -1);
        chg_virtue(creature, Virtue::PATIENCE, -1);
        chg_virtue(creature, Virtue::CHANCE, 1);
    }

    /* We have tried it */
    const auto tval = bi_key.tval();
    if (tval == ItemKindType::FOOD) {
        item->mark_as_tried();
    }

    /* The creature is now aware of the object */
    if (ident && !item->is_aware()) {
        object_aware(creature, *item);
        gain_exp(creature, (level + (creature.get_level() >> 1)) / creature.get_level());
    }

    auto &dur = DeferredUpdateRequests::get_instance();
    dur.request_inventory_arrangement();
    dur.set_item_related_sub_window_flags();

    if (can_eat_all) {
        devour_item(creature, *item, i_idx);
        return;
    }

    /* Undeads drain recharge of magic device */
    if (exe_eat_charge_of_magic_device(creature, item.get(), i_idx)) {
        return;
    }

    auto food_type = CreatureRace(&creature).food();
    const auto is_food_or_corpse = (tval == ItemKindType::FOOD) || item->is_corpse();

    // バルログ・悪魔系は人間の死体を燃やして精力に換える。上流の CORPSE (死体を捧げる) は
    // 本作では MONSTER_REMAINS に改名しており、CORPSE は動物種族の「死体を食べる」の意味なので注意
    if (food_type == PlayerRaceFoodType::MONSTER_REMAINS) {
        if (item->is_corpse() && item->get_monrace().is_human()) {
            const auto item_name = describe_flavor(creature, *item, (OD_OMIT_PREFIX | OD_NAME_ONLY));
            msg_print(_("{}は燃え上り灰になった。精力を吸収した気がする。", "{} is burnt to ashes.  You absorb its vitality!"), str_upcase_first(item_name));
            (void)set_food(creature, PY_FOOD_MAX - 1);
            record_eating_incident(creature, *item);
            vary_item(creature, i_idx, -1);
            return;
        }
    }

    if (CreatureRace(&creature).equals(PlayerRaceType::SKELETON)) {
        const auto sval = bi_key.sval();
        if ((sval != SV_FOOD_WAYBREAD) && (sval >= SV_FOOD_BISCUIT)) {
            ItemEntity item_skeleton(bi_key);
            msg_print(_("食べ物がアゴを素通りして落ちた！", "The food falls through your jaws!"));

            /* Drop the object from heaven */
            (void)drop_near(creature, item_skeleton, creature.get_position());
            ate = true;
        } else {
            msg_print(_("食べ物がアゴを素通りして落ち、消えた！", "The food falls through your jaws and vanishes!"));
            ate = true;
        }
    } else if (!is_food_or_corpse) {
        // 食料でも死体でもない品は、ソウル・がらくた等として食べた場合 (ate が立っている) を除き食べない
    } else if (food_type == PlayerRaceFoodType::BLOOD) {
        /* Vampires are filled only by bloods, so reduced nutritional benefit */
        (void)set_food(creature, creature.get_food() + (calc_item_nutrition(*item) / 10));
        msg_print(_("あなたのような者にとって食糧など僅かな栄養にしかならない。", "Mere victuals hold scant sustenance for a being such as yourself."));

        if (creature.get_food() < PY_FOOD_ALERT) {
            /* Hungry */
            msg_print(_("あなたの飢えは新鮮な血によってのみ満たされる！", "Your hunger can only be satisfied with fresh blood!"));
        }
        ate = true;

    } else if (food_type == PlayerRaceFoodType::WATER) {
        msg_print(_("動物の食物はあなたにとってほとんど栄養にならない。", "The food of animals is poor sustenance for you."));
        set_food(creature, creature.get_food() + (calc_item_nutrition(*item) / 20));
        ate = true;
    } else if ((food_type == PlayerRaceFoodType::CORPSE) && item->is_corpse()) {
        /* 死体を食べる種族にとって死体は普通の食事になる */
        (void)set_food(creature, creature.get_food() + calc_item_nutrition(*item));
        ate = true;
    } else if (food_type != PlayerRaceFoodType::RATION) {
        msg_print(_("生者の食物はあなたにとってほとんど栄養にならない。", "The food of mortals is poor sustenance for you."));
        set_food(creature, creature.get_food() + (calc_item_nutrition(*item) / 20));
        ate = true;
    } else {
        if (bi_key == BaseitemKey(ItemKindType::FOOD, SV_FOOD_WAYBREAD)) {
            /* Waybread is always fully satisfying. */
            set_food(creature, std::max<short>(creature.get_food(), PY_FOOD_MAX - 1));
            ate = true;
        } else if (bi_key.tval() == ItemKindType::FOOD) {
            /* Food can feed the creature */
            (void)set_food(creature, creature.get_food() + item->pval);
            ate = true;
        }
    }

    if (!ate) {
        msg_print("流石に食べるのを躊躇した。");
        return;
    }

    // 所持品の整理は実際に食べた場合だけ予約する。これより前に抜ける 2 経路
    // (魔法道具の充填吸収・バルログの死体焼却) では、所持数を変える
    // store_item() / inven_item_increase() が必要なフラグを自分で立てる。
    static constexpr auto flags_iaf = {
        InventoryArrangementFlag::COMBINATION,
        InventoryArrangementFlag::REORDER,
    };
    dur.set_flags(flags_iaf);

    record_eating_incident(creature, *item);

    vary_item(creature, i_idx, -1);
}

/*!
 * @brief 食料を食べるコマンドのメインルーチン /
 * Eat some food (from the pack or floor)
 */
void do_cmd_eat_food(CreatureEntity &creature)
{
    CreatureClass(creature).break_samurai_stance({ SamuraiStanceType::MUSOU, SamuraiStanceType::KOUKIJIN });
    // 足元の死体も床のアイテムと同じ選択肢に並べる。食べ尽くした死体は
    // スコープを抜ける時にフロアから外れ、残っていた持ち物が周りへ散らばる
    ScopedCorpseFloorItems corpse_floor_items(creature);
    constexpr auto q = _("どれを食べますか? ", "Eat which item? ");
    constexpr auto s = _("食べ物がない。", "You have nothing to eat.");
    const auto &[item, i_idx] = choose_item(creature, q, s, (USE_INVEN | USE_FLOOR), FuncItemTester(item_tester_hook_eatable, creature));
    if (!item) {
        return;
    }

    exe_eat_food(creature, i_idx);
}
