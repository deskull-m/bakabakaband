/*!
 * @file racial-vampire.cpp
 * @brief 隣のモンスターから生命力を吸う処理の実装
 */

#include "racial/racial-vampire.h"
#include "floor/geometry.h"
#include "hpmp/hp-mp-processor.h"
#include "player/digestion-processor.h"
#include "player/player-status.h"
#include "spell-kind/spells-specific-bolt.h"
#include "system/creature-entity.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "target/target-getter.h"
#include "view/display-messages.h"
#include <algorithm>

namespace {
//! 吸った生命力 1 あたりに増える満腹度
constexpr auto FOOD_PER_DAMAGE = 100;

//! 1 回の吸血で増える満腹度の上限 (食料 1 個分)
constexpr auto MAX_FOOD_GAIN = 5000;
}

/*!
 * @brief 吸血が与えるダメージを求める
 * @param level クリーチャーのレベル
 * @return ダメージ
 */
int VampiricDrain::get_damage(int level)
{
    return level * 2;
}

/*!
 * @brief 生命力を吸ったあとの満腹度を求める
 * @param food 今の満腹度
 * @param damage 吸った生命力
 * @return 吸ったあとの満腹度。吸血では食べ過ぎにならない
 */
int VampiricDrain::calc_food(int food, int damage)
{
    const auto gain = std::min(MAX_FOOD_GAIN, FOOD_PER_DAMAGE * damage);
    return std::min(food + gain, PY_FOOD_MAX - 1);
}

/*!
 * @brief 吸った生命力の分だけ満腹度を上げる
 * @param creature クリーチャーへの参照
 * @param damage 吸った生命力
 * @details すでに食べ過ぎのときは、満腹度を変えない (食べ過ぎを治しもしない)
 */
void VampiricDrain::gain_nutrition(CreatureEntity &creature, int damage)
{
    if (creature.get_food() >= PY_FOOD_MAX) {
        return;
    }

    const auto food = calc_food(creature.get_food(), damage);
    (void)set_food(creature, static_cast<short>(food));
}

/*!
 * @brief 隣のモンスターに噛みつき、生命力を吸う
 * @param creature クリーチャーへの参照
 * @param heals_when_full 満腹のときにもHPが回復するか
 * @return 噛みつく動作をしたら true (何もない場所に噛みついたときも含む)。攻撃できない場所にいるとき、方向を選ばなかったときは false
 */
bool VampiricDrain::bite(CreatureEntity &creature, bool heals_when_full)
{
    const auto &floor = *creature.get_floor();
    if (floor.is_melee_prevented_at(creature.get_position())) {
        msg_print(_("なぜか攻撃することができない。", "Something prevents you from attacking."));
        return false;
    }

    const auto dir = get_direction(creature);
    if (!dir) {
        return false;
    }

    const auto pos = creature.get_neighbor(dir);
    const auto &grid = floor.get_grid(pos);
    stop_mouth(creature);
    if (!grid.has_monster()) {
        msg_print(_("何もない場所に噛みついた！", "You bite into thin air!"));
        return true;
    }

    msg_print(_("あなたはニヤリとして牙をむいた...", "You grin and bare your fangs..."));

    const auto damage = get_damage(creature.get_level());
    if (!hypodynamic_bolt(creature, dir, damage)) {
        msg_print(_("げぇ！ひどい味だ。", "Yechh. That tastes foul."));
        return true;
    }

    if (heals_when_full || (creature.get_food() < PY_FOOD_FULL)) {
        (void)hp_player(creature, damage);
    } else {
        msg_print(_("あなたは空腹ではありません。", "You were not hungry."));
    }

    gain_nutrition(creature, damage);
    return true;
}
