/*!
 * @file class-types.h
 * @brief 職業の種類の定義
 */

#pragma once

enum class PlayerClassType : short {
    WARRIOR = 0,
    MAGE = 1,
    PRIEST = 2,
    ROGUE = 3,
    RANGER = 4,
    PALADIN = 5,
    WARRIOR_MAGE = 6,
    CHAOS_WARRIOR = 7,
    MONK = 8,
    MINDCRAFTER = 9,
    HIGH_MAGE = 10,
    TOURIST = 11,
    IMITATOR = 12,
    BEASTMASTER = 13,
    SORCERER = 14,
    ARCHER = 15,
    MAGIC_EATER = 16,
    BARD = 17,
    RED_MAGE = 18,
    SAMURAI = 19,
    FORCETRAINER = 20,
    BLUE_MAGE = 21,
    CAVALRY = 22,
    BERSERKER = 23,
    SMITH = 24,
    MIRROR_MASTER = 25,
    NINJA = 26,
    SNIPER = 27,
    ELEMENTALIST = 28,
    SOLDIER = 29,
    PEASANT = 30,
    NOBLE = 31,
    CITIZEN = 32,
    RABBLE = 33,
    YAKUZA = 34,
    SUMOU_WRESTLER = 35,
    GUNNER = 36,
    BERSERK = 37,
    TANK = 38,
    MAGICAL_GIRL = 39,
    GRANDMA = 40,
    CLASSLESS = 41, //!< 職業なし (社会性を持たないモンスター用、NPC 専用)
    DANCER = 42, //!< 踊り子
    MAX,
    NONE = -1,
};

constexpr auto PLAYER_CLASS_TYPE_MAX = static_cast<short>(PlayerClassType::MAX);
