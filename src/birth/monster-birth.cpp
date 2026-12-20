/*!
 * @file monster-birth.cpp
 * @brief モンスターをプレイヤーとしてゲーム開始する処理の実装
 */

#include "birth/monster-birth.h"
#include "artifact/random-art-generator.h"
#include "autopick/autopick.h"
#include "avatar/avatar.h"
#include "birth/birth-body-spec.h"
#include "birth/birth-explanations-table.h"
#include "birth/birth-select-personality.h"
#include "birth/birth-stat.h"
#include "birth/birth-util.h"
#include "birth/game-play-initializer.h"
#include "birth/history-editor.h"
#include "birth/inventory-initializer.h"
#include "core/asking-player.h"
#include "io/input-context.h"
#include "io/input-key-acceptor.h"
#include "mind/mind-elementalist.h"
#include "monster-floor/monster-drop-generator.h"
#include "monster-race/race-kind-flags.h"
#include "monster-race/race-misc-flags.h"
#include "monster-race/race-sex-const.h"
#include "object-enchant/item-apply-magic.h"
#include "object-enchant/item-magic-applier.h"
#include "perception/object-perception.h"
#include "player-ability/player-ability-types.h"
#include "player-base/player-class.h"
#include "player-info/class-info.h"
#include "player-info/race-info.h"
#include "player-info/race-types.h"
#include "player/patron.h"
#include "player/player-personality.h"
#include "player/player-realm.h"
#include "player/player-sex.h"
#include "player/player-status-table.h"
#include "player/player-status.h"
#include "player/process-name.h"
#include "player/race-info-table.h"
#include "realm/realm-types.h"
#include "spell/spells-status.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "term/screen-processor.h"
#include "term/z-rand.h"
#include "util/dice.h"
#include "util/enum-converter.h"
#include "util/enum-range.h"
#include "view/display-messages.h"
#include "view/display-player-misc-info.h"
#include "view/display-player.h"
#include "view/display-util.h"
#include "wizard/wizard-spells.h"
#include "world/world.h"

namespace {
/*!
 * @brief 人型の体 (人型・有翼人・翼腕人) か
 * @param body 体構造
 * @return 人型なら true
 */
bool is_humanoid_body(BodyStructureType body)
{
    return (body == BodyStructureType::HUMANOID) || (body == BodyStructureType::WINGED_HUMANOID) || (body == BodyStructureType::WING_ARMED_HUMANOID);
}

/*!
 * @brief モンスター開始用に最低限のプレイヤー属性を初期化する
 * @details race/class/sex/personality 等を既定値で埋め、後続の get_extra() /
 *          update_creature() で player のステータスを算出できる状態にする。
 *          ここで設定するのは「土台」であり、その上に MonraceDefinition の
 *          パラメータを反映していく方針。
 */
void setup_default_player_attributes(CreatureEntity &creature)
{
    creature.psex = SEX_MALE;
    creature.prace = PlayerRaceType::HUMAN;
    creature.pclass = PlayerClassType::WARRIOR;
    // 性格は後続の select_player_personality() でプレイヤーが選択する。
    // ここではポインタ初期化のための既定値を入れておく。
    creature.ppersonality = PERSONALITY_ORDINARY;
    creature.set_patron(0);
    creature.set_element_realm(ElementRealmType::NONE);

    sp_ptr = &sex_info[creature.psex];
    creature.race = &race_info[enum2i(creature.prace)];
    cp_ptr = &class_info.at(creature.pclass);
    creature.pclass_ref = &class_info.at(creature.pclass);
    mp_ptr = &class_magics_info[enum2i(creature.pclass)];
    creature.personality = &personality_info[creature.ppersonality];

    PlayerRealm pr(creature);
    pr.reset();
}

/*!
 * @brief モンスター種族の kind_flags から対応するプレイヤー職業を求める
 * @details 種族定義の player_class 指定があればそれを返す。無ければ
 *          CreatureEntity::initialize_equivalent_player_classes() と同じ
 *          対応表・優先順位を用いる。複数該当する場合は最初に一致したものを
 *          採用する。該当フラグが無く、人型でない体か動物 (ANIMAL) なら
 *          職業なし (CLASSLESS)、それ以外は tl::nullopt を返す (既定の戦士のまま)。
 * @param monrace モンスター種族定義
 * @return 対応する職業。人型で手掛かりがなければ tl::nullopt
 */
tl::optional<PlayerClassType> determine_player_class_from_monrace(const MonraceDefinition &monrace)
{
    // 種族定義で職業を固定指定 (player_class) していれば、敵として生成するとき
    // (CreatureEntity::assign_fixed_player_race_and_class()) と同じくそれを優先する
    if (monrace.player_class != PlayerClassType::NONE) {
        return monrace.player_class;
    }

    const auto &kind_flags = monrace.kind_flags;
    if (kind_flags.has(MonsterKindType::WARRIOR)) {
        return PlayerClassType::WARRIOR;
    }
    if (kind_flags.has(MonsterKindType::MAGE)) {
        return PlayerClassType::MAGE;
    }
    if (kind_flags.has(MonsterKindType::PRIEST)) {
        return PlayerClassType::PRIEST;
    }
    if (kind_flags.has(MonsterKindType::ROGUE)) {
        return PlayerClassType::ROGUE;
    }
    if (kind_flags.has(MonsterKindType::RANGER)) {
        return PlayerClassType::RANGER;
    }
    if (kind_flags.has(MonsterKindType::PALADIN)) {
        return PlayerClassType::PALADIN;
    }
    if (kind_flags.has(MonsterKindType::SAMURAI)) {
        return PlayerClassType::SAMURAI;
    }
    if (kind_flags.has(MonsterKindType::NINJA)) {
        return PlayerClassType::NINJA;
    }
    if (kind_flags.has(MonsterKindType::MINDCRAFTER)) {
        return PlayerClassType::MINDCRAFTER;
    }
    if (kind_flags.has(MonsterKindType::ARCHER)) {
        return PlayerClassType::ARCHER;
    }
    if (kind_flags.has(MonsterKindType::BARD)) {
        return PlayerClassType::BARD;
    }
    if (kind_flags.has(MonsterKindType::SMITH)) {
        return PlayerClassType::SMITH;
    }
    if (kind_flags.has(MonsterKindType::KARATEKA)) {
        return PlayerClassType::MONK;
    }
    if (kind_flags.has(MonsterKindType::SOLDIER)) {
        return PlayerClassType::SOLDIER;
    }
    if (kind_flags.has(MonsterKindType::PEASANT)) {
        return PlayerClassType::PEASANT;
    }
    if (kind_flags.has(MonsterKindType::NOBLE)) {
        return PlayerClassType::NOBLE;
    }
    if (kind_flags.has(MonsterKindType::CITIZEN)) {
        return PlayerClassType::CITIZEN;
    }
    if (kind_flags.has(MonsterKindType::RABBLE)) {
        return PlayerClassType::RABBLE;
    }
    if (kind_flags.has(MonsterKindType::YAKUZA)) {
        return PlayerClassType::YAKUZA;
    }
    if (kind_flags.has(MonsterKindType::SUMOU_WRESTLER)) {
        return PlayerClassType::SUMOU_WRESTLER;
    }
    if (kind_flags.has(MonsterKindType::GUNNER)) {
        return PlayerClassType::GUNNER;
    }
    if (kind_flags.has(MonsterKindType::BERSERK)) {
        return PlayerClassType::BERSERK;
    }
    if (kind_flags.has(MonsterKindType::TANK)) {
        return PlayerClassType::TANK;
    }
    if (kind_flags.has(MonsterKindType::MAGICAL_GIRL)) {
        return PlayerClassType::MAGICAL_GIRL;
    }
    if (kind_flags.has(MonsterKindType::GRANDMA)) {
        return PlayerClassType::GRANDMA;
    }

    // 職業の手掛かりが無い個体のうち、人型でない体 (獣・竜・蟲・不定形等) と動物は
    // 職業という社会の仕組みと無縁なので「職業なし」にする。人型の個体は従来どおり既定の戦士
    if (!is_humanoid_body(monrace.body_structure) || kind_flags.has(MonsterKindType::ANIMAL)) {
        return PlayerClassType::CLASSLESS;
    }

    return tl::nullopt;
}

/*!
 * @brief 職業に応じた魔法領域を決定する
 * @details 通常のキャラ作成 (get_player_realms) ではプレイヤーが選択するが、
 *          モンスター運用時は次のように決める。
 *          - 第一領域: 種族定義の player_realm1 が職業の選択肢にあればそれ、
 *            無ければ選択可能な第一領域から無作為に 1 つ。
 *            選択可能領域を持たない職業 (戦士・忍者等) は領域なし。
 *          - 第二領域: 種族定義の player_realm2 が職業の第二領域の選択肢にあり、
 *            第一領域と異なればそれ。指定が無ければ付与しない。プリーストは通常の
 *            キャラ作成と同じく、第一領域と善悪の相反する領域を選べない。
 *          職業の選択肢に無い指定は無視する (通常のキャラ作成で選べない組み合わせを作らない)。
 * @param creature クリーチャーへの参照
 * @param monrace 開始モンスターの種族定義
 */
void assign_auto_realm(CreatureEntity &creature, const MonraceDefinition &monrace)
{
    PlayerRealm pr(creature);
    pr.reset();

    const auto choices = PlayerRealm::get_realm1_choices(creature.pclass);
    auto realm1 = RealmType::NONE;
    if (monrace.player_realm1 != RealmType::NONE && choices.has(monrace.player_realm1)) {
        realm1 = monrace.player_realm1;
    } else {
        std::vector<RealmType> candidates;
        for (auto realm : EnumRange(RealmType::LIFE, RealmType::MAX)) {
            if (choices.has(realm)) {
                candidates.push_back(realm);
            }
        }

        if (!candidates.empty()) {
            realm1 = candidates[randint0(static_cast<int>(candidates.size()))];
        }
    }

    if (realm1 == RealmType::NONE) {
        return;
    }

    auto realm2 = RealmType::NONE;
    auto realm2_choices = PlayerRealm::get_realm2_choices(creature.pclass);
    if (creature.pclass == PlayerClassType::PRIEST) {
        // 通常のキャラ作成 (impose_first_realm) と同じく、プリーストは善と悪の領域を併せ持てない
        const auto is_good_realm1 = (realm1 == RealmType::LIFE) || (realm1 == RealmType::CRUSADE);
        if (is_good_realm1) {
            realm2_choices.reset({ RealmType::DEATH, RealmType::DAEMON });
        } else {
            realm2_choices.reset({ RealmType::LIFE, RealmType::CRUSADE });
        }
    }

    if (monrace.player_realm2 != RealmType::NONE && monrace.player_realm2 != realm1 && realm2_choices.has(monrace.player_realm2)) {
        realm2 = monrace.player_realm2;
    }

    pr.set(realm1, realm2);
}

/*!
 * @brief モンスター種族に対応する職業があればプレイヤーに反映する
 * @details kind_flags から職業を判定し、該当する場合は pclass / cp_ptr /
 *          mp_ptr 等を更新したうえで魔法領域を自動決定する。該当しない場合は
 *          setup_default_player_attributes() で設定された既定 (戦士) のまま。
 *          領域は HP/MP 計算 (get_extra) に影響するため、それより前に呼ぶこと。
 * @param creature クリーチャーへの参照
 * @param monrace_id 開始モンスターの種族ID
 */
void apply_monrace_class(CreatureEntity &creature, MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    const auto pclass = determine_player_class_from_monrace(monrace);
    if (!pclass) {
        return;
    }

    creature.pclass = *pclass;
    cp_ptr = &class_info.at(creature.pclass);
    creature.pclass_ref = &class_info.at(creature.pclass);
    mp_ptr = &class_magics_info[enum2i(creature.pclass)];

    assign_auto_realm(creature, monrace);
}

/*!
 * @brief モンスター種族の kind_flags から対応するプレイヤー種族を求める
 * @details 種族定義の player_race 指定があればそれを返す。無ければ
 *          CreatureEntity::initialize_equivalent_player_races() と同じ対応表を
 *          用いるが、複数該当する場合は「無難な (癖の少ない) 種族」を優先する
 *          順序で判定する。特殊な食性・制約を持つ天使/悪魔/不死系は後回しとし、
 *          該当フラグがなければ tl::nullopt を返す。
 * @param monrace モンスター種族定義
 * @return 対応する種族。なければ tl::nullopt
 */
tl::optional<PlayerRaceType> determine_player_race_from_monrace(const MonraceDefinition &monrace)
{
    // 種族定義で種族を固定指定 (player_race) していれば、敵として生成するとき
    // (CreatureEntity::assign_fixed_player_race_and_class()) と同じくそれを優先する
    if (monrace.player_race != PlayerRaceType::NONE) {
        return monrace.player_race;
    }

    const auto &kind_flags = monrace.kind_flags;
    // 無難な種族を優先する順序 (人間 → 一般的なファンタジー種族 → 大型 →
    // 特殊種族 → 食性等に制約のあるゴーレム/悪魔/天使/不死系)
    if (kind_flags.has(MonsterKindType::HUMAN)) {
        return PlayerRaceType::HUMAN;
    }
    if (kind_flags.has(MonsterKindType::HOBBIT)) {
        return PlayerRaceType::HOBBIT;
    }
    if (kind_flags.has(MonsterKindType::DWARF)) {
        return PlayerRaceType::DWARF;
    }
    if (kind_flags.has(MonsterKindType::ELF)) {
        return PlayerRaceType::HALF_ELF;
    }
    if (kind_flags.has(MonsterKindType::ORC)) {
        return PlayerRaceType::ORC;
    }
    if (kind_flags.has(MonsterKindType::AMBERITE)) {
        return PlayerRaceType::AMBERITE;
    }
    if (kind_flags.has(MonsterKindType::NIBELUNG)) {
        return PlayerRaceType::NIBELUNG;
    }
    if (kind_flags.has(MonsterKindType::KOBOLD)) {
        return PlayerRaceType::KOBOLD;
    }
    if (kind_flags.has(MonsterKindType::YEEK)) {
        return PlayerRaceType::YEEK;
    }
    if (kind_flags.has(MonsterKindType::TROLL)) {
        return PlayerRaceType::TROLL;
    }
    if (kind_flags.has(MonsterKindType::OGRE)) {
        return PlayerRaceType::OGRE;
    }
    if (kind_flags.has(MonsterKindType::GIANT)) {
        return PlayerRaceType::GIANT;
    }
    if (kind_flags.has(MonsterKindType::BEAST)) {
        return PlayerRaceType::BEASTMAN;
    }
    if (kind_flags.has(MonsterKindType::MERFOLK)) {
        return PlayerRaceType::MERFOLK;
    }
    if (kind_flags.has(MonsterKindType::DRAGON)) {
        return PlayerRaceType::DRACONIAN;
    }
    if (kind_flags.has(MonsterKindType::FAIRY)) {
        return PlayerRaceType::SPRITE;
    }
    if (kind_flags.has(MonsterKindType::TREEFOLK)) {
        return PlayerRaceType::ENT;
    }
    if (kind_flags.has(MonsterKindType::MINDFLAYER)) {
        return PlayerRaceType::MIND_FLAYER;
    }
    if (kind_flags.has(MonsterKindType::GOLEM)) {
        return PlayerRaceType::GOLEM;
    }
    if (kind_flags.has(MonsterKindType::ROBOT)) {
        return PlayerRaceType::ANDROID;
    }
    if (kind_flags.has(MonsterKindType::DEMON)) {
        return PlayerRaceType::IMP;
    }
    if (kind_flags.has(MonsterKindType::ANGEL)) {
        return PlayerRaceType::ARCHON;
    }
    if (kind_flags.has(MonsterKindType::VAMPIRE)) {
        return PlayerRaceType::VAMPIRE;
    }
    if (kind_flags.has(MonsterKindType::ZOMBIE)) {
        return PlayerRaceType::ZOMBIE;
    }
    if (kind_flags.has(MonsterKindType::SKELETON)) {
        return PlayerRaceType::SKELETON;
    }
    if (kind_flags.has(MonsterKindType::UNDEAD)) {
        return PlayerRaceType::SPECTRE;
    }
    if (kind_flags.has(MonsterKindType::CAT)) {
        return PlayerRaceType::CAT;
    }
    if (kind_flags.has(MonsterKindType::DOG)) {
        return PlayerRaceType::DOG;
    }
    if (kind_flags.has(MonsterKindType::HORSE)) {
        return PlayerRaceType::HORSE;
    }
    if (kind_flags.has(MonsterKindType::BIRD)) {
        return PlayerRaceType::BIRD;
    }
    if (kind_flags.has(MonsterKindType::RAT)) {
        return PlayerRaceType::RAT;
    }
    if (kind_flags.has(MonsterKindType::BEAR)) {
        return PlayerRaceType::BEAR;
    }
    if (kind_flags.has(MonsterKindType::SNAKE)) {
        return PlayerRaceType::SNAKE;
    }
    if (kind_flags.has(MonsterKindType::FISH)) {
        return PlayerRaceType::FISH;
    }
    if (kind_flags.has(MonsterKindType::INSECT)) {
        return PlayerRaceType::INSECT;
    }
    if (kind_flags.has(MonsterKindType::SPIDER)) {
        return PlayerRaceType::SPIDER;
    }
    if (kind_flags.has(MonsterKindType::FROG)) {
        return PlayerRaceType::FROG;
    }
    if (kind_flags.has(MonsterKindType::BAT)) {
        return PlayerRaceType::BAT;
    }
    if (kind_flags.has(MonsterKindType::TURTLE)) {
        return PlayerRaceType::TURTLE;
    }
    if (kind_flags.has(MonsterKindType::APE)) {
        return PlayerRaceType::APE;
    }
    if (kind_flags.has(MonsterKindType::AQUATIC_MAMMAL)) {
        return PlayerRaceType::AQUATIC_MAMMAL;
    }
    if (kind_flags.has(MonsterKindType::DINOSAUR)) {
        return PlayerRaceType::DINOSAUR;
    }
    if (kind_flags.has(MonsterKindType::BOVINE)) {
        return PlayerRaceType::BOVINE;
    }
    if (kind_flags.has(MonsterKindType::SHARK)) {
        return PlayerRaceType::SHARK;
    }
    if (kind_flags.has(MonsterKindType::HYDRA)) {
        return PlayerRaceType::HYDRA;
    }
    if (kind_flags.has(MonsterKindType::SLUG)) {
        return PlayerRaceType::SLUG;
    }
    if (kind_flags.has(MonsterKindType::OCTOPUS)) {
        return PlayerRaceType::OCTOPUS;
    }
    if (kind_flags.has(MonsterKindType::SQUID)) {
        return PlayerRaceType::SQUID;
    }
    if (kind_flags.has(MonsterKindType::HARPY)) {
        return PlayerRaceType::HARPY;
    }
    if (kind_flags.has(MonsterKindType::DEER)) {
        return PlayerRaceType::DEER;
    }
    if (kind_flags.has(MonsterKindType::ELEPHANT)) {
        return PlayerRaceType::ELEPHANT;
    }
    if (kind_flags.has(MonsterKindType::LIZARD)) {
        return PlayerRaceType::LIZARD;
    }
    if (kind_flags.has(MonsterKindType::HIPPO)) {
        return PlayerRaceType::HIPPO;
    }
    if (kind_flags.has(MonsterKindType::BOAR)) {
        return PlayerRaceType::BOAR;
    }
    if (kind_flags.has(MonsterKindType::RABBIT)) {
        return PlayerRaceType::RABBIT;
    }
    if (kind_flags.has(MonsterKindType::SCORPION)) {
        return PlayerRaceType::SCORPION;
    }
    if (kind_flags.has(MonsterKindType::TANUKI)) {
        return PlayerRaceType::TANUKI;
    }
    if (kind_flags.has(MonsterKindType::SQUIRREL)) {
        return PlayerRaceType::SQUIRREL;
    }
    if (kind_flags.has(MonsterKindType::WEREWOLF)) {
        return PlayerRaceType::WEREWOLF;
    }
    if (kind_flags.has(MonsterKindType::NAGA)) {
        return PlayerRaceType::NAGA;
    }
    if (kind_flags.has(MonsterKindType::CANCER)) {
        return PlayerRaceType::CANCER;
    }
    if (kind_flags.has(MonsterKindType::WORM)) {
        return PlayerRaceType::WORM;
    }
    if (kind_flags.has(MonsterKindType::KRAKEN)) {
        return PlayerRaceType::KRAKEN;
    }
    if (kind_flags.has(MonsterKindType::DEEPONE)) {
        return PlayerRaceType::DEEPONE;
    }
    if (kind_flags.has(MonsterKindType::LEECH)) {
        return PlayerRaceType::LEECH;
    }
    if (kind_flags.has(MonsterKindType::JELLYFISH)) {
        return PlayerRaceType::JELLYFISH;
    }
    if (kind_flags.has(MonsterKindType::MINOTAUR)) {
        return PlayerRaceType::MINOTAUR;
    }
    if (kind_flags.has(MonsterKindType::SPHINX)) {
        return PlayerRaceType::SPHINX;
    }
    if (kind_flags.has(MonsterKindType::BEHOLDER)) {
        return PlayerRaceType::BEHOLDER;
    }
    if (kind_flags.has(MonsterKindType::EYE)) {
        return PlayerRaceType::EYE;
    }
    if (kind_flags.has(MonsterKindType::VORTEX)) {
        return PlayerRaceType::VORTEX;
    }
    if (kind_flags.has(MonsterKindType::OOZE)) {
        return PlayerRaceType::OOZE;
    }
    if (kind_flags.has(MonsterKindType::GHOST)) {
        return PlayerRaceType::GHOST;
    }
    if (kind_flags.has(MonsterKindType::LICH)) {
        return PlayerRaceType::LICH;
    }
    if (kind_flags.has(MonsterKindType::PLANT)) {
        return PlayerRaceType::PLANT;
    }
    if (kind_flags.has(MonsterKindType::FUNGUS)) {
        return PlayerRaceType::FUNGUS;
    }
    if (kind_flags.has(MonsterKindType::ELEMENTAL)) {
        return PlayerRaceType::ELEMENTAL;
    }
    if (kind_flags.has(MonsterKindType::HORROR)) {
        return PlayerRaceType::HORROR;
    }
    if (kind_flags.has(MonsterKindType::NIGHTSHADE)) {
        return PlayerRaceType::NIGHTSHADE;
    }
    if (kind_flags.has(MonsterKindType::QUYLTHLUG)) {
        return PlayerRaceType::QUYLTHLUG;
    }
    if (kind_flags.has(MonsterKindType::IXITXACHITL)) {
        return PlayerRaceType::IXITXACHITL;
    }
    if (kind_flags.has(MonsterKindType::MIMIC)) {
        return PlayerRaceType::MIMIC;
    }
    if (kind_flags.has(MonsterKindType::MONKEY_SPACE)) {
        return PlayerRaceType::MONKEY_SPACE;
    }
    if (kind_flags.has(MonsterKindType::PUYO)) {
        return PlayerRaceType::PUYO;
    }
    if (kind_flags.has(MonsterKindType::YAZYU)) {
        return PlayerRaceType::YAZYU;
    }
    if (kind_flags.has(MonsterKindType::QUANTUM)) {
        return PlayerRaceType::QUANTUM;
    }
    if (kind_flags.has(MonsterKindType::ELDRAZI)) {
        return PlayerRaceType::ELDRAZI;
    }
    if (kind_flags.has(MonsterKindType::SKAVEN)) {
        return PlayerRaceType::SKAVEN;
    }
    if (kind_flags.has(MonsterKindType::ALIEN)) {
        return PlayerRaceType::ALIEN;
    }
    if (kind_flags.has(MonsterKindType::PHYREXIAN)) {
        return PlayerRaceType::PHYREXIAN;
    }
    if (kind_flags.has(MonsterKindType::GREAT_OLD_ONE)) {
        return PlayerRaceType::GREAT_OLD_ONE;
    }
    if (kind_flags.has(MonsterKindType::AVATAR)) {
        return PlayerRaceType::AVATAR;
    }
    if (kind_flags.has(MonsterKindType::PLANESWALKER)) {
        return PlayerRaceType::PLANESWALKER;
    }
    if (kind_flags.has(MonsterKindType::VIRUS)) {
        return PlayerRaceType::VIRUS;
    }
    if (kind_flags.has(MonsterKindType::CHOASIAN)) {
        return PlayerRaceType::CHOASIAN;
    }
    if (kind_flags.has(MonsterKindType::FACE)) {
        return PlayerRaceType::FACE;
    }
    if (kind_flags.has(MonsterKindType::HAND)) {
        return PlayerRaceType::HAND;
    }
    if (kind_flags.has(MonsterKindType::WALL)) {
        return PlayerRaceType::WALL;
    }
    if (kind_flags.has(MonsterKindType::SHIP)) {
        return PlayerRaceType::SHIP;
    }
    if (kind_flags.has(MonsterKindType::WHEEL)) {
        return PlayerRaceType::WHEEL;
    }
    if (kind_flags.has(MonsterKindType::EXPLOSIVE)) {
        return PlayerRaceType::EXPLOSIVE;
    }
    if (kind_flags.has(MonsterKindType::ALARM)) {
        return PlayerRaceType::ALARM;
    }

    // 材質系 kind_flags (WOODEN / IRON / GOLD 等) は種族ではなく材質 (副種族) に移行済み。
    // 材質は CreatureEntity::initialize_materials() で割り当てる。ここでは種族を決めない。

    return tl::nullopt;
}

/*!
 * @brief モンスター種族に対応するプレイヤー種族があれば反映する
 * @details kind_flags から種族を判定し、該当する場合は prace / race を更新する。
 *          複数該当時は無難な種族を優先する。該当しない場合は
 *          setup_default_player_attributes() で設定された既定 (人間) のまま。
 *          種族は能力値・HP 等の算出 (get_stats / get_extra) に影響するため、
 *          それらより前に呼ぶこと。
 * @param creature クリーチャーへの参照
 * @param monrace_id 開始モンスターの種族ID
 */
void apply_monrace_race(CreatureEntity &creature, MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    const auto prace = determine_player_race_from_monrace(monrace);
    if (!prace) {
        return;
    }

    creature.prace = *prace;
    creature.race = &race_info[enum2i(creature.prace)];
}

/*!
 * @brief モンスター種族に性格が固定指定されていればプレイヤーに反映する
 * @details EMPTY_MIND (無心) のモンスターは常に性格「なし」(PERSONALITY_EMPTY) を
 *          適用する。それ以外は JSON の "personality" で指定された性格があれば
 *          常にそれを適用し、プレイヤーによる対話的な性格選択を省略する。
 *          いずれにも該当しない場合は何もせず false を返し、呼び出し側で通常の
 *          選択処理に委ねる。
 * @param creature クリーチャーへの参照
 * @param monrace_id 開始モンスターの種族ID
 * @return 固定指定を適用したら true、未指定なら false
 */
bool apply_monrace_personality(CreatureEntity &creature, MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    if (monrace.misc_flags.has(MonsterMiscType::EMPTY_MIND)) {
        creature.set_personality(PERSONALITY_EMPTY);
        return true;
    }

    if (monrace.personality == PERSONALITY_NONE) {
        return false;
    }

    creature.set_personality(monrace.personality);
    return true;
}

/*!
 * @brief モンスター種族定義の性別をプレイヤーの性別に反映する
 * @details one-monster-placer.cpp のモンスター生成時と同じ判定を用いる。
 *          データソースは kind_flags の MALE/FEMALE と MonraceDefinition::sex
 *          の 2 系統で、両方真→両性、片方→該当、なし→無性とする。
 *          性別は性格選択 (sex 制限) や各種ボーナスに影響するため、
 *          性格選択より前に確定させること。
 * @param creature クリーチャーへの参照
 * @param monrace_id 開始モンスターの種族ID
 */
void apply_monrace_sex(CreatureEntity &creature, MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    const auto has_male = monrace.kind_flags.has(MonsterKindType::MALE) || (monrace.sex == MonsterSex::MALE);
    const auto has_female = monrace.kind_flags.has(MonsterKindType::FEMALE) || (monrace.sex == MonsterSex::FEMALE);
    if (has_male && has_female) {
        creature.psex = SEX_BISEXUAL;
    } else if (has_male) {
        creature.psex = SEX_MALE;
    } else if (has_female) {
        creature.psex = SEX_FEMALE;
    } else {
        creature.psex = SEX_ASEXUAL;
    }

    sp_ptr = &sex_info[creature.psex];
}

/*!
 * @brief モンスター開始時の性格選択を行う
 * @details 通常のキャラクター作成 (birth-wizard.cpp の let_player_select_personality)
 *          と同様に、性格選択メニューと説明文付きの確認を繰り返す。
 *          'S' で前段階へ戻る選択をした場合は false を返す。
 * @param creature クリーチャーへの参照
 * @return 性格を確定したら true、戻る選択をしたら false
 */
bool select_player_personality(CreatureEntity &creature)
{
    creature.ppersonality = PERSONALITY_ORDINARY;
    while (true) {
        if (!get_player_personality(creature)) {
            return false;
        }

        clear_from(10);
        display_wrap_around(personality_explanations[creature.ppersonality], 74, 12, 3);

        if (input_check_strict(creature, _("よろしいですか？", "Are you sure? "), UserCheck::DEFAULT_Y)) {
            break;
        }

        display_player_name(creature, true);
    }

    return true;
}

/*!
 * @brief MonraceDefinition のパラメータをプレイヤーステータスに反映する
 * @details HP / AC / 速度等、モンスターから派生できるパラメータを設定する。
 *          能力値補正は get_max_stats() が stat_max_max で頭打ちにするため、
 *          ここではなく get_max_stats() の後で apply_monrace_stat_modifiers() を呼ぶ。
 */
void apply_monrace_to_player(CreatureEntity &creature, MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);

    // 名前: モンスター種族名を採用 (プレイヤー名未設定時のみ)
    if (creature.name.empty()) {
        creature.name = monrace.name.string();
    }

    // r_idx / ap_r_idx を当該モンスターに揃える
    creature.polymorph_to(monrace_id);

    // HP ダイスをモンスター種族のものに揃える (hp_table[] は get_extra で再計算)
    creature.hit_dice = monrace.hit_dice;

    // 速度: モンスターの基本速度を採用 (110 = 通常)
    creature.set_speed(monrace.speed);

    // 体構造由来の拡張装備スロット (尾の指輪・翼装飾 等) を確保する。
    // 装備可能スロットの判定 (can_equip_to) は r_idx の monrace 側
    // body_structure を参照するように調整済み。
    creature.init_extended_inventory();
}

/*!
 * @brief モンスターとして始めたときの開始レベル (種族レベルの半分) を返す
 */
PLAYER_LEVEL calc_monster_start_level(const MonraceDefinition &monrace)
{
    return static_cast<PLAYER_LEVEL>(std::clamp(monrace.level / 2, 1, PY_MAX_LEVEL));
}

/*!
 * @brief モンスターとしてのキャラクター作成の最後に、ゲームを始めるかを確かめる
 * @param creature クリーチャーへの参照
 * @return ゲームを始めるなら true、初めからやり直すなら false
 * @details 通常のキャラクター作成 (player_birth_wizard) の最後の確認と同じ。
 *          キャラクター情報を表示し、'h' で生い立ちとの表示を切り替えられる。
 *          'Q' で中断する (birth_quit() は戻らない)。
 */
static bool confirm_monster_birth(CreatureEntity &creature)
{
    auto mode = 0;
    while (true) {
        (void)display_player(creature, mode);
        const std::string prompt = mode ? _("[ 'Q' 中断, 'S' 初めから, 'h' その他の情報, Enter ゲーム開始 ]", "['Q'uit, 'S'tart over, 'h' Misc., or Enter to continue]")
                                        : _("[ 'Q' 中断, 'S' 初めから, 'h' 生い立ちを表示, Enter ゲーム開始 ]", "['Q'uit, 'S'tart over, 'h'istory, or Enter to continue]");
        prt(prompt, 23, _(6, 2));
        const InputContextScope input_context({ InputKind::BIRTH, prompt, BirthInputDetails{ BirthStep::START } });
        const auto c = inkey();
        if (c == 'Q') {
            birth_quit();
        }

        if (c == 'S') {
            return false;
        }

        if ((c == 'h') || (c == 'H')) {
            mode = mode ? 0 : 1;
            continue;
        }

        return true;
    }
}

/*!
 * @brief 開始時のプレイヤーレベルと経験値を設定する
 * @details NPC 生成時の慣例に倣い、モンスター種族の natural depth
 *          (monrace.level) を「生成階層」とみなして 2 で割った値を
 *          初期プレイヤーレベルとする。経験値はそのレベル到達に必要な値に
 *          揃える。get_extra() で expfact が設定された後に呼ぶこと。
 */
void apply_initial_level(CreatureEntity &creature, MonraceId monrace_id)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    const auto initial_plv = calc_monster_start_level(monrace);
    const auto required_exp = calc_monster_start_exp(creature);
    creature.set_exp(required_exp);
    creature.set_max_exp(required_exp);
    creature.set_max_max_exp(required_exp);

    creature.set_level(initial_plv);
    creature.set_max_plv(initial_plv);
}

}

EXP calc_monster_start_exp(const CreatureEntity &creature)
{
    const auto monrace_id = creature.get_r_idx();
    if (monrace_id == MonraceId::PLAYER) {
        return 0;
    }

    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    const auto initial_plv = calc_monster_start_level(monrace);
    if (initial_plv < 2) {
        return 0;
    }

    const auto is_android = creature.get_prace() == PlayerRaceType::ANDROID;
    return static_cast<EXP>(calc_next_level_exp(initial_plv - 1, creature.expfact, is_android));
}

bool player_birth_as_monster(CreatureEntity &creature)
{
    term_clear();
    put_str(_("モンスターを選んでください。", "Select a monster to play as."), 2, 2);

    const auto monrace_id = wiz_select_summon_monrace_id();
    if (!monrace_id) {
        return false;
    }

    // 土台となるプレイヤー属性を埋める (race/class/sex/personality 等)
    setup_default_player_attributes(creature);

    // 性別をモンスター種族定義 (MALE/FEMALE) から決定する
    // (性格の性別制限に影響するため性格選択より前に確定させる)
    apply_monrace_sex(creature, *monrace_id);

    // モンスター種族に対応するプレイヤー種族があれば反映する
    // (複数該当時は無難な種族を優先。能力値計算に影響するため先に確定させる)
    apply_monrace_race(creature, *monrace_id);

    // 年齢・身長・体重を通常のキャラクター作成と同様に種族と性別から決める
    get_ahw(creature);

    // モンスター種族に対応する職業があれば反映し、魔法領域を自動決定する
    // (HP/MP 計算に影響するため get_extra() より前に確定させる)
    apply_monrace_class(creature, *monrace_id);

    // 職業固有のデータ (修行僧の構え・忍者の超隠密・侍の型等) を職業と領域に合わせて作る。
    // 通常のキャラクター作成 (player_birth_wizard) と同じく、職業と領域が決まった後に呼ぶ
    CreatureClass(creature).init_specific_data();

    // 性格: モンスター種族に固定指定があれば常にそれを使い、
    // なければ通常キャラ作成と同様にプレイヤーが選択する
    // (能力値・ボーナスに影響するため get_stats() より前に確定させる)
    if (!apply_monrace_personality(creature, *monrace_id)) {
        term_clear();
        if (!select_player_personality(creature)) {
            return false;
        }
    }

    // プレイヤー作成と同じローラーで基礎能力値を振る
    get_stats(creature);

    // モンスター固有のパラメータを反映 (HP / AC / 速度 / 能力値補正)
    apply_monrace_to_player(creature, *monrace_id);

    // HP / MP / 経験値テーブル等の通常初期化
    get_extra(creature, true);
    get_max_stats(creature);

    // 種族の能力値補正 (JSON 指定分 + 指定の無い能力値への種族レベル比例の既定補正) を
    // 敵として生成される時 (place_monster_one) と同じ式で適用する。
    // get_max_stats() は stat_max_max を 25.0〜31.0 に引き直して stat_max を
    // そこへ切り詰めるため、補正が消えないよう**その後**に適用する
    // (補正後の値まで stat_max_max を引き上げる点も敵生成と同じ)。
    creature.apply_monrace_stat_modifiers(MonraceList::get_instance().get_monrace(*monrace_id));

    initialize_virtues(creature);

    // 初期レベルを「生成階層 / 2」相当に揃える (get_extra で expfact が
    // セットされた後に呼ぶ必要があるためここで実施)
    apply_initial_level(creature, *monrace_id);

    // 初期アイテム所持を「敵として生成される時」と同様にする。
    // place_monster_one() と同じく、所持金 (get_money_for_creature)・
    // 種族固有の生成時装備 (equip_monster_fixed_items: equip_kinds / equip_tvals) と
    // 一般ドロップ品 (generate_monster_drop_items: drop_flags ベース) を付与する。
    // 生成時装備は敵と同じく一般ドロップより先に与え、種族固有の装備が先にスロットを取る (#9716)。
    // drop_kinds (固定ドロップ) は敵でも死亡時のみのドロップであり生成時には
    // 所持しないため、ここでは付与しない。
    get_money_for_creature(creature);
    // 性格 (なまけもの・いかさま) と種族 (アンドロイド) の補正は通常のプレイヤーと同じく掛ける (#9712)
    apply_personality_and_race_money_modifiers(creature);
    equip_monster_fixed_items(creature, creature);
    generate_monster_drop_items(creature, creature);

    // プレイヤー名入力 (モンスター種族名がデフォルト)
    get_name(creature);
    process_player_name(creature, AngbandWorld::get_instance().creating_savefile);

    edit_history(creature);

    static constexpr auto flags = {
        StatusRecalculatingFlag::BONUS,
        StatusRecalculatingFlag::HP,
        StatusRecalculatingFlag::MP,
    };
    DeferredUpdateRequests::get_instance().set_flags(flags);
    update_creature(creature);
    creature.hp = creature.maxhp;
    creature.set_current_mp(creature.get_max_mp());

    // 通常のキャラクター作成 (player_birth_wizard) と同じく、最後に中断・やり直しを選ばせる (#9788)
    if (!confirm_monster_birth(creature)) {
        return false;
    }

    init_turn(creature);
    init_dungeon_quests(creature);

    msg_print(_("{} としてゲームを開始します。", "Starting game as {}."),
        MonraceList::get_instance().get_monrace(*monrace_id).name.string());

    return true;
}
