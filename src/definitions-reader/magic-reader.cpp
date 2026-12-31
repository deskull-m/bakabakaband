#include "definitions-reader/magic-reader.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/magic-tokens-table.h"
#include "definitions-reader/parse-error-types.h"
#include "player-base/player-class.h"
#include "player-info/class-info.h"
#include "player-info/class-types.h"
#include "player/player-realm.h"
#include "system/spell-info-list.h"
#include "system/system-variables.h"
#include "util/enum-converter.h"
#include "util/enum-range.h"
#include "view/display-messages.h"
#include <limits>
#include <nlohmann/json.hpp>
#include <utility>

namespace {
//! 装備重量閾値の上限。
constexpr auto MAX_CLASS_MAGIC_VALUE = std::numeric_limits<short>::max() / 16;

//! 職業魔法の定義形式の版
constexpr auto CLASS_MAGIC_DEFINITION_VERSION = 2;

//! 得意さの段階の範囲
constexpr auto MIN_APTITUDE = -9;
constexpr auto MAX_APTITUDE = 9;

//! 魔法書 1 巻に載っている魔法の数
constexpr auto SPELLS_IN_BOOK = 8;

/*!
 * @brief 魔法の載っている巻を返す
 * @param spell_id 呪文ID (0〜31)
 * @return 巻 (1〜4)
 */
int book_of_spell(int spell_id)
{
    return spell_id / SPELLS_IN_BOOK + 1;
}
}

/*!
 * @brief ClassMagicDefinitions のルートの版と、段階 1 つあたりの動き (aptitude_steps) を読む
 * @param root ClassMagicDefinitions のルートの JSON Object
 * @param steps 読み込んだ段階 1 つあたりの動きの格納先
 * @return エラーコード。版が 2 でないか、aptitude_steps が無いか範囲外ならエラー
 */
ParseErrorType MagicReader::read_aptitude_steps(const nlohmann::json &root, AptitudeSteps &steps)
{
    int version = 0;
    if (const auto err = info_set_integer(get_json_value(root, "version"), version, true); !err) {
        msg_print(_("職業魔法の定義形式の版読込失敗。", "Failed to load class magic definition version."));
        return err.error();
    }
    if (version != CLASS_MAGIC_DEFINITION_VERSION) {
        msg_print(_("職業魔法の定義形式の版が不正です。", "Invalid version of class magic definitions."));
        return ParseErrorType::INVALID_VALUE;
    }

    const auto &steps_obj = get_json_value(root, "aptitude_steps");
    if (steps_obj.is_null()) {
        msg_print(_("aptitude_steps がありません。", "aptitude_steps is missing."));
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (!steps_obj.is_object()) {
        msg_print(_("aptitude_steps はオブジェクトである必要があります。", "aptitude_steps must be an object."));
        return ParseErrorType::INVALID_TYPE;
    }

    AptitudeSteps result;
    if (const auto err = info_set_integer(get_json_value(steps_obj, "learn_level_percent"), result.learn_level_percent, true, Range(0, 100)); !err) {
        msg_print(_("段階 1 つあたりの習得レベルの動き読込失敗。", "Failed to load aptitude_steps.learn_level_percent."));
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(steps_obj, "mana_cost_percent"), result.mana_cost_percent, true, Range(0, 50)); !err) {
        msg_print(_("段階 1 つあたりの消費MPの動き読込失敗。", "Failed to load aptitude_steps.mana_cost_percent."));
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(steps_obj, "difficulty"), result.difficulty, true, Range(0, 20)); !err) {
        msg_print(_("段階 1 つあたりの難易度の動き読込失敗。", "Failed to load aptitude_steps.difficulty."));
        return err.error();
    }
    steps = result;
    return ParseErrorType::NONE;
}

/*!
 * @brief コンストラクタ
 * @param class_data 職業 1 つの JSON Object
 * @param previous_id 直前に読み込んだ職業ID (昇順・重複の検証用)
 * @param steps 段階 1 つあたりの動き (省略時はすべて 0 で、どの段階でも基準値のまま)
 */
MagicReader::MagicReader(const nlohmann::json &class_data, int &previous_id, const AptitudeSteps &steps)
    : class_data(class_data)
    , previous_id(previous_id)
    , steps(steps)
{
}

/*!
 * @brief 職業魔法情報(ClassMagicDefinitions)のパース関数
 * @return エラーコード
 */
ParseErrorType MagicReader::read() const
{
    if (!this->class_data.is_object()) {
        return ParseErrorType::INVALID_TYPE;
    }

    int class_id = 0;
    if (const auto err = this->set_class_id(class_id); err != ParseErrorType::NONE) {
        msg_print(_("職業ID読込失敗。ID: '{}'。", "Failed to load class id. ID: '{}'."), this->previous_id);
        return err;
    }

    if (class_id <= this->previous_id) {
        return ParseErrorType::NON_SEQUENTIAL_RECORDS;
    }
    this->previous_id = class_id;
    // レコード全体が有効と確定するまで、既存の職業定義 (技能領域の基準値を含む) を維持する。
    player_magic magics_info = class_magics_info[class_id];

    if (const auto err = this->set_spell_type(magics_info); err != ParseErrorType::NONE) {
        msg_print(_("呪文タイプ読込失敗。ID: '{}'。", "Failed to load spell type. ID: '{}'."), this->previous_id);
        return err;
    }
    if (const auto err = this->set_magic_status(magics_info); err != ParseErrorType::NONE) {
        msg_print(_("呪文行使に使用する能力値読込失敗。ID: '{}'。", "Failed to load magic status. ID: '{}'."), this->previous_id);
        return err;
    }
    if (const auto err = info_set_bool(get_json_value(this->class_data, "has_glove_mp_penalty"), magics_info.has_glove_mp_penalty, true); !err) {
        msg_print(_("籠手によるMPペナルティ読込失敗。ID: '{}'。", "Failed to load glove_mp_penalty. ID: '{}'."), this->previous_id);
        return err.error();
    }
    if (const auto err = info_set_bool(get_json_value(this->class_data, "has_magic_fail_rate_cap"), magics_info.has_magic_fail_rate_cap, true); !err) {
        msg_print(_("最低呪文失率情報読込失敗。ID: '{}'。", "Failed to load magic_fail_rate_cap. ID: '{}'."), this->previous_id);
        return err.error();
    }
    if (const auto err = info_set_bool(get_json_value(this->class_data, "is_spell_trainable"), magics_info.is_spell_trainable, true); !err) {
        msg_print(_("呪文訓練可能性読込失敗。ID: '{}'。", "Failed to load spell_trainability. ID: '{}'."), this->previous_id);
        return err.error();
    }
    // 魔法を使わない職業は省略する
    magics_info.spell_first = tl::nullopt;
    if (const auto &first_spell_level = get_json_value(this->class_data, "first_spell_level"); !first_spell_level.is_null()) {
        int spell_first{};
        if (const auto err = info_set_integer(first_spell_level, spell_first, true, Range(0, PY_MAX_LEVEL)); !err) {
            msg_print(_("呪文行使開始レベル読込失敗。ID: '{}'。", "Failed to load spell-first level. ID: '{}'."), this->previous_id);
            return err.error();
        }
        magics_info.spell_first = spell_first;
    }
    // 魔法書を使う職業は、MP と覚えられる魔法の数を最初の魔法のレベルから求めるので省略できない
    if ((magics_info.spell_book != ItemKindType::NONE) && !magics_info.spell_first) {
        msg_print(_("魔法書を使う職業は呪文行使開始レベルを省略できません。ID: '{}'。", "A class that uses spellbooks requires first_spell_level. ID: '{}'."), this->previous_id);
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (const auto err = info_set_integer(get_json_value(this->class_data, "armour_weight_limit"), magics_info.spell_weight, true, Range(0, MAX_CLASS_MAGIC_VALUE)); !err) {
        msg_print(_("MP重量制限値読込失敗。ID: '{}'。", "Failed to load spell-weight value. ID: '{}'."), this->previous_id);
        return err.error();
    }
    if (const auto err = this->set_realm_data(magics_info, i2enum<PlayerClassType>(class_id)); err != ParseErrorType::NONE) {
        msg_print(_("呪文データ読込失敗。ID: '{}'。", "Failed to load spell data. ID: '{}'."), this->previous_id);
        return err;
    }

    class_magics_info[class_id] = std::move(magics_info);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから職業IDを取得する
 * @param class_id 職業ID
 * @return エラーコード
 */
ParseErrorType MagicReader::set_class_id(int &class_id) const
{
    const auto player_class = info_read_token(get_json_value(this->class_data, "name"), magic_class_list);
    if (!player_class) {
        return player_class.error();
    }
    class_id = enum2i(*player_class);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから職業で使用する呪文タイプを取得する
 * @param magics_info 保存先の魔法情報構造体
 * @return エラーコード
 */
ParseErrorType MagicReader::set_spell_type(player_magic &magics_info) const
{
    const auto tval = info_read_token(get_json_value(this->class_data, "spell_type"), magic_spelltype_to_tval);
    if (!tval) {
        return tval.error();
    }
    magics_info.spell_book = *tval;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから職業で呪文行使に使用する能力値を取得する
 * @param magics_info 保存先の魔法情報構造体
 * @return エラーコード
 */
ParseErrorType MagicReader::set_magic_status(player_magic &magics_info) const
{
    const auto status = info_read_token(get_json_value(this->class_data, "magic_status"), magic_name_to_stat);
    if (!status) {
        return status.error();
    }
    magics_info.spell_stat = *status;
    return ParseErrorType::NONE;
}

/*!
 * @brief 職業魔法の定義に書かれた魔法の名前を読み、書いてよい魔法かを確かめる
 * @param spell_tag_obj 魔法の名前 (呪文タグ)
 * @param max_book 領域の習得できる巻数
 * @param realm 呪文の領域
 * @param listed 領域の魔法ごとに、unlearnable か overrides に書かれたかどうか (読んだ魔法の分を立てる)
 * @param out_spell_id 読んだ魔法の呪文ID
 * @return エラーコード。同じ魔法を 2 度書いたか習得できる巻数より後ろの魔法なら INVALID_VALUE
 */
ParseErrorType MagicReader::read_listed_spell(const nlohmann::json &spell_tag_obj, int max_book, RealmType realm, SpellListedFlags &listed, int &out_spell_id)
{
    const auto spell_id = info_read_token(spell_tag_obj, [realm](const std::string &name) { return SpellInfoList::get_instance().get_spell_id(realm, name); });
    if (!spell_id) {
        return spell_id.error();
    }

    const auto &tag = spell_tag_obj.get_ref<const std::string &>();
    if (listed[*spell_id]) {
        msg_print(_("魔法 '{}' が 2 度書かれています。", "Spell '{}' is listed twice."), tag);
        return ParseErrorType::INVALID_VALUE;
    }
    // 習得できる巻数より後ろの巻の魔法は、書かなくても習得できない
    if (book_of_spell(*spell_id) > max_book) {
        msg_print(_("魔法 '{}' は習得できる巻数より後ろの巻にあります。", "Spell '{}' is in a book after max_book."), tag);
        return ParseErrorType::INVALID_VALUE;
    }

    listed[*spell_id] = true;
    out_spell_id = static_cast<int>(*spell_id);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Arrayから習得できない魔法の一覧を読む
 * @param unlearnable_obj 習得できない魔法の名前 (呪文タグ) の配列。省略してよい
 * @param max_book 領域の習得できる巻数
 * @param realm 呪文の領域
 * @param listed 領域の魔法ごとに、unlearnable か overrides に書かれたかどうか (読んだ魔法の分を立てる)
 * @param unlearnable 領域の魔法ごとに、習得できない魔法かどうか (読んだ魔法の分を立てる)
 * @return エラーコード
 */
ParseErrorType MagicReader::read_unlearnable_spells(const nlohmann::json &unlearnable_obj, int max_book, RealmType realm, SpellListedFlags &listed, SpellListedFlags &unlearnable)
{
    if (unlearnable_obj.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!unlearnable_obj.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }
    for (const auto &spell_tag_obj : unlearnable_obj) {
        int spell_id{};
        if (const auto err = read_listed_spell(spell_tag_obj, max_book, realm, listed, spell_id); err != ParseErrorType::NONE) {
            return err;
        }
        unlearnable[spell_id] = true;
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Arrayから魔法ごとの段階の上書きを読む
 * @param overrides_obj 上書き (呪文タグと段階) の配列。省略してよい
 * @param max_book 領域の習得できる巻数
 * @param realm 呪文の領域
 * @param aptitude 領域の段階 (第一領域として選んだとき)
 * @param aptitude_as_second 領域の段階 (第二領域として選んだとき)
 * @param listed 領域の魔法ごとに、unlearnable か overrides に書かれたかどうか (読んだ魔法の分を立てる)
 * @param overrides 領域の魔法ごとの上書きの段階 (読んだ魔法の分を書く)
 * @return エラーコード
 * @details 習得できない魔法への上書きは、unlearnable と同じ魔法を 2 度書いたものとしてエラーにする。
 * 第一・第二の両方の段階と同じ段階の上書きは、書かなくても同じ値になるのでエラーにする。
 */
ParseErrorType MagicReader::read_overrides(const nlohmann::json &overrides_obj, int max_book, RealmType realm, int aptitude, int aptitude_as_second, SpellListedFlags &listed, SpellAptitudes &overrides)
{
    if (overrides_obj.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!overrides_obj.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }
    for (const auto &override_obj : overrides_obj) {
        if (!override_obj.is_object()) {
            return override_obj.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto &spell_tag_obj = get_json_value(override_obj, "spell_tag");
        int spell_id{};
        if (const auto err = read_listed_spell(spell_tag_obj, max_book, realm, listed, spell_id); err != ParseErrorType::NONE) {
            return err;
        }

        auto spell_aptitude = 0;
        if (const auto err = info_set_integer(get_json_value(override_obj, "aptitude"), spell_aptitude, true, Range(MIN_APTITUDE, MAX_APTITUDE)); !err) {
            msg_print(_("魔法ごとの段階読込失敗。", "Failed to load spell aptitude."));
            return err.error();
        }
        if ((spell_aptitude == aptitude) && (spell_aptitude == aptitude_as_second)) {
            msg_print(_("魔法 '{}' の段階は領域の段階と同じです (書かない)。", "Aptitude of spell '{}' is the same as the realm (omit it)."), spell_tag_obj.get_ref<const std::string &>());
            return ParseErrorType::INVALID_VALUE;
        }

        overrides[spell_id] = spell_aptitude;
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief 職業が選べる魔法領域が、過不足なく定義に書かれているかを確かめる
 * @param pclass 職業
 * @param listed 領域ごとに、定義に書かれたかどうか
 * @param has_second 領域ごとに、aptitude_as_second が書かれたかどうか
 * @return 過不足が無ければ NONE。選べる領域が無ければ TOO_FEW_ARGUMENTS、選べない領域があるか、
 * 第一・第二の両方には選べない領域に aptitude_as_second があれば INVALID_VALUE
 * @details 全領域を使う職業 (ソーサラー・赤魔道師) は魔法の 10 領域すべてを書く。技能領域は書かない。
 */
ParseErrorType MagicReader::check_realm_choices(PlayerClassType pclass, const RealmListedFlags &listed, const RealmListedFlags &has_second)
{
    const auto realm1_choices = PlayerRealm::get_realm1_choices(pclass);
    const auto realm2_choices = PlayerRealm::get_realm2_choices(pclass);
    const auto is_every_magic = CreatureClass::is_every_magic(pclass);
    for (const auto realm : EnumRange(RealmType::LIFE, RealmType::MAX)) {
        if (!PlayerRealm::is_magic(realm)) {
            if (listed[enum2i(realm)]) {
                msg_print(_("技能領域 '{}' は書きません。", "Technic realm '{}' must not be listed."), PlayerRealm::get_name(realm).string());
                return ParseErrorType::INVALID_VALUE;
            }
            continue;
        }

        const auto is_choosable = is_every_magic || realm1_choices.has(realm) || realm2_choices.has(realm);
        if (is_choosable && !listed[enum2i(realm)]) {
            msg_print(_("職業が選べる領域 '{}' が書かれていません。", "Realm '{}' that the class can choose is not listed."), PlayerRealm::get_name(realm).string());
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        if (!is_choosable && listed[enum2i(realm)]) {
            msg_print(_("職業が選べない領域 '{}' が書かれています。", "Realm '{}' that the class cannot choose is listed."), PlayerRealm::get_name(realm).string());
            return ParseErrorType::INVALID_VALUE;
        }
        if (has_second[enum2i(realm)] && !(realm1_choices.has(realm) && realm2_choices.has(realm))) {
            msg_print(_("領域 '{}' は第一・第二の両方には選べないので、第二領域としての段階は書けません。", "Realm '{}' cannot be both the first and the second realm, so aptitude_as_second is not allowed."), PlayerRealm::get_name(realm).string());
            return ParseErrorType::INVALID_VALUE;
        }
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから職業毎に定義された各領域の段階を取得する
 * @param magics_info 保存先の魔法情報構造体
 * @param pclass 職業
 * @return エラーコード
 */
ParseErrorType MagicReader::set_realm_data(player_magic &magics_info, PlayerClassType pclass) const
{
    const auto &realms_data = get_json_value(this->class_data, "realms");
    if (realms_data.is_null()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (!realms_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    RealmListedFlags realm_listed{};
    RealmListedFlags has_second{};
    // 読み直したときに、定義から消えた領域の段階が残らないようにする
    magics_info.aptitude.fill(tl::nullopt);
    magics_info.aptitude_second.fill(tl::nullopt);
    for (const auto &realm : realms_data) {
        if (!realm.is_object()) {
            return realm.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto &realm_name_obj = get_json_value(realm, "name");
        const auto realm_name = info_read_token(realm_name_obj, realms_list);
        if (!realm_name) {
            return realm_name.error();
        }

        const auto realm_id = *realm_name;
        if (realm_listed[enum2i(realm_id)]) {
            msg_print(_("領域 '{}' が 2 度書かれています。", "Realm '{}' is listed twice."), realm_name_obj.get_ref<const std::string &>());
            return ParseErrorType::INVALID_VALUE;
        }
        realm_listed[enum2i(realm_id)] = true;
        if (const auto err = this->set_realm_spells(realm, magics_info, realm_id, has_second[enum2i(realm_id)]); err != ParseErrorType::NONE) {
            return err;
        }
    }

    return check_realm_choices(pclass, realm_listed, has_second);
}

/*!
 * @brief 領域の段階と例外を読み、職業別の魔法の値を基準値から求める
 * @param realm_data 領域の JSON Object
 * @param magics_info 保存先の魔法情報構造体
 * @param realm 呪文の領域
 * @param has_second aptitude_as_second が書かれていれば true にする
 * @return エラーコード
 * @details 第一領域用の表は aptitude、第二領域用の表は aptitude_as_second (省略時は aptitude) の段階で求める。
 * 領域の段階そのものも、呪文の効果が参照できるよう保存する。
 * 魔法ごとの上書きは両方の表に効く。習得できる巻数より後ろの巻の魔法と unlearnable の魔法は習得できない。
 */
ParseErrorType MagicReader::set_realm_spells(const nlohmann::json &realm_data, player_magic &magics_info, RealmType realm, bool &has_second) const
{
    // 省略時は全巻を習得できる
    auto &max_book = magics_info.max_book[enum2i(realm)];
    max_book = MAX_BOOKS_IN_REALM;
    if (const auto err = info_set_integer(get_json_value(realm_data, "max_book"), max_book, false, Range(1, MAX_BOOKS_IN_REALM)); !err) {
        msg_print(_("習得できる巻数読込失敗。", "Failed to load max_book."));
        return err.error();
    }

    // 省略時は段階 0 (基準値のまま)
    auto aptitude = 0;
    if (const auto err = info_set_integer(get_json_value(realm_data, "aptitude"), aptitude, false, Range(MIN_APTITUDE, MAX_APTITUDE)); !err) {
        msg_print(_("領域の段階読込失敗。", "Failed to load realm aptitude."));
        return err.error();
    }
    auto aptitude_as_second = aptitude;
    if (const auto &second_obj = get_json_value(realm_data, "aptitude_as_second"); !second_obj.is_null()) {
        if (const auto err = info_set_integer(second_obj, aptitude_as_second, true, Range(MIN_APTITUDE, MAX_APTITUDE)); !err) {
            msg_print(_("第二領域としての段階読込失敗。", "Failed to load aptitude_as_second."));
            return err.error();
        }
        if (aptitude_as_second == aptitude) {
            msg_print(_("第二領域としての段階が第一領域と同じです (書かない)。", "aptitude_as_second is the same as aptitude (omit it)."));
            return ParseErrorType::INVALID_VALUE;
        }
        has_second = true;
    }
    magics_info.aptitude[enum2i(realm)] = aptitude;
    magics_info.aptitude_second[enum2i(realm)] = aptitude_as_second;

    SpellListedFlags listed{};
    SpellListedFlags unlearnable{};
    if (const auto err = read_unlearnable_spells(get_json_value(realm_data, "unlearnable"), max_book, realm, listed, unlearnable); err != ParseErrorType::NONE) {
        msg_print(_("習得できない魔法の一覧読込失敗。", "Failed to load unlearnable spells."));
        return err;
    }
    SpellAptitudes overrides{};
    if (const auto err = read_overrides(get_json_value(realm_data, "overrides"), max_book, realm, aptitude, aptitude_as_second, listed, overrides); err != ParseErrorType::NONE) {
        msg_print(_("魔法ごとの段階の一覧読込失敗。", "Failed to load spell overrides."));
        return err;
    }

    const auto &spells = SpellInfoList::get_instance();
    for (auto spell_id = 0; spell_id < SPELLS_IN_REALM; spell_id++) {
        auto &first = magics_info.info[enum2i(realm)][spell_id];
        auto &second = magics_info.info_second[enum2i(realm)][spell_id];
        // 読み直したときに前の値が残らないよう、習得できない状態から組み立てる
        first = magic_type{};
        second = magic_type{};
        if ((book_of_spell(spell_id) > max_book) || unlearnable[spell_id]) {
            continue;
        }

        const auto &spell = spells.get_spell_info(realm, spell_id);
        const auto derived_first = derive_magic_by_aptitude(spell.base, this->steps, overrides[spell_id].value_or(aptitude));
        const auto derived_second = derive_magic_by_aptitude(spell.base, this->steps, overrides[spell_id].value_or(aptitude_as_second));
        if (!derived_first || !derived_second) {
            msg_print(_("魔法 '{}' の職業別の値が範囲外です。", "Derived values of spell '{}' are out of range."), spell.tag);
            return ParseErrorType::INVALID_VALUE;
        }
        first = *derived_first;
        second = *derived_second;
    }
    return ParseErrorType::NONE;
}
