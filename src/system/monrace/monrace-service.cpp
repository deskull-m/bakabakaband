#include "system/monrace/monrace-service.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-population.h"
#include "system/monrace/monrace-populations.h"
#include "system/monrace/monrace-records.h"
#include "system/system-variables.h"
#include "util/string-processor.h"

namespace {
const MonraceDefinition &definition_of(MonraceId monrace_id)
{
    return MonraceList::get_instance().get_monrace(monrace_id);
}

MonracePopulation &population_of(MonraceId monrace_id)
{
    return MonracePopulations::get_instance().get_population(monrace_id);
}
}

/*!
 * @brief モンスターを引数で与えたフィルタ関数で検索する
 *
 * @param filter このフィルタ関数がtrueを返すモンスターを検索する
 * @param is_known_only trueならばプレイヤーが既知のモンスターのみを対象とする。falseならば全てのモンスターを対象とする。
 * @return std::vector<MonraceId> 検索結果のモンスター種族IDリスト
 */
std::vector<MonraceId> MonraceService::search(const std::function<bool(const MonraceDefinition &)> &filter, bool is_known_only)
{
    std::vector<MonraceId> result_ids;
    const auto &records = MonraceRecords::get_instance();
    for (const auto &[id, monrace] : MonraceList::get_instance()) {
        if (!monrace->is_valid()) {
            continue;
        }

        if (is_known_only && !records.has_been_seen(id)) {
            continue;
        }

        if (filter(*monrace)) {
            result_ids.push_back(id);
        }
    }

    return result_ids;
}

/*!
 * @brief モンスターを名前で検索する
 *
 * 引数で与えた名前を含む(部分一致)モンスターを検索する。
 *
 * @param name 検索するモンスターの名前
 * @param is_known_only trueならばプレイヤーが既知のモンスターのみを対象とする。falseならば全てのモンスターを対象とする。
 * @return std::vector<MonraceId> 検索結果のモンスター種族IDリスト
 */
std::vector<MonraceId> MonraceService::search_by_name(std::string_view name, bool is_known_only)
{
    std::vector<MonraceId> result_ids;
    const auto lowered_search_name = str_tolower(name);

    auto filter = [&](const MonraceDefinition &monrace) {
        const auto lowered_en_name = str_tolower(monrace.name.en_string());

#ifdef JP
        return str_find(lowered_en_name, lowered_search_name) || str_find(monrace.name.string(), lowered_search_name);
#else
        return str_find(lowered_en_name, lowered_search_name);
#endif
    };

    return search(std::move(filter), is_known_only);
}

/*!
 * @brief モンスターのシンボルで検索する
 *
 * @param symbol 検索するモンスターのシンボル
 * @param is_known_only trueならばプレイヤーが既知のモンスターのみを対象とする。falseならば全てのモンスターを対象とする。
 * @return std::vector<MonraceId> 検索結果のモンスター種族IDリスト
 */
std::vector<MonraceId> MonraceService::search_by_symbol(char symbol, bool is_known_only)
{
    auto filter = [&](const MonraceDefinition &monrace) {
        return monrace.symbol_char_is_any_of(std::string(1, symbol));
    };

    return search(std::move(filter), is_known_only);
}

/*!
 * @brief 種族の出現規則から、残せる数の初期値を入れる
 * @param monrace_id 出現規則を持つ種族
 * @details 馬鹿馬鹿band独自の動員可能数 (mob_num) は種族定義側に残るため、こちらも併せて初期化する.
 */
void MonraceService::reset_max_number(MonraceId monrace_id)
{
    auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    auto &population = population_of(monrace_id);
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE) || monrace.population_flags.has(MonsterPopulationType::ONLY_ONE)) {
        population.set_max_number(MAX_UNIQUE_NUM);
        monrace.mob_num = MAX_UNIQUE_NUM;
        return;
    }

    if (monrace.population_flags.has(MonsterPopulationType::NAZGUL)) {
        population.set_max_number(MAX_NAZGUL_NUM);
        monrace.mob_num = MAX_NAZGUL_NUM;
        return;
    }

    if (monrace.population_flags.has(MonsterPopulationType::BUNBUN_STRIKER)) {
        population.set_max_number(MAX_BUNBUN_NUM);
        monrace.mob_num = MAX_BUNBUN_NUM;
        return;
    }

    population.set_max_number(monrace.mob_num);
}

/*!
 * @brief セーブデータから読んだ動員可能数 (mob_num) に合わせて、全種族の残せる数を入れ直す
 * @details 残せる数はセーブされず、ユニークやナズグルの種族定義にも動員可能数が無い。
 * 入れ直さないと 0 のままになり、生きているユニークが撃破済みとして扱われる.
 */
void MonraceService::restore_max_numbers()
{
    auto &monraces = MonraceList::get_instance();
    std::vector<MonraceId> dead_uniques;
    for (const auto &[monrace_id, monrace] : monraces) {
        auto &population = population_of(monrace_id);
        if (monrace->kind_flags.has(MonsterKindType::UNIQUE)) {
            population.set_max_number(MAX_UNIQUE_NUM);
            if (monrace->mob_num <= 0) {
                dead_uniques.push_back(monrace_id);
            }

            continue;
        }

        if (monrace->population_flags.has(MonsterPopulationType::ONLY_ONE)) {
            population.set_max_number(MAX_UNIQUE_NUM);
            continue;
        }

        if (monrace->population_flags.has(MonsterPopulationType::NAZGUL)) {
            population.set_max_number(monrace->mob_num);
            continue;
        }

        if (monrace->population_flags.has(MonsterPopulationType::BUNBUN_STRIKER)) {
            population.set_max_number(MAX_BUNBUN_NUM);
        }
    }

    // 合体・分離するユニークは片方を倒すともう片方も撃破済みになるので、全種族を入れ直した後でまとめて処理する
    for (const auto monrace_id : dead_uniques) {
        monraces.kill_unique_monster(monrace_id);
    }
}

/*!
 * @brief ユニークが撃破済みかを返す
 * @param monrace_id 種別を持つ種族
 * @return ユニークかつ動員可能数が 0 ならば true
 */
bool MonraceService::is_dead_unique(MonraceId monrace_id)
{
    return definition_of(monrace_id).kind_flags.has(MonsterKindType::UNIQUE) && (definition_of(monrace_id).mob_num == 0);
}

/*!
 * @brief ユニークが今の階に既にいるかを返す
 * @param monrace_id 種別を持つ種族
 * @return ユニークで、今の階に1体以上いるならば true
 */
bool MonraceService::is_unique_on_floor(MonraceId monrace_id)
{
    return definition_of(monrace_id).kind_flags.has(MonsterKindType::UNIQUE) && population_of(monrace_id).has_entity();
}

/*!
 * @brief 生きているか死んでいるユニークだけを、表示対象として残す
 * @param monrace_id 表示する種族
 * @param is_alive 生きているユニークのリストならば true、撃破したユニークのリストならば false
 * @return is_alive の条件に見合うユニークならば true
 * @details 闘技場のモンスターとは再戦できないので、生きているなら表示から外す.
 */
bool MonraceService::should_display(MonraceId monrace_id, bool is_alive)
{
    const auto &monrace = definition_of(monrace_id);
    if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return false;
    }

    const auto is_except_arena = is_alive ? (monrace.rarity > 100) && (monrace.misc_flags.has_not(MonsterMiscType::QUESTOR)) : false;
    if (is_except_arena) {
        return false;
    }

    const auto max_num = population_of(monrace_id).get_max_number();
    if (is_alive) {
        return max_num > 0;
    }

    return max_num == 0;
}

/*!
 * @brief この種族を今の階に生成できるかを返す
 * @param monrace_id 生成する種族
 * @return 生成できるならば true
 * @details ユニークとナズグルは、今いる数が残せる数 (または動員可能数) より少ないときだけ生成できる.
 */
bool MonraceService::can_generate(MonraceId monrace_id)
{
    const auto &monrace = definition_of(monrace_id);
    const auto &population = population_of(monrace_id);
    auto allows_generation = monrace.kind_flags.has_not(MonsterKindType::UNIQUE) && monrace.population_flags.has_not(MonsterPopulationType::NAZGUL);
    allows_generation |= population.get_current_number() < monrace.mob_num;
    allows_generation |= population.get_current_number() < population.get_max_number();
    return allows_generation;
}
