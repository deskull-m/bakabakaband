#include "status/temporary-resistance.h"
#include "action/travel-execution.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "game-option/disturbance-options.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "status/status-change-notice.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include "system/deferred-update-requests.h"
#include "view/display-messages.h"

/*!
 * @brief 一時的浮遊の継続時間をセットする / Set "tim_levitation", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_levitation(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_LEVITATION,
        .start_message = _("体が宙に浮き始めた。", "You begin to fly!"),
        .end_message = _("もう宙に浮かべなくなった。", "You stop flying."),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_ultimate_res(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::ULTIMATE_RESISTANCE,
        .start_message = _("あらゆることに対して耐性がついた気がする！", "You feel resistant!"),
        .end_message = _("あらゆることに対する耐性が薄れた気がする。", "You feel less resistant"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_tim_res_nether(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_RES_NETHER,
        .start_message = _("地獄の力に対して耐性がついた気がする！", "You feel nether-resistant!"),
        .end_message = _("地獄の力に対する耐性が薄れた気がする。", "You feel less nether-resistant"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_tim_res_lite(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_RES_LITE,
        .start_message = _("閃光の力に対して耐性がついた気がする！", "You feel lite-resistant!"),
        .end_message = _("閃光の力に対する耐性が薄れた気がする。", "You feel less lite-resistant"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_tim_res_dark(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_RES_DARK,
        .start_message = _("暗黒の力に対して耐性がついた気がする！", "You feel dark-resistant!"),
        .end_message = _("暗黒の力に対する耐性が薄れた気がする。", "You feel less dark-resistant"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_tim_res_fear(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_RES_FEAR,
        .start_message = _("恐怖の力に対して耐性がついた気がする！", "You feel fear-resistant!"),
        .end_message = _("恐怖の力に対する耐性が薄れた気がする。", "You feel less fear-resistant"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_tim_res_time(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_RES_TIME,
        .start_message = _("時間逆転の力に対して耐性がついた気がする！", "You feel time-resistant!"),
        .end_message = _("時間逆転の力に対する耐性が薄れた気がする。", "You feel less time-resistant"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool set_tim_imm_dark(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_IMM_DARK,
        .start_message = _("暗黒の力に対して完全な耐性がついた気がする！", "You feel dark-immunity!"),
        .end_message = _("暗黒の力に対する完全な耐性を喪った気がする。", "You feel lose dark-immunity"),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}
