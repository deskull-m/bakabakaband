/*!
 * @file monrace-configs.h
 * @brief プレイヤーが変えたモンスター種族の表示シンボル一覧
 */

#pragma once

#include "system/monrace/monrace-config.h"
#include "util/abstract-map-wrapper.h"

enum class MonraceId : short;
namespace test {
class MonraceListTestAccess;
}

class MonraceConfigs : public util::AbstractMapWrapper<MonraceId, MonraceConfig> {
public:
    MonraceConfigs(const MonraceConfigs &) = delete;
    MonraceConfigs &operator=(const MonraceConfigs &) = delete;
    MonraceConfigs(MonraceConfigs &&) = delete;
    MonraceConfigs &operator=(MonraceConfigs &&) = delete;
    ~MonraceConfigs() override;

    static MonraceConfigs &get_instance();
    void initialize();
    void ensure(MonraceId monrace_id);
    const MonraceConfig &get_config(MonraceId monrace_id) const;
    MonraceConfig &get_config(MonraceId monrace_id);
    DisplaySymbol get_symbol(MonraceId monrace_id) const;
    void reset_from_definitions();

private:
    friend class test::MonraceListTestAccess;

    MonraceConfigs() = default;

    static MonraceConfigs instance;
    Container configs;

    void validate(MonraceId monrace_id) const;

    Container &get_inner_container() override
    {
        return this->configs;
    }
};
