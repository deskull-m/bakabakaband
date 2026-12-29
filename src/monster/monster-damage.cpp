/*!
 * @file monster-damage.cpp
 * @brief モンスターがダメージを受けた時の処理と経験値の加算処理の実装
 */

#include "monster/monster-damage.h"
#include "avatar/avatar-changer.h"
#include "core/speed-table.h"
#include "core/stuff-handler.h"
#include "effect/effect-characteristics.h"
#include "effect/effect-processor.h"
#include "game-option/birth-options.h"
#include "game-option/play-record-options.h"
#include "io/files-util.h"
#include "io/report.h"
#include "io/write-diary.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "mind/mind-ninja.h"
#include "monster-floor/monster-death.h"
#include "monster-floor/monster-remover.h"
#include "monster-floor/monster-summon.h"
#include "monster-floor/place-monster-types.h"
#include "monster-race/monster-kind-type-name.h"
#include "monster-race/monster-race-hook.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-party.h"
#include "monster/monster-status-setter.h"
#include "monster/monster-status.h"
#include "monster/monster-update.h"
#include "mutation/mutation-investor-remover.h"
#include "object-enchant/object-curse.h"
#include "player/eldritch-horror.h"
#include "player/special-defense-types.h"
#include "spell-kind/spells-random.h"
#include "spell-kind/spells-teleport.h"
#include "status/bad-status-setter.h"
#include "status/experience.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "system/monrace/monrace-records.h"
#include "system/player-type-definition.h"
#include "tracking/health-bar-tracker.h"
#include "tracking/lore-tracker.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <algorithm>
#include <fmt/format.h>
#include <optional>
#include <sstream>
#include <string>

/*
 * @brief コンストラクタ
 * @param creature クリーチャーへの参照
 * @param m_idx ダメージを与えたモンスターのID
 * @param dam 与えたダメージ量
 * @param fear ダメージによってモンスターが恐慌状態に陥ったならばtrue
 * @param attribute 与えたダメージの種類 (単一属性)
 * @param note モンスターが倒された際の特別なメッセージ述語
 */
MonsterDamageProcessor::MonsterDamageProcessor(CreatureEntity &creature, MONSTER_IDX m_idx, int dam, bool *fear, AttributeType attribute)
    : creature(creature)
    , m_idx(m_idx)
    , dam(dam)
    , fear(fear)
{
    this->attribute_flags.clear();
    this->attribute_flags.set((AttributeType)attribute);
}

/*
 * @brief コンストラクタ
 * @param creature クリーチャーへの参照
 * @param m_idx ダメージを与えたモンスターのID
 * @param dam 与えたダメージ量
 * @param fear ダメージによってモンスターが恐慌状態に陥ったならばtrue
 * @param attribute_flags 与えたダメージの種類 (複数属性)
 * @param note モンスターが倒された際の特別なメッセージ述語
 */
MonsterDamageProcessor::MonsterDamageProcessor(CreatureEntity &creature, MONSTER_IDX m_idx, int dam, bool *fear, AttributeFlags attribute_flags)
    : creature(creature)
    , m_idx(m_idx)
    , dam(dam)
    , fear(fear)
    , attribute_flags(attribute_flags)
{
}

/*!
 * @brief ダメージを受けるモンスターが失うHPを求める
 * @param hp ダメージを受ける前のHP
 * @param dam ダメージ量
 * @return 失うHP。倒れるモンスターは、残っていたHPの分だけを数える
 * @details 倒すのに余ったダメージは数えない。ダメージが負のときは0を返す
 */
int MonsterHpLoss::calc(int hp, int dam)
{
    return std::clamp(dam, 0, std::max(hp, 0));
}

/*!
 * @brief モンスターのHPをダメージに応じて減算し、失わせたHPも返す
 * @param note モンスターが倒された際の特別なメッセージ述語
 * @return モンスターが死んだかと、このダメージでモンスターが失ったHP
 * @details
 * exp_mon をコピーしているのは、撃破時の経験値を算出する頃にはmonsterが無効モンスターになっているため.
 * 失ったHPは、HPを減らす直前に求める。経験値によるレベルアップの報酬は、対象を消したり、
 * 倒した対象の番号へ別のモンスターを召喚したりするので、後からHPを見比べても求められない。
 */
MonsterHitResult MonsterDamageProcessor::mon_take_hit_with_result(std::string_view note)
{
    auto &monster = this->creature.get_floor()->m_list[this->m_idx];
    const auto exp_mon = monster.clone();
    auto exp_dam = (monster.hp > this->dam) ? this->dam : monster.hp;
    this->get_exp_from_mon(exp_mon, exp_dam);
    if (this->genocide_patron()) {
        return { true, 0 };
    }

    const auto lost_hp = MonsterHpLoss::calc(monster.hp, this->dam);
    this->process_masochist_reaction();
    monster.apply_raw_damage(this->dam);

    if (AngbandWorld::get_instance().wizard) {
        msg_print(_("合計{}/{}のダメージを与えた。", "You do {} (out of {}) damage."), monster.get_dealt_damage(), monster.maxhp);
    }

    if (this->process_dead_exp_virtue(note, exp_mon)) {
        return { true, lost_hp };
    }

    // HP変身チェック
    if (this->check_and_process_hp_transform()) {
        return { false, lost_hp };
    }

    this->add_monster_fear();
    return { false, lost_hp };
}

/*!
 * @brief モンスターのHPをダメージに応じて減算する
 * @param note モンスターが倒された際の特別なメッセージ述語
 * @return モンスターが生きていればfalse、死んだらtrue
 */
bool MonsterDamageProcessor::mon_take_hit(std::string_view note)
{
    return this->mon_take_hit_with_result(note).is_dead;
}

bool MonsterDamageProcessor::genocide_patron()
{
    const auto &monster = creature.get_floor()->get_monster(this->m_idx);
    if (!monster.is_valid()) {
        this->m_idx = 0;
    }

    this->set_redraw();

    // 集団AI: 被弾で目を覚ました個体は同じパーティの仲間を起こす。
    // set_monster_csleep() が true を返すのは睡眠→覚醒の遷移時だけなので、
    // 既に起きている個体への攻撃ではパーティ走査は走らない。
    if (set_monster_csleep(*creature.get_floor(), this->m_idx, 0) && (this->m_idx > 0)) {
        alert_party_members(this->creature, this->m_idx);
    }

    set_superstealth(this->creature, false);

    return this->m_idx == 0;
}

bool MonsterDamageProcessor::process_dead_exp_virtue(std::string_view note, const CreatureEntity &exp_target)
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);
    auto &monrace = monster.get_real_monrace();
    if (monster.hp >= 0) {
        return false;
    }

    this->death_special_flag_monster();
    this->increase_kill_numbers();
    const auto m_name = monster_desc(creature, monster, MD_TRUE_NAME);
    this->death_amberites(m_name);
    this->death_choasians(m_name);
    this->dying_scream(m_name);
    AvatarChanger ac(creature, monster);
    ac.change_virtue();
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE) && record_destroy_uniq) {
        std::stringstream ss;
        ss << monrace.name << (monster.is_cloned() ? _("(クローン)", "(Clone)") : "");
        exe_write_diary(*creature.get_floor(), DiaryKind::UNIQUE, 0, ss.str());
    }

    sound(SoundKind::KILL);
    this->show_kill_message(note, m_name);
    this->show_bounty_message();
    monster_death(creature, this->m_idx, true, this->attribute_flags);
    delete_monster_idx(creature, this->m_idx);
    this->get_exp_from_mon(exp_target, exp_target.max_maxhp * 2);
    *this->fear = false;
    return true;
}

/*
 * @brief たぬき、カメレオン、ナズグル、ユニークの死亡時処理
 * @param m_ptr ダメージを与えたモンスターの構造体参照ポインタ
 */
void MonsterDamageProcessor::death_special_flag_monster()
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);
    auto monrace_id = monster.get_r_idx();
    auto &monrace = monster.get_monrace();
    auto &monrace_records = MonraceRecords::get_instance();
    if (monrace.misc_flags.has(MonsterMiscType::TANUKI)) {
        monster.set_ap_r_idx(monrace_id);
        monrace_records.increment_seen_count(monrace_id);
    }

    if (monster.is_chameleon()) {
        monrace_id = monster.get_real_monrace_id();
        monrace_records.increment_seen_count(monrace_id);
    }

    if (monster.is_cloned()) {
        return;
    }

    if (monrace.population_flags.has(MonsterPopulationType::NAZGUL)) {
        return;
    }

    if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return;
    }

    MonraceList::get_instance().kill_unique_monster(monrace_id);
}

void MonsterDamageProcessor::increase_kill_numbers()
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);
    // 撃破数・思い出カウンタの更新は定義の改変なので可変の定義を取り直す
    auto &monrace = MonraceList::get_instance().get_monrace(monster.get_real_monrace_id());
    monrace.increment_kills_this_game();
    creature.plus_incident_tree("KILL", 1);

    // Record kills by MonsterKindType
    for (size_t i = 0; i < static_cast<size_t>(MonsterKindType::MAX); i++) {
        const auto kind = static_cast<MonsterKindType>(i);
        if (monrace.kind_flags.has(kind)) {
            const std::string tag = get_monster_kind_type_tag(kind);
            const std::string key = "KILL/RACE/" + tag;
            creature.plus_incident_tree(key, 1);
        }
    }

    // Record kills by Alliance
    if (monrace.alliance_idx != AllianceType::NONE) {
        const std::string tag = get_alliance_type_tag(monrace.alliance_idx);
        const std::string key = "KILL/ALLIANCE/" + tag;
        creature.plus_incident_tree(key, 1);
    }

    const auto is_hallucinated = creature.is_hallucinated();
    if ((!monster.is_visible_on_map() || is_hallucinated) && monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return;
    }

    auto &monraces = MonraceList::get_instance();
    if (monster.is_kage()) {
        auto &shadower = monraces.get_monrace(MonraceId::KAGE);
        shadower.increment_witnessed_kills_this_game();
        shadower.increment_kills_all_games();
        shadower.decrement_mob_numbers();
    } else {
        monrace.increment_witnessed_kills_this_game();
        monrace.increment_kills_all_games();
        monrace.decrement_mob_numbers();
    }

    LoreTracker::get_instance().set_trackee(monster.get_ap_r_idx());
}

void MonsterDamageProcessor::death_amberites(std::string_view m_name)
{
    const auto &monster = this->creature.get_floor()->get_monster(this->m_idx);
    const auto &r_ref = monster.get_real_monrace();
    if (r_ref.kind_flags.has_not(MonsterKindType::AMBERITE) || one_in_(2)) {
        return;
    }

    auto curses = 1 + randint1(3);
    auto stop_ty = false;
    auto count = 0;
    msg_print(_("{}は恐ろしい血の呪いをあなたにかけた！", "{} puts a terrible blood curse on you!"), str_upcase_first(m_name));
    curse_equipment(this->creature, 100, 50);
    do {
        stop_ty = activate_ty_curse(this->creature, stop_ty, &count);
    } while (--curses);
}

void MonsterDamageProcessor::death_choasians(std::string_view m_name)
{
    const auto &monster = this->creature.get_floor()->get_monster(this->m_idx);
    const auto &r_ref = monster.get_real_monrace();
    if (r_ref.kind_flags.has_not(MonsterKindType::CHOASIAN) || one_in_(3)) {
        return;
    }

    auto chaos_effects = 2 + randint1(3);
    msg_print(_("{}は死の際に混沌の力を解き放った！", "{} unleashes chaotic forces upon death!"), str_upcase_first(m_name));

    // 混沌の効果：装備品の変化、テレポート、変身、突然変異など
    for (auto i = 0; i < chaos_effects; i++) {
        switch (randint1(5)) {
        case 1:
            // 装備品のランダムな変化
            curse_equipment(this->creature, 50, 25);
            break;
        case 2:
            // テレポート
            teleport_player(this->creature, 100, TELEPORT_NONMAGICAL);
            break;
        case 3:
            // 一時的な混乱
            sanity_blast(this->creature, m_idx);
            break;
        case 4:
            // 突然変異のチャンス
            if (one_in_(3)) {
                gain_mutation(this->creature, 0);
            }
            break;
        case 5:
            // ランダムな属性ダメージ
            project(this->creature, 0, 2, this->creature.y, this->creature.x,
                randint1(100), static_cast<AttributeType>(randint1(15) + 1), PROJECT_KILL);
            break;
        }
    }
}

void MonsterDamageProcessor::dying_scream(std::string_view m_name)
{
    const auto &monster = creature.get_floor()->get_monster(this->m_idx);
    const auto &r_ref = monster.get_real_monrace();
    if (r_ref.speak_flags.has_none_of({ MonsterSpeakType::SPEAK_ALL, MonsterSpeakType::SPEAK_DEATH })) {
        return;
    }

    const auto death_message = r_ref.get_message(m_name, MonsterMessageType::SPEAK_DEATH);
    if (death_message) {
        msg_print(*death_message);
    }

#ifdef WORLD_SCORE
    if (monster.get_r_idx() == MonraceId::SERPENT) {
        capture_screen_dump(creature);
    }
#endif
}

void MonsterDamageProcessor::show_kill_message(std::string_view note, std::string_view m_name)
{
    const auto &floor = *this->creature.get_floor();
    const auto &monster = floor.get_monster(this->m_idx);
    if (!note.empty()) {
        msg_print("{}{}", str_upcase_first(m_name), note);
        return;
    }

    if (!monster.is_visible_on_map()) {
        auto mes = this->creature.is_echizen() ? _("せっかくだから{}を殺した。", "Because it's time, you have killed {}.")
                                               : _("{}を殺した。", "You have killed {}.");
        msg_print(fmt::format(fmt::runtime(mes), m_name));
        return;
    }

    const auto is_explodable = monster.is_explodable();
    const auto died_mes = monster.get_died_message();
    if (monster.has_living_flag()) {
        if (is_explodable) {
            this->show_explosion_message(died_mes, m_name);
            return;
        }

        auto mes = this->creature.is_echizen() ? _("せっかくだから{}を葬り去った。", "Because it's time, you have slain {}.")
                                               : _("{}を葬り去った。", "You have slain {}.");
        msg_print(fmt::format(fmt::runtime(mes), m_name));
        return;
    }

    if (is_explodable) {
        this->show_explosion_message(died_mes, m_name);
        return;
    }

    auto mes = this->creature.is_echizen() ? _("せっかくだから{}を倒した。", "Because it's time, you have destroyed {}.")
                                           : _("{}を倒した。", "You have destroyed {}.");
    msg_print(fmt::format(fmt::runtime(mes), m_name));
}

void MonsterDamageProcessor::show_explosion_message(std::string_view died_mes, std::string_view m_name)
{
    std::stringstream ss;
    ss << _(m_name, str_upcase_first(m_name));
    ss << died_mes;
    msg_print(ss.str());
    return;
}

void MonsterDamageProcessor::show_bounty_message()
{
    auto &floor = *creature.get_floor();
    auto &monster = floor.get_monster(this->m_idx);
    const auto &monrace = monster.get_real_monrace();
    if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE) || monster.is_cloned() || vanilla_town) {
        return;
    }

    if (monster.is_chameleon()) {
        return;
    }

    if (monrace.is_bounty(true)) {
        const auto m_name = monster_desc(creature, monster, MD_TRUE_NAME | _(0, MD_POSSESSIVE));
        msg_print(_("{}の首には賞金がかかっている。", "There is a price on {} head."), m_name);
    }
}

/*!
 * @brief モンスターに与えたダメージを元に経験値を加算する /
 * Calculate experience point to be get
 * @param m_ptr ダメージを与えたモンスターの構造体参照ポインタ
 * @details
 * <pre>
 * Even the 64 bit operation is not big enough to avoid overflaw
 * unless we carefully choose orders of ENERGY_MULTIPLICATION and ENERGY_DIVISION.
 * Get the coefficient first, and multiply (potentially huge) base
 * experience point of a monster later.
 * </pre>
 */
void MonsterDamageProcessor::get_exp_from_mon(const CreatureEntity &target, int exp_dam)
{
    const auto &monrace = target.get_monrace();
    if (!target.is_valid() || target.is_pet() || AngbandSystem::get_instance().is_phase_out()) {
        return;
    }

    /*
     * - Ratio of monster's level to creature's level effects
     * - Varying speed effects
     * - Get a fraction in proportion of damage point
     */
    auto new_exp = monrace.level * speed_to_energy(static_cast<byte>(target.speed)) * exp_dam;
    auto new_exp_frac = 0U;
    auto div_h = 0;
    auto div_l = (uint)((creature.get_max_plv() + 2) * speed_to_energy(monrace.speed));

    /* Use (average maxhp * 2) as a denominator */
    int compensation = monrace.misc_flags.has(MonsterMiscType::FORCE_MAXHP) ? monrace.hit_dice.maxroll() * 2 : monrace.hit_dice.floored_expected_value_multiplied_by(2);
    s64b_mul(&div_h, &div_l, 0, static_cast<uint32_t>((ironman_nightmare ? 2 : 1) * compensation));

    /* Special penalty in the wilderness */
    if (!this->creature.get_floor()->is_underground()) {
        auto is_dungeon_monster = monrace.wilderness_flags.has_not(MonsterWildernessType::WILD_ONLY);
        is_dungeon_monster |= monrace.kind_flags.has_not(MonsterKindType::UNIQUE);
        if (is_dungeon_monster) {
            s64b_mul(&div_h, &div_l, 0, 5);
        }
    }

    /* Do ENERGY_DIVISION first to prevent overflaw */
    s64b_div(&new_exp, &new_exp_frac, div_h, div_l);

    /* Special penalty for mutiply-monster */
    if (monrace.misc_flags.has(MonsterMiscType::MULTIPLY) || (target.get_r_idx() == MonraceId::DAWN)) {
        int monnum_penarty = monrace.get_kills_this_game() / 400;
        if (monnum_penarty > 8) {
            monnum_penarty = 8;
        }

        while (monnum_penarty--) {
            /* Divide by 4 */
            s64b_rshift(&new_exp, &new_exp_frac, 2);
        }
    }

    /* Special penalty for rest_and_shoot exp scum */
    if ((target.get_dealt_damage() > target.max_maxhp) && (target.hp >= 0)) {
        int over_damage = target.get_dealt_damage() / target.max_maxhp;
        if (over_damage > 32) {
            over_damage = 32;
        }

        while (over_damage--) {
            /* 9/10 for once */
            s64b_mul(&new_exp, &new_exp_frac, 0, 9);
            s64b_div(&new_exp, &new_exp_frac, 0, 10);
        }
    }

    s64b_mul(&new_exp, &new_exp_frac, 0, monrace.mexp);
    gain_exp_64(creature, new_exp, new_exp_frac);
}

void MonsterDamageProcessor::set_redraw()
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);
    HealthBarTracker::get_instance().set_flags_if_shown(this->m_idx, monster);
}

void MonsterDamageProcessor::add_monster_fear()
{
    const auto &monster = creature.get_floor()->get_monster(this->m_idx);
    if (monster.is_fearful() && (this->dam > 0)) {
        auto fear_remining = monster.get_remaining_fear() - randint1(this->dam);
        if (set_monster_monfear(*creature.get_floor(), this->m_idx, fear_remining)) {
            *this->fear = false;
        }
    }

    const auto &monrace = monster.get_monrace();
    if (monster.is_fearful() || monrace.resistance_flags.has(MonsterResistanceType::NO_FEAR) ||
        monster.is_frenzied()) {
        return;
    }

    int percentage = (100L * monster.hp) / monster.maxhp;
    if ((randint1(10) < percentage) && ((this->dam < monster.hp) || evaluate_percent(20))) {
        return;
    }

    *this->fear = true;
    auto fear_condition = (this->dam >= monster.hp) && (percentage > 7);
    auto fear_value = randint1(10) + (fear_condition ? 20 : (11 - percentage) * 5);
    (void)set_monster_monfear(*creature.get_floor(), this->m_idx, fear_value);
}

/*!
 * @brief マゾヒストモンスターの特殊反応処理
 * @details マゾヒストはダメージを受けると興奮し、一定確率で少量回復する
 */
void MonsterDamageProcessor::process_masochist_reaction()
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);
    const auto &monrace = monster.get_monrace();

    if (!monrace.misc_flags.has(MonsterMiscType::MASOCHIST)) {
        return;
    }

    if (one_in_(3) && this->dam < std::min(monster.maxhp / 10, 40)) {
        (void)set_monster_monfear(*creature.get_floor(), this->m_idx, 0);
        *this->fear = false;

        // 一定確率で少量回復
        if (monster.hp > 0) {
            auto heal_amount = randint1(this->dam / 4 + 1);
            monster.heal_hp(heal_amount);

            if (monster.is_visible_on_map()) {
                msg_print(_("{}は苦痛に悦んでいる！", "{} seems to enjoy the pain!"), str_upcase_first(monster.get_monrace().name));
            }
        }
    }
}

/*!
 * @brief サディストモンスターの特殊反応処理
 * @details サディストは他者に苦痛を与えると興奮し、攻撃力が一時的に上昇する
 */
void MonsterDamageProcessor::process_sadist_reaction()
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);
    const auto &monrace = monster.get_monrace();

    if (!monrace.misc_flags.has(MonsterMiscType::SADIST)) {
        return;
    }

    // SADISTモンスターがプレイヤーにダメージを与えた場合の興奮状態
    if (this->dam > 0 && one_in_(4)) {
        (void)set_monster_monfear(*creature.get_floor(), this->m_idx, 0);
        *this->fear = false;

        // 一時的な加速効果付与（興奮状態）
        (void)set_monster_fast(*creature.get_floor(), this->m_idx, monster.get_remaining_acceleration() + 100);

        if (monster.is_visible_on_map()) {
            msg_print(_("{}は他者の苦痛に興奮している！", "{} gets excited by others' pain!"), str_upcase_first(monster.get_monrace().name));
        }
    }
}

/*!
 * @brief HP変身のチェックと実行
 * @return 変身した場合true、しなかった場合false
 */
bool MonsterDamageProcessor::check_and_process_hp_transform()
{
    auto &monster = creature.get_floor()->get_monster(this->m_idx);

    // 変身条件のチェック
    if (monster.has_transformed()) {
        return false; // 既に変身済み
    }

    if (!MonraceList::is_valid(monster.get_transform_r_idx()) || monster.get_transform_hp_threshold() == 0) {
        return false; // 変身設定がない
    }

    // HP閾値チェック（最大HPの%で判定）
    const auto hp_percent = (100 * monster.hp) / monster.maxhp;
    if (hp_percent > monster.get_transform_hp_threshold()) {
        return false; // まだ変身しない
    }

    // 変身先の種族情報を取得
    const auto new_r_idx = monster.get_transform_r_idx();
    auto &new_monrace = MonraceList::get_instance().get_monrace(new_r_idx);

    // 変身前の情報を保存
    const auto old_hp = monster.hp;
    const auto old_maxhp = monster.max_maxhp;
    const auto old_sub_align = monster.get_sub_align();
    const auto old_name = monster_desc(creature, monster, MD_INDEF_VISIBLE);

    // 種族カウンターの更新
    MonracePopulations::get_instance().get_population(monster.get_real_monrace_id()).decrement_current_numbers();
    monster.set_r_idx(new_r_idx);
    MonracePopulations::get_instance().get_population(new_r_idx).increment_current_numbers();
    monster.set_ap_r_idx(new_r_idx);

    // 新しいHPの計算
    monster.max_maxhp = new_monrace.misc_flags.has(MonsterMiscType::FORCE_MAXHP)
                            ? new_monrace.hit_dice.maxroll()
                            : new_monrace.hit_dice.roll();

    if (ironman_nightmare) {
        const auto hp = monster.max_maxhp * 2;
        monster.max_maxhp = std::min(MONSTER_MAXHP, hp);
    }

    monster.maxhp = monster.max_maxhp;
    // HPは変身前の割合を維持
    monster.hp = old_hp * monster.maxhp / old_maxhp;

    // 変身フラグを設定
    monster.set_has_transformed(true);

    // 変身先の変身情報をコピー
    monster.set_transform_r_idx(new_monrace.transform_r_idx);
    monster.set_transform_hp_threshold(new_monrace.transform_hp_threshold);

    // アライメントを維持
    monster.set_sub_align(old_sub_align);

    // メッセージ表示
    if (monster.is_visible_on_map()) {
        const auto new_name = monster_desc(creature, monster, MD_INDEF_VISIBLE);
        msg_print(_("{}は{}に変身した！", "{} transforms into {}!"),
            str_upcase_first(old_name), new_name);
    }

    // 再描画フラグを設定
    this->set_redraw();
    DeferredUpdateRequests::get_instance().set_flag(MainWindowRedrawingFlag::MAP);

    // モンスターの情報を更新
    update_monster(creature, this->m_idx, true);

    return true;
}
