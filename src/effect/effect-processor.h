#pragma once

#include "effect/attribute-types.h"
#include "system/angband.h"

//! project() の結果。
struct ProjectResult {
    bool notice{ false }; //!< プレイヤー/モンスター/アイテム/地形などに何らかの効果を及ぼしたか
    bool affected_player{ false }; //!< プレイヤーに何らかの効果を及ぼしたか(ラーニング判定用)
    int monster_lost_hp{ 0 }; //!< 効果のダメージでモンスターが失ったHPの合計。反射されて跳ね返った先の分は含まない

    ProjectResult() = default;
};

class CapturedMonsterType;
class CreatureEntity;
class EffectPlayerType;
ProjectResult project(
    CreatureEntity &creature, const MONSTER_IDX src_idx, POSITION rad, POSITION y, POSITION x, const int dam, const AttributeType typ,
    BIT_FLAGS flag, tl::optional<CapturedMonsterType *> cap_mon_ptr = tl::nullopt);
