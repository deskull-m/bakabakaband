#pragma once

#include "definitions-reader/parse-error-types.h"
#include "realm/realm-types.h"
#include "spell/magic-aptitude.h"
#include "system/spell-info-list.h"
#include "util/enum-converter.h"

#include <array>
#include <nlohmann/json_fwd.hpp>
#include <tl/optional.hpp>

enum class PlayerClassType : short;
struct player_magic;

class MagicReader {
public:
    static ParseErrorType read_aptitude_steps(const nlohmann::json &root, AptitudeSteps &steps);

    MagicReader(const nlohmann::json &class_data, int &previous_id, const AptitudeSteps &steps = {});
    MagicReader(nlohmann::json &&, int &, const AptitudeSteps & = {}) = delete;
    MagicReader(const MagicReader &) = delete;
    MagicReader(MagicReader &&) = delete;
    MagicReader &operator=(const MagicReader &) = delete;
    MagicReader &operator=(MagicReader &&) = delete;

    ParseErrorType read() const;

private:
    //! 領域の魔法ごとに、unlearnable か overrides に書かれたかどうか
    using SpellListedFlags = std::array<bool, SPELLS_IN_REALM>;
    //! 領域の魔法ごとの、上書きの段階 (上書きの無い魔法は値なし)
    using SpellAptitudes = std::array<tl::optional<int>, SPELLS_IN_REALM>;
    //! 領域ごとに、定義に書かれたかどうか
    using RealmListedFlags = std::array<bool, enum2i(RealmType::MAX)>;

    static ParseErrorType read_listed_spell(const nlohmann::json &spell_tag_obj, int max_book, RealmType realm, SpellListedFlags &listed, int &out_spell_id);
    static ParseErrorType read_unlearnable_spells(const nlohmann::json &unlearnable_obj, int max_book, RealmType realm, SpellListedFlags &listed, SpellListedFlags &unlearnable);
    static ParseErrorType read_overrides(const nlohmann::json &overrides_obj, int max_book, RealmType realm, int aptitude, int aptitude_as_second, SpellListedFlags &listed, SpellAptitudes &overrides);
    static ParseErrorType check_realm_choices(PlayerClassType pclass, const RealmListedFlags &listed, const RealmListedFlags &has_second);

    ParseErrorType set_class_id(int &class_id) const;
    ParseErrorType set_spell_type(player_magic &magics_info) const;
    ParseErrorType set_magic_status(player_magic &magics_info) const;
    ParseErrorType set_realm_data(player_magic &magics_info, PlayerClassType pclass) const;
    ParseErrorType set_realm_spells(const nlohmann::json &realm_data, player_magic &magics_info, RealmType realm, bool &has_second) const;

    const nlohmann::json &class_data;
    int &previous_id; //!< 直前に読み込んだ職業ID (昇順・重複の検証用。読み込み全体で共有)
    AptitudeSteps steps; //!< 段階 1 つあたりの動き (ルートの aptitude_steps)
};
