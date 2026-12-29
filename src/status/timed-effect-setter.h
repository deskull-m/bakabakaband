/*!
 * @file timed-effect-setter.h
 * @brief クリーチャーの時限の効果の継続時間を変える共通の処理
 * @details 上流 (hengband#6259) の TimedEffectSetter を bakabakaband の構造へ適応したもの。
 * 上流は効果ごとの生フィールド (player_ptr->shield 等) を直接書き換える方式だが、
 * bakabakaband では全時限効果が CreatureEntity::timed_effects_map に単一管理されているため、
 * CreatureTimedEffect のキーと get/set_timed_effect() 経由で継続時間を読み書きする。
 * メッセージはプレイヤーとモンスターで出し分ける notify_self() seam を使う。
 */

#pragma once

#include "system/angband.h"
#include "system/deferred-update-requests.h"
#include "util/flag-group.h"
#include <string_view>

class CreatureEntity;
enum class CreatureTimedEffect;

//! 時限の効果の継続時間を変えようとしたときの変化
enum class TimedEffectChange {
    REJECTED, //!< 今の継続時間の方が長いので変えない
    STARTED, //!< 効果が始まる
    ENDED, //!< 効果が終わる
    CONTINUED, //!< 効果が続く、または無いまま
};

//! 効果が終わったときの効果音
enum class TimedEffectEndSound {
    AFTER_MESSAGE, //!< メッセージの後に鳴らす
    BEFORE_MESSAGE, //!< メッセージの前に鳴らす
    NONE, //!< 鳴らさない
};

//! 時限の効果の表示の描き直しを求める場合
enum class TimedEffectRedraw {
    ALWAYS, //!< 継続時間を変えるたびに求める
    ON_NOTICE, //!< 始まり・終わりを伝えたときだけ求める
    NONE, //!< 求めない
};

/*!
 * @brief set_timed_effect_duration() で変える効果の性質
 * @details メッセージはプレイヤー向けの文 (message) と、視認時にモンスター向けへ出す文 (message_others、
 * "{}" にモンスター名が入る) の 2 つを持つ。message_others が空ならモンスターには何も表示しない (notify_self の 1 引数版)。
 */
struct TimedEffectSetting {
    CreatureTimedEffect effect; //!< 変える時限の効果
    std::string_view start_message; //!< 効果が始まったときのプレイヤー向けメッセージ
    std::string_view start_message_others = {}; //!< 効果が始まったときのモンスター向けメッセージ (空なら表示しない)
    std::string_view end_message; //!< 効果が終わったときのプレイヤー向けメッセージ
    std::string_view end_message_others = {}; //!< 効果が終わったときのモンスター向けメッセージ (空なら表示しない)
    bool (*can_notice_start)(CreatureEntity &) = nullptr; //!< 始まりを伝えるか (nullptr なら常に伝える)
    bool (*can_notice_end)(CreatureEntity &) = nullptr; //!< 終わりを伝えるか (nullptr なら常に伝える)
    void (*on_start)(CreatureEntity &) = nullptr; //!< 始まりを伝えた後の処理 (継続時間を変える前に行う)
    void (*on_end)(CreatureEntity &) = nullptr; //!< 終わりを伝えた後の処理 (継続時間を変える前に行う)
    TimedEffectEndSound end_sound = TimedEffectEndSound::AFTER_MESSAGE; //!< 効果が終わったときの効果音
    TimedEffectRedraw redraw = TimedEffectRedraw::ALWAYS; //!< 時限の効果の表示の描き直しを求める場合
    EnumClassFlagGroup<StatusRecalculatingFlag> recalculation{ StatusRecalculatingFlag::BONUS }; //!< 始まり・終わりを伝えたときに求める再計算
    void (*finish)(CreatureEntity &) = nullptr; //!< 始まり・終わりを伝えたときの最後の処理 (nullptr なら finish_timed_effect_change())
};

TIME_EFFECT clamp_timed_effect_duration(TIME_EFFECT v);
TimedEffectChange judge_timed_effect_change(TIME_EFFECT current, TIME_EFFECT v, bool do_dec);
bool set_timed_effect_duration(CreatureEntity &creature, const TimedEffectSetting &setting, TIME_EFFECT v, bool do_dec);
