#include "room/pit-nest-util.h"
#include "grid/door.h"
#include "monster-floor/place-monster-types.h"
#include "monster-race/monster-race-hook.h"
#include "monster/monster-info.h"
#include "monster/monster-list.h"
#include "monster/monster-util.h"
#include "room/rooms-builder.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "util/enum-converter.h"
#include "util/probability-table.h"
#include <fmt/format.h>

void nest_pit_type::prepare_filter(CreatureEntity &creature) const
{
    auto &filter = PitNestFilter::get_instance();
    switch (this->pn_hook) {
    case PitNestHook::NONE:
        break;
    case PitNestHook::CLONE: {
        get_mon_num_prep_enum(creature, MonraceHook::VAULT);
        const auto monrace_id = get_mon_num(creature, 0, creature.get_floor()->dun_level + 10, PM_NONE);
        filter.set_monrace_id(monrace_id);
        get_mon_num_prep_enum(creature);
        break;
    }
    case PitNestHook::SYMBOL: {
        get_mon_num_prep_enum(creature, MonraceHook::VAULT);
        const auto monrace_id = get_mon_num(creature, 0, creature.get_floor()->dun_level + 10, PM_NONE);
        get_mon_num_prep_enum(creature);
        const auto symbol = MonraceList::get_instance().get_monrace(monrace_id).symbol_definition.character;
        filter.set_monrace_symbol(symbol);
        break;
    }
    case PitNestHook::DRAGON:
        filter.set_dragon_breaths();
        break;
    default:
        THROW_EXCEPTION(std::logic_error, fmt::format("Invalid hook! {}", enum2i(this->pn_hook)));
    }
}

/*!
 * @brief ダンジョン毎に指定されたピット配列を基準にランダムなnestタイプを決める
 * @param floor フロアへの参照
 * @param nest_types nest定義のマップ
 * @return 選択されたnestのID、選択失敗した場合nullopt.
 */
tl::optional<NestKind> pick_nest_type(const FloorType &floor, const std::map<NestKind, nest_pit_type> &nest_types)
{
    ProbabilityTable<NestKind> table;
    for (const auto &[nest_kind, nest] : nest_types) {
        if (nest.level > floor.dun_level) {
            continue;
        }

        if (floor.get_dungeon_definition().nest.has_not(nest_kind)) {
            continue;
        }

        table.entry_item(nest_kind, nest.chance * MAX_DEPTH / (std::min(floor.dun_level, MAX_DEPTH - 1) - nest.level + 5));
    }

    if (table.empty()) {
        return tl::nullopt;
    }

    return table.pick_one_at_random();
}

/*!
 * @brief ダンジョン毎に指定されたピット配列を基準にランダムなpitタイプを決める
 * @param floor フロアへの参照
 * @param pit_types pit定義のマップ
 * @return 選択されたpitのID、選択失敗した場合nullopt.
 */
tl::optional<PitKind> pick_pit_type(const FloorType &floor, const std::map<PitKind, nest_pit_type> &pit_types)
{
    ProbabilityTable<PitKind> table;
    for (const auto &[pit_kind, pit] : pit_types) {
        if (pit.level > floor.dun_level) {
            continue;
        }

        if (floor.get_dungeon_definition().pit.has_not(pit_kind)) {
            continue;
        }

        table.entry_item(pit_kind, pit.chance * MAX_DEPTH / (std::min(floor.dun_level, MAX_DEPTH - 1) - pit.level + 5));
    }

    if (table.empty()) {
        return tl::nullopt;
    }

    return table.pick_one_at_random();
}

/*!
 * @brief Pit/Nestに格納するモンスターを選択する
 * @param creature クリーチャーへの参照
 * @param align アライメントが中立に設定されたモンスター実体 (その他の中身は空)
 * @param boost 選択基準となるフロアの増分
 * @return モンスター種族ID (見つからなかったらnullopt)
 * @details Nestにはそのフロアの通常レベルより11高いモンスターを中心に選ぶ
 */
tl::optional<MonraceId> select_pit_nest_monrace_id(CreatureEntity &creature, uint8_t &sub_align, int boost)
{
    const auto &floor = *creature.get_floor();
    const auto &monraces = MonraceList::get_instance();
    for (auto attempts = 100; attempts > 0; attempts--) {
        const auto monrace_id = get_mon_num(creature, 0, floor.dun_level + boost, PM_NONE);
        const auto &monrace = monraces.get_monrace(monrace_id);
        if (monster_has_hostile_sub_align(sub_align, monrace)) {
            continue;
        }

        if (MonraceList::is_valid(monrace_id)) {
            return monrace_id;
        }

        return tl::nullopt;
    }

    return tl::nullopt;
}

/*!
 * @brief pit と nest の部屋を作る
 * @param creature クリーチャーへの参照
 * @param center 部屋の中心
 * @details 外壁で囲んだ大きな部屋の中に、隠し扉を 1 つ付けた内壁の部屋を作る。
 * 内側の部屋の中はテレポートの行き先にならない。
 */
void place_pit_nest_rooms(CreatureEntity &creature, const Pos2D &center)
{
    const Rect2D rectangle(center, Pos2DVec(4, 11));
    place_room_with_outer_walls(creature, rectangle);

    auto &floor = *creature.get_floor();
    const auto inner_rectangle = rectangle.resized(-2);
    place_room_inner_walls(creature, inner_rectangle);
    for (const auto &pos : inner_rectangle) {
        floor.get_grid(pos).add_info(CAVE_NO_TELEPORT_DEST);
    }

    place_secret_door(creature, select_random_side_center(inner_rectangle));
}
