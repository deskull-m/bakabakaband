/*!
 * @file monster-knockback.h
 * @brief プレイヤーの攻撃でモンスターを吹き飛ばす処理の定義
 */

#pragma once

#include "util/point-2d.h"

class CreatureEntity;
class MonsterKnockback {
public:
    static void push(CreatureEntity &creature, CreatureEntity &monster, const Pos2DVec &vec);
};
