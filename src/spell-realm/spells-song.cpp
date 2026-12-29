#include "spell-realm/spells-song.h"
#include "action/travel-execution.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "game-option/disturbance-options.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "player-base/player-class.h"
#include "player-info/bard-data-type.h"
#include "player/attack-defense-types.h"
#include "player/player-realm.h"
#include "player/player-skill.h"
#include "realm/realm-song-numbers.h"
#include "spell/magic-type.h"
#include "spell/spell-info.h"
#include "spell/spells-execution.h"
#include "status/action-setter.h"
#include "status/status-change-notice.h"
#include "status/timed-effect-setter.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include "system/deferred-update-requests.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "util/bit-flags-calculator.h"
#include "view/display-messages.h"

/*!
 * @brief プレイヤーの歌に関する継続処理
 */
void check_music(CreatureEntity &creature)
{
    if (!CreatureClass(creature).equals(PlayerClassType::BARD)) {
        return;
    }

    auto interupting_song_effect = get_interrupting_song_effect(creature);
    if ((get_singing_song_effect(creature) == 0) && (interupting_song_effect == 0)) {
        return;
    }

    if (creature.has_anti_magic() || creature.get_floor()->has_terrain_characteristics(creature.get_position(), TerrainCharacteristics::ANTI_MAGIC)) {
        stop_singing(creature);
        return;
    }

    const auto spell_id = get_singing_song_id(creature);
    const auto &spell = PlayerRealm::get_spell_info(RealmType::MUSIC, spell_id);

    MANA_POINT need_mana = mod_need_mana(creature, spell.smana, spell_id, RealmType::MUSIC);
    uint32_t need_mana_frac = 0;

    s64b_rshift(&need_mana, &need_mana_frac, 1);
    if (s64b_cmp(creature.get_current_mp(), creature.current_mp_frac, need_mana, need_mana_frac) < 0) {
        stop_singing(creature);
        return;
    }

    creature.sub_current_mp_with_frac(need_mana, need_mana_frac);
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(MainWindowRedrawingFlag::MP);
    if (interupting_song_effect != 0) {
        set_singing_song_effect(creature, interupting_song_effect);
        set_interrupting_song_effect(creature, MUSIC_NONE);
        msg_print(_("歌を再開した。", "You resume singing."));
        creature.set_action(ACTION_SING);
        dur.request_monster_update_and_map_redrawing();
        dur.request_bonus_and_max_hp_recalculation();
        static constexpr auto flags_mwrf = {
            MainWindowRedrawingFlag::TIMED_EFFECT,
            MainWindowRedrawingFlag::ACTION,
        };
        dur.set_flags(flags_mwrf);
    }

    PlayerSkill(creature).gain_continuous_spell_skill_exp(RealmType::MUSIC, spell_id);
    exe_spell(creature, RealmType::MUSIC, spell_id, SpellProcessType::CONTNUATION);
}

/*!
 * @brief 隠遁の歌の継続時間をセットする / Set "tim_stealth", notice observable changes
 * @param v 継続時間
 * @param do_dec 現在の継続時間より長い値のみ上書きする
 * @return ステータスに影響を及ぼす変化があった場合TRUEを返す。
 */
bool set_tim_stealth(CreatureEntity &creature, TIME_EFFECT v, bool do_dec)
{
    static constexpr TimedEffectSetting setting{
        .effect = CreatureTimedEffect::TIM_STEALTH,
        .start_message = _("足音が小さくなった！", "You begin to walk silently!"),
        .end_message = _("足音が大きくなった。", "You no longer walk silently."),
        .can_notice_start = [](CreatureEntity &creature) { return !creature.is_time_limit_stealth(); },
        .can_notice_end = [](CreatureEntity &creature) { return !music_singing(creature, MUSIC_STEALTH); },
    };
    return set_timed_effect_duration(creature, setting, v, do_dec);
}

/*!
 * @brief 歌の停止を処理する / Stop singing if the creature is a Bard
 */
void stop_singing(CreatureEntity &creature)
{
    if (!CreatureClass(creature).equals(PlayerClassType::BARD)) {
        return;
    }

    if (get_interrupting_song_effect(creature) != 0) {
        set_interrupting_song_effect(creature, MUSIC_NONE);
        return;
    }

    if (get_singing_song_effect(creature) == 0) {
        return;
    }

    if (creature.get_action() == ACTION_SING) {
        set_action(creature, ACTION_NONE);
    }

    (void)exe_spell(creature, RealmType::MUSIC, get_singing_song_id(creature), SpellProcessType::STOP);
    set_singing_song_effect(creature, MUSIC_NONE);
    set_singing_song_id(creature, 0);
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::BONUS);
    dur.set_flag(MainWindowRedrawingFlag::TIMED_EFFECT);
}

bool music_singing(CreatureEntity &creature, int music_songs)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    return bird_data && (bird_data->singing_song == music_songs);
}

bool music_singing_any(CreatureEntity &creature)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    return bird_data && (bird_data->singing_song != MUSIC_NONE);
}

int32_t get_singing_song_effect(CreatureEntity &creature)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return 0;
    }

    return bird_data->singing_song;
}

void set_singing_song_effect(CreatureEntity &creature, const int32_t magic_num)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return;
    }

    bird_data->singing_song = i2enum<realm_song_type>(magic_num);
}

int32_t get_interrupting_song_effect(CreatureEntity &creature)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return 0;
    }

    return bird_data->interrputing_song;
}

void set_interrupting_song_effect(CreatureEntity &creature, const int32_t magic_num)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return;
    }

    bird_data->interrputing_song = i2enum<realm_song_type>(magic_num);
}

int32_t get_singing_count(CreatureEntity &creature)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return 0;
    }

    return bird_data->singing_duration;
}

void set_singing_count(CreatureEntity &creature, const int32_t magic_num)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return;
    }

    bird_data->singing_duration = magic_num;
}

byte get_singing_song_id(CreatureEntity &creature)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return 0;
    }

    return bird_data->singing_song_spell_idx;
}

void set_singing_song_id(CreatureEntity &creature, const byte magic_num)
{
    auto bird_data = CreatureClass(creature).get_specific_data<bard_data_type>();
    if (!bird_data) {
        return;
    }

    bird_data->singing_song_spell_idx = magic_num;
}
