#pragma once

enum class VaultFeatureType {
    NO_ROTATION, //!< vault生成時の回転を禁止
    NO_REFLECTION, //!< vault生成時の反転(鏡映)を禁止
    MAX,
};