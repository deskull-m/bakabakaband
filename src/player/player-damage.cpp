/*!
 * @file player-damage.cpp
 * @brief プレイヤーへのダメージの処理
 */

#include "player/player-damage.h"
#include "autopick/autopick-pref-processor.h"
#include "avatar/avatar.h"
#include "blue-magic/blue-magic-checker.h"
#include "cmd-io/cmd-process-screen.h"
#include "core/asking-player.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "dungeon/quest.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/floor-object.h"
#include "floor/wild.h"
#include "game-option/birth-options.h"
#include "game-option/cheat-options.h"
#include "game-option/game-play-options.h"
#include "game-option/input-options.h"
#include "game-option/play-record-options.h"
#include "game-option/special-options.h"
#include "inventory/inventory-damage.h"
#include "inventory/inventory-slot-types.h"
#include "io/files-util.h"
#include "io/input-context.h"
#include "io/report.h"
#include "io/write-diary.h"
#include "main/music-definitions-table.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "market/arena-entry.h"
#include "mind/mind-mirror-master.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "mutation/mutation-flag-types.h"
#include "object-enchant/tr-types.h"
#include "object-hook/hook-armor.h"
#include "object/item-tester-hooker.h"
#include "object/object-broken.h"
#include "object/object-kind-hook.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/race-types.h"
#include "player-info/samurai-data-type.h"
#include "player/player-personality-types.h"
#include "player/player-status-flags.h"
#include "player/player-status-resist.h"
#include "player/player-status.h"
#include "player/race-info-table.h"
#include "player/special-defense-types.h"
#include "racial/racial-android.h"
#include "save/save.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "status/element-resistance.h"
#include "sv-definition/sv-junk-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/building-type-definition.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/inner-game-data.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/player-type-definition.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "term/z-rand.h"
#include "util/bit-flags-calculator.h"
#include "util/enum-converter.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "view/view-event.h"
#include "world/world.h"
#include <fmt/format.h>
#include <sstream>
#include <string>

using dam_func = int (*)(CreatureEntity &creature, int dam, std::string_view kb_str, bool aura);

/*!
 * @brief 酸攻撃による装備のAC劣化処理 /
 * Acid has hit the creature, attempt to affect some armor.
 * @param 酸を浴びたキャラクタへの参照ポインタ
 * @return 装備による軽減があったならTRUEを返す
 * @details
 * 免疫があったらそもそもこの関数は実行されない (確実に錆びない).
 * Note that the "base armor" of an object never changes.
 * If any armor is damaged (or resists), the creature takes less damage.
 */
static bool acid_minus_ac(CreatureEntity &creature)
{
    constexpr static auto candidates = {
        INVEN_MAIN_HAND,
        INVEN_SUB_HAND,
        INVEN_BODY,
        INVEN_OUTER,
        INVEN_ARMS,
        INVEN_HEAD,
        INVEN_FEET,
    };

    const auto slot = creature.resolve_armor_slot(rand_choice(candidates));
    auto &item = *creature.inventory[slot];
    if (!item.is_valid() || !item.is_protector()) {
        return false;
    }

    const auto item_name = describe_flavor(creature, item, OD_OMIT_PREFIX | OD_NAME_ONLY);
    const auto item_flags = item.get_flags();
    if (item.ac + item.to_a <= 0) {
        msg_print(_("{}は既にボロボロだ！", "Your {} is already fully corroded!"), item_name);
        return false;
    }

    if (item_flags.has(TR_IGNORE_ACID)) {
        msg_print(_("しかし{}には効果がなかった！", "Your {} is unaffected!"), item_name);
        return true;
    }

    msg_print(_("{}が酸で腐食した！", "Your {} is corroded!"), item_name);
    item.to_a--;
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::BONUS);
    dur.set_flag(SubWindowRedrawingFlag::PLAYER);
    calc_android_exp(creature);
    return true;
}

/*!
 * @brief 酸属性によるプレイヤー損害処理 /
 * Hurt the creature with Acid
 * @param creature 酸を浴びたクリーチャーへの参照
 * @param dam 基本ダメージ量
 * @param kb_str ダメージ原因記述
 * @param monspell 原因となったモンスター特殊攻撃ID
 * @param aura オーラよるダメージが原因ならばTRUE
 * @return 修正HPダメージ量
 * @details 酸オーラは存在しないが関数ポインタのために引数だけは用意している
 */
int acid_dam(CreatureEntity &creature, int dam, std::string_view kb_str, bool aura)
{
    int inv = (dam < 30) ? 1 : (dam < 60) ? 2
                                          : 3;
    bool double_resist = is_oppose_acid(creature);
    dam = dam * calc_acid_damage_rate(creature) / 100;
    if (dam <= 0) {
        return 0;
    }

    if (aura || !check_multishadow(creature)) {
        if ((!(double_resist || creature.has_resist_acid())) && one_in_(CHANCE_ABILITY_SCORE_DECREASE)) {
            (void)do_dec_stat(creature, A_CHR);
        }

        if (acid_minus_ac(creature)) {
            dam = (dam + 1) / 2;
        }
    }

    int get_damage = take_hit(creature, aura ? DAMAGE_NOESCAPE : DAMAGE_ATTACK, dam, kb_str);
    if (!aura && !(double_resist && creature.has_resist_acid())) {
        inventory_damage(creature, BreakerAcid(), inv);
    }

    return get_damage;
}

/*!
 * @brief 電撃属性によるプレイヤー損害処理 /
 * Hurt the creature with electricity
 * @param creature 電撃を浴びたクリーチャーへの参照
 * @param dam 基本ダメージ量
 * @param kb_str ダメージ原因記述
 * @param monspell 原因となったモンスター特殊攻撃ID
 * @param aura オーラよるダメージが原因ならばTRUE
 * @return 修正HPダメージ量
 */
int elec_dam(CreatureEntity &creature, int dam, std::string_view kb_str, bool aura)
{
    int inv = (dam < 30) ? 1 : (dam < 60) ? 2
                                          : 3;
    bool double_resist = is_oppose_elec(creature);

    dam = dam * calc_elec_damage_rate(creature) / 100;

    if (dam <= 0) {
        return 0;
    }

    if (aura || !check_multishadow(creature)) {
        if ((!(double_resist || creature.has_resist_elec())) && one_in_(CHANCE_ABILITY_SCORE_DECREASE)) {
            (void)do_dec_stat(creature, A_DEX);
        }
    }

    int get_damage = take_hit(creature, aura ? DAMAGE_NOESCAPE : DAMAGE_ATTACK, dam, kb_str);
    if (!aura && !(double_resist && creature.has_resist_elec())) {
        inventory_damage(creature, BreakerElec(), inv);
    }

    return get_damage;
}

/*!
 * @brief 火炎属性によるプレイヤー損害処理 /
 * Hurt the creature with Fire
 * @param creature 火炎を浴びたクリーチャーへの参照
 * @param dam 基本ダメージ量
 * @param kb_str ダメージ原因記述
 * @param monspell 原因となったモンスター特殊攻撃ID
 * @param aura オーラよるダメージが原因ならばTRUE
 * @return 修正HPダメージ量
 */
int fire_dam(CreatureEntity &creature, int dam, std::string_view kb_str, bool aura)
{
    int inv = (dam < 30) ? 1 : (dam < 60) ? 2
                                          : 3;
    bool double_resist = is_oppose_fire(creature);

    /* Totally immune */
    if (creature.has_immune_fire() || (dam <= 0)) {
        return 0;
    }

    dam = dam * calc_fire_damage_rate(creature) / 100;
    if (aura || !check_multishadow(creature)) {
        if ((!(double_resist || creature.has_resist_fire())) && one_in_(CHANCE_ABILITY_SCORE_DECREASE)) {
            (void)do_dec_stat(creature, A_STR);
        }
    }

    int get_damage = take_hit(creature, aura ? DAMAGE_NOESCAPE : DAMAGE_ATTACK, dam, kb_str);
    if (!aura && !(double_resist && creature.has_resist_fire())) {
        inventory_damage(creature, BreakerFire(), inv);
    }

    return get_damage;
}

/*!
 * @brief 冷気属性によるプレイヤー損害処理 /
 * Hurt the creature with Cold
 * @param creature 冷気を浴びたクリーチャーへの参照
 * @param dam 基本ダメージ量
 * @param kb_str ダメージ原因記述
 * @param monspell 原因となったモンスター特殊攻撃ID
 * @param aura オーラよるダメージが原因ならばTRUE
 * @return 修正HPダメージ量
 */
int cold_dam(CreatureEntity &creature, int dam, std::string_view kb_str, bool aura)
{
    int inv = (dam < 30) ? 1 : (dam < 60) ? 2
                                          : 3;
    bool double_resist = is_oppose_cold(creature);
    if (creature.has_immune_cold() || (dam <= 0)) {
        return 0;
    }

    dam = dam * calc_cold_damage_rate(creature) / 100;
    if (aura || !check_multishadow(creature)) {
        if ((!(double_resist || creature.has_resist_cold())) && one_in_(CHANCE_ABILITY_SCORE_DECREASE)) {
            (void)do_dec_stat(creature, A_STR);
        }
    }

    int get_damage = take_hit(creature, aura ? DAMAGE_NOESCAPE : DAMAGE_ATTACK, dam, kb_str);
    if (!aura && !(double_resist && creature.has_resist_cold())) {
        inventory_damage(creature, BreakerCold(), inv);
    }

    return get_damage;
}

/*!
 * @brief 汚物(糞)属性によるプレイヤー損害処理
 * Hurt the creature with filth (feces)
 * @param creature 汚物を浴びたクリーチャーへの参照
 * @param dam 基本ダメージ量
 * @param kb_str ダメージ原因記述
 * @param aura オーラよるダメージが原因ならばTRUE
 * @return 修正HPダメージ量
 * @details 毒耐性でダメージを軽減し、耐性が無ければ一定確率で毒状態を付与する。
 */
int dirt_dam(CreatureEntity &creature, int dam, std::string_view kb_str, bool aura)
{
    bool double_resist = is_oppose_pois(creature);
    dam = dam * calc_pois_damage_rate(creature) / 100;
    if (dam <= 0) {
        return 0;
    }

    int get_damage = take_hit(creature, aura ? DAMAGE_NOESCAPE : DAMAGE_ATTACK, dam, kb_str);
    if ((aura || !check_multishadow(creature)) && !(double_resist || creature.has_resist_pois())) {
        (void)BadStatusSetter(creature).mod_poison(randint1(dam) + 1);
    }

    return get_damage;
}

/*!
 * @brief プレイヤーの死亡時強制セーブ処理
 * @param creature クリーチャーへの参照
 */
static void death_save(CreatureEntity &creature)
{
    if (!cheat_save && !save_player(creature, SaveType::CLOSE_GAME)) {
        msg_print(_("セーブ失敗！", "death save failed!"));
    }
}

/*
 * Decreases players hit points and sets death flag if necessary
 *
 * Invulnerability needs to be changed into a "shield"
 *
 * Hack -- this function allows the user to save (or quit)
 * the game when he dies, since the "You die." message is shown before
 * setting the creature to "dead".
 */
int take_hit(CreatureEntity &creature, int damage_type, int damage, std::string_view hit_from, MonraceId killer_monrace_id)
{
    const auto old_chp = creature.hp;
    const auto hp_warning_threshold = (creature.maxhp * hitpoint_warn / 10);
    if (creature.is_dead()) {
        return 0;
    }

    if (creature.is_sutemi()) {
        damage *= 2;
    }

    if (CreatureClass(creature).samurai_stance_is(SamuraiStanceType::IAI)) {
        damage += (damage + 4) / 5;
    }

    if (damage_type != DAMAGE_USELIFE) {
        disturb(creature, true, true);
        if (auto_more) {
            creature.set_now_damaged(true);
        }
    }

    // 防御（無敵・分身・幽体化・無想の構え）による軽減を仮想メソッド経由で処理
    if (creature.calc_damage_reduction(damage, damage_type)) {
        return 0;
    }

    // HP にダメージを適用（dealt_damage 蓄積を含む）
    // DAMAGE_GENO / USELIFE / LOSELIFE は特別扱いのためヘルパーを使わずインラインで処理
    if (damage_type == DAMAGE_USELIFE || damage_type == DAMAGE_LOSELIFE) {
        creature.hp -= damage;
        if (creature.hp < -9999) {
            creature.hp = -9999;
        }
        if (damage > 0) {
            notify_view_damage(creature, damage);
        }
    } else if (damage_type == DAMAGE_GENO) {
        creature.hp -= damage;
        if (creature.hp < -9999) {
            creature.hp = -9999;
        }
        if (creature.hp < 0) {
            damage += creature.hp;
            creature.hp = 0;
        }
        if (damage > 0) {
            notify_view_damage(creature, damage);
            creature.on_take_hit(damage);
        }
    } else {
        creature.apply_raw_damage(damage);
    }

    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(MainWindowRedrawingFlag::HP);
    if (damage_type != DAMAGE_GENO && creature.hp == 0) {
        chg_virtue(creature, Virtue::SACRIFICE, 1);
        chg_virtue(creature, Virtue::CHANCE, 2);
    }

    const auto &floor = *creature.get_floor();
    auto &world = AngbandWorld::get_instance();
    if (creature.hp < 0 && !cheat_immortal) {
        creature.killer_monrace_id = killer_monrace_id;
        notify_view_death(creature);
        creature.on_death(hit_from);
        return damage;
    }

    handle_stuff(creature);
    if (creature.hp < hp_warning_threshold) {
        if (old_chp > hp_warning_threshold) {
            bell();
        }

        sound(SoundKind::WARN);
        if (record_danger && (old_chp > hp_warning_threshold)) {
            if (creature.is_hallucinated() && damage_type == DAMAGE_ATTACK) {
                hit_from = _("何か", "something");
            }

            std::stringstream ss;
            ss << _(hit_from, "was in a critical situation because of ");
            ss << _("によってピンチに陥った。", hit_from);
            ss << _("", ".");
            exe_write_diary(floor, DiaryKind::DESCRIPTION, 0, ss.str());
        }

        if (auto_more) {
            creature.set_now_damaged(true);
        }

        msg_print(_("*** 警告:低ヒット・ポイント！ ***", "*** LOW HITPOINT WARNING! ***"));
        msg_erase();
        flush();
    }

    if ((damage_type != DAMAGE_USELIFE) && (damage_type != DAMAGE_LOSELIFE)) {
        PlayerDancer(creature).on_damaged(damage);
    }

    if (world.is_wild_mode() && !creature.is_leaving() && (creature.hp < std::max(hp_warning_threshold, creature.maxhp / 5))) {
        change_wild_mode(creature, false);
    }

    return damage;
}

/*!
 * @brief プレイヤーがダメージを受けた際の dealt_damage 蓄積処理
 * @param damage 受けたダメージ量
 */
void PlayerType::on_take_hit(int damage)
{
    this->add_dealt_damage(damage);
    if (this->get_dealt_damage() > 999999999) {
        this->set_dealt_damage(999999999);
    }
}

/*!
 * @brief プレイヤーの防御による被ダメージ軽減処理
 * @param damage 元のダメージ量（参照渡し。関数内で軽減後の値に書き換えられる）
 * @param damage_type ダメージ種別
 * @return true ならダメージが完全吸収された（呼び出し元は以降の処理をスキップすべき）
 * @details
 * 無敵バリア・分身・幽体化・無想の構えによるダメージ軽減を処理する。
 * DAMAGE_USELIFE / DAMAGE_LOSELIFE はスキップする。
 * ロジックは従来 take_hit() 内にインライン展開されていたものを抽出。
 */
bool PlayerType::calc_damage_reduction(int &damage, int damage_type)
{
    if ((damage_type == DAMAGE_USELIFE) || (damage_type == DAMAGE_LOSELIFE)) {
        return false;
    }

    if (this->is_invulnerable() && (damage < 9000)) {
        if (damage_type == DAMAGE_FORCE) {
            msg_print(_("バリアが切り裂かれた！", "The attack cuts your shield of invulnerability open!"));
        } else if (one_in_(PENETRATE_INVULNERABILITY)) {
            msg_print(_("無敵のバリアを破って攻撃された！", "The attack penetrates your shield of invulnerability!"));
        } else {
            return true;
        }
    }

    if (check_multishadow(*this)) {
        if (damage_type == DAMAGE_FORCE) {
            msg_print(_("幻影もろとも体が切り裂かれた！", "The attack hits Shadow together with you!"));
        } else if (damage_type == DAMAGE_ATTACK) {
            msg_print(_("攻撃は幻影に命中し、あなたには届かなかった。", "The attack hits Shadow, but you are unharmed!"));
            return true;
        }
    }

    if (this->get_timed_effect(CreatureTimedEffect::WRAITH_FORM)) {
        if (damage_type == DAMAGE_FORCE) {
            msg_print(_("半物質の体が切り裂かれた！", "The attack cuts through your ethereal body!"));
        } else {
            damage /= 2;
            if ((damage == 0) && one_in_(2)) {
                damage = 1;
            }
        }
    }

    if (CreatureClass(*this).samurai_stance_is(SamuraiStanceType::MUSOU)) {
        damage /= 2;
        if ((damage == 0) && one_in_(2)) {
            damage = 1;
        }
    }

    return false;
}

/*!
 * @brief プレイヤー死亡時の処理（take_hit の死亡コードを抽出）
 * @param cause 死亡原因の文字列（hit_from に相当）
 * @details 呼び出し前に this->killer_monrace_id を設定しておくこと
 */
void PlayerType::on_death(std::string_view cause)
{
    const auto is_android = CreatureRace(this).equals(PlayerRaceType::ANDROID);
    sound(SoundKind::DEATH);
    chg_virtue(*this, Virtue::SACRIFICE, 10);
    handle_stuff(*this);
    this->set_leaving(true);
    this->is_dead_ = true;

    const auto &floor = *this->get_floor();
    auto &world = AngbandWorld::get_instance();
    if (floor.inside_arena) {
        auto &entries = ArenaEntryList::get_instance();
        entries.set_defeated_entry();
        const auto &m_name = entries.get_monrace().name;
        msg_print(_("あなたは{}の前に敗れ去った。", "You are beaten by {}."), m_name);
        msg_erase();
        if (record_arena) {
            exe_write_diary(floor, DiaryKind::ARENA, 0, m_name);
        }

        death_save(*this);
        return;
    }

    const auto q_idx = floor.get_quest_id();
    const auto is_seppuku = cause == "Seppuku";
    const auto is_seppuku_by_won = world.total_winner && is_seppuku;
    play_music(TerminalRequest::MUSIC_BASIC, MUSIC_BASIC_GAMEOVER);

#ifdef WORLD_SCORE
    capture_screen_dump(*this);
#endif
    auto hit_from = cause;
    if (is_seppuku) {
        this->died_from = hit_from;
        if (!is_seppuku_by_won) {
            this->died_from = _("切腹", "Seppuku");
        }
    } else {
        const auto is_hallucinated = this->is_hallucinated();
        auto paralysis_state = "";
        if (this->is_paralyzed()) {
            paralysis_state = this->has_free_act() ? _("彫像状態で", " while being the statue") : _("麻痺状態で", " while paralyzed");
        }

        const auto hallucintion_state = is_hallucinated ? _("幻覚に歪んだ", "hallucinatingly distorted ") : "";
#ifdef JP
#else
        if (is_hallucinated) {
            for (const std::string_view prefix : { "a ", "A ", "an ", "An ", "the ", "The " }) {
                if (hit_from.starts_with(prefix)) {
                    hit_from.remove_prefix(prefix.length());
                    break;
                }
            }
        }
#endif
        this->died_from = fmt::format(_("{0}{1}{2}", "{1}{2}{0}"), paralysis_state, hallucintion_state, hit_from);
    }

    world.total_winner = false;
    if (is_seppuku_by_won) {
        InnerGameData::get_instance().add_retired_class(this->pclass);
        exe_write_diary(floor, DiaryKind::DESCRIPTION, 0, _("勝利の後切腹した。", "committed seppuku after the winning."));
    } else {
        std::string place;
        if (floor.inside_arena) {
            place = _("アリーナ", "in the Arena");
        } else if (!floor.is_underground()) {
            place = _("地上", "on the surface");
        } else if (inside_quest(q_idx) && (QuestType::is_fixed(q_idx) && (q_idx != QuestId::MELKO))) {
            place = _("クエスト", "in a quest");
        } else {
            place = fmt::format(_("{}階", "on level {}"), floor.dun_level);
        }

        const auto note = fmt::format(_("{0}で{1}に殺されて飽きた。", "Tired of killed by {1} {0}."), place, this->died_from);
        exe_write_diary(floor, DiaryKind::DESCRIPTION, 0, note);
    }

    this->death_count++;

    // 死亡履歴を記録
    DeathRecord death_record;
    death_record.game_turn = world.game_turn;
    const auto [day, hour, min] = world.extract_date_time(this->prace);
    death_record.day = static_cast<int16_t>(day);
    death_record.hour = static_cast<int16_t>(hour);
    death_record.min = static_cast<int16_t>(min);
    death_record.player_level = this->get_level();
    death_record.cause = this->died_from;
    death_record.killer_monrace_id = this->killer_monrace_id;
    this->death_history.push_back(death_record);

    // インシデントに死亡回数を記録
    this->plus_incident_tree("DEAD", 1);

    // モンスターに殺された場合はDEAD/(ID)を記録
    if (this->killer_monrace_id != MonraceId::PLAYER && this->killer_monrace_id != static_cast<MonraceId>(0)) {
        const std::string death_key = "DEAD/" + std::to_string(enum2i(this->killer_monrace_id));
        this->plus_incident_tree(death_key, 1);
    }

    // クエスト中に死亡した場合、クエストを失敗状態にする
    if (!is_seppuku_by_won && inside_quest(q_idx)) {
        auto &quests = QuestList::get_instance();
        auto &quest = quests.get_quest(q_idx);
        if (quest.status == QuestStatusType::TAKEN) {
            record_quest_final_status(&quest, this->get_level(), QuestStatusType::FAILED);
            if (quest.type == QuestKindType::RANDOM) {
                if (record_rand_quest) {
                    exe_write_diary_quest(*this, DiaryKind::RAND_QUEST_F, q_idx);
                }
            } else {
                if (record_fix_quest) {
                    exe_write_diary_quest(*this, DiaryKind::FIX_QUEST_F, q_idx);
                }
            }
        }
    }

    exe_write_diary(floor, DiaryKind::GAMESTART, 1, _("-------- ゲームオーバー --------", "--------   Game  Over   --------"));
    exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, "\n\n\n\n");
    death_save(*this);
    flush();
    if (input_check_strict(*this, _("画面を保存しますか？", "Dump the screen? "), UserCheck::NO_HISTORY)) {
        do_cmd_save_screen(*this);
    }

    flush();
    this->last_message = "";
    if (!last_words) {
#ifdef JP
        msg_print("あなたは{}ました。", is_android ? "壊れ" : "死に");
#else
        msg_print(is_android ? "You are broken." : "You die.");
#endif
        msg_erase();
        return;
    }

    tl::optional<std::string> death_message_opt;
    if (is_seppuku_by_won) {
        death_message_opt = get_random_line(_("seppuku_j.txt", "seppuku.txt"), 0);
    } else {
        death_message_opt = get_random_line(_("death_j.txt", "death.txt"), 0);
    }

    auto &death_message = *death_message_opt;
    constexpr auto max_last_words = 1024;
    const auto prompt = is_seppuku_by_won ? _("辞世の句: ", "Haiku: ") : _("断末魔の叫び: ", "Last words: ");
    while (true) {
        const auto input_last_words = input_string(prompt, max_last_words, death_message);
        if (!input_last_words) {
            continue;
        }

        if (input_check_strict(*this, _("よろしいですか？", "Are you sure? "), UserCheck::NO_HISTORY)) {
            death_message = *input_last_words;
            break;
        }
    }

    if (death_message.empty()) {
#ifdef JP
        death_message = fmt::format("あなたは{}ました。", is_android ? "壊れ" : "死に");
#else
        death_message = is_android ? "You are broken." : "You die.";
#endif
    } else {
        this->last_message = death_message;
    }

#ifdef JP
    if (!is_seppuku_by_won) {
        msg_print(death_message);
        return;
    }

    const auto w = game_term->wid;
    const auto h = game_term->hgt;
    constexpr std::array<Pos2D, 9> msg_positions = { { { 3, 5 }, { 4, 7 }, { 5, 9 }, { 4, 12 }, { 5, 14 }, { 4, 17 }, { 5, 19 }, { 6, 21 }, { 4, 23 } } };
    term_clear();

    /* 桜散る */
    auto &rng = get_external_rng();
    for (auto i = 0; i < 40; i++) {
        // 変数名に x / y を使うと CreatureEntity の同名メンバを隠し MSVC が C4458 を出す。
        // また Pos2D にまとめると引数の評価順が未規定に戻るため、2 文のまま扱う。
        const auto petal_x = randint0(rng, w / 2) * 2;
        const auto petal_y = randint0(rng, h);
        term_putstr(petal_x, petal_y, 2, TERM_VIOLET, "υ");
    }

    constexpr std::string_view open_quote = "「";
    auto str = death_message.data();
    if (death_message.starts_with(open_quote)) {
        str += open_quote.length();
    }

    auto *str2 = angband_strstr(str, "」");
    if (str2 != nullptr) {
        *str2 = '\0';
    }

    // 残りが空になったら終わる (括弧の中が空の句は最初から空なので何も書かない)
    auto i = 0;
    while ((i < 9) && (*str != '\0')) {
        str2 = angband_strstr(str, " ");
        size_t len = (str2 == nullptr) ? strlen(str) : str2 - str;
        if (len != 0) {
            term_putstr_v(w * 3 / 4 - 2 - msg_positions[i].x * 2, msg_positions[i].y, TERM_WHITE, { str, len });
            i++;
        }

        if (str2 == nullptr) {
            break;
        }

        str = str2 + 1;
    }

    term_putstr(w - 1, h - 1, 1, TERM_WHITE, " ");
    flush();
#ifdef WORLD_SCORE
    capture_screen_dump(*this);
#endif
    // 辞世の句などを画面に表示しただけで、プロンプトは表示していない
    (void)input_key_with_context(InputKind::ANY_KEY, "");
    return;
#else
    msg_print(death_message);
    return;
#endif
}

/*!
 * @brief 属性に応じた敵オーラによるプレイヤーのダメージ処理
 * @param m_ptr オーラを持つモンスターの構造体参照ポインタ
 * @param immune ダメージを回避できる免疫フラグ
 * @param flags_offset オーラフラグ配列の参照オフセット
 * @param r_flags_offset モンスターの耐性配列の参照オフセット
 * @param aura_flag オーラフラグ配列
 * @param dam_func ダメージ処理を行う関数の参照ポインタ
 * @param message オーラダメージを受けた際のメッセージ
 */
/*!
 * @brief オーラ属性に対応する突然変異をソースが持つか [提案C5]
 * @details FIRE_BODY→火オーラ / ELEC_TOUC→電オーラ。COLD オーラに対応する突然変異は無い。
 * opt-in (JSON "mutations") 個体のみ true。プレイヤー・非対応では false。
 */
static bool source_has_aura_by_mutation(const CreatureEntity &source, MonsterAuraType aura_flag)
{
    switch (aura_flag) {
    case MonsterAuraType::FIRE:
        return source.has_mutation(PlayerMutationType::FIRE_BODY);
    case MonsterAuraType::ELEC:
        return source.has_mutation(PlayerMutationType::ELEC_TOUC);
    default:
        return false;
    }
}

static void process_aura_damage(const CreatureEntity &source, CreatureEntity &creature, bool immune, MonsterAuraType aura_flag, dam_func dam_func, concptr message)
{
    const auto &monrace = source.get_monrace();
    const auto has_native_aura = monrace.aura_flags.has(aura_flag);
    // [提案C5] FIRE_BODY→火オーラ / ELEC_TOUC→電オーラ 突然変異も native オーラと同様に反撃 (opt-in・既定OFF)
    if ((!has_native_aura && !source_has_aura_by_mutation(source, aura_flag)) || immune) {
        return;
    }

    int aura_damage = Dice::roll(1 + (monrace.level / 26), 1 + (monrace.level / 17));
    msg_print(message);
    (*dam_func)(creature, aura_damage, monster_desc(creature, source, MD_WRONGDOER_NAME).data(), true);
    // 種族由来 (native) オーラのみ思い出フラグを記録する (mutation 由来は monrace 固有でないため記録しない)
    if (has_native_aura && is_original_ap_and_seen(creature, source)) {
        // 思い出 (既知のオーラ) への記録は定義の改変なので可変の定義を取り直す
        MonraceList::get_instance().get_monrace(source.get_r_idx()).get_known_auras().set(aura_flag);
    }

    handle_stuff(creature);
}

/*!
 * @brief 敵オーラによるプレイヤーのダメージ処理
 * @param source オーラを持つモンスターへの参照
 * @param creature ダメージを受けるクリーチャーへの参照
 */
void touch_zap_player(const CreatureEntity &source, CreatureEntity &creature)
{
    constexpr auto fire_mes = _("突然とても熱くなった！", "You are suddenly very hot!");
    constexpr auto cold_mes = _("突然とても寒くなった！", "You are suddenly very cold!");
    constexpr auto elec_mes = _("電撃をくらった！", "You get zapped!");
    constexpr auto dirt_mes = _("汚物にまみれた！", "You are covered with filth!");
    process_aura_damage(source, creature, creature.has_immune_fire() != 0, MonsterAuraType::FIRE, fire_dam, fire_mes);
    process_aura_damage(source, creature, creature.has_immune_cold() != 0, MonsterAuraType::COLD, cold_dam, cold_mes);
    process_aura_damage(source, creature, creature.has_immune_elec() != 0, MonsterAuraType::ELEC, elec_dam, elec_mes);
    process_aura_damage(source, creature, false, MonsterAuraType::DIRT, dirt_dam, dirt_mes);
}

/*!
 * @brief プレイヤーの脱糞処理
 * @param creature クリーチャーへの参照
 */
void player_defecate(CreatureEntity &creature)
{
    auto &baseitems = BaseitemList::get_instance();
    ItemEntity item;
    disturb(creature, false, true);
    msg_print(_("ブッチッパ！", "BRUUUUP! Oops."));
    msg_erase();
    item.generate(baseitems.lookup_baseitem_id({ ItemKindType::JUNK, SV_JUNK_FECES }));
    (void)drop_near(creature, item, creature.get_position());

    // 脱糞した数をインシデントに記録
    creature.plus_incident_tree("DEFECATE", 1);
}
