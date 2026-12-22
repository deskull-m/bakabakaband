/*!
 * @brief 破邪魔法処理
 * @date 2020/06/05
 * @author Hourier
 */

#include "spell-realm/spells-crusade.h"
#include "action/travel-execution.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "effect/effect-characteristics.h"
#include "effect/effect-processor.h"
#include "game-option/disturbance-options.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "player-info/race-info.h"
#include "spell-kind/spells-detection.h"
#include "spell-kind/spells-floor.h"
#include "spell-kind/spells-sight.h"
#include "spell/range-calc.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include "system/deferred-update-requests.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "target/target-checker.h"
#include "target/target-getter.h"
#include "view/display-messages.h"
#include <cmath>

/*!
 * @brief 一時的聖なるのオーラの継続時間をセットする / Set "tim_sh_holy", notice observable changes
 * @param creature クリーチャーエンティティの参照
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_sh_holy(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_SH_HOLY,
        .start_message = _("体が聖なるオーラで覆われた。", "You are enveloped by a holy aura!"),
        .end_message = _("聖なるオーラが消えた。", "The holy aura disappeared."),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 目には目をの残り時間をセットする / Set "tim_eyeeye", notice observable changes
 * @param creature クリーチャーエンティティの参照
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す
 * @details 呪術領域でも使えるが、汎用性と行数の兼ね合いを考えて破邪側に入れた
 */
bool set_tim_eyeeye(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_EYEEYE,
        .start_message = _("法の守り手になった気がした！", "You feel like a keeper of commandments!"),
        .end_message = _("懲罰を執行することができなくなった。", "You lost your aura of retribution."),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

void check_emission(CreatureEntity &creature)
{
    if (creature.get_timed_effect(CreatureTimedEffect::TIM_EMISSION) > 0) {
        if (creature.get_level() > 29) {
            map_area(creature, creature.get_cur_lite());
        }
        if (creature.get_level() > 24) {
            detect_traps(creature, creature.get_cur_lite(), true, DetectionNotice::NEW_ONLY);
        }
        if (creature.get_level() > 19) {
            detect_monsters_evil(creature, creature.get_cur_lite(), DetectionNotice::NEW_ONLY);
        }
    }
}

void check_demigod(CreatureEntity &creature)
{
    if (creature.get_mimic_form() == MimicKindType::DEMIGOD) {
        const Dice dice(1, creature.get_level() * 4);

        dispel_evil(creature, dice.roll());
    }
}

bool has_slay_demon_from_exorcism(const CreatureEntity &creature)
{
    if (creature.get_timed_effect(CreatureTimedEffect::TIM_EXORCISM) > 0) {
        if (creature.get_level() < THRESHOLD_KILL_FROM_EXORCISM) {
            return true;
        }
    }
    return false;
}

bool has_kill_demon_from_exorcism(const CreatureEntity &creature)
{
    if (creature.get_timed_effect(CreatureTimedEffect::TIM_EXORCISM) > 0) {
        if (creature.get_level() >= THRESHOLD_KILL_FROM_EXORCISM) {
            return true;
        }
    }
    return false;
}

bool has_slay_undead_from_exorcism(const CreatureEntity &creature)
{
    if (creature.get_timed_effect(CreatureTimedEffect::TIM_EXORCISM) > 0) {
        if (creature.get_level() < THRESHOLD_KILL_FROM_EXORCISM) {
            return true;
        }
    }
    return false;
}

bool has_kill_undead_from_exorcism(const CreatureEntity &creature)
{
    if (creature.get_timed_effect(CreatureTimedEffect::TIM_EXORCISM) > 0) {
        if (creature.get_level() >= THRESHOLD_KILL_FROM_EXORCISM) {
            return true;
        }
    }
    return false;
}
