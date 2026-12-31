/*!
 * @file poison-resistance-checker.cpp
 * @brief プレイヤーに毒が効くかを決める耐性の判定
 */

#include "status/poison-resistance-checker.h"
#include "status/element-resistance.h"
#include "system/creature-entity.h"

/*!
 * @brief 永続か一時的な毒耐性を持っているかを返す
 * @param creature クリーチャーへの参照
 * @return どちらか一方でも持っていればtrue
 */
bool PoisonResistanceChecker::has_resistance(CreatureEntity &creature)
{
    return (creature.has_resist_pois() != 0) || is_oppose_pois(creature);
}
