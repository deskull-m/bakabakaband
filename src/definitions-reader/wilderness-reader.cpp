#include "definitions-reader/wilderness-reader.h"
#include "floor/floor-base-definitions.h"
#include "game-option/birth-options.h"
#include "definitions-reader/definitions-reader-util.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/jsonc-document-loader.h"
#include "io/files-util.h"
#include "main/init-error-messages-table.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/floor/town-list.h"
#include "system/floor/wilderness-grid.h"
#include "system/gamevalue.h"
#include "util/angband-files.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include <algorithm>
#include <array>
#include <fmt/format.h>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <utility>

namespace {
ParseErrorType read_localized_integer(const nlohmann::json &value, int &destination, const Range &range)
{
    if (value.is_number_integer()) {
        const auto result = info_set_integer(value, destination, true, range);
        return result ? ParseErrorType::NONE : result.error();
    }
    if (!value.is_object()) {
        return value.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }

#ifdef JP
    const auto result = info_set_integer(get_json_value(value, "ja"), destination, true, range);
#else
    const auto result = info_set_integer(get_json_value(value, "en"), destination, true, range);
#endif
    return result ? ParseErrorType::NONE : result.error();
}

//! 荒野の定義ファイルを読み込めなかった理由
struct WildernessLoadError {
    std::string message; //!< 起動時に表示する診断
    ParseErrorType code = ParseErrorType::GENERIC; //!< 定義の誤りならその種類、ファイルを開けない・構文エラーなら GENERIC
};

/*!
 * @brief 荒野の定義ファイルを読み込む
 * @return 読み込んだ定義、失敗時はファイルを開けない・構文エラー・定義の誤りを区別した理由
 */
tl::expected<WildernessDefinition, WildernessLoadError> load_wilderness_definition()
{
    const auto path = path_build(ANGBAND_DIR_EDIT, WILDERNESS_DEFINITION);
    const auto loaded = JsoncDocumentLoader::load(path);
    if (!loaded) {
        if (loaded.error().kind == JsoncLoadErrorKind::CANNOT_OPEN) {
            return tl::make_unexpected(WildernessLoadError{ fmt::format(_("{}: ファイルを開けません", "{}: cannot open the file"), WILDERNESS_DEFINITION) });
        }
        return tl::make_unexpected(WildernessLoadError{ format_json_syntax_error(WILDERNESS_DEFINITION, loaded.error().message) });
    }

    try {
        const auto &json_object = *loaded;
        WildernessDefinition definition;
        if (const auto code = WildernessReader(json_object).read(definition); code != ParseErrorType::NONE) {
            return tl::make_unexpected(WildernessLoadError{
                fmt::format(_("{}: {} (エラー{})", "{}: {} (error {})"), WILDERNESS_DEFINITION, describe_parse_error(code), enum2i(code)), code });
        }

        return definition;
    } catch (const nlohmann::json::exception &e) {
        return tl::make_unexpected(WildernessLoadError{ format_json_syntax_error(WILDERNESS_DEFINITION, e.what()) });
    }
}
}

WildernessReader::WildernessReader(const nlohmann::json &data)
    : data(data)
{
}

ParseErrorType WildernessReader::read(WildernessDefinition &definition) const
{
    if (!this->data.is_object()) {
        return ParseErrorType::INVALID_TYPE;
    }

    int version{};
    if (const auto err = info_set_integer(get_json_value(this->data, "version"), version, true, Range(1, 1)); !err) {
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(this->data, "width"), definition.width, true, Range(2, 32767)); !err) {
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(this->data, "height"), definition.height, true, Range(2, 32767)); !err) {
        return err.error();
    }

    const auto &towns_data = get_json_value(this->data, "towns");
    if (!towns_data.is_array() || towns_data.empty()) {
        return towns_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }

    std::set<int> town_ids;
    for (const auto &town_data : towns_data) {
        if (!town_data.is_object()) {
            return ParseErrorType::INVALID_TYPE;
        }

        WildernessTownDefinition town;
        if (const auto err = info_set_integer(get_json_value(town_data, "id"), town.id, true, Range(1, 32767)); !err) {
            return err.error();
        }
        if (!town_ids.insert(town.id).second) {
            return ParseErrorType::NON_SEQUENTIAL_RECORDS;
        }
        if (const auto err = info_set_string(get_json_value(town_data, "name"), town.name, true); !err) {
            return err.error();
        }
        const auto &alias_data = get_json_value(town_data, "alias");
        if (!alias_data.is_null()) {
            std::string alias;
            if (const auto err = info_set_string(alias_data, alias, true); !err) {
                return err.error();
            }
            town.alias = std::move(alias);
        }
        definition.towns.push_back(std::move(town));
    }

    const auto &maps = get_json_value(this->data, "maps");
    if (!maps.is_object()) {
        return maps.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }
    if (const auto err = this->read_map(get_json_value(maps, "normal"), definition.width, definition.height, definition.normal); err != ParseErrorType::NONE) {
        return err;
    }
    if (definition.normal.layout.size() != static_cast<size_t>(definition.height)) {
        return ParseErrorType::INVALID_VALUE;
    }
    for (const auto &row : definition.normal.layout) {
        if (row.size() != static_cast<size_t>(definition.width)) {
            return ParseErrorType::INVALID_VALUE;
        }
    }

    if (const auto err = this->read_map(get_json_value(maps, "compact"), definition.width, definition.height, definition.compact); err != ParseErrorType::NONE) {
        return err;
    }

    const auto has_undefined_town = [&town_ids](const WildernessMapDefinition &map) {
        return std::any_of(map.letters.begin(), map.letters.end(), [&town_ids](const auto &letter) {
            return letter.town != 0 && !town_ids.contains(letter.town);
        });
    };
    if (has_undefined_town(definition.normal) || has_undefined_town(definition.compact)) {
        return ParseErrorType::INVALID_VALUE;
    }

    return ParseErrorType::NONE;
}

ParseErrorType WildernessReader::read_map(const nlohmann::json &map_data, int width, int height, WildernessMapDefinition &map) const
{
    if (!map_data.is_object()) {
        return map_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }

    const auto &letters_data = get_json_value(map_data, "letters");
    if (!letters_data.is_array() || letters_data.empty()) {
        return letters_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }

    std::array<bool, 256> defined_symbols{};
    for (const auto &letter_data : letters_data) {
        if (!letter_data.is_object()) {
            return ParseErrorType::INVALID_TYPE;
        }
        const auto &symbol_data = get_json_value(letter_data, "symbol");
        if (!symbol_data.is_string()) {
            return ParseErrorType::INVALID_TYPE;
        }
        const auto &symbol = symbol_data.get_ref<const std::string &>();
        if (symbol.size() != 1 || symbol[0] < 0x20 || symbol[0] > 0x7e) {
            return ParseErrorType::INVALID_VALUE;
        }
        const auto symbol_index = static_cast<unsigned char>(symbol[0]);
        if (defined_symbols[symbol_index]) {
            return ParseErrorType::INVALID_VALUE;
        }
        defined_symbols[symbol_index] = true;

        WildernessLetterDefinition letter{ symbol[0], WildernessTerrain::EDGE, 0, 0, 0 };
        if (const auto err = info_set_integer(get_json_value(letter_data, "terrain"), letter.terrain, true, Range(0, enum2i(WildernessTerrain::MAX) - 1)); !err) {
            return err.error();
        }
        const auto &level_data = get_json_value(letter_data, "level");
        if (!level_data.is_null()) {
            // 生成は階層を MAX_DEPTH - 1 で頭打ちにし、地上の階層はセーブで16ビットになるため、それより深い値は受け付けない。
            if (const auto err = read_localized_integer(level_data, letter.level, Range(0, MAX_DEPTH - 1)); err != ParseErrorType::NONE) {
                return err;
            }
        }
        const auto &town_data = get_json_value(letter_data, "town");
        if (!town_data.is_null()) {
            if (const auto err = info_set_integer(town_data, letter.town, true, Range(0, std::numeric_limits<short>::max())); !err) {
                return err.error();
            }
        }
        const auto &road_data = get_json_value(letter_data, "road");
        if (!road_data.is_null()) {
            if (const auto err = info_set_integer(road_data, letter.road, true, Range(0, 15)); !err) {
                return err.error();
            }
        }
        map.letters.push_back(letter);
    }

    const auto &layout_data = get_json_value(map_data, "layout");
    if (!layout_data.is_array() || layout_data.empty()) {
        return layout_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_VALUE;
    }
    // マップの大きさの範囲外 (荒野の高さを超える行数) は、クエスト地図と同じく範囲外エラーに統一する。
    if (layout_data.size() > static_cast<size_t>(height)) {
        return ParseErrorType::OUT_OF_BOUNDS;
    }
    for (const auto &row_data : layout_data) {
        if (!row_data.is_string()) {
            return ParseErrorType::INVALID_TYPE;
        }
        const auto &row = row_data.get_ref<const std::string &>();
        // 空行は値エラーのまま、荒野の幅を超える行は範囲外エラーに統一する (幅の不一致は呼出側で値エラーとして扱う)。
        if (row.empty()) {
            return ParseErrorType::INVALID_VALUE;
        }
        if (row.size() > static_cast<size_t>(width)) {
            return ParseErrorType::OUT_OF_BOUNDS;
        }
        for (const auto symbol : row) {
            if (!defined_symbols[static_cast<unsigned char>(symbol)]) {
                return ParseErrorType::INVALID_VALUE;
            }
        }
        map.layout.push_back(row);
    }

    const auto &position_data = get_json_value(map_data, "starting_position");
    if (!position_data.is_object()) {
        return position_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }
    if (const auto err = info_set_integer(get_json_value(position_data, "x"), map.starting_position.x, true, Range(1, width - 1)); !err) {
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(position_data, "y"), map.starting_position.y, true, Range(1, height - 1)); !err) {
        return err.error();
    }
    if (map.starting_position.y >= static_cast<int>(map.layout.size()) || map.starting_position.x >= static_cast<int>(map.layout[map.starting_position.y].size())) {
        return ParseErrorType::OUT_OF_BOUNDS;
    }

    return ParseErrorType::NONE;
}

tl::expected<void, std::string> initialize_wilderness_definition()
{
    const auto definition = load_wilderness_definition();
    if (!definition) {
        return tl::make_unexpected(definition.error().message);
    }

    auto &wilderness = WildernessGrids::get_instance();
    wilderness.initialize_width(definition->width);
    wilderness.initialize_height(definition->height);
    wilderness.initialize_grids();
    return {};
}

tl::expected<void, ParseErrorType> apply_wilderness_definition()
{
    const auto definition = load_wilderness_definition();
    if (!definition) {
        return tl::make_unexpected(definition.error().code);
    }
    const auto use_compact = vanilla_town || lite_town;
    const auto &map = use_compact ? definition->compact : definition->normal;

    // 町名は使用中のマップに応じて設定する (旧実装の W:D 時のマップ別命名を踏襲)。
    auto &towns = TownList::get_instance();
    for (const auto &town : definition->towns) {
        if (town.id >= static_cast<int>(towns.size())) {
            continue;
        }
        const auto &chosen = (use_compact && town.alias) ? *town.alias : town.name;
        towns.get_town(town.id).init_name(chosen);
    }

    auto &letters = WildernessLetters::get_instance();
    letters.initialize();
    for (const auto &letter_definition : map.letters) {
        auto &letter = letters.get_grid(static_cast<unsigned char>(letter_definition.symbol));
        letter.set_terrain(letter_definition.terrain);
        letter.set_level(letter_definition.level);
        letter.set_town(letter_definition.town);
        letter.set_road(letter_definition.road);
    }

    auto &wilderness = WildernessGrids::get_instance();
    for (size_t y = 0; y < map.layout.size(); ++y) {
        const auto &row = map.layout[y];
        for (size_t x = 0; x < row.size(); ++x) {
            const auto &letter = letters.get_grid(static_cast<unsigned char>(row[x]));
            wilderness.get_grid({ static_cast<int>(y), static_cast<int>(x) }).initialize(letter);
        }
    }

    if (!wilderness.has_player_located()) {
        wilderness.set_starting_player_position(map.starting_position);
        wilderness.initialize_position();
    }

    for (const auto &[dungeon_id, dungeon] : DungeonList::get_instance()) {
        if (dungeon_id == DungeonId::WILDERNESS) {
            continue;
        }

        // ダンジョンの座標は DungeonDefinitions.jsonc から値域検証なしで読み込まれる
        // (set_dungeon_position() は負値も巨大値もそのまま通す) ため、ここで荒野の広さに
        // 収まっているか確かめる。WildernessGrids::get_grid() は at() 構成なので、範囲外の
        // ままでは未捕捉の std::out_of_range となりゲームが落ちてしまう。
        const auto &pos = dungeon->get_position();
        const auto is_in_bounds = (pos.y >= 0) && (pos.y < definition->height) && (pos.x >= 0) && (pos.x < definition->width);
        if (!is_in_bounds) {
            msg_print(_("ダンジョン「{}」の座標 ({},{}) が荒野の範囲外です。", "Dungeon '{}' has an out-of-bounds position ({},{})."),
                dungeon->name, pos.y, pos.x);
            msg_erase();
            return tl::make_unexpected(ParseErrorType::OUT_OF_BOUNDS);
        }

        auto &grid = wilderness.get_grid(pos);
        grid.set_entrance(dungeon_id);
        if (!grid.has_town()) {
            grid.set_level(dungeon->mindepth);
        }
    }

    return {};
}
