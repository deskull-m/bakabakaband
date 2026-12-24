/*!
 * @brief 突然変異でのみ得ることができる特殊能力処理
 * @date 2020/07/04
 * @author Hourier
 */

#include "mutation/mutation-techniques.h"
#include "cmd-action/cmd-attack.h"
#include "floor/geometry.h"
#include "grid/grid.h"
#include "monster/monster-info.h"
#include "player/digestion-processor.h"
#include "player/player-move.h"
#include "player/player-status.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/terrain/terrain-definition.h"
#include "target/target-getter.h"
#include "util/bit-flags-calculator.h"
#include "view/display-messages.h"
#include <fmt/format.h>

/*!
 * @brief 岩石食い
 * @param creature クリーチャーへの参照
 * @return 方向の入力を取り消したらfalse、それ以外は岩を食べられなくてもtrue
 * @details 岩を食べたときだけ、岩を崩してそのマスへ移動する。
 */
bool eat_rock(CreatureEntity &creature)
{
    const auto dir = get_direction(creature);
    if (!dir) {
        return false;
    }

    const auto pos = creature.get_neighbor(dir);
    const auto &grid = creature.get_floor()->get_grid(pos);
    const auto &terrain = grid.get_terrain();
    const auto &terrain_mimic = grid.get_terrain(TerrainKind::MIMIC);

    stop_mouth(creature);
    if (terrain_mimic.flags.has_not(TerrainCharacteristics::STONE)) {
        msg_print(_("この地形は食べられない。", "You cannot eat this feature."));
        return true;
    }

    if (terrain.flags.has(TerrainCharacteristics::PERMANENT)) {
        msg_print(_("いてっ！この{}はあなたの歯より硬い！", "Ouch!  This {} is harder than your teeth!"), terrain_mimic.name);
        return true;
    }

    if (grid.has_monster()) {
        const auto &monster = creature.get_floor()->get_monster(grid.m_idx);
        msg_print(_("何かが邪魔しています！", "There's something in the way!"));
        if (!monster.is_visible_on_map() || !monster.is_pet()) {
            do_cmd_attack(creature, pos.y, pos.x, HISSATSU_NONE);
        }

        return true;
    }

    if (terrain.flags.has(TerrainCharacteristics::TREE)) {
        msg_print(_("木の味は好きじゃない！", "You don't like the woody taste!"));
        return true;
    }

    if (terrain.flags.has(TerrainCharacteristics::GLASS)) {
        msg_print(_("ガラスの味は好きじゃない！", "You don't like the glassy taste!"));
        return true;
    }

    if (terrain.flags.has(TerrainCharacteristics::DOOR) || terrain.flags.has(TerrainCharacteristics::CAN_DIG)) {
        (void)set_food(creature, creature.get_food() + 3000);
    } else if (terrain.flags.has(TerrainCharacteristics::MAY_HAVE_GOLD) || terrain.flags.has(TerrainCharacteristics::HAS_GOLD)) {
        (void)set_food(creature, creature.get_food() + 5000);
    } else {
        msg_print(_("この{}はとてもおいしい！", "This {} is very filling!"), terrain_mimic.name);
        (void)set_food(creature, creature.get_food() + 10000);
    }

    cave_alter_feat(creature, pos.y, pos.x, TerrainCharacteristics::STONE);
    DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::FLOW);
    (void)move_player_effect(creature, pos.y, pos.x, MPE_DONT_PICKUP);
    return true;
}
