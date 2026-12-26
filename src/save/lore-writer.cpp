#include "load/load-util.h"
#include "load/old/monster-flag-types-savefile50.h"
#include "save/save-util.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-records.h"
#include "util/bit-flags-calculator.h"

/*!
 * @brief モンスターの思い出を書き込む / Write a "lore" record
 * @param r_idx モンスター種族ID
 */
void wr_lore(MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    const auto &monrace_records = MonraceRecords::get_instance();
    wr_s16b(monrace_records.get_seen_count(monrace_id));
    wr_s16b(static_cast<short>(monrace.get_killed_player_count()));
    wr_s16b(static_cast<short>(monrace.get_witnessed_kills_this_game()));
    wr_s16b(static_cast<short>(monrace.get_kills_this_game()));
    wr_s16b(static_cast<short>(monrace.get_kills_all_games()));

    wr_byte(monrace.get_woken_count());
    wr_byte(monrace.get_unnoticed_count());

    uint8_t tmp8u = monrace.knows_evolution() ? 1 : 0;
    wr_byte(tmp8u);

    wr_byte(static_cast<uint8_t>(monrace.get_most_gold_dropped()));
    wr_byte(static_cast<uint8_t>(monrace.get_most_items_dropped()));

    wr_byte(0); /* unused now */
    wr_byte(monrace.get_seen_spell_kinds_count());

    // r_blowsのサイズと内容を保存（下位互換性のため最低4個は保存）
    for (size_t i = 0; i < 4; i++) {
        wr_byte(i < monrace.get_seen_blows().size() ? monrace.get_seen_blows()[i] : 0);
    }
    // 4個を超える部分は拡張データとして保存（将来の互換性のため）
    if (monrace.get_seen_blows().size() > 4) {
        for (size_t i = 4; i < monrace.get_seen_blows().size(); i++) {
            wr_byte(monrace.get_seen_blows()[i]);
        }
    }

    wr_FlagGroup(monrace.get_known_resistances(), wr_byte);
    wr_FlagGroup(monrace.get_known_abilities(), wr_byte);
    wr_FlagGroup(monrace.get_known_auras(), wr_byte);
    wr_FlagGroup(monrace.get_known_habits(), wr_byte);
    wr_FlagGroup(monrace.get_known_creature_kinds(), wr_byte);
    wr_FlagGroup(monrace.get_known_eras(), wr_byte);
    wr_FlagGroup(monrace.get_known_drops(), wr_byte);
    wr_FlagGroup(monrace.get_known_movements(), wr_byte);
    wr_FlagGroup(monrace.get_known_special_traits(), wr_byte);
    wr_FlagGroup(monrace.get_known_other_traits(), wr_byte);

    wr_s16b(static_cast<int16_t>(monrace.mob_num));
    wr_s16b(monrace.floor_id);

    wr_s16b(monrace.get_defeat_level());
    wr_u32b(monrace.get_defeat_time());
    wr_byte(0);
}
