/*!
 * @file eldritch-horror.cpp
 * @brief エルドリッチホラー処理の実装
 */

#include "player/eldritch-horror.h"
#include "core/stuff-handler.h"
#include "locale/english.h"
#include "monster-floor/place-monster-types.h"
#include "monster-race/monster-race-hook.h"
#include "monster/horror-descriptions.h"
#include "monster/monster-describer.h"
#include "monster/monster-info.h"
#include "monster/monster-list.h"
#include "monster/monster-util.h"
#include "monster/smart-learn-types.h"
#include "mutation/mutation-flag-types.h"
#include "player-base/player-race.h"
#include "player-info/mimic-info-table.h"
#include "player-info/race-info.h"
#include "player/player-status-flags.h"
#include "player/player-status.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <string>
#include <string_view>

/*!
 * @brief エルドリッチホラーを、種族または時限の耐性で無効にする確率を求める
 * @param life 種族 (変身中は変身先) の生命の形態
 * @param has_timed_resistance 時限のエルドリッチホラーへの耐性があるか
 * @param level プレイヤーのレベル
 * @param is_nightmare 悪夢 (薬・罠・宿) によるものか。false ならモンスターを見たことによるもの
 * @return 無効にする確率 (%)。100 以上なら必ず無効にし、0 なら耐性が無い
 * @details 時限の耐性は、アンデッドの種族と同じ確率になる。デーモンとアンデッドの種族が元から持つ確率には重ならない
 */
int EldritchHorrorResistance::calc_percent(PlayerRaceLifeType life, bool has_timed_resistance, int level, bool is_nightmare)
{
    if (life == PlayerRaceLifeType::DEMON) {
        return is_nightmare ? 20 + level : 100;
    }

    if ((life != PlayerRaceLifeType::UNDEAD) && !has_timed_resistance) {
        return 0;
    }

    return (is_nightmare ? 10 : 25) + level;
}

/*!
 * @brief エルドリッチホラーを、種族または時限の耐性で無効にするか判定する
 * @param creature クリーチャーへの参照
 * @param is_nightmare 悪夢 (薬・罠・宿) によるものか
 * @return 無効にしたら true
 * @details 耐性が無いときと、必ず無効にするときは、乱数を引かない
 */
static bool resists_eldritch_horror(CreatureEntity &creature, bool is_nightmare)
{
    const auto has_timed_resistance = creature.get_timed_effect(CreatureTimedEffect::TIM_RES_HORROR) > 0;
    const auto percent = EldritchHorrorResistance::calc_percent(CreatureRace(&creature).life(), has_timed_resistance, creature.get_level(), is_nightmare);
    if (percent >= 100) {
        return true;
    }

    return (percent > 0) && evaluate_percent(percent);
}

static bool process_mod_hallucination(CreatureEntity &creature, std::string_view m_name, const MonraceDefinition &monrace)
{
    if (!creature.is_hallucinated()) {
        return false;
    }

    msg_print(_("{}{}の顔を見てしまった！", "You behold the {} visage of {}!"), rand_choice(funny_desc), m_name);
    if (one_in_(3)) {
        msg_print(rand_choice(funny_comments));
        BadStatusSetter(creature).mod_hallucination(randnum1<short>(monrace.level));
    }

    return true;
}

/*!
 * @brief ELDRITCH_HORRORによるプレイヤーの精神破壊処理
 * @param m_idx ELDRITCH_HORRORを引き起こしたモンスターの参照ID。薬・罠・魔法の影響ならtl::nullopt。(デフォルト: tl::nullopt)
 * @param necro 暗黒領域魔法の詠唱失敗によるものならばtrueを指定する (デフォルト: false)
 */
void sanity_blast(CreatureEntity &creature, tl::optional<short> m_idx, bool necro)
{
    const auto &world = AngbandWorld::get_instance();
    if (AngbandSystem::get_instance().is_phase_out() || !world.character_dungeon) {
        return;
    }

    auto &monraces = MonraceList::get_instance();
    auto power = 100;
    if (!necro && m_idx) {
        auto &monster = creature.get_floor()->get_monster(*m_idx);
        // 思い出 (正体不明の恐怖) を記録するため可変の外見種族定義を取り直す
        auto &monrace = MonraceList::get_instance().get_monrace(monster.get_ap_r_idx());
        const auto m_name = monster_desc(creature, monster, 0);
        power = monrace.level / 2;
        if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
            if (monrace.misc_flags.has(MonsterMiscType::HAS_FRIENDS)) {
                power /= 2;
            }
        } else {
            power *= 2;
        }

        if (!world.is_loading_now) {
            return;
        }

        if (!monster.is_visible_on_map()) {
            return;
        }

        if (monrace.misc_flags.has_not(MonsterMiscType::ELDRITCH_HORROR)) {
            return;
        }

        if (monster.is_pet()) {
            return;
        }

        if (randint1(100) > power) {
            return;
        }

        if (evaluate_percent(creature.get_skill_save() - power)) {
            return;
        }

        if (process_mod_hallucination(creature, m_name, monrace)) {
            return;
        }

        msg_print(monrace.build_eldritch_horror_message(m_name));
        monrace.get_known_other_traits().set(MonsterMiscType::ELDRITCH_HORROR);
        if (resists_eldritch_horror(creature, false)) {
            return;
        }
    } else if (!necro) {
        get_mon_num_prep_enum(creature, MonraceHook::NIGHTMARE);
        const auto monrace_id = get_mon_num(creature, 0, MAX_DEPTH, PM_NONE);
        auto &monrace = monraces.get_monrace(monrace_id);
        power = monrace.level + 10;
        const auto &desc = monrace.name;
        get_mon_num_prep_enum(creature);
        std::string m_name;
#ifdef JP
#else

        if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
            m_name = (is_a_vowel(desc.data()[0])) ? "an " : "a ";
        }
#endif
        m_name.append(desc);

        if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
            if (monrace.misc_flags.has(MonsterMiscType::HAS_FRIENDS)) {
                power /= 2;
            }
        } else {
            power *= 2;
        }

        if (evaluate_percent(creature.get_skill_save() * 100 / power)) {
            msg_print(_("夢の中で{}に追いかけられた。", "{} chases you through your dreams."), str_upcase_first(m_name));
            return;
        }

        if (process_mod_hallucination(creature, m_name, monrace)) {
            return;
        }

        msg_print(monrace.build_eldritch_horror_message(desc));
        monrace.get_known_other_traits().set(MonsterMiscType::ELDRITCH_HORROR);
        if (resists_eldritch_horror(creature, true)) {
            return;
        }
    } else {
        msg_print(_("ネクロノミコンを読んで正気を失った！", "Your sanity is shaken by reading the Necronomicon!"));
    }

    /* 過去の効果無効率再現のため5回saving_throw 実行 */
    auto save = true;
    for (auto i = 0; i < 5; i++) {
        save &= evaluate_percent(creature.get_skill_save() - power);
    }

    if (save) {
        return;
    }

    switch (randint1(22)) {
    case 1: {
        if (creature.get_mutations().has_not(PlayerMutationType::MORONIC)) {
            if ((creature.get_stat_use(A_INT) < 4) && (creature.get_stat_use(A_WIS) < 4)) {
                msg_print(_("あなたは完璧な馬鹿になったような気がした。しかしそれは元々だった。", "You turn into an utter moron!"));
            } else {
                msg_print(_("あなたは完璧な馬鹿になった！", "You turn into an utter moron!"));
            }

            if (creature.get_mutations().has(PlayerMutationType::HYPER_INT)) {
                msg_print(_("あなたの脳は生体コンピュータではなくなった。", "Your brain is no longer a living computer."));
                creature.remove_mutation(PlayerMutationType::HYPER_INT);
            }

            creature.add_mutation(PlayerMutationType::MORONIC);
        }

        break;
    }
    case 2: {
        if (creature.get_mutations().has_not(PlayerMutationType::COWARDICE) && !creature.has_resist_fear()) {
            msg_print(_("あなたはパラノイアになった！", "You become paranoid!"));
            if (creature.get_mutations().has(PlayerMutationType::FEARLESS)) {
                msg_print(_("あなたはもう恐れ知らずではなくなった。", "You are no longer fearless."));
                creature.remove_mutation(PlayerMutationType::FEARLESS);
            }

            creature.add_mutation(PlayerMutationType::COWARDICE);
        }

        break;
    }
    case 3: {
        if (creature.get_mutations().has_not(PlayerMutationType::HALLU) && !creature.has_resist_chaos()) {
            msg_print(_("幻覚をひき起こす精神錯乱に陥った！", "You are afflicted by a hallucinatory insanity!"));
            creature.add_mutation(PlayerMutationType::HALLU);
        }

        break;
    }
    case 4: {
        if (creature.get_mutations().has_not(PlayerMutationType::BERS_RAGE) && !creature.has_resist_conf()) {
            msg_print(_("激烈な感情の発作におそわれるようになった！", "You become subject to fits of berserk rage!"));
            creature.add_mutation(PlayerMutationType::BERS_RAGE);
        }

        break;
    }
    case 5:
    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12: {
        BadStatusSetter bss(creature);
        if (!creature.has_resist_conf()) {
            (void)bss.mod_confusion(randint0(4) + 4);
        }

        if (!creature.has_resist_chaos() && one_in_(3)) {
            (void)bss.mod_hallucination(randint0(250) + 150);
        }

        /*!< @todo いつからかは不明だがreturnとbreakが同時に存在している。どちらがデッドコードか不明瞭なので保留 */
        return;
        break;
    }
    case 13:
    case 14:
    case 15: {
        BadStatusSetter bss(creature);
        if (!creature.has_resist_conf()) {
            (void)bss.mod_confusion(randint0(4) + 4);
        }
        if (!creature.has_free_act()) {
            (void)bss.mod_paralysis(randint0(4) + 4);
        }
        if (!creature.has_resist_chaos()) {
            (void)bss.mod_hallucination(randint0(250) + 150);
        }

        do {
            (void)do_dec_stat(creature, A_INT);
        } while (!creature.try_resist_eldritch_horror());

        do {
            (void)do_dec_stat(creature, A_WIS);
        } while (!creature.try_resist_eldritch_horror());

        break;
    }
    case 16:
    case 17: {
        if (lose_all_info(creature)) {
            msg_print(_("あまりの恐怖に全てのことを忘れてしまった！", "You forget everything in your utmost terror!"));
        }
        break;
    }
    case 18:
    case 19:
    case 20:
    case 21:
    case 22: {
        do_dec_stat(creature, A_INT);
        do_dec_stat(creature, A_WIS);
        break;
    }
    default:
        break;
    }

    DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::BONUS);
    handle_stuff(creature);
}
