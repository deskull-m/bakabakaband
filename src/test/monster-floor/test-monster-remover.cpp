/*!
 * @file test-monster-remover.cpp
 * @brief モンスターと共に失われる固定アーティファクトの生成済みフラグの扱い
 */

#include "artifact/fixed-art-types.h"
#include "game-option/birth-options.h"
#include "inventory/inventory-slot-types.h"
#include "monster-floor/monster-remover.h"
#include "object/tval-types.h"
#include "system/artifact-type-definition.h"
#include "system/artifact/artifact-record.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/baseitem/baseitem-record.h"
#include "system/baseitem/baseitem-records.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/monster-corpse.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "test/scoped-vector-wrapper.h"
#include "test/system/monrace-list-test-access.h"
#include "test/system/monrace-records-test-access.h"
#include "world/world.h"
#include <doctest/doctest.h>

namespace {
constexpr auto TEST_FA_ID = static_cast<FixedArtifactId>(1);
constexpr auto TEST_MONRACE_ID = static_cast<MonraceId>(1);

/*!
 * @brief オプションとダンジョン生成済みフラグをテスト後に戻す
 */
class ScopedPreserveState {
public:
    ScopedPreserveState(bool new_preserve_mode, bool new_character_dungeon)
        : old_preserve_mode(preserve_mode)
        , old_character_dungeon(AngbandWorld::get_instance().character_dungeon)
    {
        preserve_mode = new_preserve_mode;
        AngbandWorld::get_instance().character_dungeon = new_character_dungeon;
    }

    ~ScopedPreserveState()
    {
        preserve_mode = this->old_preserve_mode;
        AngbandWorld::get_instance().character_dungeon = this->old_character_dungeon;
    }

    ScopedPreserveState(const ScopedPreserveState &) = delete;
    ScopedPreserveState &operator=(const ScopedPreserveState &) = delete;

private:
    bool old_preserve_mode;
    bool old_character_dungeon;
};
}

TEST_CASE("Fixed artifacts lost with a monster")
{
    test::MonraceRecordsTestAccess monrace_records_guard;
    test::MonraceListTestAccess monraces_guard;
    MonraceList::get_instance().emplace(TEST_MONRACE_ID);

    test::ScopedVectorWrapper<BaseitemList> baseitems_guard{ BaseitemList::get_instance() };
    test::ScopedVectorWrapper<BaseitemRecords> records_guard{ BaseitemRecords::get_instance() };
    auto &baseitems = BaseitemList::get_instance();
    baseitems.resize(2);
    BaseitemRecords::get_instance().initialize(2);
    auto &baseitem = baseitems.get_baseitem(1);
    baseitem.bi_key = BaseitemKey(ItemKindType::SWORD, 4);

    auto &artifacts = ArtifactList::get_instance();
    if (artifacts.empty()) {
        artifacts.emplace(TEST_FA_ID, ArtifactType());
    }

    auto &records = ArtifactRecords::get_instance();
    records.set_generated(TEST_FA_ID, true);

    CreatureEntity monster;
    monster.init_monster_profile();
    monster.set_r_idx(TEST_MONRACE_ID);
    monster.set_ap_r_idx(TEST_MONRACE_ID);
    auto &held = *monster.inventory[INVEN_MAIN_HAND];
    held.bi_id = 1;
    held.bi_key = baseitem.bi_key;
    held.number = 1;
    held.fa_id = TEST_FA_ID;

    SUBCASE("An unidentified one can be generated again in preserve mode")
    {
        ScopedPreserveState state(true, true);
        release_held_fixed_artifacts(monster);
        CHECK_FALSE(records.get_generated(TEST_FA_ID));
    }

    SUBCASE("An identified one stays generated")
    {
        ScopedPreserveState state(true, true);
        held.ident.set(IdentificationFlag::KNOWN);
        release_held_fixed_artifacts(monster);
        CHECK(records.get_generated(TEST_FA_ID));
    }

    SUBCASE("It stays generated without preserve mode")
    {
        ScopedPreserveState state(false, true);
        release_held_fixed_artifacts(monster);
        CHECK(records.get_generated(TEST_FA_ID));
    }

    SUBCASE("It is released while the floor is being generated even without preserve mode")
    {
        ScopedPreserveState state(false, false);
        release_held_fixed_artifacts(monster);
        CHECK_FALSE(records.get_generated(TEST_FA_ID));
    }

    SUBCASE("One moved into a corpse stays generated")
    {
        ScopedPreserveState state(true, true);
        const MonsterCorpse corpse(monster);
        monster.discard_all_inventory();
        release_held_fixed_artifacts(monster);
        CHECK(records.get_generated(TEST_FA_ID));
        CHECK(corpse.body.inventory[INVEN_MAIN_HAND]->is_specific_artifact(TEST_FA_ID));
    }

    records.set_generated(TEST_FA_ID, false);
}
