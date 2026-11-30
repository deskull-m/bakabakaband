#include "definitions-reader/message-reader.h"
#include "definitions-reader/definitions-reader-util.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/parse-error-types.h"
#include "definitions-reader/race-info-tokens-table.h"
#include "locale/character-encoding.h"
#include "system/monrace/monrace-message.h"
#include "view/display-messages.h"
#include <nlohmann/json.hpp>
#include <string>

MessageReader::MessageReader(const nlohmann::json &message_data)
    : message_data(message_data)
{
}

/*!
 * @brief モンスターメッセージ情報(JSON Object)のパース関数
 * @return エラーコード
 */
ParseErrorType MessageReader::read() const
{
    if (const auto err = this->set_mon_message(); err != ParseErrorType::NONE) {
        msg_print(_("モンスターメッセージ読込失敗。", "Failed to load monster message."));
        return err;
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからid群をセットする
 * @param id_list_data id群情報の格納されたJSON Object
 * @param id_list id群情報を保管するvector
 * @return エラーコード
 */
static ParseErrorType set_id_list(const nlohmann::json &id_list_data, std::vector<int> &id_list)
{
    if (!id_list_data.is_array()) {
        return id_list_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }

    for (const auto &id_data : id_list_data) {
        if (!id_data.is_number()) {
            return ParseErrorType::INVALID_TYPE;
        }
        int id{};
        if (const auto err = info_set_integer(id_data, id, true, Range(1, 9999)); !err) {
            return err.error();
        }
        id_list.push_back(id);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのメッセージをセットする
 * @param message_data メッセージ情報の格納されたJSON Object
 * @return エラーコード
 * @details 選択言語が無く他言語だけがあるメッセージは読み飛ばし、後続のメッセージの解析を続ける。
 */
ParseErrorType MessageReader::set_mon_message() const
{
    const auto &group_data = this->message_data;
    if (!group_data.is_object()) {
        return group_data.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }
    const auto &message_array = get_json_value(group_data, "message");
    // id_list の誤りより先に報告する
    if (!message_array.is_array()) {
        return message_array.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
    }
    auto id_list = std::vector<int>();

    const auto id_list_iter = group_data.find("id_list");
    const auto has_id_list = (id_list_iter != group_data.end());

    if (has_id_list) {
        ParseErrorType id_err = set_id_list(id_list_iter.value(), id_list);
        if (id_err != ParseErrorType::NONE) {
            return id_err;
        }
    } else {
        const auto &name_obj = get_json_value(group_data, "name");
        if (!name_obj.is_string()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }

        const auto group_name = name_obj.get<std::string>();
        if (group_name != "DEFAULT") {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
    }

    for (const auto &message : message_array) {
        if (!message.is_object()) {
            return message.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto action = info_read_token(get_json_value(message, "action"), r_info_message_flags);
        if (!action) {
            return action.error();
        }

        const auto chance_iter = message.find("chance");
        if (chance_iter == message.end() || !chance_iter->is_number()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        const auto &chance_data = chance_iter.value();
        int chance{};
        if (const auto err = info_set_integer(chance_data, chance, true, Range(1, 100)); !err) {
            return err.error();
        }

        bool use_name = true;
        const auto use_name_iter = message.find("use_name");
        if (use_name_iter != message.end()) {
            const auto &use_name_data = use_name_iter.value();
            if (const auto err = info_set_bool(use_name_data, use_name, false); !err) {
                return err.error();
            }
        }

        const auto &language_list = get_json_value(message, "message");
        if (!language_list.is_object()) {
            return language_list.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto &ja_list = language_list.find("ja");
        const auto &en_list = language_list.find("en");
#ifdef JP
        if (ja_list == language_list.end()) {
            if (en_list == language_list.end()) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }
            continue;
        }
        const auto &message_list = ja_list.value();
#else
        if (en_list == language_list.end()) {
            if (ja_list == language_list.end()) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }
            continue;
        }
        const auto &message_list = en_list.value();
#endif

        for (const auto &message_str : message_list) {
            if (message_str.is_null()) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }
            if (!message_str.is_string()) {
                return ParseErrorType::INVALID_TYPE;
            }
#ifdef JP
            auto str_test = utf8_to_sys(message_str.get<std::string>());
            if (!str_test) {
                return ParseErrorType::INVALID_VALUE;
            }
            auto str = std::move(*str_test);
#else
            auto str = message_str.get<std::string>();
#endif
            if (has_id_list) {
                for (auto id : id_list) {
                    MonraceMessageList::get_instance().emplace(id, *action, chance, use_name, str);
                }
            } else {
                MonraceMessageList::get_instance().emplace_default(*action, chance, use_name, str);
            }
        }
    }
    return ParseErrorType::NONE;
}
