#pragma once

#include "definitions-reader/parse-error-types.h"
#include "system/spell-info-list.h"

#include <array>
#include <nlohmann/json_fwd.hpp>

enum class RealmType;
struct player_magic;

class MagicReader {
public:
    MagicReader(const nlohmann::json &class_data, int &previous_id);
    MagicReader(nlohmann::json &&, int &) = delete;
    MagicReader(const MagicReader &) = delete;
    MagicReader(MagicReader &&) = delete;
    MagicReader &operator=(const MagicReader &) = delete;
    MagicReader &operator=(MagicReader &&) = delete;

    ParseErrorType read() const;

private:
    //! 領域の魔法ごとに、定義 (spells_info か unlearnable) に書かれたかどうか
    using SpellListedFlags = std::array<bool, SPELLS_IN_REALM>;

    static ParseErrorType read_listed_spell(const nlohmann::json &spell_tag_obj, const player_magic &magics_info, RealmType realm, SpellListedFlags &listed, int &out_spell_id);
    static ParseErrorType set_unlearnable_spells(const nlohmann::json &unlearnable_obj, const player_magic &magics_info, RealmType realm, SpellListedFlags &listed);
    static ParseErrorType check_all_spells_listed(RealmType realm, int max_book, const SpellListedFlags &listed);

    ParseErrorType set_class_id(int &class_id) const;
    ParseErrorType set_spell_type(player_magic &magics_info) const;
    ParseErrorType set_magic_status(player_magic &magics_info) const;
    ParseErrorType set_spell_data(const nlohmann::json &spell_data, player_magic &magics_info, RealmType realm, SpellListedFlags &listed) const;
    ParseErrorType set_realm_data(player_magic &magics_info) const;

    const nlohmann::json &class_data;
    int &previous_id; //!< 直前に読み込んだ職業ID (昇順・重複の検証用。読み込み全体で共有)
};
