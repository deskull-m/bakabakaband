#include "lore/monster-lore-snapshot.h"
#include "game-option/cheat-options.h"
#include "game-option/text-display-options.h"
#include "system/creature-entity.h"
#include "system/monrace/monrace-populations.h"
#include "system/monrace/monrace-records.h"
#include "world/world.h"

/*!
 * @brief 思い出の表示を決める今の値を写す
 * @param creature クリーチャーへの参照
 * @param monrace 思い出を表示するモンスター種族
 * @details 種族の思い出 (r_*) のうち、表示に使わない r_kind_flags は写さない
 * (種族の種別は倒した数と定義から表示する)。
 * 魔法の威力の計算には破滅の手で HP を使うが、思い出の破滅の手の威力は固定の文言 (40%-60%) なので、HP も写さない。
 */
MonsterLoreSnapshot::MonsterLoreSnapshot(const CreatureEntity &creature, const MonraceDefinition &monrace)
    : monrace_id(monrace.idx)
    , player_level(creature.get_level())
    , player_max_level(creature.get_max_plv())
    , is_wizard(AngbandWorld::get_instance().wizard)
    , knows_everything(cheat_know)
    , shows_summary(show_lore_summary)
    , shows_depth_in_feet(depth_in_feet)
    , has_been_seen(MonraceRecords::get_instance().has_been_seen(monrace.idx))
    , max_num(MonracePopulations::get_instance().get_population(monrace.idx).get_max_number())
    , r_deaths(monrace.get_killed_player_count())
    , r_pkills(monrace.get_witnessed_kills_this_game())
    , r_akills(monrace.get_kills_this_game())
    , r_tkills(monrace.get_kills_all_games())
    , r_wake(monrace.get_woken_count())
    , r_ignore(monrace.get_unnoticed_count())
    , r_can_evolve(monrace.knows_evolution())
    , r_drop_gold(monrace.get_most_gold_dropped())
    , r_drop_item(monrace.get_most_items_dropped())
    , r_cast_spell(monrace.get_seen_spell_kinds_count())
    , r_blows(monrace.get_seen_blows())
    , r_ability_flags(monrace.get_known_abilities())
    , r_aura_flags(monrace.get_known_auras())
    , r_behavior_flags(monrace.get_known_habits())
    , r_resistance_flags(monrace.get_known_resistances())
    , r_drop_flags(monrace.get_known_drops())
    , r_feature_flags(monrace.get_known_movements())
    , r_special_flags(monrace.get_known_special_traits())
    , r_misc_flags(monrace.get_known_other_traits())
{
}
