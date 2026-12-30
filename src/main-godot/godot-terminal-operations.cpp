/*!
 * @file godot-terminal-operations.cpp
 * @brief Godot バックエンドの描画と入力の実装
 */

#include "main-godot/godot-terminal-operations.h"
#include "main-godot/godot-term-hooks.h"
#include "term/terminal-request.h"
#include "term/z-term.h"

namespace {

/*!
 * @brief Godot の描画と入力
 * @details 既存の term_*_godot 関数を操作のインターフェースへ橋渡しする。
 */
class GodotTerminalOperations : public TerminalFrontendNoOperation {
public:
    void initialize(term_type &term) override
    {
        term_init_godot(&term);
    }

    void shutdown(term_type &term) override
    {
        term_nuke_godot(&term);
    }

    int request(TerminalRequest tr, int value) override
    {
        return term_request_godot(tr, value);
    }

    void draw_cursor(int column, int row) override
    {
        term_curs_godot(column, row);
    }

    void wipe(int column, int row, int cell_count) override
    {
        term_wipe_godot(column, row, cell_count);
    }

    void draw_text(int column, int row, int cell_count, TERM_COLOR color, std::string_view text) override
    {
        term_text_godot(column, row, cell_count, color, text);
    }

    void resize() override
    {
        term_resize_hook_godot();
    }

    void draw_tile(int column, int row, const std::vector<uint8_t> &foreground_attributes, std::string_view foreground_characters,
        const std::vector<uint8_t> &background_attributes, std::string_view background_characters) override
    {
        term_pict_godot(column, row, foreground_attributes, foreground_characters, background_attributes, background_characters);
    }
};

}

/*!
 * @brief Godot の描画と入力を返す
 * @return 全端末で共有する実装
 */
std::shared_ptr<TerminalFrontendOperationsBase> godot_terminal_operations()
{
    static const auto operations = std::make_shared<GodotTerminalOperations>();
    return operations;
}
