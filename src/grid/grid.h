#pragma once

/*!
 * @file grid.h
 * @brief グリッドに関するコントローラ的処理定義
 * @author Hourier
 * @date 2015/01/25
 */

#include "alliance/alliance.h"
#include "object/object-index-list.h"
#include "spell/spells-util.h"
#include "system/angband.h"
#include "util/point-2d.h"
#include <string>
#include <tl/optional.hpp>

enum class AttributeType;
class Grid;
class GridTemplate {
public:
    GridTemplate()
        : GridTemplate(0, 0, 0, 0, 0, AllianceType::NONE)
    {
    }

    GridTemplate(BIT_FLAGS info, FEAT_IDX feat, FEAT_IDX mimic, short special, uint16_t occurrence, AllianceType alliance_idx)
        : info(info)
        , feat(feat)
        , mimic(mimic)
        , special(special)
        , occurrence(occurrence)
        , terrain_description("")
        , alliance_idx(alliance_idx)
    {
    }

    BIT_FLAGS info;
    FEAT_IDX feat;
    FEAT_IDX mimic;
    short special;
    uint16_t occurrence;
    std::string terrain_description;
    AllianceType alliance_idx;

    bool matches(const Grid &grid) const;
};

enum grid_bold_type {
    GB_FLOOR,
    GB_EXTRA,
    GB_EXTRA_PERM,
    GB_INNER,
    GB_INNER_PERM,
    GB_OUTER,
    GB_OUTER_NOPERM,
    GB_SOLID,
    GB_SOLID_PERM,
    GB_SOLID_NOPERM,
    GB_WATER
};

class CreatureEntity;
class DisplaySymbol;
class FloorType;
class Grid;
class PlayerType;
class MonraceDefinition;
enum class GridCountKind;
enum class TerrainCharacteristics;
enum class TerrainTag;
void set_terrain_id_to_grid(CreatureEntity &creature, const Pos2D &pos, TerrainTag tag);
void set_terrain_id_to_grid(CreatureEntity &creature, const Pos2D &pos, short terrain_id);
tl::optional<Pos2D> new_player_spot(CreatureEntity &creature);
bool player_can_enter(CreatureEntity &creature, FEAT_IDX feature, BIT_FLAGS16 mode);
void update_local_illumination(CreatureEntity &creature, const Pos2D &pos);
bool no_lite(CreatureEntity &creature);
bool can_read_floor_message(CreatureEntity &creature, const Pos2D &pos);
void print_rel(CreatureEntity &creature, const DisplaySymbol &symbol, const Pos2D &pos);
void print_bolt_pict(CreatureEntity &creature, const Pos2D &pos_src, const Pos2D &pos_dst, AttributeType typ);
void note_spot(CreatureEntity &creature, const Pos2D &pos);
void lite_spot(CreatureEntity &creature, const Pos2D &pos);
void erase_overlay_spot(CreatureEntity &creature, const Pos2D &pos);
void update_flow(CreatureEntity &creature);
void cave_alter_feat(CreatureEntity &creature, POSITION y, POSITION x, TerrainCharacteristics action);
bool cave_monster_teleportable_bold(CreatureEntity &creature, MONSTER_IDX m_idx, POSITION y, POSITION x, teleport_flags mode);
bool cave_player_teleportable_bold(CreatureEntity &creature, POSITION y, POSITION x, teleport_flags mode);
void place_grid(CreatureEntity &creature, Grid &grid, grid_bold_type pg_type);
void place_bold(CreatureEntity &creature, POSITION y, POSITION x, grid_bold_type gh_type);
