#include "spell-realm/spells-demon.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"

/*!
 * @brief 一時的火炎のオーラの継続時間をセットする / Set "tim_sh_fire", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_sh_fire(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_SH_FIRE,
        .start_message = _("体が炎のオーラで覆われた。", "You are enveloped by a fiery aura!"),
        .end_message = _("炎のオーラが消えた。", "The fiery aura disappeared."),
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}
