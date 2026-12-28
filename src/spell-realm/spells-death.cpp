/*!
 * @file spells-death.cpp
 * @brief 暗黒領域の時限効果の実装
 * @details 上流 (hengband#6389) は効果ごとの生フィールド (player_ptr->tim_night_sight 等) を
 * 書き換える方式だが、bakabakaband では全時限効果が CreatureEntity::timed_effects_map に
 * 単一管理されているため、CreatureTimedEffect のキーと set_timed_effect_duration() 経由で扱う。
 */

#include "spell-realm/spells-death.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include <algorithm>
#include <limits>

namespace {
//! 死神の手の特効が強まるレベル (破邪の悪魔祓いと同じ)
constexpr auto REAPER_HAND_STRONG_LEVEL = 45;

/*!
 * @brief 継続時間を、時限効果の型に収める
 * @param v 継続時間
 * @return 型に収めた継続時間
 */
TIME_EFFECT to_duration(int v)
{
    constexpr int max_duration = std::numeric_limits<TIME_EFFECT>::max();
    return static_cast<TIME_EFFECT>(std::clamp(v, 0, max_duration));
}
}

/*!
 * @brief 時限の暗視の継続時間をセットする
 * @param creature クリーチャーへの参照
 * @param v 継続時間
 * @param do_dec 効果が続いているときに、今より短い継続時間でも上書きするか
 * @return 効果が始まったか終わったことを伝えたら true
 * @details 視界の計算し直しは、能力の再計算 (update_bonuses) で暗視の有無が変わったときに求める
 */
bool DeathRealmEffect::set_night_sight(CreatureEntity &creature, int v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_NIGHT_SIGHT,
        .start_message = _("暗闇を見通せるようになった。", "You can see in the dark."),
        .end_message = _("暗闇を見通せなくなった。", "You can no longer see in the dark."),
    };
    return set_timed_effect_duration(creature, setting, to_duration(v), do_dec);
}

/*!
 * @brief 時限のエルドリッチホラーへの耐性の継続時間をセットする
 * @param creature クリーチャーへの参照
 * @param v 継続時間
 * @param do_dec 効果が続いているときに、今より短い継続時間でも上書きするか
 * @return 効果が始まったか終わったことを伝えたら true
 */
bool DeathRealmEffect::set_horror_resistance(CreatureEntity &creature, int v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_RES_HORROR,
        .start_message = _("精神が死者のように静まった。", "Your mind becomes as calm as the dead."),
        .end_message = _("精神の静けさが失われた。", "Your mind is no longer as calm as the dead."),
    };
    return set_timed_effect_duration(creature, setting, to_duration(v), do_dec);
}

/*!
 * @brief 時限の暗黒のオーラの継続時間をセットする
 * @param creature クリーチャーへの参照
 * @param v 継続時間
 * @param do_dec 効果が続いているときに、今より短い継続時間でも上書きするか
 * @return 効果が始まったか終わったことを伝えたら true
 */
bool DeathRealmEffect::set_dark_aura(CreatureEntity &creature, int v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_SH_DARK,
        .start_message = _("体が暗黒のオーラで覆われた。", "You are enveloped by a dark aura!"),
        .end_message = _("暗黒のオーラが消えた。", "The dark aura disappeared."),
    };
    return set_timed_effect_duration(creature, setting, to_duration(v), do_dec);
}

/*!
 * @brief 時限の死神の手の継続時間をセットする
 * @param creature クリーチャーへの参照
 * @param v 継続時間
 * @param do_dec 効果が続いているときに、今より短い継続時間でも上書きするか
 * @return 効果が始まったか終わったことを伝えたら true
 */
bool DeathRealmEffect::set_reaper_hand(CreatureEntity &creature, int v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_REAPER_HAND,
        .start_message = _("手に死神の力が宿った。", "The power of the Reaper fills your hands!"),
        .end_message = _("死神の力が消えた。", "The power of the Reaper has left your hands."),
    };
    return set_timed_effect_duration(creature, setting, to_duration(v), do_dec);
}

/*!
 * @brief 暗黒のオーラが打撃 1 回につき返すダメージのダイスを返す
 * @param level プレイヤーのレベル
 * @return ダイス。10 レベルごとに 1 個増える
 */
Dice DeathRealmEffect::get_dark_aura_dice(int level)
{
    return Dice(2 + level / 10, 6);
}

/*!
 * @brief 死神の手が生命のあるモンスターへ与える特効の倍率を返す
 * @param level プレイヤーのレベル
 * @return 倍率(/10倍)
 */
short DeathRealmEffect::get_reaper_hand_multiplier(int level)
{
    return level < REAPER_HAND_STRONG_LEVEL ? short{ 15 } : short{ 20 };
}
