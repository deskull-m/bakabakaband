#include "definitions-reader/spell-reader.h"
#include "definitions-reader/definitions-reader-util.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/parse-error-types.h"
#include "system/spell-info-list.h"
#include "system/system-variables.h"
#include "view/display-messages.h"
#include <limits>
#include <nlohmann/json.hpp>

namespace {
//! 基準の消費MP・初回経験値倍率の上限。職業魔法 (ClassMagicDefinitions) の上限と同じ値にする。
constexpr auto MAX_SPELL_BASE_VALUE = std::numeric_limits<short>::max() / 16;
}

SpellReader::SpellReader(const nlohmann::json &realm_data, SpellInfoList &spell_info_list, Session &session)
    : realm_data(realm_data)
    , spell_info_list(spell_info_list)
    , session(session)
{
}

/*!
 * @brief 呪文情報(SpellDefinitions)のパース関数
 * @return エラーコード
 */
ParseErrorType SpellReader::read() const
{
    const auto record_index = ++this->session.record_index; //!< @note 呪文領域は数値IDを持たないため、エラー表示用に要素の順序を用いる

    RealmType realm_id = RealmType::NONE;
    if (const auto err = this->set_realm(realm_id); err != ParseErrorType::NONE) {
        msg_print(_("領域名読込失敗。ID: '{}'。", "Failed to load realm name. ID: '{}'."), record_index);
        return err;
    }

    if (const auto err = this->set_book_data(realm_id); err != ParseErrorType::NONE) {
        msg_print(_("呪文詳細読込失敗。ID: '{}'。", "Failed to load spell data. ID: '{}'."), record_index);
        return err;
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから呪文領域IDを取得する
 * @param realm 呪文領域
 * @return エラーコード
 */
ParseErrorType SpellReader::set_realm(RealmType &realm) const
{
    if (this->realm_data.is_null()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto realm_token = info_read_token(get_json_value(this->realm_data, "name"), realms_list);
    if (!realm_token) {
        return realm_token.error();
    }
    realm = *realm_token;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから各呪文の詳細を取得する
 * @param spell_data 情報の格納されたJSON Object
 * @param realm 領域ID
 * @return エラーコード
 */
ParseErrorType SpellReader::set_spell_data(const nlohmann::json &spell_data, RealmType realm) const
{
    if (spell_data.is_null()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    int spell_id{};
    if (const auto err = info_set_integer(get_json_value(spell_data, "spell_id"), spell_id, true, Range(0, 31)); !err) {
        msg_print(_("呪文ID読込失敗。ID: '{}'。", "Failed to load spell ID. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    auto info = SpellInfo();
    info.idx = static_cast<short>(spell_id);

    const auto &tag_obj = get_json_value(spell_data, "spell_tag");
    if (tag_obj.is_null()) {
        msg_print(_("呪文タグ読込失敗。ID: '{}'。", "Failed to load spell tag. ID: '{}'."), this->session.record_index);
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (!tag_obj.is_string()) {
        msg_print(_("呪文タグ読込失敗。ID: '{}'。", "Failed to load spell tag. ID: '{}'."), this->session.record_index);
        return ParseErrorType::INVALID_TYPE;
    }
    info.tag = tag_obj.get<std::string>();

    // 同じ領域に同じ呪文ID・タグを 2 つ書くと、エラーにならず上書きされるので弾く
    auto &record = this->session.realms[realm];
    if (!record.ids.insert(info.idx).second) {
        msg_print(_("呪文ID '{}' が領域内で重複しています。", "Duplicate spell ID '{}' in a realm."), spell_id);
        return ParseErrorType::NON_SEQUENTIAL_RECORDS;
    }
    if (!record.tags.insert(info.tag).second) {
        msg_print(_("呪文タグ '{}' が領域内で重複しています。", "Duplicate spell tag '{}' in a realm."), info.tag);
        return ParseErrorType::INVALID_VALUE;
    }

    if (const auto err = info_set_string(get_json_value(spell_data, "name"), info.name, true); !err) {
        msg_print(_("呪文名読込失敗。ID: '{}'。", "Failed to load spell name. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    if (const auto err = info_set_string(get_json_value(spell_data, "description"), info.description, true); !err) {
        msg_print(_("呪文説明読込失敗。ID: '{}'。", "Failed to load spell description. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    PLAYER_LEVEL learn_level{};
    if (const auto err = info_set_integer(get_json_value(spell_data, "learn_level"), learn_level, true, Range(1, PY_MAX_LEVEL)); !err) {
        msg_print(_("呪文の基準習得レベル読込失敗。ID: '{}'。", "Failed to load spell base learn_level. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    info.base.set_learn_level(learn_level);
    if (const auto err = info_set_integer(get_json_value(spell_data, "mana_cost"), info.base.smana, true, Range(1, MAX_SPELL_BASE_VALUE)); !err) {
        msg_print(_("呪文の基準コスト読込失敗。ID: '{}'。", "Failed to load spell base mana_cost. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(spell_data, "difficulty"), info.base.sfail, true, Range(0, 100)); !err) {
        msg_print(_("呪文の基準難易度読込失敗。ID: '{}'。", "Failed to load spell base difficulty. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    if (const auto err = info_set_integer(get_json_value(spell_data, "first_cast_exp_rate"), info.base.sexp, true, Range(0, MAX_SPELL_BASE_VALUE)); !err) {
        msg_print(_("呪文の基準詠唱ボーナスEXP読込失敗。ID: '{}'。", "Failed to load spell base first_cast_exp_rate. ID: '{}'."), this->session.record_index);
        return err.error();
    }
    this->spell_info_list.set_spell_info(realm, spell_id, std::move(info));

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectから各呪文の詳細を呪文書単位で取得する
 * @param realm 領域ID
 * @return エラーコード
 */
ParseErrorType SpellReader::set_book_data(RealmType realm) const
{
    const auto &book_obj = get_json_value(this->realm_data, "books");
    if (book_obj.is_null()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (!book_obj.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &book : book_obj) {
        if (!book.is_object()) {
            return book.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto &spells_obj = get_json_value(book, "spells");
        if (spells_obj.is_null()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        if (!spells_obj.is_array()) {
            return ParseErrorType::INVALID_TYPE;
        }

        for (const auto &spell : spells_obj) {
            if (!spell.is_object()) {
                return spell.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
            }

            if (const auto err = this->set_spell_data(spell, realm); err != ParseErrorType::NONE) {
                return err;
            }
        }
    }
    return ParseErrorType::NONE;
}
