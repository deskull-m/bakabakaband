/*
 * @brief 地形特性定義
 */

#include "system/terrain/terrain-definition.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/enums/terrain/terrain-tag.h"
#include "util/enum-converter.h"
#include "util/flag-group.h"
#include <algorithm>
#include <unordered_map>

namespace {
const std::unordered_map<TerrainCharacteristics, EnumClassFlagGroup<TerrainAction>> TERRAIN_ACTIONS_TABLE = {
    { TerrainCharacteristics::BASH, { TerrainAction::CRASH_GLASS } },
    { TerrainCharacteristics::DISARM, { TerrainAction::DESTROY } },
    { TerrainCharacteristics::TUNNEL, { TerrainAction::DESTROY, TerrainAction::CRASH_GLASS } },
    { TerrainCharacteristics::STONE, { TerrainAction::DESTROY, TerrainAction::CRASH_GLASS } },
    { TerrainCharacteristics::CAN_DISINTEGRATE, { TerrainAction::DESTROY, TerrainAction::NO_DROP, TerrainAction::CRASH_GLASS } },
};

constexpr auto CONVERSION_STREAM_BEGIN = 5;
}

bool TerrainType::has(TerrainCharacteristics tc, TerrainAction ta)
{
    static const auto begin = TERRAIN_ACTIONS_TABLE.begin();
    static const auto end = TERRAIN_ACTIONS_TABLE.end();
    const auto action = std::find_if(begin, end, [tc](const auto &x) { return x.first == tc; });
    if (action == end) {
        return false;
    }

    return action->second.has(ta);
}

bool TerrainType::is_permanent_wall() const
{
    return this->flags.has_all_of({ TerrainCharacteristics::WALL, TerrainCharacteristics::PERMANENT });
}

bool TerrainType::can_damage_player() const
{
    return this->flags.has_any_of({
               TerrainCharacteristics::LAVA,
               TerrainCharacteristics::VOID,
               TerrainCharacteristics::COLD_PUDDLE,
               TerrainCharacteristics::ELEC_PUDDLE,
               TerrainCharacteristics::ACID_PUDDLE,
               TerrainCharacteristics::POISON_PUDDLE,
           }) ||
           this->flags.has_all_of({ TerrainCharacteristics::WATER, TerrainCharacteristics::DEEP });
}

/*!
 * @brief ドアやカーテンが開いているかを調べる
 * @return 閉じる機能の有無
 * @details 上流でダンジョン側の判定と併せて判定すること
 */
bool TerrainType::is_open() const
{
    return this->flags.has(TerrainCharacteristics::CLOSE);
}

/*!
 * @brief 閉じたドアであるかを調べる
 * @return 閉じたドアか否か
 */
bool TerrainType::is_closed_door() const
{
    return (this->flags.has(TerrainCharacteristics::OPEN) || this->flags.has(TerrainCharacteristics::BASH)) &&
           this->flags.has_not(TerrainCharacteristics::MOVE);
}

bool TerrainType::has(TerrainCharacteristics tc) const
{
    return this->flags.has(tc);
}

bool TerrainType::set_specific_type(uint8_t specific_type)
{
    if (this->flags.has(TerrainCharacteristics::TRAP)) {
        this->trap_type = i2enum<TrapType>(specific_type);
        return true;
    }

    if (this->flags.has(TerrainCharacteristics::PATTERN)) {
        this->pattern_tile_type = i2enum<PatternTileType>(specific_type);
        return true;
    }

    if (this->flags.has(TerrainCharacteristics::STORE)) {
        this->store_sale_type = i2enum<StoreSaleType>(specific_type);
        return true;
    }

    if (this->flags.has(TerrainCharacteristics::BLDG)) {
        this->building_type = i2enum<BuildingType>(specific_type);
        return true;
    }

    if (this->flags.has(TerrainCharacteristics::CONVERT)) {
        if (specific_type >= CONVERSION_STREAM_BEGIN) {
            this->conversion_type = TerrainConversionType::STREAM;
            this->stream_index = specific_type - CONVERSION_STREAM_BEGIN;
            return true;
        }

        this->conversion_type = i2enum<TerrainConversionType>(specific_type);
        return true;
    }

    return false;
}
