#include "definitions-reader/magic-reader.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/magic-tokens-table.h"
#include "definitions-reader/parse-error-types.h"
#include "player-info/class-info.h"
#include "system/spell-info-list.h"
#include "system/system-variables.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include <algorithm>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>

namespace {
//! 消費MP・初回経験値倍率・装備重量閾値の上限。
constexpr auto MAX_CLASS_MAGIC_VALUE = std::numeric_limits<short>::max() / 16;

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

MagicReader::MagicReader(const nlohmann::json &class_data, int &previous_id)
    : class_data(class_data)
    , previous_id(previous_id)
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
    player_magic &magics_info = class_magics_info[class_id];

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
    if (const auto err = this->set_realm_data(magics_info); err != ParseErrorType::NONE) {
        msg_print(_("呪文データ読込失敗。ID: '{}'。", "Failed to load spell data. ID: '{}'."), this->previous_id);
        return err;
    }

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
 * @brief JSON Objectから各呪文の詳細を取得する
 * @param spell_data 各呪文情報の格納されたJSON Object
 * @param magics_info 保存先の魔法情報構造体
 * @param realm 呪文の領域
 * @return エラーコード
 */
ParseErrorType MagicReader::set_spell_data(const nlohmann::json &spell_data, player_magic &magics_info, RealmType realm, SpellListedFlags &listed) const
{
    int spell_id{};
    if (const auto err = read_listed_spell(get_json_value(spell_data, "spell_tag"), magics_info, realm, listed, spell_id); err != ParseErrorType::NONE) {
        return err;
    }
    auto &info = magics_info.info[enum2i(realm)][spell_id];

    PLAYER_LEVEL learn_level{};
    if (const auto err = info_set_integer(get_json_value(spell_data, "learn_level"), learn_level, true, Range(1, PY_MAX_LEVEL)); !err) {
        msg_print(_("呪文学習レベル読込失敗。ID: '{}'。", "Failed to load spell learn_level. ID: '{}'."), this->previous_id);
        return err.error();
    }
    info.set_learn_level(learn_level);
    if (const auto err = info_set_integer(get_json_value(spell_data, "mana_cost"), info.smana, true, Range(0, MAX_CLASS_MAGIC_VALUE)); !err) {
        msg_print(_("呪文コスト読込失敗。ID: '{}'。", "Failed to load spell mana_cost. ID: '{}'."), this->previous_id);
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(spell_data, "difficulty"), info.sfail, true, Range(0, 100)); !err) {
        msg_print(_("呪文難易度読込失敗。ID: '{}'。", "Failed to load spell difficulty. ID: '{}'."), this->previous_id);
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(spell_data, "first_cast_exp_rate"), info.sexp, true, Range(0, MAX_CLASS_MAGIC_VALUE)); !err) {
        msg_print(_("呪文詠唱ボーナスEXP読込失敗。ID: '{}'。", "Failed to load spell first_cast_exp_rate. ID: '{}'."), this->previous_id);
        return err.error();
    }

    // 第二領域として選んだときの値は、今は第一領域と同じ (位置ごとの値は定義ファイルにまだ無い)
    magics_info.info_second[enum2i(realm)][spell_id] = info;
    return ParseErrorType::NONE;
}

/*!
 * @brief 職業魔法の定義に書かれた魔法の名前を読み、書いてよい魔法かを確かめる
 * @param spell_tag_obj 魔法の名前 (呪文タグ)
 * @param magics_info 保存先の魔法情報構造体 (習得できる巻数を見る)
 * @param realm 呪文の領域
 * @param listed 領域の魔法ごとに、定義に書かれたかどうか (読んだ魔法の分を立てる)
 * @param out_spell_id 読んだ魔法の呪文ID
 * @return エラーコード。同じ魔法を 2 度書いたか習得できる巻数より後ろの魔法なら INVALID_VALUE
 */
ParseErrorType MagicReader::read_listed_spell(const nlohmann::json &spell_tag_obj, const player_magic &magics_info, RealmType realm, SpellListedFlags &listed, int &out_spell_id)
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
    if (book_of_spell(*spell_id) > magics_info.max_book[enum2i(realm)]) {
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
 * @param magics_info 保存先の魔法情報構造体
 * @param realm 呪文の領域
 * @param listed 領域の魔法ごとに、定義に書かれたかどうか (読んだ魔法の分を立てる)
 * @return エラーコード
 * @details 習得できない魔法の値は、領域を読み始めるときに空 (習得レベルが値なし) にしてあるので、ここでは書き換えない。
 */
ParseErrorType MagicReader::set_unlearnable_spells(const nlohmann::json &unlearnable_obj, const player_magic &magics_info, RealmType realm, SpellListedFlags &listed)
{
    if (unlearnable_obj.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!unlearnable_obj.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }
    for (const auto &spell_tag_obj : unlearnable_obj) {
        int spell_id{};
        if (const auto err = read_listed_spell(spell_tag_obj, magics_info, realm, listed, spell_id); err != ParseErrorType::NONE) {
            return err;
        }
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief 習得できる巻の魔法がすべて、習得できる魔法か習得できない魔法のどちらかとして書かれているかを確かめる
 * @param realm 呪文の領域
 * @param max_book 習得できる巻数
 * @param listed 領域の魔法ごとに、定義に書かれたかどうか
 * @return すべて書かれていれば NONE、書かれていない魔法があれば TOO_FEW_ARGUMENTS
 * @details 魔法の定義 (SpellDefinitions) に無い枠は数えない。
 */
ParseErrorType MagicReader::check_all_spells_listed(RealmType realm, int max_book, const SpellListedFlags &listed)
{
    const auto &spells = SpellInfoList::get_instance();
    for (auto spell_id = 0; spell_id < SPELLS_IN_REALM; spell_id++) {
        if ((book_of_spell(spell_id) > max_book) || listed[spell_id]) {
            continue;
        }

        const auto &spell = spells.get_spell_info(realm, spell_id);
        if (spell.base.is_learnable()) {
            msg_print(_("魔法 '{}' が spells_info にも unlearnable にもありません。", "Spell '{}' is in neither spells_info nor unlearnable."), spell.tag);
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから職業毎に定義された各呪文の詳細を取得する
 * @param magics_info 保存先の魔法情報構造体
 * @return エラーコード
 */
ParseErrorType MagicReader::set_realm_data(player_magic &magics_info) const
{
    const auto &realms_data = get_json_value(this->class_data, "realms");
    if (realms_data.is_null()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (!realms_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &realm : realms_data) {
        if (!realm.is_object()) {
            return realm.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto realm_name = info_read_token(get_json_value(realm, "name"), realms_list);
        if (!realm_name) {
            return realm_name.error();
        }

        const auto realm_id = *realm_name;
        // 省略時は全巻を習得できる
        auto &max_book = magics_info.max_book[enum2i(realm_id)];
        max_book = MAX_BOOKS_IN_REALM;
        if (const auto err = info_set_integer(get_json_value(realm, "max_book"), max_book, false, Range(1, MAX_BOOKS_IN_REALM)); !err) {
            msg_print(_("習得できる巻数読込失敗。", "Failed to load max_book."));
            return err.error();
        }

        // 読み直したときに前の値が残らないよう、領域の魔法をすべて習得できない状態にしてから読む
        std::fill(std::begin(magics_info.info[enum2i(realm_id)]), std::end(magics_info.info[enum2i(realm_id)]), magic_type{});
        std::fill(std::begin(magics_info.info_second[enum2i(realm_id)]), std::end(magics_info.info_second[enum2i(realm_id)]), magic_type{});

        SpellListedFlags listed{};
        const auto &spells_info_obj = get_json_value(realm, "spells_info");
        if (spells_info_obj.is_null()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        if (!spells_info_obj.is_array()) {
            return ParseErrorType::INVALID_TYPE;
        }

        for (const auto &spell : spells_info_obj) {
            if (!spell.is_object()) {
                return spell.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
            }

            if (const auto err = this->set_spell_data(spell, magics_info, realm_id, listed); err != ParseErrorType::NONE) {
                msg_print(_("呪文データ読込失敗。ID: '{}'。", "Failed to load spell data. ID: '{}'."), this->previous_id);
                return err;
            }
        }

        if (const auto err = set_unlearnable_spells(get_json_value(realm, "unlearnable"), magics_info, realm_id, listed); err != ParseErrorType::NONE) {
            msg_print(_("習得できない魔法の一覧読込失敗。ID: '{}'。", "Failed to load unlearnable spells. ID: '{}'."), this->previous_id);
            return err;
        }
        if (const auto err = check_all_spells_listed(realm_id, max_book, listed); err != ParseErrorType::NONE) {
            return err;
        }
    }

    return ParseErrorType::NONE;
}
