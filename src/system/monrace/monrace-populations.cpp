/*!
 * @file monrace-populations.cpp
 * @brief モンスター種族の現在の存在数と所在階の一覧
 */

#include "system/monrace/monrace-populations.h"
#include "system/angband-exceptions.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "util/enum-converter.h"
#include <fmt/format.h>

MonracePopulations MonracePopulations::instance{};

MonracePopulations::~MonracePopulations() = default;

/*!
 * @brief 唯一の一覧を返す
 */
MonracePopulations &MonracePopulations::get_instance()
{
    return instance;
}

/*!
 * @brief 種族一覧にある各種族の存在数を 0 で作り直す
 */
void MonracePopulations::initialize()
{
    this->populations.clear();
    for (const auto &[monrace_id, monrace] : MonraceList::get_instance()) {
        auto &population = this->populations.try_emplace(monrace_id).first->second;

        // 馬鹿馬鹿独自仕様: 生成可能な残り数 (max_num) は savefile に保存されず、ロード時に定義の
        // 動員可能数 (mob_num) から復元する。種族定義ロード直後の初期値もこれに揃える。
        population.set_max_number(monrace->mob_num);
    }
}

/*!
 * @brief 登録済みの種族IDの存在数が無ければ、0 で足す
 * @param monrace_id モンスター種族ID
 */
void MonracePopulations::ensure(MonraceId monrace_id)
{
    this->validate(monrace_id);
    this->populations.try_emplace(monrace_id);
}

/*!
 * @brief 種族IDの存在数を返す
 * @param monrace_id モンスター種族ID
 */
const MonracePopulation &MonracePopulations::get_population(MonraceId monrace_id) const
{
    this->validate(monrace_id);
    return this->populations.at(monrace_id);
}

/*!
 * @brief 種族IDの存在数を返す
 * @param monrace_id モンスター種族ID
 */
MonracePopulation &MonracePopulations::get_population(MonraceId monrace_id)
{
    this->validate(monrace_id);
    return this->populations.at(monrace_id);
}

/*!
 * @brief 現在フロアに存在している各種族の数を全て 0 にする
 */
void MonracePopulations::reset_current_numbers()
{
    for (auto &entry : this->populations) {
        entry.second.reset_current_numbers();
    }
}

/*!
 * @brief 種族IDを受け付けられるか確かめる
 * @param monrace_id モンスター種族ID
 * @details 負のIDと、種族一覧に無いIDは受け付けない。
 */
void MonracePopulations::validate(MonraceId monrace_id) const
{
    const auto index = enum2i(monrace_id);
    if ((index < 0) || !MonraceList::get_instance().contains(monrace_id)) {
        THROW_EXCEPTION(std::runtime_error, fmt::format("Invalid monster race ID: {}", index));
    }
}
