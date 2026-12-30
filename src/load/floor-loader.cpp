#include "load/floor-loader.h"
#include "floor/dungeon-feeling.h"
#include "floor/floor-generator.h"
#include "floor/floor-object.h"
#include "floor/floor-save-util.h"
#include "game-option/birth-options.h"
#include "grid/grid.h"
#include "io/files-util.h"
#include "io/uid-checker.h"
#include "load/item/item-loader-factory.h"
#include "load/load-util.h"
#include "load/monster/monster-loader-factory.h"
#include "load/old-feature-types.h"
#include "load/old/item-loader-savefile50.h"
#include "load/old/load-v1-5-0.h"
#include "load/old/monster-loader-savefile50.h"
#include "locale/character-encoding.h"
#include "monster/monster-info.h"
#include "monster/monster-list.h"
#include "save/floor-writer.h"
#include "system/angband-system.h"
#include "system/angband-version.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/floor/floor-info.h"
#include "system/floor/monster-corpse.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "util/angband-files.h"
#include "util/enum-converter.h"
#include "util/finalizer.h"
#include <algorithm>
#include <fmt/format.h>
#include <fstream>

namespace {
/*!
 * @brief v62 の死体の所持品から亡骸の形 (死体 / 骨) を取り出す
 * @details v62 では死体・骨のアイテムを死体の所持品へ入れていた。v63 以降は
 *          MonsterCorpse::remains_sval で表すので、その種族の死体・骨のアイテムを
 *          所持品から外して形だけを移す。見つからなければ既定 (死体) のまま。
 */
void extract_remains_from_belongings(MonsterCorpse &corpse)
{
    for (auto &item_ptr : corpse.body.inventory) {
        if (!item_ptr || !MonsterCorpse::is_remains_item(*item_ptr)) {
            continue;
        }

        if (item_ptr->pval != enum2i(corpse.body.get_r_idx())) {
            continue;
        }

        corpse.remains_sval = *item_ptr->bi_key.sval();
        item_ptr->wipe();
        return;
    }
}

/*!
 * @brief 匂いの付いたグリッドを読み込む
 * @param floor 読み込み先のフロア (大きさと scent_when は読み込み済み)
 * @return エラーコード (数や位置がフロアに収まらなければ 171)
 * @details 匂いは scent_when に周りの補正の 2 までを足して付くので、壊れたセーブでそれより新しい匂いがあれば、その範囲に収める
 */
errr rd_scented_grids(FloorType &floor)
{
    const auto num_scented_grids = rd_u16b();
    if (num_scented_grids > floor.height * floor.width) {
        return 171;
    }

    for (auto i = 0; i < num_scented_grids; i++) {
        const auto y = rd_byte();
        const auto x = rd_byte();
        const auto when = rd_byte();
        const Pos2D pos(y, x);
        if (!floor.contains(pos, FloorBoundary::OUTER_WALL_INCLUSIVE)) {
            return 171;
        }

        floor.get_grid(pos).when = static_cast<byte>(std::min<int>(when, floor.scent_when + 2));
    }

    return 0;
}
}

/*!
 * @brief 保存されたフロアを読み込む / Read the saved floor
 * @param creature クリーチャーへの参照
 * @param sf_ptr 最後に保存されたフロアへの参照ポインタ
 * @return info読み込みエラーコード
 * @details
 * この関数は、セーブデータの互換性を保つために多くのデータ改変処理を備えている。
 * 現在確認している処理は以下の通り、
 * <ul>
 * <li>1.7.0.2で8bitだったGridのfeat,mimicのID値を16bitに拡張する処理。</li>
 * <li>1.7.0.8までに廃止、IDなどを差し替えたクエスト番号を置換する処理。</li>
 * </ul>
 * 書き込まれるデータ構造は wr_dungeon() と一致していなければならない。
 * The monsters/objects must be loaded in the same order
 * that they were stored, since the actual indexes matter.
 */
errr rd_saved_floor(CreatureEntity &creature, saved_floor_type *sf_ptr)
{
    auto &floor = *creature.get_floor();
    clear_cave(creature);
    creature.x = creature.y = 0;

    if (!sf_ptr) {
        floor.dun_level = rd_s16b();
        floor.base_level = floor.dun_level;
    } else {
        auto floor_id = rd_s16b();
        if (floor_id != sf_ptr->floor_id) {
            return 171;
        }

        if (rd_byte() != sf_ptr->savefile_id) {
            return 171;
        }

        if (rd_s16b() != sf_ptr->dun_level) {
            return 171;
        }
        floor.dun_level = sf_ptr->dun_level;

        if (rd_s32b() != sf_ptr->last_visit) {
            return 171;
        }

        if (rd_u32b() != sf_ptr->visit_mark) {
            return 171;
        }

        if (rd_s16b() != sf_ptr->upper_floor_id) {
            return 171;
        }

        if (rd_s16b() != sf_ptr->lower_floor_id) {
            return 171;
        }
    }

    floor.base_level = rd_s16b();
    floor.num_repro = rd_s16b();

    creature.y = rd_u16b();
    creature.x = rd_u16b();

    floor.height = rd_s16b();
    floor.width = rd_s16b();

    DungeonFeeling::get_instance().set_feeling(rd_byte());

    auto limit = rd_u16b();
    std::vector<GridTemplate> templates(limit);

    for (auto &ct_ref : templates) {
        ct_ref.info = rd_u16b();
        ct_ref.feat = rd_s16b();
        ct_ref.mimic = rd_s16b();
        ct_ref.special = rd_s16b();

        // セーブファイルバージョン34以降でalliance_idxを読み込み
        if (!loading_savefile_version_is_older_than(34)) {
            ct_ref.alliance_idx = static_cast<AllianceType>(rd_s16b());
        } else {
            ct_ref.alliance_idx = AllianceType::NONE;
        }

        // セーブファイルバージョン29以降でterrain_descriptionを読み込み
        if (!loading_savefile_version_is_older_than(29)) {
            ct_ref.terrain_description = rd_string();
        } else {
            ct_ref.terrain_description = "";
        }
    }

    POSITION ymax = floor.height;
    POSITION xmax = floor.width;
    for (POSITION x = 0, y = 0; y < ymax;) {
        auto count = rd_byte();

        uint16_t id = 0;
        byte tmp8u;
        do {
            tmp8u = rd_byte();
            id += tmp8u;
        } while (tmp8u == MAX_UCHAR);

        for (int i = count; i > 0; i--) {
            auto &grid = floor.grid_array[y][x];
            grid.info = templates[id].info;
            grid.feat = templates[id].feat;
            grid.mimic = templates[id].mimic;
            grid.special = templates[id].special;
            grid.alliance_idx = templates[id].alliance_idx;
            grid.terrain_description = templates[id].terrain_description;

            if (++x >= xmax) {
                x = 0;
                if (++y >= ymax) {
                    break;
                }
            }
        }
    }

    limit = rd_u16b();
    if (limit > MAX_FLOOR_ITEMS) {
        return 151;
    }

    auto item_loader = ItemLoaderFactory::create_loader();
    for (int i = 1; i < limit; i++) {
        const auto item_idx = floor.pop_empty_index_item();
        if (i != item_idx) {
            return 152;
        }

        auto &item = *floor.o_list[item_idx];
        item_loader->rd_item(&item);
        // [フェーズ A-4b] held_m_idx 付きアイテムは旧 hold_o_idx_list 経路の遺物。
        // フェーズ A-4b 以降はモンスター所持アイテムは monster.inventory[] に
        // 一本化されているため、ここで読み込まれた floor.o_list 上の重複は
        // wipe して破棄する (pre-A-1 の本物に対応する場合は失われるが許容)
        if (item.held_m_idx != 0) {
            item.wipe();
            continue;
        }
        auto &list = get_o_idx_list_contains(floor, item_idx);
        list.add(floor, item_idx, item.stack_idx);
    }

    limit = rd_u16b();
    if (limit > MAX_FLOOR_MONSTERS) {
        return 161;
    }

    auto monster_loader = MonsterLoaderFactory::create_loader();
    for (auto i = 1; i < limit; i++) {
        const auto m_idx = floor.pop_empty_index_monster();
        if (i != m_idx) {
            return 162;
        }

        auto &monster = floor.m_list[m_idx];
        monster_loader->rd_monster(monster);
        // 倒されたモンスターの跡 (空きの番号) は、番号を保つためにそのまま書かれている。
        // グリッドに置かず、生きているモンスターの数 (m_cnt) からも種族の数 (cur_num) からも除く。
        if (!monster.is_valid()) {
            floor.m_cnt--;
            continue;
        }
        monster.set_floor(creature.get_floor());
        auto &grid = floor.get_grid(monster.get_position());
        grid.m_idx = m_idx;
        MonracePopulations::get_instance().get_population(monster.get_real_monrace_id()).increment_current_numbers();
    }

    if (loading_savefile_version_is_older_than(62)) {
        return 0;
    }

    // 死体はモンスターと同じ形式で並んでいる。グリッドのチェインは保存して
    // いないので、読み込んだ座標から組み直す (cur_num は死亡時に減らしてある
    // ので、生きたモンスターと違って increment_current_numbers() は呼ばない)。
    limit = rd_u16b();
    if (limit > MAX_FLOOR_CORPSES) {
        return 163;
    }

    for (auto i = 1; i < limit; i++) {
        MonsterCorpse loaded;
        monster_loader->rd_monster(loaded.body);
        if (loading_savefile_version_is_older_than(63)) {
            extract_remains_from_belongings(loaded);
        } else {
            loaded.remains_sval = rd_byte();
        }

        const auto pos = loaded.get_position();
        const auto is_position_valid = floor.contains(pos, FloorBoundary::OUTER_WALL_INCLUSIVE);
        if (loading_savefile_version_is_older_than(70)) {
            // 見つけたかを保存していなかったので、地形を覚えているマスの死体だけを見つけたことにする
            loaded.found = is_position_valid && floor.get_grid(pos).is_mark();
        } else {
            loaded.found = rd_bool();
        }

        if (!loaded.is_valid() || !is_position_valid) {
            continue;
        }

        const auto corpse_idx = floor.pop_empty_index_corpse();
        if (corpse_idx == 0) {
            return 164;
        }

        auto &corpse = floor.get_corpse(corpse_idx);
        corpse = std::move(loaded);
        corpse.body.set_floor(creature.get_floor());
        auto &corpse_grid = floor.get_grid(pos);
        corpse.next_corpse_idx = corpse_grid.corpse_idx;
        corpse_grid.corpse_idx = corpse_idx;
    }

    if (!loading_savefile_version_is_older_than(65)) {
        if (const auto err = rd_scented_grids(floor); err != 0) {
            return err;
        }
    }

    return 0;
}

/*!
 * @brief 保存フロア読み込みのサブ関数 / Actually load and verify a floor save data
 * @param creature クリーチャーへの参照
 * @param sf_ptr 保存フロア読み込み先
 * @return 成功したらtrue
 */
static bool load_floor_aux(CreatureEntity &creature, saved_floor_type *sf_ptr)
{
    load_xor_byte = 0;
    strip_bytes(1);

    v_check = 0L;
    x_check = 0L;

    auto &system = AngbandSystem::get_instance();
    system.set_version({ H_VER_MAJOR, H_VER_MINOR, H_VER_PATCH, H_VER_EXTRA });
    loading_savefile_version = SAVEFILE_VERSION;

    if (saved_floor_file_sign != rd_u32b()) {
        return false;
    }

    if (rd_saved_floor(creature, sf_ptr)) {
        return false;
    }
    auto n_v_check = v_check;
    auto c_v_check = rd_u32b();
    if (c_v_check != n_v_check) {
        return true;
    }

    auto n_x_check = x_check;
    return rd_u32b() == n_x_check;
}

/*!
 * @brief 一時保存フロア情報を読み込む / Attempt to load the temporarily saved-floor data
 * @param creature クリーチャーへの参照
 * @param sf_ptr 保存フロア読み込み先
 * @param mode オプション
 * @return 成功したらtrue
 */
bool load_floor(CreatureEntity &creature, saved_floor_type *sf_ptr, BIT_FLAGS mode)
{
    const auto finalizer = util::make_finalizer([backup = loading_character_encoding]() {
        loading_character_encoding = backup;
    });

    /*
     * Temporary files are always written in system depended kanji
     * code.
     */
    loading_character_encoding = SYSTEM_CHARACTER_ENCODING;

    std::istream *old_fff = nullptr;
    byte old_xor_byte = 0;
    uint32_t old_v_check = 0;
    uint32_t old_x_check = 0;
    AngbandVersion version_backup{};
    uint32_t old_loading_savefile_version = 0;
    auto &system = AngbandSystem::get_instance();
    if (mode & SLF_SECOND) {
        old_fff = loading_savefile;
        old_xor_byte = load_xor_byte;
        old_v_check = v_check;
        old_x_check = x_check;
        version_backup = system.get_version();
        old_loading_savefile_version = loading_savefile_version;
    }

    auto floor_savefile = savefile.string();
    const auto ext = fmt::format(".F{:02}", sf_ptr->savefile_id);
    floor_savefile.append(ext);

    safe_setuid_grab();
    auto ifs = open_ifstream(floor_savefile, std::ios::binary);
    safe_setuid_drop();

    // 例外で抜けても破棄した ifs を指したままにしない (SLF_SECOND なら呼び出し元のストリームに戻す)
    const auto restore_stream = util::make_finalizer([old_fff] { loading_savefile = old_fff; });
    bool is_save_successful = static_cast<bool>(ifs);
    if (is_save_successful) {
        loading_savefile = &ifs;
        is_save_successful = load_floor_aux(creature, sf_ptr);
        if (ifs.bad()) {
            is_save_successful = false;
        }

        ifs.close();
        safe_setuid_grab();
        if (!(mode & SLF_NO_KILL)) {
            (void)fd_kill(floor_savefile);
        }

        safe_setuid_drop();
    }

    if (mode & SLF_SECOND) {
        load_xor_byte = old_xor_byte;
        v_check = old_v_check;
        x_check = old_x_check;
        system.set_version(version_backup);
        loading_savefile_version = old_loading_savefile_version;
    }

    return is_save_successful;
}
