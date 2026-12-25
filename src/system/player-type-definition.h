#pragma once

#include "system/creature-entity.h"
#include <string_view>

constexpr size_t PLAYER_NAME_MAX_WIDTH = 31; /*!< プレイヤー名の最大表示幅 / Max display width of a player's name */
constexpr size_t PLAYER_NAME_MAX_BYTES = 40; /*!< セーブデータが名前として保持できるバイト数の上限 (ロード時に超過分は切り詰められる) / Max byte length of a player's name kept in the savefile */

class PlayerType : public CreatureEntity {
public:
    PlayerType();

    bool is_valid() const override;
    bool is_dead() const override;

    bool is_player() const override;

    void on_take_hit(int damage) override;
    void on_death(std::string_view cause) override;
    bool calc_damage_reduction(int &damage, int damage_type) override;

    bool should_skip_natural_regen() const override;
    int get_base_natural_regen_amount() const override;
    int apply_state_regen_modifier(int amount) const override;
    int apply_creature_specific_regen_modifier(int amount) const override;

    void wipe() override;

    std::string get_title() const override;

    /*!
     * @brief プレイヤー唯一のインスタンスを取得する
     * @return プレイヤーインスタンスへの参照
     * @note 原則としてエントリポイント・シグナルハンドラ・UIコールバック等の
     * 「プレイヤー参照の根」でのみ使用すること。通常のゲームロジックからは
     * CreatureEntity & 引数経由で受け取ること。
     */
    static PlayerType &get_instance();

    /*!
     * @brief プレイヤー唯一のインスタンスを取得する（ポインタ版）
     * @return プレイヤーインスタンスへのポインタ
     * @note 用途は get_instance() と同じ。ポインタが必要な場所専用。
     */
    static PlayerType *get_instance_ptr();
};
