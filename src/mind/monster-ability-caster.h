/*!
 * @file monster-ability-caster.h
 * @brief モンスター化したプレイヤーが種族固有能力 (ability_flags) を行使する処理
 * @details 固有能力はレイシャルパワー (do_cmd_racial_power) の一覧に並べて使う。
 *          'm' キーは職業の呪文 (領域魔法等) のために空けてある。
 */

#pragma once

#include "monster-race/race-ability-flags.h"
#include "system/angband.h"
#include <tl/optional.hpp>
#include <vector>

class CreatureEntity;

/*!
 * @brief モンスター化プレイヤーが行使できる固有能力の一覧を返す
 * @return r_idx が PLAYER (= 通常のプレイヤー) なら空。それ以外は monrace の
 *         ability_flags のうち青魔法として発動できる能力
 */
std::vector<MonsterAbilityType> collect_monster_abilities(const CreatureEntity &creature);

/*!
 * @brief 固有能力の消費 MP を返す
 */
int calc_monster_ability_mana(CreatureEntity &creature, MonsterAbilityType ability);

/*!
 * @brief 固有能力の失敗率 [%] を返す (青魔法と同じ式)
 */
PERCENTAGE calc_monster_ability_failure(CreatureEntity &creature, MonsterAbilityType ability);

/*!
 * @brief 固有能力をレイシャルパワーの呼び出し番号へ符号化する
 * @details RC_IDX_MONSTER_ABILITY_BASE 以下の負数になる。種族・職業の呼び出し番号 (-1〜-4) と
 *          突然変異 ID (0 以上) のどちらとも重ならない。
 */
int make_monster_ability_racial_number(MonsterAbilityType ability);

/*!
 * @brief レイシャルパワーの呼び出し番号から固有能力を取り出す
 * @return 固有能力の番号でなければ tl::nullopt
 */
tl::optional<MonsterAbilityType> parse_monster_ability_racial_number(int number);

/*!
 * @brief 固有能力を 1 つ行使する
 * @return 行動を消費したら true、キャンセルした場合 false
 * @details MP 判定・失敗判定・MP 消費 (不足時の気絶) まで行い、行動を消費した場合は
 *          自身で行動エネルギーを設定する。レイシャルパワー側の MP 消費・失敗判定は通さない。
 */
bool use_monster_ability(CreatureEntity &creature, MonsterAbilityType ability);
