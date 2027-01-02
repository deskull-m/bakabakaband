/*!
 * @file monster-attack-player.h
 * @brief モンスターからプレイヤーへの直接攻撃処理
 */

#pragma once

#include "system/angband.h"
#include "util/dice.h"

enum class RaceBlowEffectType;
enum class RaceBlowMethodType;
class CreatureEntity;
class MonraceRecord;
class SpellHex;
class ItemEntity;
class MonsterAttackPlayer {
public:
    MonsterAttackPlayer(CreatureEntity &creature, short m_idx);
#ifdef JP
    int abbreviate = 0; // 2回目以降の省略表現フラグ.
#endif
    short m_idx;
    CreatureEntity *m_ptr;
    RaceBlowMethodType method;
    RaceBlowEffectType effect;
    bool do_silly_attack;
    concptr act = nullptr;
    bool do_cut = false;
    bool do_stun = false;
    bool touched = false;
    bool explode = false;
    DEPTH rlev = 0;
    GAME_TEXT m_name[MAX_NLEN]{};
    Dice damage_dice{};
    ItemEntity *o_ptr = nullptr;
    bool obvious = false;
    int damage = 0; //!< 今処理している打撃のダメージ
    bool blinked = false;
    int total_damage = 0; //!< この攻撃でプレイヤーが受けたダメージの累計
    GAME_TEXT ddesc[MAX_MONSTER_NAME]{};
    ARMOUR_CLASS ac = 0;
    bool alive = true;
    bool fear = false;
    short weapon_slot_for_blow = -1; //!< [フェーズ B-2 二刀流] 当該打撃で使用する武器スロット (-1 = 武器なし)
    bool do_quake = false; //!< [B-2b5] 地震武器による地震を全打撃終了後に起こすか

    void make_attack_normal();
    void reduce_damage();

private:
    CreatureEntity *creature_ptr;

    static int stat_value(const int raw);
    bool check_no_blow();
    bool attack_afterimage();
    bool process_monster_blows();
    bool check_monster_continuous_attack();
    bool process_monster_attack_hit();
    bool effect_protecion_from_evil();
    void describe_silly_attacks();
    void describe_weapon_attack();
    void select_cut_stun();
    void calc_player_cut();
    void process_player_stun();
    void monster_explode();
    void process_monster_attack_evasion();
    void describe_attack_evasion();
    void gain_armor_exp();
    void gain_evasion_exp();
    void increase_blow_type_seen(const int ap_cnt);
    void postprocess_monster_blows(MonraceRecord &record);
    void process_thief_teleport(const SpellHex &spell_hex);
    void process_sadist_reaction();
};
