#include "market/building-craft-soul.h"
#include "core/asking-player.h"
#include "core/stuff-handler.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/floor-object.h"
#include "inventory/inventory-object.h"
#include "market/building-util.h"
#include "monster-race/race-kind-flags.h"
#include "object/item-tester-hooker.h"
#include "object/item-use-flags.h"
#include "object/object-value.h"
#include "racial/racial-android.h"
#include "sv-definition/sv-other-types.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "term/screen-processor.h"
#include "term/z-rand.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include <algorithm>
#include <array>
#include <tl/optional.hpp>
#include <utility>

namespace {
//! モンスター種族 (MonsterKindType) と、それに対応する武器のスレイ特性 (基本スレイのみ) の対応表。
struct SoulSlayEntry {
    MonsterKindType kind;
    tr_type slay;
};

constexpr std::array<SoulSlayEntry, 10> SOUL_SLAY_TABLE = { {
    { MonsterKindType::ANIMAL, TR_SLAY_ANIMAL },
    { MonsterKindType::EVIL, TR_SLAY_EVIL },
    { MonsterKindType::GOOD, TR_SLAY_GOOD },
    { MonsterKindType::HUMAN, TR_SLAY_HUMAN },
    { MonsterKindType::UNDEAD, TR_SLAY_UNDEAD },
    { MonsterKindType::DEMON, TR_SLAY_DEMON },
    { MonsterKindType::ORC, TR_SLAY_ORC },
    { MonsterKindType::TROLL, TR_SLAY_TROLL },
    { MonsterKindType::GIANT, TR_SLAY_GIANT },
    { MonsterKindType::DRAGON, TR_SLAY_DRAGON },
} };

//! ソウルの宿主モンスターのレベルから算出する、スレイ非該当時のフォールバック強化量。
int calc_soul_enchant_bonus(const MonraceDefinition &monrace)
{
    return std::clamp<int>(monrace.level / 10, 1, 5);
}
}

/*!
 * @brief ソウルの宿主モンスターが持つ種族性質に対応し、かつ対象武器がまだ持たないスレイ特性を集める (Issue #159)
 * @param monrace ソウルの宿主モンスターの種族定義
 * @param weapon 合成対象の武器
 * @return 付与候補となるスレイ特性の一覧 (SOUL_SLAY_TABLE の順)
 * @details 折れた武器修復 (building-craft-fix.cpp) の collect_transplantable_abilities と同じ発想で、
 * 「材料 (ソウル) が持ち、対象がまだ持たない」特性だけを候補にする純粋関数。対象の既存スレイは
 * 重複付与しない。基本スレイのみを扱い、強力な皆殺し (TR_KILL_*) は対象外。
 */
std::vector<tr_type> collect_soul_slay_candidates(const MonraceDefinition &monrace, const ItemEntity &weapon)
{
    const auto weapon_flags = weapon.get_flags();
    std::vector<tr_type> candidates;
    for (const auto &entry : SOUL_SLAY_TABLE) {
        if (monrace.kind_flags.has(entry.kind) && weapon_flags.has_not(entry.slay)) {
            candidates.push_back(entry.slay);
        }
    }

    return candidates;
}

namespace {
//! 合成対象の武器を選ぶ。正統な近接武器で、固定・ランダムアーティファクトでない 1 個の品に限る。
tl::optional<std::pair<std::shared_ptr<ItemEntity>, short>> select_synthesis_weapon(CreatureEntity &creature, const int row)
{
    prt(_("ソウルを捧げて武器にその宿主の性質を宿らせます。", "Offer a soul to imbue a weapon with its owner's nature."), row, 2);
    prt(_("材料にしたソウルはなくなります！", "The material soul will disappear after the synthesis!!"), row + 1, 2);
    constexpr auto q = _("どの武器に宿らせますか？", "Imbue which weapon? ");
    constexpr auto s = _("合成できる武器がありません。", "You have no weapon for the synthesis.");
    const auto &[item, i_idx] = choose_item(creature, q, s, (USE_INVEN | USE_EQUIP), FuncItemTester(&ItemEntity::is_orthodox_melee_weapons));
    if (!item) {
        return tl::nullopt;
    }

    if (item->is_fixed_or_random_artifact()) {
        msg_print(_("アーティファクトには宿らせられない。", "You cannot imbue an artifact."));
        return tl::nullopt;
    }

    if (item->number > 1) {
        msg_print(_("一度に複数へ宿らせることはできません！", "They are too many to imbue at once!"));
        return tl::nullopt;
    }

    return std::make_pair(item, i_idx);
}

//! 合成の材料となるソウルを選ぶ。
tl::optional<std::pair<std::shared_ptr<ItemEntity>, short>> select_material_soul(CreatureEntity &creature)
{
    constexpr auto q = _("材料とするソウルは？", "Which soul for material? ");
    constexpr auto s = _("材料となるソウルがありません。", "You have no soul for the material.");
    const auto soul_tester = [](const ItemEntity *o_ptr) {
        return (o_ptr->bi_key.tval() == ItemKindType::MONSTER_REMAINS) && (o_ptr->bi_key.sval() == SV_SOUL);
    };
    const auto &[item, i_idx] = choose_item(creature, q, s, (USE_INVEN | USE_EQUIP), FuncItemTester(soul_tester));
    if (!item) {
        return tl::nullopt;
    }

    return std::make_pair(item, i_idx);
}

/*!
 * @brief ソウル合成処理のメインルーチン
 * @param creature クリーチャーへの参照
 * @param bcost 基本合成費用
 * @return 実際にかかった費用
 */
PRICE synthesize_soul_into_weapon_aux(CreatureEntity &creature, PRICE bcost)
{
    clear_bldg(0, 22);
    const auto row = 7;
    const auto weapon_selection = select_synthesis_weapon(creature, row);
    if (!weapon_selection) {
        return 0;
    }

    const auto &[weapon, weapon_idx] = *weapon_selection;
    const auto weapon_name = describe_flavor(creature, *weapon, OD_NAME_ONLY);
    prt(fmt::format(_("宿らせる武器： {}", "Imbuing: {}"), weapon_name), row + 3, 2);

    const auto soul_selection = select_material_soul(creature);
    if (!soul_selection) {
        return 0;
    }

    const auto &[soul, soul_idx] = *soul_selection;
    const auto &monrace = MonraceList::get_instance().get_monrace(i2enum<MonraceId, int>(soul->pval));
    const auto soul_name = describe_flavor(creature, *soul, OD_NAME_ONLY);
    prt(fmt::format(_("材料とするソウル： {}", "Material : {}"), soul_name), row + 4, 2);

    const auto cost = bcost + object_value_real(weapon.get()) * 2;
    if (!input_check(fmt::format(_("＄{}かかりますがよろしいですか？ ", "Costs {} gold, okay? "), cost))) {
        return 0;
    }

    if (creature.get_au() < cost) {
        msg_print(_("合成するだけのゴールドがありません！", "You do not have the gold for the synthesis!"));
        msg_erase();
        return 0;
    }

    const auto candidates = collect_soul_slay_candidates(monrace, *weapon);
    if (!candidates.empty()) {
        const auto slay = rand_choice(candidates);
        weapon->art_flags.set(slay);
        msg_print(_("武器にソウルの宿主の性質が宿った！", "The weapon is imbued with the soul owner's nature!"));
    } else {
        // 宿主の種族性質に対応するスレイが無い (または対象が既に全て持つ) 場合は、
        // ソウルの格 (宿主レベル) に応じた命中・ダメージ強化でフォールバックする。
        const auto bonus = calc_soul_enchant_bonus(monrace);
        weapon->to_h += static_cast<short>(bonus);
        weapon->to_d += static_cast<short>(bonus);
        msg_print(_("武器にソウルの力が宿った！", "The weapon is imbued with the soul's power!"));
    }

    weapon->discount = 99;

    calc_android_exp(creature);
    inven_item_increase(creature, soul_idx, -1);
    inven_item_optimize(creature, soul_idx);

    DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::BONUS);
    handle_stuff(creature);
    return cost;
}
}

/*!
 * @brief ソウル合成処理の過渡ルーチン
 * @param creature クリーチャーへの参照
 * @param bcost 基本合成費用
 * @return 実際にかかった費用
 */
int synthesize_soul_into_weapon(CreatureEntity &creature, PRICE bcost)
{
    screen_save();
    const auto cost = synthesize_soul_into_weapon_aux(creature, bcost);
    screen_load();
    return cost;
}
