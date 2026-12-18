/*!
 * @brief アイテムが特定種別のものであるかどうかの判定関数群
 * @date 2018/12/15
 * @author deskull
 */

#include "object/object-kind-hook.h"
#include "object/tval-types.h"
#include "sv-definition/sv-amulet-types.h"
#include "sv-definition/sv-other-types.h"
#include "sv-definition/sv-ring-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include <algorithm>
#include <map>
#include <sstream>
#include <vector>

/*!
 * @brief オブジェクトが薬かどうかを判定する /
 * @param bi_id 判定したいオブジェクトのベースアイテムID
 * @return オブジェクトが薬ならばTRUEを返す
 */
bool kind_is_potion(short bi_id)
{
    return BaseitemList::get_instance().get_baseitem(bi_id).bi_key.tval() == ItemKindType::POTION;
}

bool kind_is_nasty(short bi_id)
{
    return BaseitemList::get_instance().get_baseitem(bi_id).flags.has(TR_NASTY);
}

bool kind_is_sushi(short bi_id)
{
    return BaseitemList::get_instance().get_baseitem(bi_id).flags.has(TR_SUSHI);
}

/*!
 * @brief ベースアイテムが上質として扱われるかどうかを返す。
 * Hack -- determine if a template is "good"
 * @param bi_id 判定したいベースアイテムのID
 * @return ベースアイテムが上質ならばTRUEを返す。
 */
bool kind_is_good(short bi_id)
{
    const auto &baseitem = BaseitemList::get_instance().get_baseitem(bi_id);
    const auto &bi_key = baseitem.bi_key;

    // 防具は AC の修正値が負でなければ上質
    if (bi_key.is_protector()) {
        return baseitem.to_a >= 0;
    }

    // 武器は命中・ダメージの修正値が負でなければ上質
    if (bi_key.is_weapon()) {
        return (baseitem.to_h >= 0) && (baseitem.to_d >= 0);
    }

    // 魔法書は 3 冊目以降なら上質 (秘術の魔法書を除く)
    if (bi_key.is_spell_book()) {
        return bi_key.is_high_level_book();
    }

    switch (bi_key.tval()) {
    // 矢弾は矢・ボルトなら上質
    case ItemKindType::BOLT:
    case ItemKindType::ARROW:
        return true;

    // 指輪はスピード・王者の加護の指輪なら上質
    case ItemKindType::RING:
        return (bi_key.sval() == SV_RING_SPEED) || (bi_key.sval() == SV_RING_LORDLY);

    // アミュレットは賢者・耐性のアミュレットなら上質
    case ItemKindType::AMULET:
        return (bi_key.sval() == SV_AMULET_THE_MAGI) || (bi_key.sval() == SV_AMULET_RESISTANCE);
    default:
        return false;
    }
}
