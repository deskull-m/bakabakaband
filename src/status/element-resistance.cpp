#include "status/element-resistance.h"
#include "action/travel-execution.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "game-option/disturbance-options.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/race-info.h"
#include "player-info/samurai-data-type.h"
#include "player/special-defense-types.h"
#include "realm/realm-song-numbers.h"
#include "spell-realm/spells-song.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"

namespace {
//! 元素の一時耐性が切れたことを伝えるか (歌や無想の型で耐性が残らないなら true)
bool can_notice_oppose_end(CreatureEntity &creature)
{
    return !music_singing(creature, MUSIC_RESIST) && !CreatureClass(creature).samurai_stance_is(SamuraiStanceType::MUSOU);
}

//! 元素の一時耐性の性質を作る。描き直しは始まり・終わりを伝えたときだけ求め、再計算は求めない。
constexpr TimedEffectSetting make_oppose_setting(CreatureTimedEffect effect, std::string_view start_message, std::string_view end_message, bool (*can_notice_start)(CreatureEntity &))
{
    return {
        .effect = effect,
        .start_message = start_message,
        .end_message = end_message,
        .can_notice_start = can_notice_start,
        .can_notice_end = can_notice_oppose_end,
        .redraw = TimedEffectRedraw::ON_NOTICE,
        .recalculation = {},
    };
}
}

/*!
 * @brief 一時的酸耐性の継続時間をセットする / Set "oppose_acid", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_oppose_acid(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr auto setting = make_oppose_setting(CreatureTimedEffect::OPPOSE_ACID,
        _("酸への耐性がついた気がする！", "You feel resistant to acid!"),
        _("酸への耐性が薄れた気がする。", "You feel less resistant to acid."),
        [](CreatureEntity &creature) { return !is_oppose_acid(creature); });
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 一時的電撃耐性の継続時間をセットする / Set "oppose_elec", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_oppose_elec(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr auto setting = make_oppose_setting(CreatureTimedEffect::OPPOSE_ELEC,
        _("電撃への耐性がついた気がする！", "You feel resistant to electricity!"),
        _("電撃への耐性が薄れた気がする。", "You feel less resistant to electricity."),
        [](CreatureEntity &creature) { return !is_oppose_elec(creature); });
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 一時的火炎耐性の継続時間をセットする / Set "oppose_fire", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_oppose_fire(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    if ((CreatureRace(&creature).equals(PlayerRaceType::BALROG) && (creature.get_level() > 44)) || (creature.get_mimic_form() == MimicKindType::DEMON)) {
        v = 1;
    }

    static constexpr auto setting = make_oppose_setting(CreatureTimedEffect::OPPOSE_FIRE,
        _("火への耐性がついた気がする！", "You feel resistant to fire!"),
        _("火への耐性が薄れた気がする。", "You feel less resistant to fire."),
        [](CreatureEntity &creature) { return !is_oppose_fire(creature); });
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 一時的冷気耐性の継続時間をセットする / Set "oppose_cold", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_oppose_cold(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr auto setting = make_oppose_setting(CreatureTimedEffect::OPPOSE_COLD,
        _("冷気への耐性がついた気がする！", "You feel resistant to cold!"),
        _("冷気への耐性が薄れた気がする。", "You feel less resistant to cold."),
        [](CreatureEntity &creature) { return !is_oppose_cold(creature); });
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 一時的毒耐性の継続時間をセットする / Set "oppose_pois", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_oppose_pois(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    if (CreatureClass(creature).has_poison_resistance()) {
        v = 1;
    }

    static constexpr auto setting = make_oppose_setting(CreatureTimedEffect::OPPOSE_POIS,
        _("毒への耐性がついた気がする！", "You feel resistant to poison!"),
        _("毒への耐性が薄れた気がする。", "You feel less resistant to poison."),
        [](CreatureEntity &creature) { return !is_oppose_pois(creature); });
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

bool is_oppose_acid(CreatureEntity &creature)
{
    auto can_oppose_acid = creature.get_timed_effect(CreatureTimedEffect::OPPOSE_ACID) != 0;
    can_oppose_acid |= music_singing(creature, MUSIC_RESIST);
    can_oppose_acid |= CreatureClass(creature).samurai_stance_is(SamuraiStanceType::MUSOU);
    return can_oppose_acid;
}

bool is_oppose_elec(CreatureEntity &creature)
{
    auto can_oppose_elec = creature.get_timed_effect(CreatureTimedEffect::OPPOSE_ELEC) != 0;
    can_oppose_elec |= music_singing(creature, MUSIC_RESIST);
    can_oppose_elec |= CreatureClass(creature).samurai_stance_is(SamuraiStanceType::MUSOU);
    return can_oppose_elec;
}

bool is_oppose_fire(CreatureEntity &creature)
{
    auto can_oppose_fire = creature.get_timed_effect(CreatureTimedEffect::OPPOSE_FIRE) != 0;
    can_oppose_fire |= music_singing(creature, MUSIC_RESIST);
    can_oppose_fire |= CreatureClass(creature).samurai_stance_is(SamuraiStanceType::MUSOU);
    can_oppose_fire |= creature.get_mimic_form() == MimicKindType::DEMON;
    can_oppose_fire |= (CreatureRace(&creature).equals(PlayerRaceType::BALROG) && creature.get_level() > 44);
    return can_oppose_fire;
}

bool is_oppose_cold(CreatureEntity &creature)
{
    auto can_oppose_cold = creature.get_timed_effect(CreatureTimedEffect::OPPOSE_COLD) != 0;
    can_oppose_cold |= music_singing(creature, MUSIC_RESIST);
    can_oppose_cold |= CreatureClass(creature).samurai_stance_is(SamuraiStanceType::MUSOU);
    return can_oppose_cold;
}

bool is_oppose_pois(CreatureEntity &creature)
{
    CreatureClass pc(creature);
    auto can_oppose_pois = creature.get_timed_effect(CreatureTimedEffect::OPPOSE_POIS) != 0;
    can_oppose_pois |= music_singing(creature, MUSIC_RESIST);
    can_oppose_pois |= pc.samurai_stance_is(SamuraiStanceType::MUSOU);
    can_oppose_pois |= pc.has_poison_resistance();
    return can_oppose_pois;
}
