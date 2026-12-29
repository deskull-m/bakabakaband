/*!
 * @brief ソウル合成 (market/building-craft-soul.cpp) のテスト (Issue #159)
 *
 * ソウルの宿主モンスターの種族性質に対応し、対象武器がまだ持たないスレイ特性の
 * 集め方を確かめる。
 */

#include "market/building-craft-soul.h"
#include "monster-race/race-kind-flags.h"
#include "object-enchant/tr-types.h"
#include "object/tval-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "test/scoped-vector-wrapper.h"
#include <algorithm>
#include <doctest/doctest.h>
#include <vector>

namespace {

//! 特性を持たない剣のベースアイテムを 1 種類だけ用意し、そのアイテムを返す。
ItemEntity make_plain_sword()
{
    auto &baseitems = BaseitemList::get_instance();
    baseitems.resize(2);
    auto &baseitem = baseitems.get_baseitem(1);
    baseitem.name = "Test";
    baseitem.bi_key = BaseitemKey(ItemKindType::SWORD, 1);
    ItemEntity item;
    item.bi_id = 1;
    item.bi_key = baseitem.bi_key;
    return item;
}

bool contains(const std::vector<tr_type> &candidates, tr_type flag)
{
    return std::find(candidates.begin(), candidates.end(), flag) != candidates.end();
}

}

TEST_CASE("collect_soul_slay_candidates")
{
    test::ScopedVectorWrapper<BaseitemList> saved_baseitems{ BaseitemList::get_instance() };
    const auto weapon = make_plain_sword();

    SUBCASE("宿主の種族性質に対応するスレイを集める")
    {
        MonraceDefinition monrace;
        monrace.kind_flags.set(MonsterKindType::DRAGON);
        const auto candidates = collect_soul_slay_candidates(monrace, weapon);
        CHECK(candidates == std::vector<tr_type>{ TR_SLAY_DRAGON });
    }

    SUBCASE("複数の種族性質はテーブル順で集める")
    {
        MonraceDefinition monrace;
        monrace.kind_flags.set({ MonsterKindType::DRAGON, MonsterKindType::UNDEAD });
        const auto candidates = collect_soul_slay_candidates(monrace, weapon);
        // テーブル順は UNDEAD が DRAGON より先。
        CHECK(candidates == std::vector<tr_type>{ TR_SLAY_UNDEAD, TR_SLAY_DRAGON });
    }

    SUBCASE("対象が既に持つスレイは重複して集めない")
    {
        MonraceDefinition monrace;
        monrace.kind_flags.set(MonsterKindType::DRAGON);
        auto armed_weapon = make_plain_sword();
        armed_weapon.art_flags.set(TR_SLAY_DRAGON);
        CHECK(collect_soul_slay_candidates(monrace, armed_weapon).empty());
    }

    SUBCASE("対応するスレイを持たない種族性質は集めない")
    {
        MonraceDefinition monrace;
        monrace.kind_flags.set(MonsterKindType::ANGEL);
        CHECK(collect_soul_slay_candidates(monrace, weapon).empty());
    }

    SUBCASE("種族性質が無ければ空")
    {
        const MonraceDefinition monrace;
        CHECK(collect_soul_slay_candidates(monrace, weapon).empty());
    }

    SUBCASE("動物・邪悪など複数対応を個別に拾える")
    {
        MonraceDefinition monrace;
        monrace.kind_flags.set({ MonsterKindType::ANIMAL, MonsterKindType::EVIL });
        const auto candidates = collect_soul_slay_candidates(monrace, weapon);
        CHECK(candidates.size() == 2);
        CHECK(contains(candidates, TR_SLAY_ANIMAL));
        CHECK(contains(candidates, TR_SLAY_EVIL));
    }
}
