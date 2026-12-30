#include "mspell/summon-checker.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-race/monster-race-hook.h"
#include "monster/monster-util.h"
#include "player-base/player-race.h"
#include "spell/summon-types.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-service.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"

/*!
 * @brief 指定されたモンスター種族がsummon_specific_typeで指定された召喚条件に合うかどうかを返す
 * @param creature クリーチャーへの参照
 * @return 召喚条件が一致するならtrue
 * @details
 */
bool check_summon_specific(CreatureEntity &creature, MonraceId summoner_idx, MonraceId r_idx, summon_type type)
{
    const auto &monrace = MonraceList::get_instance().get_monrace(r_idx);
    const auto &smonrace = MonraceList::get_instance().get_monrace(summoner_idx);
    switch (type) {
    case SUMMON_ANT:
        return monrace.symbol_char_is_any_of("a");
    case SUMMON_SPIDER:
        return monrace.symbol_char_is_any_of("S");
    case SUMMON_HOUND:
        return monrace.symbol_char_is_any_of("CZ");
    case SUMMON_HYDRA:
        return monrace.symbol_char_is_any_of("M");
    case SUMMON_FAIRY:
        return monrace.kind_flags.has(MonsterKindType::FAIRY);
    case SUMMON_APE:
        return monrace.kind_flags.has(MonsterKindType::APE);
    case SUMMON_ANGEL:
        return monrace.symbol_char_is_any_of("A") && (monrace.kind_flags.has(MonsterKindType::EVIL) || monrace.kind_flags.has(MonsterKindType::GOOD));
    case SUMMON_DEMON:
        return monrace.kind_flags.has(MonsterKindType::DEMON);
    case SUMMON_UNDEAD:
        return monrace.kind_flags.has(MonsterKindType::UNDEAD);
    case SUMMON_DRAGON:
        return monrace.kind_flags.has(MonsterKindType::DRAGON);
    case SUMMON_HI_UNDEAD:
        return monrace.symbol_char_is_any_of("LVW");
    case SUMMON_HI_DRAGON:
        return monrace.symbol_char_is_any_of("D");
    case SUMMON_HI_DEMON:
        return monrace.symbol_char_is_any_of("UHB") && monrace.kind_flags.has(MonsterKindType::DEMON);
    case SUMMON_AMBERITES:
        return monrace.kind_flags.has(MonsterKindType::AMBERITE);
    case SUMMON_CHOASIANS:
        return monrace.kind_flags.has(MonsterKindType::CHOASIAN);
    case SUMMON_UNIQUE:
        return monrace.kind_flags.has(MonsterKindType::UNIQUE);
    case SUMMON_MOLD:
        return monrace.symbol_char_is_any_of("m");
    case SUMMON_BAT:
        return monrace.symbol_char_is_any_of("b");
    case SUMMON_QUYLTHULG:
        return monrace.symbol_char_is_any_of("Q");
    case SUMMON_COIN_MIMIC:
        return monrace.symbol_char_is_any_of("$");
    case SUMMON_MIMIC:
        return monrace.symbol_char_is_any_of("!?=$|");
    case SUMMON_GOLEM:
        return monrace.symbol_char_is_any_of("g");
    case SUMMON_CATS:
        return monrace.kind_flags.has(MonsterKindType::CAT);
    case SUMMON_PUYO:
        return monrace.kind_flags.has(MonsterKindType::PUYO);
    case SUMMON_HOMO:
        return monrace.kind_flags.has(MonsterKindType::HOMO_SEXUAL);
    case SUMMON_TOKUSAN:
        return monrace.kind_flags.has(MonsterKindType::HOMO_SEXUAL) && monrace.is_male();
    case SUMMON_PERVERTS:
        return monrace.kind_flags.has(MonsterKindType::PERVERT);
    case SUMMON_WALL:
        return monrace.kind_flags.has(MonsterKindType::WALL);
    case SUMMON_INSECT:
        return monrace.kind_flags.has(MonsterKindType::INSECT);
    case SUMMON_ELDRAZI:
        return monrace.kind_flags.has(MonsterKindType::ELDRAZI);
    case SUMMON_ROBOT:
        return monrace.kind_flags.has(MonsterKindType::ROBOT);
    case SUMMON_CYBER:
        return monrace.symbol_char_is_any_of("U") && monrace.ability_flags.has(MonsterAbilityType::ROCKET);
    case SUMMON_KIN: {
        const auto summon_kin_type = MonraceList::is_valid(summoner_idx) ? MonraceList::get_instance().get_monrace(summoner_idx).symbol_definition.character : CreatureRace(&creature).get_summon_symbol();
        return (monrace.symbol_definition.character == summon_kin_type) && (r_idx != MonraceId::HAGURE);
    }
    case SUMMON_DAWN:
        return r_idx == MonraceId::DAWN;
    case SUMMON_ANIMAL:
        return monrace.kind_flags.has(MonsterKindType::ANIMAL);
    case SUMMON_ANIMAL_RANGER: {
        auto is_match = monrace.kind_flags.has(MonsterKindType::ANIMAL);
        is_match &= monrace.symbol_char_is_any_of("abcflqrwBCHIJKMRS");
        is_match &= monrace.kind_flags.has_not(MonsterKindType::DRAGON);
        is_match &= monrace.kind_flags.has_not(MonsterKindType::EVIL);
        is_match &= monrace.kind_flags.has_not(MonsterKindType::UNDEAD);
        is_match &= monrace.kind_flags.has_not(MonsterKindType::DEMON);
        is_match &= monrace.misc_flags.has_not(MonsterMiscType::MULTIPLY);
        is_match &= monrace.ability_flags.none();
        return is_match;
    }
    case SUMMON_SMALL_MOAI:
        return r_idx == MonraceId::SMALL_MOAI;
    case SUMMON_PYRAMID:
        return one_in_(16) ? monrace.symbol_char_is_any_of("z") : r_idx == MonraceId::SCARAB;
    case SUMMON_PHANTOM:
        return (r_idx == MonraceId::PHANTOM_B) || (r_idx == MonraceId::PHANTOM_W);
    case SUMMON_BLUE_HORROR:
        return r_idx == MonraceId::BLUE_HORROR;
    case SUMMON_TOTEM_MOAI:
        return r_idx == MonraceId::TOTEM_MOAI;
    case SUMMON_LIVING:
        return monrace.has_living_flag();
    case SUMMON_HI_DRAGON_LIVING:
        return monrace.symbol_char_is_any_of("D") && monrace.has_living_flag();
    case SUMMON_ELEMENTAL:
        return monrace.symbol_char_is_any_of("E");
    case SUMMON_VORTEX:
        return monrace.symbol_char_is_any_of("v");
    case SUMMON_HYBRID:
        return monrace.symbol_char_is_any_of("H");
    case SUMMON_KAMIKAZE:
        return monrace.is_explodable();
    case SUMMON_KAMIKAZE_LIVING: {
        return monrace.is_explodable() && monrace.has_living_flag();
    case SUMMON_MANES:
        return r_idx == MonraceId::MANES;
    case SUMMON_LOUSE:
        return r_idx == MonraceId::LOUSE;
    case SUMMON_GUARDIANS:
        return monrace.misc_flags.has(MonsterMiscType::GUARDIAN);
    case SUMMON_KNIGHTS: {
        auto is_match = r_idx == MonraceId::NOV_PALADIN;
        is_match |= r_idx == MonraceId::NOV_PALADIN_G;
        is_match |= r_idx == MonraceId::PALADIN;
        is_match |= r_idx == MonraceId::W_KNIGHT;
        is_match |= r_idx == MonraceId::ULTRA_PALADIN;
        is_match |= r_idx == MonraceId::KNI_TEMPLAR;
        return is_match;
    }
    case SUMMON_EAGLES: {
        auto is_match = monrace.symbol_char_is_any_of("B");
        is_match &= monrace.wilderness_flags.has(MonsterWildernessType::WILD_MOUNTAIN);
        is_match &= monrace.wilderness_flags.has(MonsterWildernessType::WILD_ONLY);
        return is_match;
    }
    case SUMMON_PIRANHAS:
        return r_idx == MonraceId::PIRANHA;
    case SUMMON_ARMAGE_GOOD:
        return monrace.symbol_char_is_any_of("A") && monrace.kind_flags.has(MonsterKindType::GOOD);
    case SUMMON_ARMAGE_EVIL:
        return monrace.kind_flags.has(MonsterKindType::DEMON) || (monrace.symbol_char_is_any_of("A") && monrace.kind_flags.has(MonsterKindType::EVIL));
    case SUMMON_APOCRYPHA_FOLLOWERS:
        return (r_idx == MonraceId::FOLLOWER_WARRIOR) || (r_idx == MonraceId::FOLLOWER_MAGE);
    case SUMMON_APOCRYPHA_DRAGONS:
        return monrace.symbol_char_is_any_of("D") && (monrace.level >= 60) && (r_idx != MonraceId::WYRM_COLOURS) && (r_idx != MonraceId::ALDUIN);
    case SUMMON_VESPOID:
        return r_idx == MonraceId::VESPOID;
    case SUMMON_ANTI_TIGERS: {
        auto is_match = one_in_(32) ? monrace.symbol_char_is_any_of("P") : false;
        is_match |= one_in_(48) ? monrace.symbol_char_is_any_of("d") : false;
        is_match |= one_in_(16) ? monrace.symbol_char_is_any_of("l") : false;
        is_match |= (r_idx == MonraceId::STAR_VAMPIRE) || (r_idx == MonraceId::SWALLOW) || (r_idx == MonraceId::HAWK);
        is_match |= (r_idx == MonraceId::LION) || (r_idx == MonraceId::BUFFALO) || (r_idx == MonraceId::FIGHTER) || (r_idx == MonraceId::GOLDEN_EAGLE);
        is_match |= (r_idx == MonraceId::SHALLOW_PUDDLE) || (r_idx == MonraceId::DEEP_PUDDLE) || (r_idx == MonraceId::SKY_WHALE);
        return is_match;
    }
    case SUMMON_POWERFUL_EYE_SENIOR:
        return r_idx == MonraceId::POWERFUL_EYE_SENIOR;
        break;
    case SUMMON_TURBAN_KID:
        return r_idx == MonraceId::TURBAN_KID;
        break;
    case SUMMON_DEAD_UNIQUE: {
        return MonraceService::is_dead_unique(r_idx);
    }
    case SUMMON_ALLIANCE: {
        return (monrace.alliance_idx == smonrace.alliance_idx);
    }
    case SUMMON_KACHO: {
        return r_idx == MonraceId::KACHO_CAT || r_idx == MonraceId::KACHO_ANGEL;
    }
    case SUMMON_NASTY: {
        return monrace.kind_flags.has(MonsterKindType::NASTY);
    }

    default:
        return false;
    }
    }
}
