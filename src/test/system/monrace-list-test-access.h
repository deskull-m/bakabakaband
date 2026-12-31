#pragma once

#include "system/monrace/monrace-configs.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "test/definitions-reader/scoped-reader-state.h"
#include <map>
#include <memory>
#include <vector>

namespace test {
/*!
 * @brief テストの間だけ MonraceList と表示シンボル一覧の中身を空にし、スコープを抜けるときに元へ戻す
 * @details 種族の一覧を差し替えるため monraces を退避し、添字キャッシュ (monrace_flat_cache)
 *          は退避後の shared_ptr を指す宙ぶらりんのポインタになるので空にする。
 *          表示シンボル一覧 (MonraceConfigs) も種族IDをキーに持つため同時に退避する。
 */
class MonraceListTestAccess {
public:
    MonraceListTestAccess()
        : monraces(MonraceList::get_instance())
        , monrace_configs(MonraceConfigs::get_instance())
        , monrace_populations(MonracePopulations::get_instance())
        , reader_state()
    {
        this->monraces.monraces.swap(this->saved_monraces);
        this->monraces.monrace_flat_cache.clear();
        this->monrace_configs.configs.swap(this->saved_configs);
        this->monrace_populations.populations.swap(this->saved_populations);
    }

    MonraceListTestAccess(const MonraceListTestAccess &) = delete;
    MonraceListTestAccess &operator=(const MonraceListTestAccess &) = delete;

    ~MonraceListTestAccess()
    {
        this->monraces.monraces.swap(this->saved_monraces);
        this->monraces.monrace_flat_cache.clear();
        this->monrace_configs.configs.swap(this->saved_configs);
        this->monrace_populations.populations.swap(this->saved_populations);
    }

private:
    MonraceList &monraces;
    std::map<MonraceId, std::shared_ptr<MonraceDefinition>> saved_monraces;
    MonraceConfigs &monrace_configs;
    MonraceConfigs::Container saved_configs;
    MonracePopulations &monrace_populations;
    MonracePopulations::Container saved_populations;
    ScopedReaderState reader_state;
};
}
