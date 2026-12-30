/*!
 * @file godot-terminal-operations.h
 * @brief Godot バックエンドの描画と入力
 */

#pragma once

#include "term/terminal-frontend-operations-base.h"
#include <memory>

std::shared_ptr<TerminalFrontendOperationsBase> godot_terminal_operations();
