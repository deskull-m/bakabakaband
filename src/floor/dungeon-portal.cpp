/*!
 * @brief 他ダンジョンへのポータルの行き先 (Issue #9582)
 * @details
 * ポータルの行き先はフロア生成時に抽選してグリッドの special に記録する。
 * special が 0 (= WILDERNESS) のままのポータルは行き先未決定 (旧セーブ等) として扱う。
 * WILDERNESS はポータルの行き先にならないので、0 を「未決定」の印に使える。
 */
#include "floor/dungeon-portal.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "term/z-rand.h"
#include "util/enum-converter.h"
#include <fmt/format.h>
#include <vector>

/*!
 * @brief ポータルの行き先を抽選する
 * @param current_dungeon_id 現在のダンジョン (行き先から除く)
 * @param level 現在の階層。ポータルは同じ階層へ転移するので、この階層を含むダンジョンだけが行き先になる
 * @return 行き先。候補が無ければ tl::nullopt
 */
tl::optional<DungeonId> choose_portal_destination(DungeonId current_dungeon_id, int level)
{
    const auto &dungeons = DungeonList::get_instance();
    std::vector<DungeonId> candidates;
    for (auto d_idx = DungeonId::ANGBAND; d_idx < DungeonId::MAX; d_idx = static_cast<DungeonId>(static_cast<int>(d_idx) + 1)) {
        if (d_idx == current_dungeon_id || d_idx == DungeonId::WILDERNESS) {
            continue;
        }

        if (dungeons.get_dungeon(d_idx).is_in_depth_range(level)) {
            candidates.push_back(d_idx);
        }
    }

    if (candidates.empty()) {
        return tl::nullopt;
    }

    return candidates[randint0(candidates.size())];
}

/*!
 * @brief フロア上の行き先未決定のポータルに行き先を割り当てる
 * @param floor フロア (dungeon_id / dun_level が確定していること)
 */
void assign_portal_destinations(FloorType &floor)
{
    for (auto y = 0; y < floor.height; y++) {
        for (auto x = 0; x < floor.width; x++) {
            auto &grid = floor.grid_array[y][x];
            if (!grid.has(TerrainCharacteristics::PORTAL) || get_portal_destination(grid)) {
                continue;
            }

            const auto destination = choose_portal_destination(floor.dungeon_id, floor.dun_level);
            if (destination) {
                grid.special = static_cast<int16_t>(enum2i(*destination));
            }
        }
    }
}

/*!
 * @brief ポータルに記録された行き先を返す
 * @return 行き先。未決定または不正な値なら tl::nullopt
 */
tl::optional<DungeonId> get_portal_destination(const Grid &grid)
{
    if (!grid.has(TerrainCharacteristics::PORTAL)) {
        return tl::nullopt;
    }

    const auto special = grid.special;
    if ((special <= enum2i(DungeonId::WILDERNESS)) || (special >= enum2i(DungeonId::MAX))) {
        return tl::nullopt;
    }

    return i2enum<DungeonId>(special);
}

/*!
 * @brief ポータルの行き先を表示用の文字列にする
 * @param grid ポータルのグリッド
 * @param level 現在の階層 (ポータルは同じ階層へ転移する)
 */
std::string describe_portal_destination(const Grid &grid, int level)
{
    const auto destination = get_portal_destination(grid);
    if (!destination) {
        return _("行き先の定まらないポータル", "portal to an unknown dungeon");
    }

    // 以前の版で階層範囲外のダンジョンが選ばれていた場合、入る時に抽選し直すので行き先未定として扱う
    const auto &dungeon = DungeonList::get_instance().get_dungeon(*destination);
    if (!dungeon.is_in_depth_range(level)) {
        return _("行き先の定まらないポータル", "portal to an unknown dungeon");
    }

    return fmt::format(_("{}へのポータル(地下{}階)", "portal to {} (level {})"), dungeon.name, level);
}
