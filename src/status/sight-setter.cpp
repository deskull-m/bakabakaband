#include "status/sight-setter.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "game-option/disturbance-options.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "realm/realm-song-numbers.h"
#include "spell-realm/spells-song.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"

/*!
 * @brief 時限ESPの継続時間をセットする / Set "tim_esp", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_esp(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_ESP,
        .start_message = _("意識が広がった気がする！", "You feel your consciousness expand!"),
        .end_message = _("意識は元に戻った。", "Your consciousness contracts again."),
        .can_notice_start = [](CreatureEntity &creature) { return !creature.is_time_limit_esp(); },
        .can_notice_end = [](CreatureEntity &creature) { return !music_singing(creature, MUSIC_MIND); },
        .recalculation = { StatusRecalculatingFlag::BONUS, StatusRecalculatingFlag::MONSTER_STATUSES },
        .finish = finish_timed_effect_change_keeping_travel,
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 時限透明視の継続時間をセットする / Set "tim_invis", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_invis(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_INVIS,
        .start_message = _("目が非常に敏感になった気がする！", "Your eyes feel very sensitive!"),
        .end_message = _("目の敏感さがなくなったようだ。", "Your eyes feel less sensitive."),
        .recalculation = { StatusRecalculatingFlag::BONUS, StatusRecalculatingFlag::MONSTER_STATUSES },
        .finish = finish_timed_effect_change_keeping_travel,
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 時限赤外線視力の継続時間をセットする / Set "tim_infra", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_infra(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_INFRA,
        .start_message = _("目がランランと輝き始めた！", "Your eyes begin to tingle!"),
        .end_message = _("目の輝きがなくなった。", "Your eyes stop tingling."),
        .recalculation = { StatusRecalculatingFlag::BONUS, StatusRecalculatingFlag::MONSTER_STATUSES },
        .finish = finish_timed_effect_change_keeping_travel,
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}
