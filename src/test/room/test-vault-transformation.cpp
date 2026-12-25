/*!
 * @brief Vault のフラグによる変換(回転・反転)制限のテスト
 */

#include "room/rooms-vault.h"
#include "room/vault-flag-types.h"
#include "util/flag-group.h"
#include <doctest/doctest.h>

namespace {
EnumClassFlagGroup<VaultFeatureType> make_flags(std::initializer_list<VaultFeatureType> flags)
{
    EnumClassFlagGroup<VaultFeatureType> result;
    for (const auto flag : flags) {
        result.set(flag);
    }

    return result;
}
}

TEST_CASE("restrict_vault_transformation keeps every transformation without flags")
{
    const auto flags = make_flags({});
    for (auto transno = 0; transno < 8; ++transno) {
        CHECK(restrict_vault_transformation(flags, transno) == transno);
    }
}

TEST_CASE("restrict_vault_transformation with NO_ROTATION clears the rotation bits only")
{
    const auto flags = make_flags({ VaultFeatureType::NO_ROTATION });
    // 下位2bit(回転)を落とし、上位bit(反転)は残す
    CHECK(restrict_vault_transformation(flags, 0) == 0);
    CHECK(restrict_vault_transformation(flags, 1) == 0);
    CHECK(restrict_vault_transformation(flags, 2) == 0);
    CHECK(restrict_vault_transformation(flags, 3) == 0);
    CHECK(restrict_vault_transformation(flags, 4) == 4);
    CHECK(restrict_vault_transformation(flags, 5) == 4);
    CHECK(restrict_vault_transformation(flags, 6) == 4);
    CHECK(restrict_vault_transformation(flags, 7) == 4);
}

TEST_CASE("restrict_vault_transformation with NO_REFLECTION clears the reflection bit only")
{
    const auto flags = make_flags({ VaultFeatureType::NO_REFLECTION });
    // 上位bit(反転)を落とし、下位2bit(回転)は残す
    CHECK(restrict_vault_transformation(flags, 0) == 0);
    CHECK(restrict_vault_transformation(flags, 1) == 1);
    CHECK(restrict_vault_transformation(flags, 2) == 2);
    CHECK(restrict_vault_transformation(flags, 3) == 3);
    CHECK(restrict_vault_transformation(flags, 4) == 0);
    CHECK(restrict_vault_transformation(flags, 5) == 1);
    CHECK(restrict_vault_transformation(flags, 6) == 2);
    CHECK(restrict_vault_transformation(flags, 7) == 3);
}

TEST_CASE("restrict_vault_transformation with both flags always yields the authored orientation")
{
    const auto flags = make_flags({ VaultFeatureType::NO_ROTATION, VaultFeatureType::NO_REFLECTION });
    for (auto transno = 0; transno < 8; ++transno) {
        CHECK(restrict_vault_transformation(flags, transno) == 0);
    }
}
