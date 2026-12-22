/*!
 * @file timed-effect-setter.cpp
 * @brief クリーチャーの時限の効果の継続時間を変える共通の処理
 */

#include "status/timed-effect-setter.h"
#include "core/disturbance.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include <algorithm>

namespace {
//! 時限の効果の継続時間の上限
constexpr TIME_EFFECT MAX_TIMED_EFFECT_DURATION = 10000;

//! プレイヤー向け・モンスター向けの 2 つのメッセージを notify_self() で出し分ける
void notify_effect_message(CreatureEntity &creature, std::string_view message, std::string_view message_others)
{
    if (message.empty()) {
        return;
    }

    if (message_others.empty()) {
        creature.notify_self(message);
    } else {
        creature.notify_self(message, message_others);
    }
}
}

/*!
 * @brief 時限の効果の継続時間を 0 から上限までに収める
 * @param v 継続時間
 * @return 収めた継続時間
 */
TIME_EFFECT clamp_timed_effect_duration(TIME_EFFECT v)
{
    return std::clamp<TIME_EFFECT>(v, 0, MAX_TIMED_EFFECT_DURATION);
}

/*!
 * @brief 時限の効果の継続時間を変えたときに、効果が始まるか終わるかを判定する
 * @param current 今の継続時間
 * @param v 新しい継続時間 (clamp_timed_effect_duration() で収めたもの)
 * @param do_dec 効果が続いているときに、今より短い継続時間でも上書きするか
 * @return 変化の種類
 * @details 効果が続いているときに do_dec が false で今より短くなるなら、変えない (REJECTED)。
 * 元の各 setter と同じく、継続時間が 0 以外なら効果が続いているとみなす。
 */
TimedEffectChange judge_timed_effect_change(TIME_EFFECT current, TIME_EFFECT v, bool do_dec)
{
    if (v > 0) {
        if ((current != 0) && !do_dec && (current > v)) {
            return TimedEffectChange::REJECTED;
        }

        return current == 0 ? TimedEffectChange::STARTED : TimedEffectChange::CONTINUED;
    }

    return current != 0 ? TimedEffectChange::ENDED : TimedEffectChange::CONTINUED;
}

/*!
 * @brief 時限の効果の継続時間を変え、始まり・終わりを伝える
 * @param creature 効果を受けるクリーチャーへの参照
 * @param setting 効果の性質
 * @param v 新しい継続時間
 * @param do_dec 効果が続いているときに、今より短い継続時間でも上書きするか
 * @return 効果が始まったか終わったことを伝えたら true
 * @details 継続時間を変えたら時限の効果の表示の描き直しを求め、始まり・終わりを伝えたときは再計算も求める。
 */
bool set_timed_effect_duration(CreatureEntity &creature, const TimedEffectSetting &setting, TIME_EFFECT v, bool do_dec)
{
    v = clamp_timed_effect_duration(v);
    if (creature.is_dead()) {
        return false;
    }

    auto notice = false;
    switch (judge_timed_effect_change(creature.get_timed_effect(setting.effect), v, do_dec)) {
    case TimedEffectChange::REJECTED:
        return false;
    case TimedEffectChange::STARTED:
        if ((setting.can_notice_start == nullptr) || setting.can_notice_start(creature)) {
            notify_effect_message(creature, setting.start_message, setting.start_message_others);
            if (setting.on_start != nullptr) {
                setting.on_start(creature);
            }

            notice = true;
        }

        break;
    case TimedEffectChange::ENDED:
        if ((setting.can_notice_end == nullptr) || setting.can_notice_end(creature)) {
            if (setting.end_sound == TimedEffectEndSound::BEFORE_MESSAGE) {
                sound(SoundKind::BUFF_EXPIRE);
            }

            notify_effect_message(creature, setting.end_message, setting.end_message_others);
            if (setting.end_sound == TimedEffectEndSound::AFTER_MESSAGE) {
                sound(SoundKind::BUFF_EXPIRE);
            }

            if (setting.on_end != nullptr) {
                setting.on_end(creature);
            }

            notice = true;
        }

        break;
    case TimedEffectChange::CONTINUED:
        break;
    }

    creature.set_timed_effect(setting.effect, v);
    auto &dur = DeferredUpdateRequests::get_instance();
    if (setting.redraw == TimedEffectRedraw::ALWAYS) {
        dur.set_flag(MainWindowRedrawingFlag::TIMED_EFFECT);
    }

    if (!notice) {
        return false;
    }

    if (setting.redraw == TimedEffectRedraw::ON_NOTICE) {
        dur.set_flag(MainWindowRedrawingFlag::TIMED_EFFECT);
    }

    dur.set_flags(setting.recalculation);
    if (setting.finish != nullptr) {
        setting.finish(creature);
    } else {
        finish_timed_effect_change(creature);
    }

    return true;
}
