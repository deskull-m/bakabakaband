#include "floor/fixed-map-generator.h"
#include "artifact/fixed-art-generator.h"
#include "artifact/fixed-art-types.h"
#include "definitions-reader/dungeon-grid.h"
#include "definitions-reader/parse-error-types.h"
#include "definitions-reader/random-grid-effect-types.h"
#include "dungeon/quest.h"
#include "floor/floor-object.h"
#include "grid/object-placer.h"
#include "io/tokenizer.h"
#include "monster-floor/monster-corpse-leaver.h"
#include "monster-floor/monster-generator.h"
#include "monster-floor/monster-remover.h"
#include "monster-floor/place-monster-types.h"
#include "monster/monster-util.h"
#include "object-enchant/item-apply-magic.h"
#include "object-enchant/item-magic-applier.h"
#include "sv-definition/sv-scroll-types.h"
#include "system/angband-system.h"
#include "system/artifact-type-definition.h"
#include "system/artifact/artifact-record.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/quest-definition.h"
#include "system/dungeon/quest-fixed-map.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "window/main-window-util.h"
#include <algorithm>

qtwg_type *initialize_quest_generator_type(qtwg_type *qtwg_ptr, int ymin, int xmin, int ymax, int xmax, int *y, int *x)
{
    qtwg_ptr->ymin = ymin;
    qtwg_ptr->xmin = xmin;
    qtwg_ptr->ymax = ymax;
    qtwg_ptr->xmax = xmax;
    qtwg_ptr->y = y;
    qtwg_ptr->x = x;
    return qtwg_ptr;
}

/*!
 * @brief フロアの所定のマスにオブジェクトを配置する
 * Place the object j_ptr to a grid
 * @param floor 現在フロアへの参照
 * @param item アイテムの参照
 * @param y 配置先Y座標
 * @param x 配置先X座標
 * @return エラーコード
 */
static void drop_here(FloorType &floor, ItemEntity &&item, POSITION y, POSITION x)
{
    // 死体・骨は床のアイテムにせず死体として横たえる (床の亡骸は MonsterCorpse だけが表す)
    if (lay_remains_as_corpses(floor, item, { y, x })) {
        return;
    }

    const auto item_idx = floor.pop_empty_index_item();
    auto &dropped_item = *floor.o_list[item_idx];
    dropped_item = std::move(item);
    dropped_item.iy = y;
    dropped_item.ix = x;
    dropped_item.held_m_idx = 0;
    auto &grid = floor.grid_array[y][x];
    grid.o_idx_list.add(floor, item_idx);
}

static void generate_artifact(CreatureEntity &creature, qtwg_type *qtwg_ptr, const FixedArtifactId a_idx)
{
    if (a_idx == FixedArtifactId::NONE) {
        return;
    }

    if (!ArtifactRecords::get_instance().get_generated(a_idx) && create_named_art(creature, a_idx, *qtwg_ptr->y, *qtwg_ptr->x)) {
        return;
    }

    ItemEntity item({ ItemKindType::SCROLL, SV_SCROLL_ACQUIREMENT });
    drop_here(*creature.get_floor(), std::move(item), *qtwg_ptr->y, *qtwg_ptr->x);
}

/**
 * @note 馬鹿馬鹿では固定配置モンスターのグループ生成はクビだ！クビだ！クビだ！
 */
static void parse_qtw_D(CreatureEntity &creature, qtwg_type *qtwg_ptr, char *s)
{
    *qtwg_ptr->x = qtwg_ptr->xmin;
    auto &floor = *creature.get_floor();
    int len = strlen(s);
    auto &monraces = MonraceList::get_instance();
    const auto &dungeon = floor.get_dungeon_definition();
    for (auto i = 0; ((*qtwg_ptr->x < qtwg_ptr->xmax) && (i < len)); (*qtwg_ptr->x)++, s++, i++) {
        auto &grid = floor.grid_array[*qtwg_ptr->y][*qtwg_ptr->x];
        int idx = s[0];
        const auto item_index = letter[idx].object;
        auto monster_index = letter[idx].monster;
        const auto random = letter[idx].random;
        grid.feat = dungeon.convert_terrain_id(letter[idx].feature);
        if (init_flags & INIT_ONLY_FEATURES) {
            continue;
        }

        grid.info = letter[idx].cave_info;
        if (random & RANDOM_MONSTER) {
            floor.monster_level = floor.base_level + monster_index;
            place_random_monster(creature, *qtwg_ptr->y, *qtwg_ptr->x, (PM_ALLOW_SLEEP | PM_ALLOW_GROUP | PM_NO_QUEST));
            floor.monster_level = floor.base_level;
        } else if (monster_index) {
            auto clone = false;
            if (monster_index < 0) {
                monster_index = -monster_index;
                clone = true;
            }

            const auto monrace_id = i2enum<MonraceId>(monster_index);
            auto &monrace = monraces.get_monrace(monrace_id);
            auto &population = MonracePopulations::get_instance().get_population(monrace_id);
            const auto old_cur_num = population.get_current_number();
            const auto old_mob_num = monrace.mob_num;
            const auto old_max_num = population.get_max_number();
            if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
                population.reset_current_numbers();
                monrace.mob_num = MAX_UNIQUE_NUM;
                population.set_max_number(MAX_UNIQUE_NUM);
            } else if (monrace.population_flags.has(MonsterPopulationType::NAZGUL)) {
                if (population.get_current_number() == monrace.mob_num) {
                    monrace.mob_num++;
                }
                population.set_max_number(monrace.mob_num);
            }

            const auto m_idx = place_specific_monster(creature, *qtwg_ptr->y, *qtwg_ptr->x, monrace_id, (PM_ALLOW_SLEEP | PM_NO_KAGE));
            if (clone && m_idx) {
                floor.get_monster(*m_idx).set_constant_flag(MonsterConstantFlagType::CLONED);
                population.set_current_number(old_cur_num);
                monrace.mob_num = old_mob_num;
                population.set_max_number(old_max_num);
            }
        }

        if ((random & RANDOM_OBJECT) && (random & RANDOM_TRAP)) {
            floor.object_level = floor.base_level + item_index;

            /*
             * Random trap and random treasure defined
             * 25% chance for trap and 75% chance for object
             */
            const Pos2D pos(*qtwg_ptr->y, *qtwg_ptr->x);
            if (evaluate_percent(75)) {
                place_object(creature, pos, 0);
            } else {
                floor.place_trap_at(pos);
            }

            floor.object_level = floor.base_level;
        } else if (random & RANDOM_OBJECT) {
            floor.object_level = floor.base_level + item_index;
            const Pos2D pos(*qtwg_ptr->y, *qtwg_ptr->x);
            if (evaluate_percent(75)) {
                place_object(creature, pos, 0);
            } else if (evaluate_percent(80)) {
                place_object(creature, pos, AM_GOOD);
            } else {
                place_object(creature, pos, AM_GOOD | AM_GREAT);
            }

            floor.object_level = floor.base_level;
        } else if (random & RANDOM_TRAP) {
            const Pos2D pos(*qtwg_ptr->y, *qtwg_ptr->x);
            floor.place_trap_at(pos);
        } else if (letter[idx].trap) {
            grid.mimic = grid.feat;
            grid.feat = dungeon.convert_terrain_id(letter[idx].trap);
        } else if (item_index) {
            ItemEntity item(item_index);
            if (item.bi_key.tval() == ItemKindType::GOLD) {
                item = floor.make_gold(item.bi_key);
            }

            ItemMagicApplier(creature, &item, floor.base_level, AM_NO_FIXED_ART | AM_GOOD).execute();
            drop_here(floor, std::move(item), *qtwg_ptr->y, *qtwg_ptr->x);
        }

        generate_artifact(creature, qtwg_ptr, letter[idx].artifact);
        grid.special = letter[idx].special;
    }
}

static bool parse_qtw_P(CreatureEntity &creature, qtwg_type *qtwg_ptr)
{
    if (qtwg_ptr->buf[0] != 'P') {
        return false;
    }

    // サイズ取得モード、またはダンジョン生成モードでない場合は処理しない
    if ((init_flags & (INIT_CREATE_DUNGEON | INIT_GET_SIZE)) == 0) {
        return true;
    }

    const auto tokens = tokenize(qtwg_ptr->buf + 2, 2);
    if (tokens.size() != 2) {
        return true;
    }

    int panels_y = (*qtwg_ptr->y / SCREEN_HGT);
    if (*qtwg_ptr->y % SCREEN_HGT) {
        panels_y++;
    }

    auto &floor = *creature.get_floor();
    floor.height = panels_y * SCREEN_HGT;
    int panels_x = (*qtwg_ptr->x / SCREEN_WID);
    if (*qtwg_ptr->x % SCREEN_WID) {
        panels_x++;
    }

    floor.width = panels_x * SCREEN_WID;
    panel_row_min = floor.height;
    panel_col_min = floor.width;

    // サイズ取得モードの場合はここで終了
    if (init_flags & INIT_GET_SIZE) {
        return true;
    }

    if (floor.is_in_quest()) {
        Pos2D p_pos(std::stoi(tokens[0]), std::stoi(tokens[1]));
        creature.set_position(p_pos);
        delete_monster(creature, creature.get_position());
        return true;
    }

    if (!creature.oldpx && !creature.oldpy) {
        creature.oldpy = std::stoi(tokens[0]);
        creature.oldpx = std::stoi(tokens[1]);
    }

    return true;
}

/*!
 * @brief 固定マップ (クエスト＆街＆広域マップ)をフロアに生成する
 * Parse a sub-file of the "extra info"
 * @param creature クリーチャーへの参照
 * @param buf 文字列
 * @param ymin 詳細不明
 * @param xmin 詳細不明
 * @param ymax 詳細不明
 * @param xmax 詳細不明
 * @param y 詳細不明
 * @param x 詳細不明
 * @return エラーコード
 * @todo クエスト情報のみを読み込む手段と実際にフロアデータまで読み込む処理は分離したい
 */
ParseErrorType generate_fixed_map_floor(CreatureEntity &creature, qtwg_type *qtwg_ptr, process_dungeon_file_pf parse_fixed_map)
{
    if (!qtwg_ptr->buf[0]) {
        return ParseErrorType::NONE;
    }

    if (iswspace(qtwg_ptr->buf[0])) {
        return ParseErrorType::NONE;
    }

    if (qtwg_ptr->buf[0] == '#') {
        return ParseErrorType::NONE;
    }

    if (qtwg_ptr->buf[1] != ':') {
        return ParseErrorType::GENERIC;
    }

    if (qtwg_ptr->buf[0] == '%') {
        return (*parse_fixed_map)(creature, qtwg_ptr->buf + 2, qtwg_ptr->ymin, qtwg_ptr->xmin, qtwg_ptr->ymax, qtwg_ptr->xmax);
    }

    /* Process "F:<letter>:<terrain>:<cave_info>:<monster>:<object>:<ego>:<artifact>:<trap>:<special>" -- info for dungeon grid */
    if (qtwg_ptr->buf[0] == 'F') {
        return parse_line_feature(*creature.get_floor(), qtwg_ptr->buf);
    }

    if (qtwg_ptr->buf[0] == 'D') {
        char *s = qtwg_ptr->buf + 2;
        if (init_flags & INIT_ONLY_BUILDINGS) {
            return ParseErrorType::NONE;
        }

        parse_qtw_D(creature, qtwg_ptr, s);
        (*qtwg_ptr->y)++;
        return ParseErrorType::NONE;
    }

    if (parse_qtw_P(creature, qtwg_ptr)) {
        return ParseErrorType::NONE;
    }

    if (qtwg_ptr->buf[0] == 'B') {
        return parse_line_building(qtwg_ptr->buf);
    }

    if (qtwg_ptr->buf[0] == 'V') {
        if (init_flags & INIT_ONLY_FEATURES) {
            return ParseErrorType::NONE;
        }
        return parse_line_vault(creature.get_floor(), qtwg_ptr->buf);
    }

    if (qtwg_ptr->buf[0] == 'A') {
        return parse_line_alliance(creature.get_floor(), qtwg_ptr->buf);
    }

    if (qtwg_ptr->buf[0] == 'M') {
        // skip
        return ParseErrorType::NONE;
    }

    return ParseErrorType::GENERIC;
}

/*!
 * @brief startVariants から現在の退出クエストに合う開始位置を選ぶ
 */
static const QuestStartPosition *select_quest_start(const QuestFixedMap &fixed_map)
{
    if (fixed_map.starts.empty()) {
        return nullptr;
    }

    const auto current_leaving = enum2i(leaving_quest);
    const QuestStartPosition *fallback = nullptr;
    for (const auto &start : fixed_map.starts) {
        if (!start.leaving_quest) {
            fallback = &start;
            continue;
        }

        if (*start.leaving_quest == current_leaving) {
            return &start;
        }
    }

    // 条件付きのみで一致が無い場合は配置しない (旧挙動: 該当 ?: が無ければ P: を実行しない)
    return fallback;
}

ParseErrorType generate_quest_floor_from_json(CreatureEntity &creature, QuestType &quest, const QuestFixedMap &fixed_map)
{
    // 1. 共通ベース凡例 (X/./%/D/< など) を letter[] へ適用 (旧 QuestPreferences.txt、起動時に読込済み)
    for (const auto &[symbol, cell] : QuestFixedMapList::get_instance().get_base_legend()) {
        letter[static_cast<uint8_t>(symbol)] = cell.grid;
    }

    // 2. このクエスト固有の凡例を letter[] に上書き (報酬は受託時 resolve_quest_reward で解決済み)
    for (const auto &[symbol, cell] : fixed_map.legend) {
        auto grid = cell.grid;
        if (cell.object_is_quest_reward && quest.has_reward() && !quest.is_reward_instant_artifact()) {
            grid.object = quest.get_reward_bi_id();
        }
        if (cell.artifact_is_quest_reward) {
            grid.artifact = quest.get_reward().value_or(FixedArtifactId::NONE);
        }

        letter[static_cast<uint8_t>(symbol)] = grid;
    }

    if (!fixed_map.has_map()) {
        return ParseErrorType::NONE;
    }

    // 3. マップバリアント選択: 旧 $RANDOMn は seed_town % n で決まる (乱数ではなくキャラ毎に固定)
    const auto variant_count = fixed_map.maps.size();
    const auto variant_index = (variant_count <= 1) ? 0 : (AngbandSystem::get_instance().get_seed_town() % variant_count);
    const auto &rows = fixed_map.maps[variant_index];

    // 4. 既存のセル配置ロジックでグリッドを敷く
    auto y = 0;
    auto x = 0;
    qtwg_type qg;
    initialize_quest_generator_type(&qg, 0, 0, MAX_HGT, MAX_WID, &y, &x);
    for (const auto &row : rows) {
        std::string buffer(row);
        parse_qtw_D(creature, &qg, buffer.data());

        // letter[] は街の生成と共有なので、メッセージは凡例から直接刻む
        for (auto i = 0; i < std::ssize(row); i++) {
            const auto it = fixed_map.legend.find(row[i]);
            if (it != fixed_map.legend.end()) {
                creature.get_floor()->get_grid({ y, i }).terrain_description = it->second.message;
            }
        }

        (*qg.y)++;
    }

    // 5. 開始位置とフロアサイズ (parse_qtw_P を "P:y:x" で再利用)
    if (const auto *start = select_quest_start(fixed_map); start != nullptr) {
        std::string p_line = "P:" + std::to_string(start->y) + ":" + std::to_string(start->x);
        qg.buf = p_line.data();
        parse_qtw_P(creature, &qg);
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSONCから読み込んだ固定クエストのレイアウトからフロアサイズだけを求める
 * @param creature クリーチャーへの参照
 * @param fixed_map 対象クエストのレイアウト情報
 * @return レイアウトからサイズを決定できた場合 true
 * @details
 * 旧 INIT_GET_SIZE 相当 (bakabakaband 独自。クエスト突入前にマップサイズを先に確定させる)。
 * 旧経路は D: 行を実際に敷きながら y/x を数えて P: で確定させていたが、サイズを知るだけなら
 * 行数と桁数から求まるため、グリッドを書き換えずに済ませる。
 */
bool get_quest_floor_size_from_json(CreatureEntity &creature, const QuestFixedMap &fixed_map)
{
    if (!fixed_map.has_map()) {
        return false;
    }

    // バリアントによって大きさが変わることは無いが、生成時と同じ選び方をしておく
    const auto variant_count = fixed_map.maps.size();
    const auto variant_index = (variant_count <= 1) ? 0 : (AngbandSystem::get_instance().get_seed_town() % variant_count);
    const auto &rows = fixed_map.maps[variant_index];
    if (rows.empty()) {
        return false;
    }

    auto width = 0;
    for (const auto &row : rows) {
        width = std::max<int>(width, static_cast<int>(row.length()));
    }

    width = std::min(width, MAX_WID);
    const auto height = std::min<int>(static_cast<int>(rows.size()), MAX_HGT);

    auto panels_y = height / SCREEN_HGT;
    if (height % SCREEN_HGT) {
        panels_y++;
    }

    auto panels_x = width / SCREEN_WID;
    if (width % SCREEN_WID) {
        panels_x++;
    }

    auto &floor = *creature.get_floor();
    floor.height = panels_y * SCREEN_HGT;
    floor.width = panels_x * SCREEN_WID;
    panel_row_min = floor.height;
    panel_col_min = floor.width;
    return true;
}
