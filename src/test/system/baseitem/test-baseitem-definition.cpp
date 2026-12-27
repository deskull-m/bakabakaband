/*!
 * @brief ベースアイテム定義のテスト
 */

#include "system/baseitem/baseitem-definition.h"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("BaseitemDefinition::stripped_name removes trailing tilde and hash")
{
    BaseitemDefinition baseitem;

    baseitem.name = "Potion~";
    CHECK(baseitem.stripped_name() == "Potion ");

    baseitem.name = "Statue#";
    CHECK(baseitem.stripped_name() == "Statue ");
}

TEST_CASE("BaseitemDefinition::stripped_name removes both leading and trailing tilde and hash")
{
    BaseitemDefinition baseitem;

    baseitem.name = "#Statue#";
    CHECK(baseitem.stripped_name() == "Statue ");

    baseitem.name = "~Potion~";
    CHECK(baseitem.stripped_name() == "Potion ");
}

TEST_CASE("BaseitemDefinition::stripped_name keeps spaces between words")
{
    BaseitemDefinition baseitem;

    baseitem.name = "& Ration~ of Food";
    CHECK(baseitem.stripped_name() == "Ration of Food ");

    baseitem.name = "[Conjurings & Tricks]";
    CHECK(baseitem.stripped_name() == "[Conjurings & Tricks] ");
}

#ifdef JP
TEST_CASE("BaseitemDefinition::stripped_name removes a hash following a multibyte character")
{
    /*
     * 多バイト文字 (ル) の後続のバイトを読み飛ばしたうえで、その直後の '#' を空白にすることを確かめる。
     * テストデータは16進エスケープで書く (src/test/README.md を参照)。
     */
#ifdef UTF8
    const std::string ru = "\xe3\x83\xab"; // ル (UTF-8)
#endif
    BaseitemDefinition baseitem;
    baseitem.name = ru + "#";
    CHECK(baseitem.stripped_name() == ru + " ");
}

#endif
