#pragma once

#include <cstdint>

class CreatureEntity;

/*!
 * @brief 年齢・身長・体重が「定義できない」ことを表す値
 * @details モンスター種族定義 (MonraceDefinitions.jsonc) の age / height / weight に -1 を書くとこの値が入り、
 * 表示では数値の代わりに "NaN" と出す。
 */
constexpr int16_t AGE_HEIGHT_WEIGHT_NAN = -1;

constexpr bool is_age_height_weight_nan(int value)
{
    return value < 0;
}

void get_height_weight(CreatureEntity &creature);
void get_ahw(CreatureEntity &creature);
void get_money(CreatureEntity &creature);
