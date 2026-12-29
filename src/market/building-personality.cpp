/*!
 * @file building-personality.cpp
 * @brief 施設で性格を後天的に変える処理 (#3208)
 */

#include "market/building-personality.h"
#include "birth/birth-explanations-table.h"
#include "core/asking-player.h"
#include "core/stuff-handler.h"
#include "io/write-diary.h"
#include "market/building-util.h"
#include "mutation/mutation-calculator.h"
#include "mutation/mutation-flag-types.h"
#include "player/player-personality.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "util/candidate-selector.h"
#include "util/dice.h"
#include "util/enum-converter.h"
#include "util/finalizer.h"
#include "view/display-messages.h"
#include "view/display-util.h"
#include <algorithm>
#include <fmt/format.h>

/*!
 * @brief その性格を後天的に捨てられるか
 * @details いかさま・なまけものは施設の利用自体を断られる。無心 (「なし」) は変える心が無い。
 */
bool can_abandon_personality(player_personality_type personality)
{
    switch (personality) {
    case PERSONALITY_NONE:
    case PERSONALITY_EMPTY:
    case PERSONALITY_MUNCHKIN:
    case PERSONALITY_LAZY:
        return false;
    default:
        return true;
    }
}

/*!
 * @brief その性格を後天的に得られるか
 * @param personality 変更先の性格
 * @param psex 変更する者の性別
 * @details 捨てられない性格に加えて、能力が極端な「寿司を食べないと死ぬ」と、性別の合わない性格を除く。
 */
bool can_acquire_personality(player_personality_type personality, player_sex psex)
{
    if (!can_abandon_personality(personality) || (personality == PERSONALITY_SUSHI_EATER)) {
        return false;
    }

    return is_personality_allowed_for_sex(personality, psex);
}

/*!
 * @brief 変更先として選べる性格の一覧を返す (現在の性格は含まない)
 */
std::vector<player_personality_type> collect_acquirable_personalities(player_personality_type current, player_sex psex)
{
    std::vector<player_personality_type> personalities;
    for (auto i = 0; i < MAX_SELECTABLE_PERSONALITIES; i++) {
        const auto personality = i2enum<player_personality_type>(i);
        if ((personality != current) && can_acquire_personality(personality, psex)) {
            personalities.push_back(personality);
        }
    }

    return personalities;
}

/*!
 * @brief HPダイスを新しい性格のものに替え、レベル別HPテーブルを同じ比率で伸縮する
 * @details 振り直すと、性格を変えるたびに体力のロールをやり直せてしまうため、元の出目を活かす。
 */
static void convert_hit_dice(CreatureEntity &creature, player_personality_type old_personality, player_personality_type new_personality)
{
    const auto old_sides = std::max(1, creature.hit_dice.sides);
    const auto new_sides = std::max(1, old_sides - personality_info[old_personality].a_mhp + personality_info[new_personality].a_mhp);
    if (old_sides == new_sides) {
        return;
    }

    creature.hit_dice = Dice(1, new_sides);
    for (auto i = 0; i < PY_MAX_LEVEL; i++) {
        creature.set_hp_table(i, (creature.get_hp_table(i) * new_sides + old_sides / 2) / old_sides);
    }
}

/*!
 * @brief 性格を変え、性格に応じて決まる値を更新する
 * @param creature クリーチャーへの参照
 * @param new_personality 新しい性格
 */
void apply_personality_change(CreatureEntity &creature, player_personality_type new_personality)
{
    convert_hit_dice(creature, creature.get_ppersonality(), new_personality);
    creature.set_personality(new_personality);

    // ラッキーマンは黒いオーラの突然変異を得られないので、持っていれば消す
    if (new_personality == PERSONALITY_LUCKY) {
        creature.remove_mutation(PlayerMutationType::BAD_LUCK);
    }

    creature.set_mutant_regenerate_mod(calc_mutant_regenerate_mod(creature));
}

/*!
 * @brief 変更先の性格の説明を見せて確認する
 */
static bool confirm_personality(CreatureEntity &creature, player_personality_type personality)
{
    screen_save();
    const auto finalizer = util::make_finalizer([] { screen_load(); });
    clear_bldg(0, 18);
    const auto &info = personality_info[personality];
    c_put_str(TERM_L_BLUE, info.title.data(), 3, 3);
    put_str(_("腕力 知能 賢さ 器用 耐久 魅力  HD  隠密", "Str  Int  Wis  Dex  Con  Chr   HD  Stealth"), 5, 3);
    const auto &adj = info.a_adj;
    const auto modifiers = fmt::format("{:+3}  {:+3}  {:+3}  {:+3}  {:+3}  {:+3}  {:+3}  {:+3}", adj[0], adj[1], adj[2], adj[3], adj[4], adj[5], info.a_mhp, info.a_stl);
    c_put_str(TERM_L_BLUE, modifiers, 6, 3);
    display_wrap_around(personality_explanations[personality], 74, 8, 3);
    return input_check_strict(creature, _("この性格に変わりますか？", "Change to this personality? "), UserCheck::NONE);
}

/*!
 * @brief 施設の性格変更サービス
 * @param creature クリーチャーへの参照
 * @return 性格を変えたら true (料金を取る)
 */
bool change_personality(CreatureEntity &creature)
{
    const auto current = creature.get_ppersonality();
    if (!can_abandon_personality(current)) {
        if ((current == PERSONALITY_MUNCHKIN) || (current == PERSONALITY_LAZY)) {
            msg_print(_("「{}、テメーは駄目だ。」", "'{}? Not you!'"), personality_info[current].title);
        } else {
            msg_print(_("変えるべき心が無い。", "You have no mind to change."));
        }

        return false;
    }

    const auto candidates = collect_acquirable_personalities(current, creature.get_psex());
    CandidateSelector selector(_("どの性格に変わりますか (ESCで中止): ", "Which personality do you want (ESC to cancel): "));
    selector.set_max_per_page(candidates.size());
    const auto describe = [](player_personality_type personality) { return personality_info[personality].title.string(); };
    const auto had_black_aura = creature.has_mutation(PlayerMutationType::BAD_LUCK);
    while (true) {
        const auto selected = selector.select(candidates, describe);
        if (selected == candidates.end()) {
            return false;
        }

        if (!confirm_personality(creature, *selected)) {
            continue;
        }

        apply_personality_change(creature, *selected);
        break;
    }

    const auto &title = personality_info[creature.get_ppersonality()].title;
    msg_print(_("あなたの性格は「{}」になった！", "Your personality is now '{}'!"), title);
    if (had_black_aura && !creature.has_mutation(PlayerMutationType::BAD_LUCK)) {
        msg_print(_("黒いオーラは渦巻いて消えた。", "Your black aura swirls and fades."));
    }

    const auto note = fmt::format(_("性格が「{}」に変わった。", "changed personality to '{}'."), title);
    exe_write_diary(*creature.get_floor(), DiaryKind::DESCRIPTION, 0, note);

    auto &rfu = DeferredUpdateRequests::get_instance();
    static constexpr auto flags_srf = {
        StatusRecalculatingFlag::BONUS,
        StatusRecalculatingFlag::HP,
        StatusRecalculatingFlag::MP,
        StatusRecalculatingFlag::SPELLS,
    };
    rfu.set_flags(flags_srf);
    static constexpr auto flags_mwrf = {
        MainWindowRedrawingFlag::BASIC,
        MainWindowRedrawingFlag::HP,
        MainWindowRedrawingFlag::MP,
        MainWindowRedrawingFlag::ABILITY_SCORE,
    };
    rfu.set_flags(flags_mwrf);
    rfu.set_flag(SubWindowRedrawingFlag::PLAYER);
    handle_stuff(creature);
    return true;
}
