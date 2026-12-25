#pragma once

#include "util/point-2d.h"

class CreatureEntity;

bool alloc_creature_party(CreatureEntity &creature, const Pos2D &pos_center);

/*!
 * @brief ダンジョンの生成モンスターバイアスに応じてパーティ選択の重みを補正する
 * @param rarity_weight rarity から求めた基準重み (1 以上)
 * @param fits_dungeon_bias パーティがダンジョンのバイアスに合うか (全メンバーが適合すれば true)
 * @param normal_monster_rate バイアスに合わない種族を通す割合 [%] (dungeon.normal_monster_rate)
 * @return 補正後の重み。0 を返したら候補から除外する
 * @details 個体のモンスター生成 (prepare_monrace_allocation) が、バイアスに合わない種族の
 *          重みを normal_monster_rate% へ減らすのと同じ扱いをパーティにも適用する。
 *          バイアスに合えば重みは不変。合わなければ normal_monster_rate% に減らす。
 *          normal_monster_rate は既定 0 なので、バイアスを持つダンジョン (DungeonMode が
 *          NONE 以外) では合わないパーティの重みが 0 になり生成されなくなる。
 */
constexpr int calc_party_dungeon_bias_weight(int rarity_weight, bool fits_dungeon_bias, int normal_monster_rate)
{
    if (fits_dungeon_bias) {
        return rarity_weight;
    }

    return rarity_weight * normal_monster_rate / 100;
}
