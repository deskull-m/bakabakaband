#include "definitions-reader/quest-reader.h"
#include "artifact/fixed-art-types.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/parse-error-types.h"
#include "definitions-reader/random-grid-effect-types.h"
#include "floor/floor-base-definitions.h"
#include "locale/character-encoding.h"
#include "system/dungeon/quest-definition.h"
#include "system/dungeon/quest-fixed-map.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/grid-type-definition.h"
#include "system/terrain/terrain-list.h"
#include "util/enum-converter.h"
#include <cstddef>
#include <limits>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <unordered_map>

namespace {
constexpr Range LEGEND_SHORT_RANGE(std::numeric_limits<int16_t>::min(), std::numeric_limits<int16_t>::max());
// 負のモンスターIDは生成時にshortのまま符号反転されるので、最小値は許可しない。
constexpr Range LEGEND_MONSTER_RANGE(-std::numeric_limits<MONSTER_IDX>::max(), std::numeric_limits<MONSTER_IDX>::max());
constexpr Range LEGEND_EGO_RANGE(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());

const std::unordered_map<std::string_view, QuestKindType> QUEST_KIND_TOKENS = {
    { "NONE", QuestKindType::NONE },
    { "KILL_LEVEL", QuestKindType::KILL_LEVEL },
    { "KILL_ANY_LEVEL", QuestKindType::KILL_ANY_LEVEL },
    { "FIND_ARTIFACT", QuestKindType::FIND_ARTIFACT },
    { "FIND_EXIT", QuestKindType::FIND_EXIT },
    { "KILL_NUMBER", QuestKindType::KILL_NUMBER },
    { "KILL_ALL", QuestKindType::KILL_ALL },
    { "RANDOM", QuestKindType::RANDOM },
    { "TOWER", QuestKindType::TOWER },
};

const std::unordered_map<std::string_view, QuestStatusType> QUEST_STATUS_TOKENS = {
    { "UNTAKEN", QuestStatusType::UNTAKEN },
    { "TAKEN", QuestStatusType::TAKEN },
    { "COMPLETED", QuestStatusType::COMPLETED },
    { "REWARDED", QuestStatusType::REWARDED },
    { "FINISHED", QuestStatusType::FINISHED },
    { "FAILED", QuestStatusType::FAILED },
    { "FAILED_DONE", QuestStatusType::FAILED_DONE },
    { "STAGE_COMPLETED", QuestStatusType::STAGE_COMPLETED },
};

const std::unordered_map<std::string_view, uint32_t> QUEST_FLAG_TOKENS = {
    { "SILENT", QUEST_FLAG_SILENT },
    { "PRESET", QUEST_FLAG_PRESET },
    { "ONCE", QUEST_FLAG_ONCE },
    { "TOWER", QUEST_FLAG_TOWER },
};

const std::unordered_map<std::string_view, BIT_FLAGS> CAVE_FLAG_TOKENS = {
    { "MARK", CAVE_MARK },
    { "GLOW", CAVE_GLOW },
    { "NO_TELEPORT_DEST", CAVE_NO_TELEPORT_DEST },
    { "ROOM", CAVE_ROOM },
    { "LITE", CAVE_LITE },
};

/*!
 * @brief JSONの文字列配列を std::vector<std::string> に取り込む (null/欠落は空)
 * @param localize true の場合、各行を UTF-8 から内部エンコーディングへ変換する (説明文用)。
 * マップ行のようなASCIIの記号列は変換不要なので false を指定する。
 */
void read_string_lines(const nlohmann::json &array_data, std::vector<std::string> &out, bool localize)
{
    if (!array_data.is_array()) {
        return;
    }

    for (const auto &line : array_data) {
        if (line.is_string()) {
            auto value = line.get<std::string>();
            out.push_back(localize ? utf8_to_local(value) : std::move(value));
        }
    }
}

/*!
 * @brief JSONの文字列配列をフロアに収まるマップ行として取り込む
 * @details マップ行のようなASCIIの記号列は文字コードの変換が不要なので、そのまま取り込む
 * @return 行数または行のバイト数がフロアの上限を超える場合は ParseErrorType::OUT_OF_BOUNDS、
 * 行に NUL が含まれる場合は ParseErrorType::INVALID_VALUE
 */
tl::expected<void, ParseErrorType> read_map_rows(const nlohmann::json &array_data, std::vector<std::string> &out)
{
    for (const auto &line : array_data) {
        if (!line.is_string()) {
            return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
        }

        const auto &row = line.get_ref<const std::string &>();
        // セル配置は1バイトずつ進む。幅の切り捨てと高さの配列外アクセスを読み込み時に防ぐ。
        if (out.size() >= MAX_HGT || row.size() > MAX_WID) {
            return tl::make_unexpected(ParseErrorType::OUT_OF_BOUNDS);
        }

        // parse_qtw_D() は行を C 文字列として strlen で扱うため、埋め込み NUL があると
        // そこで行が黙って切り詰められ、以降のセルが欠落する。読み込み時に不正値として弾く。
        if (row.find('\0') != std::string::npos) {
            return tl::make_unexpected(ParseErrorType::INVALID_VALUE);
        }

        out.push_back(row);
    }

    return {};
}

/*!
 * @brief 条件に関係なく、開始位置がすべてのマップ候補の範囲内か確認する
 * @return マップが無い / 座標が負 / いずれかのマップ候補の範囲外なら ParseErrorType::OUT_OF_BOUNDS
 */
tl::expected<void, ParseErrorType> validate_quest_start(const QuestFixedMap &fixed_map, const QuestStartPosition &position)
{
    if (fixed_map.maps.empty() || position.y < 0 || position.x < 0) {
        return tl::make_unexpected(ParseErrorType::OUT_OF_BOUNDS);
    }
    for (const auto &rows : fixed_map.maps) {
        if (rows.empty() || static_cast<std::size_t>(position.y) >= rows.size() || static_cast<std::size_t>(position.x) >= rows.front().size()) {
            return tl::make_unexpected(ParseErrorType::OUT_OF_BOUNDS);
        }
    }
    return {};
}

/*!
 * @brief JSON値が真偽値 true のときのみ true を返す (存在しても false や非booleanなら無効)
 */
bool json_is_true(const nlohmann::json &value)
{
    return value.is_boolean() && value.get<bool>();
}
}

ParseErrorType parse_quest_legend_cell(const nlohmann::json &cell_data, QuestLegendCell &out)
{
    if (!cell_data.is_object()) {
        return ParseErrorType::INVALID_TYPE;
    }

    auto &grid = out.grid;
    grid.set_terrain_id(TerrainTag::NONE);
    grid.monster = 0;
    grid.object = 0;
    grid.ego = EgoType::NONE;
    grid.artifact = FixedArtifactId::NONE;
    grid.set_trap_id(TerrainTag::NONE);
    grid.cave_info = 0;
    grid.special = 0;
    grid.random = RANDOM_NONE;
    out.object_is_quest_reward = false;
    out.artifact_is_quest_reward = false;
    out.message.clear();

    const auto &terrains = TerrainList::get_instance();

    const auto &terrain = get_json_value(cell_data, "terrain");
    if (terrain.is_string()) {
        const auto tag = terrain.get<std::string>();
        if (tag == "*") {
            grid.random |= RANDOM_FEATURE;
        } else {
            try {
                grid.feature = terrains.get_terrain_id(tag);
            } catch (const std::exception &) {
                return ParseErrorType::UNDEFINED_TERRAIN_TAG;
            }
        }
    } else if (!terrain.is_null()) {
        return ParseErrorType::INVALID_TYPE;
    }

    const auto &cave_info = get_json_value(cell_data, "caveInfo");
    if (!cave_info.is_null()) {
        if (!cave_info.is_array()) {
            return ParseErrorType::INVALID_TYPE;
        }
        for (const auto &flag : cave_info) {
            if (!flag.is_string()) {
                return ParseErrorType::INVALID_TYPE;
            }
            // 文字列であることは確かめたので、ここで返るエラーは未知のフラグ名の INVALID_FLAG だけになる
            const auto cave_flag = info_read_token(flag, CAVE_FLAG_TOKENS);
            if (!cave_flag) {
                return cave_flag.error();
            }
            grid.cave_info |= *cave_flag;
        }
    }

    // 整数・オブジェクト以外の値 (5.0 などの整数でない数を含む) は黙って無視せず解析エラーにする。
    const auto &monster = get_json_value(cell_data, "monster");
    if (monster.is_number()) {
        if (const auto err = info_set_integer(monster, grid.monster, true, LEGEND_MONSTER_RANGE); !err) {
            return err.error();
        }
    } else if (monster.is_object()) {
        if (json_is_true(get_json_value(monster, "random"))) {
            grid.random |= RANDOM_MONSTER;
            if (const auto err = info_set_integer(get_json_value(monster, "oodLevel"), grid.monster, false, LEGEND_SHORT_RANGE); !err) {
                return err.error();
            }
        } else {
            const auto &clone = get_json_value(monster, "cloneOf");
            if (!clone.is_null()) {
                int clone_id = 0;
                if (const auto err = info_set_integer(clone, clone_id, true, LEGEND_MONSTER_RANGE); !err) {
                    return err.error();
                }
                grid.monster = static_cast<MONSTER_IDX>(-clone_id);
            }
        }
    } else if (!monster.is_null()) {
        return ParseErrorType::INVALID_TYPE;
    }

    const auto &object = get_json_value(cell_data, "object");
    if (object.is_number()) {
        if (const auto err = info_set_integer(object, grid.object, true, LEGEND_SHORT_RANGE); !err) {
            return err.error();
        }
    } else if (object.is_object()) {
        if (json_is_true(get_json_value(object, "random"))) {
            grid.random |= RANDOM_OBJECT;
            if (const auto err = info_set_integer(get_json_value(object, "oodLevel"), grid.object, false, LEGEND_SHORT_RANGE); !err) {
                return err.error();
            }
        } else if (json_is_true(get_json_value(object, "questReward"))) {
            out.object_is_quest_reward = true;
        }
    } else if (!object.is_null()) {
        return ParseErrorType::INVALID_TYPE;
    }

    const auto &ego = get_json_value(cell_data, "ego");
    if (ego.is_number()) {
        if (const auto err = info_set_integer(ego, grid.ego, true, LEGEND_EGO_RANGE); !err) {
            return err.error();
        }
    } else if (ego.is_object() && json_is_true(get_json_value(ego, "random"))) {
        grid.random |= RANDOM_EGO;
        if (const auto err = info_set_integer(get_json_value(ego, "id"), grid.ego, false, LEGEND_EGO_RANGE); !err) {
            return err.error();
        }
    } else if (!ego.is_null() && !ego.is_object()) {
        return ParseErrorType::INVALID_TYPE;
    }

    const auto &artifact = get_json_value(cell_data, "artifact");
    if (artifact.is_number()) {
        if (const auto err = info_set_integer(artifact, grid.artifact, true, LEGEND_SHORT_RANGE); !err) {
            return err.error();
        }
    } else if (artifact.is_object()) {
        if (json_is_true(get_json_value(artifact, "random"))) {
            grid.random |= RANDOM_ARTIFACT;
            if (const auto err = info_set_integer(get_json_value(artifact, "id"), grid.artifact, false, LEGEND_SHORT_RANGE); !err) {
                return err.error();
            }
        } else if (json_is_true(get_json_value(artifact, "questReward"))) {
            out.artifact_is_quest_reward = true;
        }
    } else if (!artifact.is_null()) {
        return ParseErrorType::INVALID_TYPE;
    }

    const auto &trap = get_json_value(cell_data, "trap");
    if (trap.is_string()) {
        try {
            grid.trap = terrains.get_terrain_id(trap.get<std::string>());
        } catch (const std::exception &) {
            return ParseErrorType::UNDEFINED_TERRAIN_TAG;
        }
    } else if (trap.is_object() && json_is_true(get_json_value(trap, "random"))) {
        grid.random |= RANDOM_TRAP;
    }

    if (const auto err = info_set_integer(get_json_value(cell_data, "special"), grid.special, false, LEGEND_SHORT_RANGE); !err) {
        return err.error();
    }

    if (const auto err = info_set_string(get_json_value(cell_data, "message"), out.message, false); !err) {
        return err.error();
    }

    return ParseErrorType::NONE;
}

QuestReader::QuestReader(const nlohmann::json &quest_data, QuestType &quest, QuestFixedMap &fixed_map)
    : quest_data(quest_data)
    , quest(quest)
    , fixed_map(fixed_map)
{
}

ParseErrorType QuestReader::read() const
{
    if (!this->quest_data.is_object()) {
        return this->quest_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }

    if (const auto err = this->set_name(); !err) {
        return err.error();
    }
    if (const auto err = this->set_definition(); !err) {
        return err.error();
    }
    if (const auto err = this->set_descriptions(); !err) {
        return err.error();
    }
    if (const auto err = this->set_legend(); !err) {
        return err.error();
    }
    if (const auto err = this->set_maps(); !err) {
        return err.error();
    }
    if (const auto err = this->set_starts(); !err) {
        return err.error();
    }

    return ParseErrorType::NONE;
}

tl::expected<void, ParseErrorType> QuestReader::set_name() const
{
    // info_set_string は {ja, en} オブジェクトを受け取り、ビルド言語に応じた文字列を格納する
    return info_set_string(get_json_value(this->quest_data, "name"), this->quest.name, true);
}

tl::expected<void, ParseErrorType> QuestReader::set_definition() const
{
    const auto &definition = get_json_value(this->quest_data, "definition");
    if (!definition.is_object()) {
        return tl::make_unexpected(definition.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE);
    }

    auto &meta = this->fixed_map.metadata;
    meta.present = true;

    const auto &type = get_json_value(definition, "type");
    const auto kind = info_read_token(type, QUEST_KIND_TOKENS);
    if (!kind) {
        return tl::make_unexpected(kind.error());
    }
    meta.type = enum2i(*kind);

    if (const auto err = info_set_integer(get_json_value(definition, "level"), meta.level, true); !err) {
        return tl::make_unexpected(err.error());
    }
    if (const auto err = info_set_integer(get_json_value(definition, "numMon"), meta.num_mon, false); !err) {
        return tl::make_unexpected(err.error());
    }
    if (const auto err = info_set_integer(get_json_value(definition, "maxNum"), meta.max_num, false); !err) {
        return tl::make_unexpected(err.error());
    }
    if (const auto err = info_set_integer(get_json_value(definition, "dungeon"), meta.dungeon, false); !err) {
        return tl::make_unexpected(err.error());
    }
    if (const auto err = info_set_integer(get_json_value(definition, "monster"), meta.r_idx, false); !err) {
        return tl::make_unexpected(err.error());
    }

    const auto &flags = get_json_value(definition, "flags");
    if (!flags.is_null()) {
        if (!flags.is_array()) {
            return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
        }
        for (const auto &flag : flags) {
            if (!flag.is_string()) {
                return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
            }
            const auto it = QUEST_FLAG_TOKENS.find(flag.get<std::string>());
            if (it == QUEST_FLAG_TOKENS.end()) {
                return tl::make_unexpected(ParseErrorType::INVALID_FLAG);
            }
            meta.flags |= it->second;
        }
    }

    const auto &reward = get_json_value(definition, "reward");
    if (!reward.is_null()) {
        // オブジェクトでない報酬や整数以外の値は、報酬無しとして黙って無視せず解析エラーにする。
        if (!reward.is_object()) {
            return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
        }
        const auto &artifact = get_json_value(reward, "artifact");
        if (!artifact.is_null()) {
            if (!artifact.is_number_integer()) {
                return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
            }
            meta.reward_artifact = artifact.get<int>();
        }

        const auto &artifacts = get_json_value(reward, "artifacts");
        if (!artifacts.is_null()) {
            if (!artifacts.is_array()) {
                return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
            }
            for (const auto &candidate : artifacts) {
                if (!candidate.is_number_integer()) {
                    return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
                }
                this->fixed_map.reward_artifact_candidates.push_back(candidate.get<int>());
            }
        }
    }

    return {};
}

tl::expected<void, ParseErrorType> QuestReader::set_descriptions() const
{
    const auto &descriptions = get_json_value(this->quest_data, "descriptions");
    if (descriptions.is_null()) {
        return {};
    }
    if (!descriptions.is_array()) {
        return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
    }

    for (const auto &description : descriptions) {
        QuestDescriptionBlock block;

        const auto &when = get_json_value(description, "when");
        const auto &status_at_most = get_json_value(when, "statusAtMost");
        if (!status_at_most.is_null()) {
            const auto value = info_read_token(status_at_most, QUEST_STATUS_TOKENS);
            if (!value) {
                return tl::make_unexpected(value.error());
            }
            block.status_at_most = *value;
        }

        const auto &status = get_json_value(when, "status");
        if (!status.is_null()) {
            const auto value = info_read_token(status, QUEST_STATUS_TOKENS);
            if (!value) {
                return tl::make_unexpected(value.error());
            }
            block.status_equals = *value;
        }

        const auto &quest_type = get_json_value(when, "questType");
        if (!quest_type.is_null()) {
            const auto value = info_read_token(quest_type, QUEST_KIND_TOKENS);
            if (!value) {
                return tl::make_unexpected(value.error());
            }
            block.quest_type = *value;
        }

        const auto &text = get_json_value(description, "text");
        read_string_lines(get_json_value(text, "ja"), block.lines_ja, true);
        read_string_lines(get_json_value(text, "en"), block.lines_en, true);

        this->fixed_map.descriptions.push_back(std::move(block));
    }

    return {};
}

tl::expected<void, ParseErrorType> QuestReader::set_legend() const
{
    const auto &legend = get_json_value(this->quest_data, "legend");
    if (legend.is_null()) {
        return {};
    }
    if (!legend.is_object()) {
        return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
    }

    for (const auto &[symbol, cell_data] : legend.items()) {
        if (symbol.size() != 1) {
            return tl::make_unexpected(ParseErrorType::GENERIC);
        }

        QuestLegendCell cell;
        if (const auto err = parse_quest_legend_cell(cell_data, cell); err != ParseErrorType::NONE) {
            return tl::make_unexpected(err);
        }
        this->fixed_map.legend.insert_or_assign(symbol.front(), cell);
    }

    return {};
}

tl::expected<void, ParseErrorType> QuestReader::set_maps() const
{
    const auto &map = get_json_value(this->quest_data, "map");
    if (!map.is_null()) {
        if (!map.is_array()) {
            return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
        }
        std::vector<std::string> rows;
        if (const auto err = read_map_rows(map, rows); !err) {
            return tl::make_unexpected(err.error());
        }
        this->fixed_map.maps.push_back(std::move(rows));
        return {};
    }

    const auto &variants = get_json_value(this->quest_data, "mapVariants");
    if (!variants.is_null()) {
        if (!variants.is_array()) {
            return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
        }
        for (const auto &variant : variants) {
            if (!variant.is_array()) {
                return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
            }
            std::vector<std::string> rows;
            if (const auto err = read_map_rows(variant, rows); !err) {
                return tl::make_unexpected(err.error());
            }
            this->fixed_map.maps.push_back(std::move(rows));
        }
    }

    return {};
}

tl::expected<void, ParseErrorType> QuestReader::set_starts() const
{
    const auto &start = get_json_value(this->quest_data, "start");
    if (!start.is_null()) {
        QuestStartPosition position;
        if (const auto err = info_set_integer(get_json_value(start, "y"), position.y, true); !err) {
            return tl::make_unexpected(err.error());
        }
        if (const auto err = info_set_integer(get_json_value(start, "x"), position.x, true); !err) {
            return tl::make_unexpected(err.error());
        }
        if (const auto err = validate_quest_start(this->fixed_map, position); !err) {
            return tl::make_unexpected(err.error());
        }
        this->fixed_map.starts.push_back(position);
        return {};
    }

    const auto &variants = get_json_value(this->quest_data, "startVariants");
    if (!variants.is_null()) {
        if (!variants.is_array()) {
            return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
        }
        for (const auto &variant : variants) {
            QuestStartPosition position;
            // 整数以外の値は黙って無視せず解析エラーにする (無視すると条件付きの開始位置が無条件になる)。
            const auto &leaving_quest = get_json_value(variant, "leavingQuest");
            if (!leaving_quest.is_null()) {
                if (!leaving_quest.is_number_integer()) {
                    return tl::make_unexpected(ParseErrorType::INVALID_TYPE);
                }
                position.leaving_quest = leaving_quest.get<int>();
            }
            if (const auto err = info_set_integer(get_json_value(variant, "y"), position.y, true); !err) {
                return tl::make_unexpected(err.error());
            }
            if (const auto err = info_set_integer(get_json_value(variant, "x"), position.x, true); !err) {
                return tl::make_unexpected(err.error());
            }
            if (const auto err = validate_quest_start(this->fixed_map, position); !err) {
                return tl::make_unexpected(err.error());
            }
            this->fixed_map.starts.push_back(position);
        }
    }

    return {};
}
