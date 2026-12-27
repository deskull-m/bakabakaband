/*!
 * @file main-win-initialization.cpp
 * @date 2026/12/11
 * @author Hourier
 * @brief Windows版固有実装(設定ファイルの読み書き)
 */

#include "main-win/main-win-initialization.h"
#include "game-option/runtime-arguments.h"
#include "game-option/special-options.h"
#include "io/files-util.h"
#include "io/temp-file.h"
#include "main-win/graphics-win.h"
#include "main-win/main-win-bg.h"
#include "main-win/main-win-music.h"
#include "main-win/main-win-preference.h"
#include "main-win/main-win-sound.h"
#include "main-win/main-win-state.h"
#include "main-win/main-win-term.h"
#include "main-win/main-win-utils.h"
#include "main-win/main-win-window-frame.h"
#include "term/gameterm.h"
#include "util/enum-converter.h"
#include "view/map-tile-layout.h"
#include <filesystem>
#include <fmt/format.h>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <tl/optional.hpp>

static_assert(INI_PREFERENCE_TERM_COUNT == MAX_TERM_DATA);

AngbandIni AngbandIni::instance;

/*!
 * @brief プロセスで唯一の ini を返す
 * @return ANGBAND.INI のパスと読み書きを持つインスタンス
 */
AngbandIni &AngbandIni::get_instance()
{
    return instance;
}

/*!
 * @brief ANGBAND.INI のフルパスを覚える
 * @param file 実行ファイルの場所から決めたパス
 * @details ファイルは開かない。読み書きは load_prefs() と save_prefs() が行う。
 */
void AngbandIni::remember_path(const std::filesystem::path &file)
{
    this->path = file;
}

/*!
 * @brief ウィンドウとモニタから設定を読み、ターミナルへ戻す
 * @details 値の対応は IniPreferences が持つ。こちらは HWND とプロファイル API だけを扱う。
 */
class WindowPreferenceSource {
public:
    static TermPreferenceInput capture(int index);
    static bool shown_on_monitor(int x, int y);
    static void apply_term(int index, const TermLoadResult &loaded);

private:
    static BOOL CALLBACK monitor_enum_procedure(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM parameter);
};

/*!
 * @brief ウィンドウが開いていれば、ini に書く材料を読む
 * @param index ターミナル番号
 * @return open が偽なら、サイズや座標は読まない
 */
TermPreferenceInput WindowPreferenceSource::capture(int index)
{
    const auto &td = data[index];
    TermPreferenceInput input;
    input.open = td.w != nullptr;
    if (!input.open) {
        return input;
    }

    input.visible = td.visible;
    input.position_fixed = td.posfix;
    const auto *face = td.lf.lfFaceName[0] != '\0' ? td.lf.lfFaceName : _(L"ＭＳ ゴシック", L"Courier");
    to_multibyte font(face);
    if (const auto *text = font.c_str()) {
        input.font = text;
    }

    input.font_wid = static_cast<int>(td.lf.lfWidth);
    input.font_hgt = static_cast<int>(td.lf.lfHeight);
    input.font_wgt = static_cast<int>(td.lf.lfWeight);
    input.tile_wid = td.tile_wid;
    input.tile_hgt = td.tile_hgt;
    input.cols = td.cols;
    input.rows = td.rows;

    WINDOWPLACEMENT placement{};
    placement.length = sizeof(WINDOWPLACEMENT);
    GetWindowPlacement(td.w, &placement);
    input.maximized = IsZoomed(td.w) != FALSE;
    RECT rect = placement.rcNormalPosition;
    GetWindowRect(td.w, &rect);
    input.position_x = static_cast<int>(rect.left);
    input.position_y = static_cast<int>(rect.top);
    return input;
}

/*!
 * @brief 座標を含む 128 ドット四方の矩形が、いずれかのモニタにあるか
 */
bool WindowPreferenceSource::shown_on_monitor(int x, int y)
{
    RECT rect{ x, y, x + 128, y + 128 };
    auto in_any_monitor = false;
    ::EnumDisplayMonitors(nullptr, &rect, monitor_enum_procedure, reinterpret_cast<LPARAM>(&in_any_monitor));
    return in_any_monitor;
}

/*!
 * @brief EnumDisplayMonitors が矩形を渡したら、モニタ内だと記録して列挙を止める
 */
BOOL CALLBACK WindowPreferenceSource::monitor_enum_procedure([[maybe_unused]] HMONITOR monitor, [[maybe_unused]] HDC dc, [[maybe_unused]] LPRECT rect, LPARAM parameter)
{
    auto *result = reinterpret_cast<bool *>(parameter);
    *result = true;
    return FALSE;
}

/*!
 * @brief 読み込んだターミナルの設定を、ウィンドウの状態へ戻す
 */
void WindowPreferenceSource::apply_term(int index, const TermLoadResult &loaded)
{
    auto &td = data[index];
    if (loaded.apply_visible) {
        td.visible = loaded.visible;
    }

    td.font_want = loaded.font;
    td.lf.lfWidth = loaded.font_wid;
    td.lf.lfHeight = loaded.font_hgt;
    td.lf.lfWeight = loaded.font_wgt;
    td.tile_wid = loaded.tile_wid;
    td.tile_hgt = loaded.tile_hgt;
    td.cols = loaded.cols;
    td.rows = loaded.rows;
    if (loaded.apply_maximized) {
        AngbandWindowFrame::get_instance().remember_maximized(loaded.maximized);
    }

    if (loaded.apply_position) {
        td.pos_x = loaded.position_x;
        td.pos_y = loaded.position_y;
    }

    if (loaded.apply_position_fixed) {
        td.posfix = loaded.position_fixed;
    }
}

/*!
 * @brief ini の一つのキーへ文字列を書く
 */
static void write_ini_value(const char *section, const char *key, const std::string &value, const char *ini_file)
{
    WritePrivateProfileStringA(section, key, value.c_str(), ini_file);
}

/*!
 * @brief 一つのターミナルを ini の Term-N へ書く
 */
static void write_term_record(int index, const TermSaveRecord &record, const char *ini_file)
{
    const auto section = fmt::format("Term-{}", index);
    const auto *section_name = section.c_str();
    if (record.write_visible) {
        write_ini_value(section_name, "Visible", IniPreferences::flag(record.visible), ini_file);
    }

    WritePrivateProfileStringA(section_name, "Font", record.font ? record.font->c_str() : nullptr, ini_file);
    write_ini_value(section_name, "FontWid", IniPreferences::number(record.font_wid), ini_file);
    write_ini_value(section_name, "FontHgt", IniPreferences::number(record.font_hgt), ini_file);
    write_ini_value(section_name, "FontWgt", IniPreferences::number(record.font_wgt), ini_file);
    write_ini_value(section_name, "TileWid", IniPreferences::number(record.tile_wid), ini_file);
    write_ini_value(section_name, "TileHgt", IniPreferences::number(record.tile_hgt), ini_file);
    write_ini_value(section_name, "NumCols", IniPreferences::number(record.cols), ini_file);
    write_ini_value(section_name, "NumRows", IniPreferences::number(record.rows), ini_file);
    if (record.write_maximized) {
        write_ini_value(section_name, "Maximized", IniPreferences::flag(record.maximized), ini_file);
    }

    write_ini_value(section_name, "PositionX", IniPreferences::number(record.position_x), ini_file);
    write_ini_value(section_name, "PositionY", IniPreferences::number(record.position_y), ini_file);
    if (record.write_position_fixed) {
        write_ini_value(section_name, "PositionFix", IniPreferences::flag(record.position_fixed), ini_file);
    }
}

#ifdef UTF8
constexpr std::string_view UTF16LE_BOM = "\xff\xfe"; //!< UTF-16LE の BOM
constexpr std::string_view UTF16BE_BOM = "\xfe\xff"; //!< UTF-16BE の BOM
constexpr std::string_view UTF8_BOM = "\xef\xbb\xbf"; //!< UTF-8 の BOM

//! ini を UTF-16LE にした結果
struct PreparedIniFile {
    PreparedIniFile() = default;
    explicit PreparedIniFile(bool is_utf16, std::unique_ptr<TempFile> reading_copy = nullptr)
        : is_utf16(is_utf16)
        , reading_copy(std::move(reading_copy))
    {
    }

    PreparedIniFile(const PreparedIniFile &) = delete;
    PreparedIniFile(PreparedIniFile &&) = default;
    PreparedIniFile &operator=(const PreparedIniFile &) = delete;
    PreparedIniFile &operator=(PreparedIniFile &&) = default;

    bool is_utf16 = false; //!< ini が UTF-16LE になっていれば true
    std::unique_ptr<TempFile> reading_copy; //!< UTF-16LE にできなかった ini を読むための、一時フォルダの写し (無ければ nullptr。消えるときに写しも消す)
};

/*!
 * @brief ini ファイルの中身を読む
 * @param path ini ファイルのパス
 * @return ini の中身。ini が無ければ空。ini があっても読めなければ (ほかのプロセスが開いているなど) tl::nullopt
 */
static tl::optional<std::string> read_ini_bytes(const std::filesystem::path &path)
{
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        if (ec) {
            return tl::nullopt;
        }

        return std::string();
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return tl::nullopt;
    }

    // istreambuf_iterator は ifs の状態を更新しないため、読み取り中の失敗を ifs.bad() で拾えない。
    // サイズを測って read で読み、読み切れなければ (I/O 失敗等) tl::nullopt を返す
    ifs.seekg(0, std::ios::end);
    const std::streamoff size = ifs.tellg();
    if (size < 0) {
        return tl::nullopt;
    }

    ifs.seekg(0, std::ios::beg);
    std::string bytes;
    bytes.resize(static_cast<std::size_t>(size));
    if (size > 0) {
        ifs.read(bytes.data(), static_cast<std::streamsize>(size));
        if (ifs.bad() || (ifs.gcount() != static_cast<std::streamsize>(size))) {
            return tl::nullopt;
        }
    }

    return bytes;
}

/*!
 * @brief ini ファイルの中身を UTF-16 に変換する
 * @param text ini の中身 (BOM を除く)
 * @param code_page text のコードページ
 * @param flags MultiByteToWideChar() のフラグ
 * @return UTF-16 の中身。変換できない・NUL を含む (壊れている) なら tl::nullopt
 * @details 変換した文字列は NUL で切れるので、NUL の後ろを失って元の ini を上書きしないよう、NUL を含む ini は変換しない。
 */
static tl::optional<std::wstring> decode_ini_text(std::string_view text, UINT code_page, DWORD flags)
{
    if (text.empty()) {
        return std::wstring();
    }

    if (text.find('\0') != std::string_view::npos) {
        return tl::nullopt;
    }

    to_wchar wide_text(text, code_page, flags);
    if (wide_text.wc_str() == nullptr) {
        return tl::nullopt;
    }

    return std::wstring(wide_text.wc_str());
}

/*!
 * @brief UTF-16LE (BOM 付き) の ini ファイルを書く
 * @param path 書くファイルのパス
 * @param wide ini の中身
 * @return 書けたら true
 */
static bool write_utf16_ini_file(const std::filesystem::path &path, std::wstring_view wide)
{
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    ofs.write(UTF16LE_BOM.data(), UTF16LE_BOM.length());
    ofs.write(reinterpret_cast<const char *>(wide.data()), wide.length() * sizeof(wchar_t));
    ofs.close();
    return !ofs.fail();
}

/*!
 * @brief ini ファイルを UTF-16LE の中身で置き換える
 * @param path ini ファイルのパス
 * @param wide ini の中身
 * @return 置き換えられたら true
 * @details 失敗したときに設定を失わないよう、一時ファイルに書いてから置き換える。
 */
static bool replace_with_utf16_ini_file(const std::filesystem::path &path, std::wstring_view wide)
{
    auto tmp_path = path;
    tmp_path += L".tmp";
    std::error_code ec;
    if (!write_utf16_ini_file(tmp_path, wide) || !MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        std::filesystem::remove(tmp_path, ec);
        return false;
    }

    return true;
}

/*!
 * @brief UTF-16LE にできなかった ini を読むための写しを、一時フォルダに作る
 * @param wide ini の中身
 * @return 写し。中身が空か、作れなければ nullptr
 */
static std::unique_ptr<TempFile> make_ini_reading_copy(std::wstring_view wide)
{
    if (wide.empty()) {
        return nullptr;
    }

    auto copy = std::make_unique<TempFile>();
    if (copy->get_error_message() || !write_utf16_ini_file(copy->get_path(), wide)) {
        return nullptr;
    }

    return copy;
}

/*!
 * @brief ini ファイルを UTF-16LE (BOM 付き) にする
 * @param path ini ファイルのパス
 * @details 内部の文字コードが UTF-8 の構成は、マニフェストで ANSI のコードページを UTF-8 にしているので、
 * A 版のプロファイルの API は BOM の無い ini の中身も UTF-8 として読み書きする。
 * そのままでは、旧版や Shift_JIS の構成が CP932 で書いた ini (フォント名など) を読めず、UTF-8 で書いた ini を旧版で読めない。
 * UTF-16LE の ini なら、A 版の API は ini の中身とプロセスの ANSI のコードページの間で変換するので、どちらの構成でも読み書きできる。
 * そこで、ini が無ければ BOM だけの ini を作り、BOM の無い ini は UTF-16LE に一度だけ変換する。
 * UTF-8 の BOM の付いた ini (エディタで UTF-8 で保存したもの) は UTF-8 として、BOM の無い ini は CP932 として読む
 * (旧版の日本語版は、ANSI のコードページが CP932 の日本語の Windows を前提にしていた)。
 * BOM の無い ini を UTF-8 として読めるかで決めないのは、CP932 の半角カナの並び (「ﾃｩ」の C3 A9 など) が UTF-8 としても読めるため。
 * 読めないバイトのある ini は、置き換えて元のバイト列を失わないよう、変換せずに残す (MB_ERR_INVALID_CHARS)。
 * UTF-16LE にできなかった ini (読めないバイトがある、読み取り専用で置き換えられないなど) は、
 * A 版の API で UTF-8 として読むとフォント名などが化けるので、UTF-16LE に変換した写しを一時フォルダに作って読む
 * (読めないバイトは置き換える)。
 * @return ini を UTF-16LE にできたか、と読むための写し。ini を開けない・UTF-16BE (エディタで保存したもの)・NUL を含むなら、写しを作らずに残す
 */
static PreparedIniFile prepare_utf16_ini_file(const std::filesystem::path &path)
{
    // ini があっても読めなければ (ほかのプロセスが開いているなど)、設定を消さないよう何もしない
    const auto bytes = read_ini_bytes(path);
    if (!bytes) {
        return {};
    }

    if (bytes->starts_with(UTF16LE_BOM)) {
        return PreparedIniFile(true);
    }

    // UTF-16BE の ini はエディタで保存したもので、プロファイルの API では読めないが、読み替えずに残す
    if (bytes->starts_with(UTF16BE_BOM)) {
        return {};
    }

    const auto is_utf8 = bytes->starts_with(UTF8_BOM);
    const auto text = std::string_view(*bytes).substr(is_utf8 ? UTF8_BOM.length() : 0);
    const auto code_page = is_utf8 ? CP_UTF8 : SHIFT_JIS_CODE_PAGE;
    if (const auto wide = decode_ini_text(text, code_page, MB_ERR_INVALID_CHARS)) {
        if (replace_with_utf16_ini_file(path, *wide)) {
            return PreparedIniFile(true);
        }

        return PreparedIniFile(false, make_ini_reading_copy(*wide));
    }

    // 読めないバイトのある ini は、元の ini を上書きしないよう変換せずに残し、置き換えを許した写しを読む
    const auto wide = decode_ini_text(text, code_page, 0);
    return PreparedIniFile(false, wide ? make_ini_reading_copy(*wide) : nullptr);
}
#endif

/*!
 * @brief Write the "prefs"
 * We assume that the windows have all been initialized
 */
void AngbandIni::save_prefs()
{
#ifdef UTF8
    if (!this->utf16) {
        return;
    }
#endif
    const auto ini_path = this->path.string();
    const auto *ini_file = ini_path.c_str();
    write_ini_value("Angband", "Graphics", IniPreferences::number(arg_graphics), ini_file);
    write_ini_value("Angband", "Bigtile", IniPreferences::flag(arg_bigtile), ini_file);
    write_ini_value("Angband", "Original32MapZoom", IniPreferences::flag(original_tiles::double_map_size), ini_file);
    write_ini_value("Angband", "Sound", IniPreferences::flag(arg_sound), ini_file);
    write_ini_value("Angband", "SoundVolumeTableIndex", IniPreferences::number(arg_sound_volume_table_index), ini_file);
    write_ini_value("Angband", "Music", IniPreferences::flag(arg_music), ini_file);
    write_ini_value("Angband", "MusicVolumeTableIndex", IniPreferences::number(arg_music_volume_table_index), ini_file);
    write_ini_value("Angband", "MusicPauseInactive", IniPreferences::flag(AngbandMusic::get_instance().pauses_when_inactive()), ini_file);
    const auto &wallpaper = AngbandWallpaper::get_instance();
    write_ini_value("Angband", "BackGround", IniPreferences::number(enum2i(wallpaper.get_mode())), ini_file);
    write_ini_value("Angband", "BackGroundBitmap", IniPreferences::background_file_to_store(wallpaper.get_path()), ini_file);
    write_ini_value("Angband", "SaveFile", IniPreferences::save_file_to_store(ANGBAND_DIR.string(), savefile.string()), ini_file);
    write_ini_value("Angband", "KeepSubwindows", IniPreferences::flag(AngbandWindowFrame::get_instance().keeps_subwindows()), ini_file);

    const auto &normal_size = AngbandWindowFrame::get_instance().normal_size();
    for (auto i = 0; i < MAX_TERM_DATA; ++i) {
        const auto record = IniPreferences::term_for_save(i, WindowPreferenceSource::capture(i), normal_size.x, normal_size.y);
        if (!record) {
            continue;
        }

        write_term_record(i, *record, ini_file);
    }
}

/*!
 * @brief プロファイルから一つのターミナルを読む。既定値は、今のターミナルの状態
 */
static TermLoadInput read_term_input(int index, const char *ini_file)
{
    const auto &td = data[index];
    const auto section = fmt::format("Term-{}", index);
    const auto *section_name = section.c_str();
    TermLoadInput input;
    if (index > 0) {
        input.visible = GetPrivateProfileIntA(section_name, "Visible", td.visible, ini_file) != 0;
    }

    char font[1024]{};
    GetPrivateProfileStringA(section_name, "Font", _("ＭＳ ゴシック", "Courier"), font, 127, ini_file);
    input.font = font;
    input.font_wid = static_cast<int>(GetPrivateProfileIntA(section_name, "FontWid", 0, ini_file));
    input.font_hgt = static_cast<int>(GetPrivateProfileIntA(section_name, "FontHgt", 15, ini_file));
    input.font_wgt = static_cast<int>(GetPrivateProfileIntA(section_name, "FontWgt", 0, ini_file));
    input.tile_wid = static_cast<int>(GetPrivateProfileIntA(section_name, "TileWid", input.font_wid, ini_file));
    input.tile_hgt = static_cast<int>(GetPrivateProfileIntA(section_name, "TileHgt", input.font_hgt, ini_file));
    input.cols = static_cast<int>(GetPrivateProfileIntA(section_name, "NumCols", td.cols, ini_file));
    input.rows = static_cast<int>(GetPrivateProfileIntA(section_name, "NumRows", td.rows, ini_file));
    if (index == 0) {
        input.maximized = GetPrivateProfileIntA(section_name, "Maximized", AngbandWindowFrame::get_instance().was_maximized(), ini_file) != 0;
    }

    input.position_x = static_cast<int>(GetPrivateProfileIntA(section_name, "PositionX", 0, ini_file));
    input.position_y = static_cast<int>(GetPrivateProfileIntA(section_name, "PositionY", 0, ini_file));
    if (index > 0) {
        input.position_fixed = GetPrivateProfileIntA(section_name, "PositionFix", td.posfix, ini_file) != 0;
    }

    return input;
}

/*!
 * @brief Load the "prefs"
 */
void AngbandIni::load_prefs()
{
#ifdef UTF8
    const auto prepared = prepare_utf16_ini_file(this->path);
    this->utf16 = prepared.is_utf16;
    const auto ini_path = (prepared.reading_copy ? prepared.reading_copy->get_path() : this->path).string();
#else
    const auto ini_path = this->path.string();
#endif
    const auto *ini_file = ini_path.c_str();
    arg_graphics = static_cast<byte>(GetPrivateProfileIntA("Angband", "Graphics", enum2i(graphics_mode::GRAPHICS_NONE), ini_file));
    arg_bigtile = GetPrivateProfileIntA("Angband", "Bigtile", false, ini_file) != 0;
    original_tiles::double_map_size = GetPrivateProfileIntA("Angband", "Original32MapZoom", false, ini_file) != 0;
    use_bigtile = arg_bigtile;
    arg_sound = GetPrivateProfileIntA("Angband", "Sound", 0, ini_file) != 0;
    arg_sound_volume_table_index = IniPreferences::clamp_index(static_cast<int>(GetPrivateProfileIntA("Angband", "SoundVolumeTableIndex", 0, ini_file)), static_cast<int>(SOUND_VOLUME_TABLE.size() - 1));
    arg_music = GetPrivateProfileIntA("Angband", "Music", 0, ini_file) != 0;
    arg_music_volume_table_index = IniPreferences::clamp_index(static_cast<int>(GetPrivateProfileIntA("Angband", "MusicVolumeTableIndex", 0, ini_file)), static_cast<int>(main_win_music::VOLUME_TABLE.size() - 1));
    AngbandMusic::get_instance().set_pauses_when_inactive(GetPrivateProfileIntA("Angband", "MusicPauseInactive", 0, ini_file) != 0);
    auto &background = AngbandWallpaper::get_instance();
    background.set_mode(static_cast<BackgroundMode>(GetPrivateProfileIntA("Angband", "BackGround", 0, ini_file)));
    char wallpaper[1024]{};
    GetPrivateProfileStringA("Angband", "BackGroundBitmap", std::string(IniPreferences::default_background_file).c_str(), wallpaper, 1023, ini_file);
    background.set_path(wallpaper);
    char save_file[1024]{};
    GetPrivateProfileStringA("Angband", "SaveFile", "", save_file, 1023, ini_file);
    savefile = IniPreferences::save_file_from_store(ANGBAND_DIR, save_file);
    AngbandWindowFrame::get_instance().remember_subwindows(GetPrivateProfileIntA("Angband", "KeepSubwindows", 0, ini_file) != 0);

    IniPreferences preferences;
    for (auto i = 0; i < MAX_TERM_DATA; ++i) {
        const auto input = read_term_input(i, ini_file);
        const auto loaded = preferences.interpret_term(i, input, WindowPreferenceSource::shown_on_monitor(input.position_x, input.position_y));
        WindowPreferenceSource::apply_term(i, loaded);
    }

    AngbandWindowFrame::get_instance().remember_normal_size(preferences.normal_columns(), preferences.normal_rows());
}
