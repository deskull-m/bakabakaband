#pragma once

#include "locale/localized-string.h"
#include "player/player-personality-types.h"
#include "player/player-sex.h"
#include "system/angband.h"

struct player_personality {
    LocalizedString title; /* Type of personality */

    int16_t a_adj[6]; /* ersonality stat bonuses */

    int16_t a_dis; /* personality disarming */
    int16_t a_dev; /* personality magic devices */
    int16_t a_sav; /* personality saving throw */
    int16_t a_stl; /* personality stealth */
    int16_t a_srh; /* personality search ability */
    int16_t a_fos; /* personality search frequency */
    int16_t a_thn; /* personality combat (normal) */
    int16_t a_thb; /* personality combat (shooting) */

    int16_t a_mhp; /* Race hit-dice modifier */

    byte no; /* の */
    byte sex; /* seibetu seigen */

    /*!
     * @brief モンスターへ無作為に振るときの希少度 (小さいほど出やすい)
     * @details 抽選の重みは PERSONALITY_RARITY_WEIGHT_BASE / rarity (モンスター種族の出現テーブルと同じ換算)。
     * 0 は無作為には選ばれない (いかさま・無心)。プレイヤーの性格選択には影響しない。
     */
    byte rarity;
};

constexpr int PERSONALITY_RARITY_WEIGHT_BASE = 100;

extern const player_personality personality_info[MAX_PERSONALITIES];

bool is_personality_allowed_for_sex(const player_personality &personality, player_sex psex);
bool is_personality_allowed_for_sex(int personality_idx, player_sex psex);
int calc_personality_random_weight(const player_personality &personality);
// ap_ptr is now a member named 'personality' in PlayerType
