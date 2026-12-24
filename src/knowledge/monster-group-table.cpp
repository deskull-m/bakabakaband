/*
 * @brief シンボルテキストの配列群
 */

#include "knowledge/monster-group-table.h"
#include "locale/language-switcher.h"
#include "monster-race/monster-kind-type-name.h"
#include "monster-race/race-kind-flags.h"
#include "util/enum-converter.h"
#include <string>
#include <unordered_set>

namespace {
/*!
 * @brief 「既知のモンスター」の分類検索へ汎用的に追加する種族分類フラグの一覧を返す
 * @details UNIQUE は専用の「ユニーク」グループで扱い、Amberite 等の個別グループが
 *          既にある分類は重複を避けて除外する。それ以外の全 MonsterKindType を
 *          出現順で追加し、全種族分類フラグを検索可能にする (#966)。
 *          MONSTER_KINDS_GROUP (表示名) と MONRACE_CHARACTERS_GROUP (キー) の双方が
 *          本関数の同一順序を参照するため、両者の添字は常に一致する。
 */
const std::vector<MonsterKindType> &appended_kind_flags()
{
    static const std::vector<MonsterKindType> flags = [] {
        // 既に専用グループを持つ分類 (重複表示を避けるため汎用追加から除く)
        static const std::unordered_set<int> hardcoded = {
            enum2i(MonsterKindType::UNIQUE),
            enum2i(MonsterKindType::AMBERITE),
            enum2i(MonsterKindType::CHOASIAN),
            enum2i(MonsterKindType::SKELETON),
            enum2i(MonsterKindType::ZOMBIE),
            enum2i(MonsterKindType::CANCER),
            enum2i(MonsterKindType::FUNGAS),
            enum2i(MonsterKindType::MIMIC),
            enum2i(MonsterKindType::IXITXACHITL),
            enum2i(MonsterKindType::NAGA),
            enum2i(MonsterKindType::PERVERT),
        };
        std::vector<MonsterKindType> result;
        for (auto i = 0; i < enum2i(MonsterKindType::MAX); ++i) {
            if (hardcoded.contains(i)) {
                continue;
            }
            result.push_back(i2enum<MonsterKindType>(i));
        }
        return result;
    }();
    return flags;
}
}

/*!
 * @brief モンスターグループ表記
 * @details 人間にはp/t 両方が含まれるなど、一部吸収合併されている (犬とハウンドは別).
 *          末尾に全種族分類フラグのグループ (#966) を追加する。
 */
const std::vector<std::string> MONSTER_KINDS_GROUP = [] {
    std::vector<std::string> v = {
        _("ユニーク", "Uniques"),
        _("乗馬可能なモンスター", "Ridable monsters"),
        _("賞金首", "Wanted monsters"),
        _("アンバーの王族", "Amberite"),
        _("混沌の王族", "Chaosian"),
        _("スケルトン族", "Skeleton"),
        _("ゾンビ族", "Zombie"),
        _("カニ族", "Crab"),
        _("菌類", "Fungus"),
        _("ミミック", "Mimic"),
        _("イクシツザチトル", "Ixitxachitl"),
        _("ナーガ", "Naga"),
        _("変質者", "Pervert"),
        _("アリ", "Ant"),
        _("コウモリ", "Bat"),
        _("ムカデ", "Centipede"),
        _("ドラゴン", "Dragon"),
        _("目玉", "Floating Eye"),
        _("ネコ", "Feline"),
        _("ゴーレム", "Golem"),
        _("標準人間型生物", "Hobbit/Elf/Dwarf"),
        _("ベトベト", "Icky Thing"),
        _("ゼリー", "Jelly"),
        _("コボルド", "Kobold"),
        _("水棲生物", "Aquatic monster"),
        _("モルド", "Mold"),
        _("ナーガ", "Naga"),
        _("オーク", "Orc"),
        _("人間", "Person/Townsman"),
        _("四足獣", "Quadruped"),
        _("ネズミ", "Rodent"),
        _("デーモン", "Demon"),
        _("ボルテックス", "Vortex"),
        _("イモムシ/大群", "Worm/Worm-Mass"),
        _("イーク", "Yeek"),
        _("ゾンビ/ミイラ", "Zombie/Mummy"),
        _("天使", "Angel"),
        _("鳥", "Bird"),
        _("犬", "Canine"),
        _("エレメンタル", "Elemental"),
        _("トンボ", "Dragon Fly"),
        _("ゴースト", "Ghost"),
        _("雑種", "Hybrid"),
        _("昆虫", "Insect"),
        _("ヘビ", "Snake"),
        _("キラー・ビートル", "Killer Beetle"),
        _("リッチ", "Lich"),
        _("多首の爬虫類", "Multi-Headed Reptile"),
        _("謎の生物", "Mystery Living"),
        _("オーガ", "Ogre"),
        _("巨大人間型生物", "Giant Humanoid"),
        _("クイルスルグ", "Quylthulg"),
        _("爬虫類/両生類", "Reptile/Amphibian"),
        _("蜘蛛/サソリ/ダニ", "Spider/Scorpion/Tick"),
        _("トロル", "Troll"),
        _("バンパイア", "Vampire"),
        _("ワイト/レイス/等", "Wight/Wraith/etc"),
        _("ゾーン/ザレン/等", "Xorn/Xaren/etc"),
        _("イエティ", "Yeti"),
        _("ハウンド", "Zephyr Hound"),
        _("ミミック", "Mimic"),
        _("壁/植物/気体", "Wall/Plant/Gas"),
        _("おばけキノコ", "Mushroom patch"),
        _("球体", "Ball"),
        _("プレイヤー", "Player"),
    };
    for (const auto kind : appended_kind_flags()) {
        v.push_back(get_monster_kind_type_name(kind));
    }
    return v;
}();

/*
 * Symbols of monsters in each group. Note the "Uniques" group
 * is handled differently.
 * 末尾の "K:<n>" は全種族分類フラグ用の汎用キー (#966)。
 */
const std::vector<std::string> MONRACE_CHARACTERS_GROUP = [] {
    std::vector<std::string> v = { "Uniques", "Riding", "Wanted", "Amberites", "Chaosians", "Skeletons", "Zombies", "Crabs", "Fungi", "Mimics", "Ixitxachitls", "Nagas", "Perverts", "a", "b", "c", "dD", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n", "o",
        "pt", "q", "r", "s", "uU", "v", "w", "y", "z", "A", "B", "C", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "V", "W", "X",
        "Y", "Z", "!$&()+./=>?[\\]`{|~", "#%", ",", "*", "@" };
    for (const auto kind : appended_kind_flags()) {
        v.push_back("K:" + std::to_string(enum2i(kind)));
    }
    return v;
}();
