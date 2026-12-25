/*!
 * @file test-full-body-armor.cpp
 * @brief 全身鎧 (体の枠に入れ、頭・腕・足も覆う防具) の装備の規則を確かめる (Issue #568)
 */

#include "artifact/fixed-art-types.h"
#include "inventory/inventory-slot-types.h"
#include "object-enchant/tr-types.h"
#include "object/object-info.h"
#include "object/tval-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/baseitem/baseitem-record.h"
#include "system/baseitem/baseitem-records.h"
#include "system/creature-entity.h"
#include "system/item-entity.h"
#include "system/player-type-definition.h"
#include "test/scoped-vector-wrapper.h"
#include <doctest/doctest.h>
#include <memory>
#include <vector>

namespace {
constexpr short FULL_BODY_ARMOR_ID = 1;
constexpr short PLATE_ID = 2;
constexpr short HELM_ID = 3;
constexpr short GLOVES_ID = 4;
constexpr short BOOTS_ID = 5;
constexpr short SHIELD_ID = 6;

void define_baseitem(short bi_id, ItemKindType tval)
{
    auto &baseitem = BaseitemList::get_instance().get_baseitem(bi_id);
    baseitem.name = "Test";
    baseitem.bi_key = BaseitemKey(tval, bi_id);
}

ItemEntity make_item(short bi_id)
{
    ItemEntity item;
    item.bi_id = bi_id;
    item.bi_key = BaseitemList::get_instance().get_baseitem(bi_id).bi_key;
    item.number = 1;
    return item;
}
}

TEST_CASE("full-body armor")
{
    test::ScopedVectorWrapper<BaseitemList> saved_items{ BaseitemList::get_instance() };
    test::ScopedVectorWrapper<BaseitemRecords> saved_records{ BaseitemRecords::get_instance() };
    BaseitemList::get_instance().resize(7);
    BaseitemRecords::get_instance().initialize(7);
    define_baseitem(FULL_BODY_ARMOR_ID, ItemKindType::HARD_ARMOR);
    BaseitemList::get_instance().get_baseitem(FULL_BODY_ARMOR_ID).flags.set(TR_FULL_BODY);
    define_baseitem(PLATE_ID, ItemKindType::HARD_ARMOR);
    define_baseitem(HELM_ID, ItemKindType::HELM);
    define_baseitem(GLOVES_ID, ItemKindType::GLOVES);
    define_baseitem(BOOTS_ID, ItemKindType::BOOTS);
    define_baseitem(SHIELD_ID, ItemKindType::SHIELD);

    auto player_ptr = std::make_unique<PlayerType>();
    auto &player = *player_ptr;

    SUBCASE("フラグを持つ品だけが全身鎧と判定され、固定アーティファクトでも変わらない")
    {
        CHECK(make_item(FULL_BODY_ARMOR_ID).is_full_body_armor());
        CHECK_FALSE(make_item(PLATE_ID).is_full_body_armor());
        CHECK_FALSE(ItemEntity().is_full_body_armor());

        auto artifact = make_item(FULL_BODY_ARMOR_ID);
        artifact.fa_id = FixedArtifactId::JUDGE;
        CHECK(artifact.is_full_body_armor());
    }

    SUBCASE("着ている間だけ頭・腕・足が覆われる")
    {
        for (const int slot : { INVEN_HEAD, INVEN_ARMS, INVEN_FEET }) {
            CHECK_FALSE(player.is_slot_covered(slot));
            CHECK(player.resolve_armor_slot(slot) == slot);
        }

        *player.inventory[INVEN_BODY] = make_item(PLATE_ID);
        CHECK_FALSE(player.is_slot_covered(INVEN_HEAD));

        *player.inventory[INVEN_BODY] = make_item(FULL_BODY_ARMOR_ID);
        for (const int slot : { INVEN_HEAD, INVEN_ARMS, INVEN_FEET }) {
            CHECK(player.is_slot_covered(slot));
            CHECK(player.resolve_armor_slot(slot) == INVEN_BODY);
        }

        for (const int slot : { INVEN_BODY, INVEN_OUTER, INVEN_SUB_HAND, INVEN_NECK }) {
            CHECK_FALSE(player.is_slot_covered(slot));
            CHECK(player.resolve_armor_slot(slot) == slot);
        }
    }

    SUBCASE("全身鎧を着るには、着けている頭・腕・足の品を外す必要がある")
    {
        const auto armor = make_item(FULL_BODY_ARMOR_ID);
        CHECK(wield_slot(player, armor) == INVEN_BODY);
        CHECK(player.find_conflicting_armor_slots(armor, INVEN_BODY).empty());

        *player.inventory[INVEN_SUB_HAND] = make_item(SHIELD_ID);
        CHECK(player.find_conflicting_armor_slots(armor, INVEN_BODY).empty());

        *player.inventory[INVEN_HEAD] = make_item(HELM_ID);
        *player.inventory[INVEN_FEET] = make_item(BOOTS_ID);
        CHECK(player.find_conflicting_armor_slots(armor, INVEN_BODY) == std::vector<int>{ INVEN_HEAD, INVEN_FEET });
        CHECK(player.find_conflicting_armor_slots(make_item(PLATE_ID), INVEN_BODY).empty());
    }

    SUBCASE("全身鎧を着ている間は、頭・腕・足の品と両立しない")
    {
        *player.inventory[INVEN_BODY] = make_item(FULL_BODY_ARMOR_ID);
        CHECK(player.find_conflicting_armor_slots(make_item(GLOVES_ID), INVEN_ARMS) == std::vector<int>{ INVEN_BODY });
        CHECK(player.find_conflicting_armor_slots(make_item(SHIELD_ID), INVEN_SUB_HAND).empty());
        CHECK(player.find_conflicting_armor_slots(make_item(PLATE_ID), INVEN_BODY).empty());
    }

    SUBCASE("自動装備は両立しない品を所持品に入れる")
    {
        CHECK(player.acquire_item(make_item(HELM_ID)) == INVEN_HEAD);
        CHECK(player.acquire_item(make_item(FULL_BODY_ARMOR_ID)) < INVEN_PACK);
        CHECK_FALSE(player.inventory[INVEN_BODY]->is_valid());

        player.inventory[INVEN_HEAD]->wipe();
        CHECK(player.acquire_item(make_item(FULL_BODY_ARMOR_ID)) == INVEN_BODY);
        CHECK(player.acquire_item(make_item(GLOVES_ID)) < INVEN_PACK);
        CHECK_FALSE(player.inventory[INVEN_ARMS]->is_valid());
    }
}
