#pragma once

#include "monster-attack/monster-attack-effect.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-race/monster-aura-types.h"
#include "monster-race/race-ability-flags.h"
#include "monster-race/race-behavior-flags.h"
#include "monster-race/race-brightness-flags.h"
#include "monster-race/race-drop-flags.h"
#include "monster-race/race-era-flags.h"
#include "monster-race/race-feature-flags.h"
#include "monster-race/race-flags-resistance.h"
#include "monster-race/race-kind-flags.h"
#include "monster-race/race-misc-flags.h"
#include "monster-race/race-population-flags.h"
#include "monster-race/race-sex-const.h"
#include "monster-race/race-speak-flags.h"
#include "monster-race/race-special-flags.h"
#include "monster-race/race-visual-flags.h"
#include "monster-race/race-wilderness-flags.h"
#include "mutation/mutation-flag-types.h"
#include "player-info/class-types.h"
#include "player-info/race-types.h"
#include "player/player-personality-types.h"
#include "realm/realm-types.h"
#include "system/angband.h"
#include "system/baseitem/civilization-level-types.h"
#include "system/monrace/body-structure-types.h"
#include "system/monrace/extended-slot.h"

#include <string_view>
#include <unordered_map>

enum class MonsterAbilityType;
enum class MonsterAuraType;
enum class MonsterBehaviorType;
enum class MonsterBrightnessType;
enum class MonsterDropType;
enum class MonsterEraType;
enum class MonsterFeatureType;
enum class MonsterKindType;
enum class MonsterMiscType;
enum class MonsterPopulationType;
enum class MonsterResistanceType;
enum class MonsterSex;
enum class MonsterSpeakType;
enum class AttributeType : int;
enum class MonraceDropCategory;
enum class MonsterMessageType;
enum class MonsterSpecialType;
enum class MonsterVisualType;
enum class MonsterWildernessType;
enum class RaceBlowEffectType;
enum class RaceBlowMethodType;
enum class CreatureMaterialType : int;

extern const std::unordered_map<std::string_view, MonsterFeedType> monrace_meat_feed;
extern const std::unordered_map<std::string_view, RaceBlowMethodType> monrace_blow_method;
extern const std::unordered_map<std::string_view, RaceBlowEffectType> monrace_blow_effect;
extern const std::unordered_map<std::string_view, MonsterAbilityType> monrace_ability_flags;
extern const std::unordered_map<std::string_view, MonsterResistanceType> monrace_flagsr;
extern const std::unordered_map<std::string_view, MonsterAuraType> monrace_aura_flags;
extern const std::unordered_map<std::string_view, MonsterBehaviorType> monrace_behavior_flags;
extern const std::unordered_map<std::string_view, MonsterVisualType> monrace_visual_flags;
extern const std::unordered_map<std::string_view, MonsterKindType> monrace_kind_flags;
extern const std::unordered_map<std::string_view, MonsterEraType> monrace_era_flags;
extern const std::unordered_map<std::string_view, MonsterDropType> monrace_drop_flags;
extern const std::unordered_map<std::string_view, MonsterWildernessType> monrace_wilderness_flags;
extern const std::unordered_map<std::string_view, MonsterFeatureType> monrace_feature_flags;
extern const std::unordered_map<std::string_view, MonsterPopulationType> monrace_population_flags;
extern const std::unordered_map<std::string_view, MonsterSpeakType> monrace_speak_flags;
extern const std::unordered_map<std::string_view, MonsterMessageType> monrace_message_flags;
extern const std::unordered_map<std::string_view, MonsterBrightnessType> monrace_brightness_flags;
extern const std::unordered_map<std::string_view, MonsterSpecialType> monrace_special_flags;
extern const std::unordered_map<std::string_view, MonsterSex> monrace_sex;
extern const std::unordered_map<std::string_view, player_personality_type> monrace_personality;
extern const std::unordered_map<std::string_view, MonsterMiscType> monrace_misc_flags;
extern const std::unordered_map<std::string_view, BodyStructureType> monrace_body_structure;
extern const std::unordered_map<std::string_view, CivilizationLevel> monrace_civilization;
extern const std::unordered_map<std::string_view, ExtendedSlotType> monrace_extended_slot;
extern const std::unordered_map<std::string_view, CreatureMaterialType> monrace_materials;
extern const std::unordered_map<std::string_view, PlayerRaceType> monrace_player_race;
extern const std::unordered_map<std::string_view, PlayerClassType> monrace_player_class;
extern const std::unordered_map<std::string_view, PlayerMutationType> monrace_mutation;
extern const std::unordered_map<std::string_view, RealmType> monrace_realm;
extern const std::unordered_map<std::string_view, AttributeType> monrace_attribute;
extern const std::unordered_map<std::string_view, MonraceDropCategory> monrace_drop_category;
