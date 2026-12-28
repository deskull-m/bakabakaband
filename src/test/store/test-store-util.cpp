/*!
 * @brief 店舗 (Store) のテスト
 *
 * 店舗が自分の種類を保持し、その種類と店主の番号から店主の情報を引けることと、
 * 仕入れる杖の充填数の候補を集めることを検証する。
 */

#include "store/store-util.h"

#include "object/tval-types.h"
#include "store/store-owners.h"

#include <doctest/doctest.h>

namespace {
/*!
 * @brief 店舗の在庫に、ベースアイテムの番号を目印にしたアイテムを並べる
 * @param store 並べる店舗
 * @param bi_ids 並べるアイテムのベースアイテムの番号
 * @param stock_size 在庫の枠の数
 */
void stock_items(Store &store, std::initializer_list<short> bi_ids, short stock_size)
{
    REQUIRE_LE(bi_ids.size(), static_cast<size_t>(stock_size));
    store.stock.clear();
    for (auto i = 0; i < stock_size; ++i) {
        store.stock.push_back(std::make_unique<ItemEntity>());
    }

    store.stock_size = stock_size;
    store.stock_num = 0;
    for (const auto bi_id : bi_ids) {
        auto &item = *store.stock[store.stock_num++];
        item.bi_id = bi_id;
        item.number = 1;
    }
}

/*!
 * @brief 店舗の在庫に並んでいるアイテムの種類と充填数を書き換える
 * @param store 書き換える店舗
 * @param tval アイテムの種類
 * @param pvals 枠の順の充填数
 */
void set_charges(Store &store, ItemKindType tval, std::initializer_list<short> pvals)
{
    REQUIRE_EQ(pvals.size(), static_cast<size_t>(store.stock_num));
    auto slot = 0;
    for (const auto pval : pvals) {
        auto &item = *store.stock[slot++];
        item.bi_key = BaseitemKey(tval, item.bi_id);
        item.pval = pval;
    }
}

/*!
 * @brief これから仕入れるアイテムを作る
 * @param tval アイテムの種類
 * @param bi_id ベースアイテムの番号
 * @return アイテム
 */
ItemEntity make_new_item(ItemKindType tval, short bi_id)
{
    ItemEntity item;
    item.bi_id = bi_id;
    item.bi_key = BaseitemKey(tval, bi_id);
    item.number = 1;
    return item;
}
}

TEST_CASE("Store keeps the sale type it was created with")
{
    for (const auto sale_type : STORE_SALE_TYPE_LIST) {
        CAPTURE(sale_type);
        const Store store(sale_type);
        CHECK(store.get_sale_type() == sale_type);
    }
}

TEST_CASE("Store::get_owner returns the owner of its sale type and owner index")
{
    // CAPTURE() は内部でラムダを生成するが、構造化束縛の名前はそこへ取り込めない
    // (clang はエラーにする) ため、通常の変数で受ける
    for (const auto &owner_entry : owners) {
        const auto sale_type = owner_entry.first;
        const auto &owner_list = owner_entry.second;
        CAPTURE(sale_type);
        Store store(sale_type);
        for (auto i = 0U; i < owner_list.size(); ++i) {
            CAPTURE(i);
            store.owner = static_cast<uint8_t>(i);
            CHECK(&store.get_owner() == &owner_list[i]);
        }
    }
}

TEST_CASE("Store::collect_same_staff_pvals returns the charges of the same staffs")
{
    Store store(StoreSaleType::MAGIC);
    stock_items(store, { 11, 12, 11, 13 }, 5);
    set_charges(store, ItemKindType::STAFF, { 4, 8, 7, 9 });
    CHECK_EQ(store.collect_same_staff_pvals(make_new_item(ItemKindType::STAFF, 11)), std::vector<short>{ 4, 7 });
    CHECK_EQ(store.collect_same_staff_pvals(make_new_item(ItemKindType::STAFF, 12)), std::vector<short>{ 8 });
    CHECK_UNARY(store.collect_same_staff_pvals(make_new_item(ItemKindType::STAFF, 14)).empty());
}

TEST_CASE("Store::collect_same_staff_pvals ignores wands because their charges are totals of the stacks")
{
    Store store(StoreSaleType::MAGIC);
    stock_items(store, { 11, 11 }, 3);
    set_charges(store, ItemKindType::WAND, { 40, 65 });
    CHECK_UNARY(store.collect_same_staff_pvals(make_new_item(ItemKindType::WAND, 11)).empty());
}
