/*!
 * @file monster-birth.h
 * @brief モンスターをプレイヤーとしてゲーム開始する処理
 */

#pragma once

#include "system/h-type.h"

class CreatureEntity;

/*!
 * @brief ゲーム開始時にモンスターをプレイヤーとして生成する
 * @param creature 設定対象 (PlayerType::get_instance())
 * @return モンスター開始が完了したら true、キャンセル/失敗時 false
 * @details ウィザードモードの n コマンド相当の UI で MonraceId を選択し、
 *          そのモンスターをプレイヤーキャラクターとして初期化する。
 *          失敗時は呼び出し元で通常のキャラクター作成にフォールバックする想定。
 */
bool player_birth_as_monster(CreatureEntity &creature);

/*!
 * @brief モンスターとして始めたときの開始レベルに要る経験値を返す
 * @param creature 対象 (モンスターとしてのプレイ中のプレイヤー)
 * @return 種族レベルの半分 (1〜PY_MAX_LEVEL) に達するのに要る経験値。
 *         通常のプレイヤー (r_idx == PLAYER) なら 0
 * @details アンドロイドは経験値表が違うので、アンドロイドの表で数える。
 *          ゲーム開始時の設定と、アンドロイドの装備による経験値の下限の双方で使う。
 */
EXP calc_monster_start_exp(const CreatureEntity &creature);
