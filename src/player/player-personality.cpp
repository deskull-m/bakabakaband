#include "player/player-personality.h"
#include "mutation/mutation-flag-types.h"
#include "object-enchant/trc-types.h"
#include <algorithm>

/*!
 * @brief 性格情報 /
 * Player Character
 */
const player_personality personality_info[MAX_PERSONALITIES] = {
    { { "ふつう", "Ordinary" },
        { 0, 0, 0, 0, 0, 0 },
        0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 0, 1 },

    { { "ちからじまん", "Mighty" },
        { 2, -2, -1, 0, 1, 0 },
        -5, -5, -3, -1, -2, -2, 10, 0,
        1, 1, 0, 2 },

    { { "きれもの", "Shrewd" },
        { -2, 2, 0, 1, -1, -1 },
        3, 8, 2, 0, -2, 5, -8, -5,
        -1, 1, 0, 2 },

    { { "しあわせもの", "Pious" },
        { 0, -1, 2, -1, 0, 1 },
        -5, 2, 4, -1, 3, -2, -3, -6,
        0, 1, 0, 2 },

    { { "すばしっこい", "Nimble" },
        { -1, 1, -1, 2, -1, -1 },
        7, 2, -1, 1, 5, 5, 0, 10,
        0, 0, 0, 2 },

    { { "いのちしらず", "Fearless" },
        { 2, 1, 1, -1, -1, 0 },
        -5, 5, -2, 0, 2, -2, 10, 10,
        -1, 1, 0, 2 },

    { { "コンバット", "Combat" },
        { 1, -1, -2, 2, 0, 1 },
        -2, -3, -3, 0, -1, 2, 5, 5,
        0, 0, 0, 2 },

    { { "なまけもの", "Lazy" },
        { -2, -2, -2, -2, -2, -2 },
        -5, -5, -3, -1, -4, -2, -8, -8,
        -1, 1, 0, 2 },

    { { "セクシーギャル", "Sexy" },
        { 1, 1, 1, 1, 1, 3 },
        10, 5, 3, 0, 4, 2, 10, 10,
        0, 1, 1, 5 },

    { { "ラッキーマン", "Lucky" },
        { -2, -2, -2, -2, -2, 2 },
        10, 7, 3, 2, 10, 8, 15, 15,
        0, 1, 2, 5 },

    { { "がまんづよい", "Patient" },
        { -1, -1, 1, -2, 2, 0 },
        -5, -3, 3, 1, 0, -3, -6, -6,
        1, 0, 0, 2 },

    { { "いかさま", "Munchkin" },
        { 10, 10, 10, 10, 10, 10 },
        20, 40, 30, 10, 40, 40, 80, 80,
        15, 1, 0, 0 },

    { { "チャージマン", "Chargeman" },
        { 2, -2, -2, 0, 1, -2 },
        -7, 7, -5, -1, -2, -4, 15, 20,
        -1, 0, 0, 10 },

    { { "タフな", "The Tough" },
        { 1, -2, -2, 2, 3, -1 },
        -5, -5, -3, -1, -2, -3, 15, 0,
        1, 0, 0, 3 },

    { { "寿司を食べないと死ぬ", "Sushi Eater" },
        { 12, 8, 8, 12, 12, 8 },
        20, 40, 30, 10, 40, 40, 80, 80,
        20, 0, 0, 50 },

    { { "メスガキ", "Mesugaki" },
        { -1, 2, -1, 2, 0, 3 },
        8, 3, -2, 2, 6, 4, -5, 5,
        0, 1, 1, 5 },

    { { "なし", "None" },
        { 0, 0, 0, 0, 0, 0 },
        0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 0, 0 },

};

// ap_ptr is now a member named 'personality' in PlayerType

/*!
 * @brief その性別でその性格を選べるか / Whether a creature of the sex can take the personality
 * @details 性格の性別制限 (sex) は 0 で制限なし、1 で女性限定、2 で男性限定。
 * 両性は女性限定・男性限定のどちらも選べ、無性 (と未設定) はどちらも選べない。
 */
bool is_personality_allowed_for_sex(const player_personality &personality, player_sex psex)
{
    if (personality.sex == 0) {
        return true;
    }

    switch (psex) {
    case SEX_FEMALE:
    case SEX_MALE:
        return personality.sex == (psex + 1);
    case SEX_BISEXUAL:
        return true;
    default:
        return false;
    }
}

bool is_personality_allowed_for_sex(int personality_idx, player_sex psex)
{
    return is_personality_allowed_for_sex(personality_info[personality_idx], psex);
}

/*!
 * @brief モンスターへ性格を無作為に振るときの抽選の重みを返す
 * @details 希少度の逆数に比例する (PERSONALITY_RARITY_WEIGHT_BASE / rarity、下限 1)。希少度 0 は 0 (選ばれない)。
 */
int calc_personality_random_weight(const player_personality &personality)
{
    if (personality.rarity == 0) {
        return 0;
    }

    return std::max(1, PERSONALITY_RARITY_WEIGHT_BASE / personality.rarity);
}
