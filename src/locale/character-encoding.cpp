/*!
 *  @file character-encoding.cpp
 *  @brief 文字コード処理関数
 */

#include "locale/character-encoding.h"
#include <algorithm>

#if defined(UTF8) && defined(_WIN32)
#error "The UTF-8 internal encoding is not supported on Windows yet"
#endif

#ifdef JP
#include "system/angband-exceptions.h"
#include "system/angband.h"
#include "view/display-messages.h"
#include <vector>
#ifdef WIN32
#include <windows.h>
#undef min
#undef max
#else
#include "util/finalizer.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <iconv.h>
#include <initializer_list>
#endif
#endif

/*!
 * @brief 文字列の最初の文字のUTF-8エンコーディングにおけるバイト長を返す
 *
 * UTF-8エンコーディングの文字列が渡されるのを想定し、
 * その文字列の最初の文字のバイト長を返す。
 * UTF-8エンコーディングとして適合しなければ0を返す。
 * また文字列が空の場合も0を返す。
 *
 * 先頭バイトは C2-DF・E0-EF・F0-F4 だけを受け付け、冗長な表現 (E0 80-9F・F0 80-8F)、
 * サロゲート (ED A0-BF)、U+10FFFF を超える値 (F4 90-BF) は 2 バイト目の範囲で弾く。
 * EUC-JP の文字 (「澄」の C0 A1 など) を UTF-8 と取り違えないようにするため。
 *
 * @param str 判定する文字列
 *
 * @return 最初の文字のバイト長を返す。
 *         空文字列もしくはUTF-8エンコーディングに適合しない場合は0を返す。
 */
int utf8_next_char_byte_length(std::string_view str)
{
    if (str.empty()) {
        return 0;
    }

    const auto start_byte = static_cast<unsigned char>(str.front());
    const auto length = utf8_lead_byte_length(start_byte);
    if (length <= 1) {
        return length;
    }

    if (std::ssize(str) < length) {
        return 0;
    }

    // 2 バイト目に許す範囲の判定
    unsigned char second_min = 0x80;
    unsigned char second_max = 0xbf;
    switch (start_byte) {
    case 0xe0:
        second_min = 0xa0;
        break;
    case 0xed:
        second_max = 0x9f;
        break;
    case 0xf0:
        second_min = 0x90;
        break;
    case 0xf4:
        second_max = 0x8f;
        break;
    default:
        break;
    }

    const auto second_byte = static_cast<unsigned char>(str[1]);
    if ((second_byte < second_min) || (second_byte > second_max)) {
        return 0;
    }

    const auto trailing_bytes = str.substr(2, static_cast<size_t>(length - 2));
    const auto is_valid_trailing_byte = [](unsigned char c) { return (c & 0xc0) == 0x80; };

    return std::ranges::all_of(trailing_bytes, is_valid_trailing_byte) ? length : 0;
}

/*!
 * @brief 文字列がUTF-8の文字列として適合かどうかを判定する
 *
 * @param str 判定する文字列
 *
 * @return 文字列がUTF-8として適合ならtrue、そうでなければfalse
 */
bool is_utf8_str(std::string_view str)
{
    while (!str.empty()) {
        const int byte_length = utf8_next_char_byte_length(str);

        if (byte_length == 0) {
            return false;
        }

        str.remove_prefix(byte_length);
    }

    return true;
}

#ifdef JP

/*!
 * @brief 文字コードをSJISからEUCに変換する / Convert SJIS string to EUC string
 * @param str 変換する文字列のポインタ
 */
void sjis2euc(char *str)
{
    int i;
    unsigned char c1, c2;

    int len = strlen(str);

    std::vector<char> tmp(len + 1);

    for (i = 0; i < len; i++) {
        c1 = str[i];
        if (c1 & 0x80) {
            i++;
            c2 = str[i];
            if (c2 >= 0x9f) {
                c1 = c1 * 2 - (c1 >= 0xe0 ? 0xe0 : 0x60);
                c2 += 2;
            } else {
                c1 = c1 * 2 - (c1 >= 0xe0 ? 0xe1 : 0x61);
                c2 += 0x60 + (c2 < 0x7f);
            }
            tmp[i - 1] = c1;
            tmp[i] = c2;
        } else {
            tmp[i] = c1;
        }
    }
    tmp[len] = 0;
    strcpy(str, tmp.data());
}

/*!
 * @brief 文字コードをEUCからSJISに変換する / Convert EUC string to SJIS string
 * @param str 変換する文字列のポインタ
 */
void euc2sjis(char *str)
{
    int i;
    unsigned char c1, c2;

    int len = strlen(str);

    std::vector<char> tmp(len + 1);

    for (i = 0; i < len; i++) {
        c1 = str[i];
        if (c1 & 0x80) {
            i++;
            c2 = str[i];
            if (c1 % 2) {
                c1 = (c1 >> 1) + (c1 < 0xdf ? 0x31 : 0x71);
                c2 -= 0x60 + (c2 < 0xe0);
            } else {
                c1 = (c1 >> 1) + (c1 < 0xdf ? 0x30 : 0x70);
                c2 -= 2;
            }

            tmp[i - 1] = c1;
            tmp[i] = c2;
        } else {
            tmp[i] = c1;
        }
    }
    tmp[len] = 0;
    strcpy(str, tmp.data());
}

/*!
 * @brief 旧版のデータの文字列の文字コード (EUC-JP か Shift_JIS か) を推定する
 * @param str 推定する文字列
 * @return 推定した文字コード
 *         ASCII と EUC-JP/Shift_JIS のどちらとも解釈できる文字のみの文字列や、壊れた文字列など、
 *         文字コードを判定できなかった場合は UNKNOWN
 *         (ASCII は判定に使わないので US_ASCII を返すことはない)
 */
CharacterEncoding guess_legacy_encoding(std::string_view str)
{
    auto encoding = CharacterEncoding::UNKNOWN;
    for (size_t i = 0; i < str.size(); i++) {
        /* First byte */
        const auto c1 = static_cast<unsigned char>(str[i]);

        /* ASCII は判定に影響しないので読み飛ばす */
        if (!(c1 & 0x80)) {
            continue;
        }

        /* Second byte (文字列の末尾で欠けていれば 0 とみなし、壊れた文字列として扱う) */
        i++;
        const auto c2 = (i < str.size()) ? static_cast<unsigned char>(str[i]) : static_cast<unsigned char>(0);

        /*
         * Shift_JIS の1バイト目 F0-FC (ユーザー定義文字・IBM 拡張文字) は sjis2euc() で
         * EUC-JP に変換できない (1バイト目が 0x00 や制御文字になる) ため、Shift_JIS とはみなさない。
         * EUC-JP の1バイト目 F5-FE には JIS X 0208 の文字が無いため、EUC-JP ともみなさない。
         * これで、髙 (FB FC) などの IBM 拡張文字を EUC-JP と誤判定しなくなる。
         */
        const auto in_range = [](unsigned char c, unsigned char lo, unsigned char hi) { return (lo <= c) && (c <= hi); };
        const auto is_euc_jp = in_range(c1, 0xa1, 0xf4) && in_range(c2, 0xa1, 0xfe);
        const auto is_cp932 = (in_range(c1, 0x81, 0x9f) || in_range(c1, 0xe0, 0xef)) && (in_range(c2, 0x40, 0x7e) || in_range(c2, 0x80, 0xfc));

        /* どちらとも解釈できる文字 (1バイト目 E0-EF、2バイト目 A1-FC の第2水準漢字など) は判定に使わない */
        if (is_euc_jp && is_cp932) {
            continue;
        }

        if (is_euc_jp) {
            /* Only EUC is allowed */
            if (encoding == CharacterEncoding::UNKNOWN || encoding == CharacterEncoding::EUC_JP) {
                encoding = CharacterEncoding::EUC_JP;
                continue;
            }
        } else if (is_cp932) {
            /* Only SJIS is allowed */
            if (encoding == CharacterEncoding::UNKNOWN || encoding == CharacterEncoding::SHIFT_JIS) {
                encoding = CharacterEncoding::SHIFT_JIS;
                continue;
            }
        }

        /* Broken string, no conversion */
        return CharacterEncoding::UNKNOWN;
    }

    return encoding;
}

#ifdef UTF8
namespace {
/*!
 * @brief 文字列の中の文字を、対応表に従ってすべて置き換える
 * @param str 置き換える文字列。途中に '\0' があっても、文字列の長さまで置き換える
 * @param pairs (置き換え前, 置き換え後) の UTF-8 のバイト列の表
 */
template <size_t N>
void replace_characters(std::string &str, const std::array<std::pair<std::string_view, std::string_view>, N> &pairs)
{
    for (const auto &[from, to] : pairs) {
        for (auto pos = str.find(from); pos != std::string::npos; pos = str.find(from, pos + to.length())) {
            str.replace(pos, from.length(), to);
        }
    }
}

/*!
 * @brief 旧版のデータの文字列を、iconv で UTF-8 に変換する
 * @param str 変換する文字列
 * @param encoding str の文字コード (EUC-JP か Shift_JIS)
 * @param replace_invalid 読めないバイトを '?' に置き換えて変換を続けるか
 * @return UTF-8 に変換した文字列。変換に失敗した場合は tl::nullopt
 * @details 旧版の EUC-JP は文字列リテラルを euc-jp-ms で変換してビルドしていたので、使えれば EUC-JP-MS として読む。
 * 使えずに EUC-JP として読んだときは、全角チルダなど EUC-JP-MS と対応の違う文字を、EUC-JP-MS で読んだ文字に戻す。
 */
tl::optional<std::string> legacy_to_utf8(std::string_view str, CharacterEncoding encoding, bool replace_invalid)
{
    // 空文字列では一時バッファの data() が nullptr になり、iconv() に渡せないので、そのまま返す
    if (str.empty()) {
        return std::string();
    }

    // EUC-JP-MS を開けたか (開けずに EUC-JP を開いたなら false)
    static const auto [euc_cd, is_euc_jp_ms] = [] {
        const auto cd = iconv_open("UTF-8", "EUC-JP-MS");
        if (cd != reinterpret_cast<iconv_t>(-1)) {
            return std::make_pair(cd, true);
        }

        return std::make_pair(iconv_open("UTF-8", "EUC-JP"), false);
    }();
    static const auto sjis_cd = iconv_open("UTF-8", "CP932");
    const auto cd = (encoding == CharacterEncoding::EUC_JP) ? euc_cd : sjis_cd;
    if (cd == reinterpret_cast<iconv_t>(-1)) {
        return tl::nullopt;
    }

    // glibc の iconv は EUC-JP の 80-A0 (8E・8F を除く) と FF を C1 制御文字などとして通すが、旧版の EUC-JP の文字列には現れないので、読めないバイトとする
    std::string input(str);
    if (encoding == CharacterEncoding::EUC_JP) {
        for (auto &c : input) {
            const auto byte = static_cast<unsigned char>(c);
            if (((byte >= 0x80) && (byte <= 0xa0) && (byte != 0x8e) && (byte != 0x8f)) || (byte == 0xff)) {
                if (!replace_invalid) {
                    return tl::nullopt;
                }

                c = '?';
            }
        }
    }

    // どちらの文字コードでも、1 バイトあたり UTF-8 で 3 バイト以下になる (Shift_JIS の半角カナは 1 バイトが 3 バイトになる)
    std::string utf8(input.length() * 3, '\0');
    size_t inlen_left = input.length();
    size_t outlen_left = utf8.length();
    char *in = input.data();
    char *out = utf8.data();
    while (inlen_left > 0) {
        // 前の呼び出しや前の読めないバイトで途中になった変換の状態を引き継がないよう、初期状態に戻す
        iconv(cd, nullptr, nullptr, nullptr, nullptr);
        if (iconv(cd, &in, &inlen_left, &out, &outlen_left) != static_cast<size_t>(-1)) {
            break;
        }

        // 不正な並び (EILSEQ) と末尾で欠けた文字 (EINVAL) は、置き換えるなら 1 バイトを '?' にして次のバイトから続ける
        if (!replace_invalid || (errno == E2BIG)) {
            return tl::nullopt;
        }

        *out++ = '?';
        outlen_left--;
        in++;
        inlen_left--;
    }

    utf8.resize(utf8.length() - outlen_left);
    if ((encoding == CharacterEncoding::EUC_JP) && !is_euc_jp_ms) {
        // EUC-JP と EUC-JP-MS で対応する文字が違うもの (EUC-JP で読んだ文字, EUC-JP-MS で読んだ文字)
        constexpr std::array<std::pair<std::string_view, std::string_view>, 6> JIS_TO_MS_CHARACTERS = { {
            { "\xe3\x80\x9c", "\xef\xbd\x9e" }, /* A1C1: WAVE DASH -> FULLWIDTH TILDE (波ダッシュ → 全角チルダ) */
            { "\xe2\x80\x96", "\xe2\x88\xa5" }, /* A1C2: DOUBLE VERTICAL LINE -> PARALLEL TO (双柱 → 平行) */
            { "\xe2\x88\x92", "\xef\xbc\x8d" }, /* A1DD: MINUS SIGN -> FULLWIDTH HYPHEN-MINUS (マイナス記号 → 全角ハイフンマイナス) */
            { "\xc2\xa2", "\xef\xbf\xa0" }, /* A1F1: CENT SIGN -> FULLWIDTH CENT SIGN (セント記号 → 全角のセント記号) */
            { "\xc2\xa3", "\xef\xbf\xa1" }, /* A1F2: POUND SIGN -> FULLWIDTH POUND SIGN (ポンド記号 → 全角のポンド記号) */
            { "\xc2\xac", "\xef\xbf\xa2" }, /* A2CC: NOT SIGN -> FULLWIDTH NOT SIGN (否定記号 → 全角の否定記号) */
        } };
        replace_characters(utf8, JIS_TO_MS_CHARACTERS);
    }

    return utf8;
}

/*!
 * @brief UTF-8 として読めないバイトを '?' に置き換える
 * @param str 文字列
 * @return 置き換えた文字列
 */
std::string replace_invalid_utf8(std::string_view str)
{
    std::string replaced;
    replaced.reserve(str.length());
    for (size_t pos = 0; pos < str.length();) {
        const auto length = utf8_next_char_byte_length(str.substr(pos));
        if (length <= 0) {
            replaced.push_back('?');
            pos++;
            continue;
        }

        replaced.append(str.substr(pos, length));
        pos += length;
    }

    return replaced;
}
}
#endif

/*!
 * @brief 旧版のデータの文字列を、内部の文字コードに変換する
 * @param str 変換する文字列
 * @param encoding str の文字コード (guess_legacy_encoding() で推定したものなど)
 * @return 内部の文字コードに変換した文字列。encoding が EUC-JP・Shift_JIS のどちらでもないときは、変換せずに返す
 * @details 内部の文字コードが EUC-JP・Shift_JIS のときは、2 バイトの文字を 2 バイトに置き換えるだけなので、長さは変わらない。
 * 内部の文字コードが UTF-8 のときは、変換に失敗すると tl::nullopt を返す。
 */
tl::optional<std::string> legacy_to_sys(std::string_view str, CharacterEncoding encoding)
{
#ifdef UTF8
    switch (encoding) {
    case CharacterEncoding::EUC_JP:
    case CharacterEncoding::SHIFT_JIS:
        return legacy_to_utf8(str, encoding, false);
    default:
        return std::string(str);
    }
#else
    std::string converted(str);
    switch (encoding) {
#ifdef EUC
    case CharacterEncoding::SHIFT_JIS:
        sjis2euc(converted.data());
        break;
#endif

#ifdef SJIS
    case CharacterEncoding::EUC_JP:
        euc2sjis(converted.data());
        break;
#endif
    default:
        break;
    }

    return converted;
#endif
}

/*!
 * @brief 旧版のデータの文字列を内部の文字コードに変換し、変換できない部分は置き換える
 * @param str 変換する文字列
 * @param encoding str の文字コード (guess_legacy_encoding() で推定したものなど)
 * @return 内部の文字コードに変換した文字列
 * @details 内部の文字コードが UTF-8 のときは、読めないバイト (末尾で欠けた文字など) を '?' に置き換える。
 * encoding が UNKNOWN なら、旧版の Unix 版の文字コード (EUC-JP) として読む (EUC-JP の構成が、推定できない文字列を内部の文字コードのまま扱うのと同じ)。
 * US_ASCII・UTF_8 なら、UTF-8 として読めないバイトを '?' に置き換える。
 * 内部の文字コードが EUC-JP・Shift_JIS のときは legacy_to_sys() と同じで、置き換えない。
 * ただし UTF_8 (内部の文字コードを UTF-8 にした構成で書いたセーブ) は、UTF-8 から変換し、内部の文字コードに無い文字と読めないバイトは '?' に置き換える。
 */
std::string legacy_to_sys_replacing_invalid(std::string_view str, CharacterEncoding encoding)
{
#ifdef UTF8
    // 文字コードが分からなければ EUC-JP として読む
    const auto legacy_encoding = (encoding == CharacterEncoding::UNKNOWN) ? CharacterEncoding::EUC_JP : encoding;
    if ((legacy_encoding == CharacterEncoding::EUC_JP) || (legacy_encoding == CharacterEncoding::SHIFT_JIS)) {
        // iconv がその文字コードを扱えず変換できなければ、UTF-8 として読めないバイトを置き換えるだけにする
        if (auto utf8 = legacy_to_utf8(str, legacy_encoding, true)) {
            return std::move(*utf8);
        }
    }

    return replace_invalid_utf8(str);
#else
    // 移行の間は同じ版で両方の構成を行き来することがあるので、UTF-8 の構成で書いたセーブも読めるようにする
    if (encoding == CharacterEncoding::UTF_8) {
        if (auto sys_str = utf8_to_sys(str)) {
            return std::move(*sys_str);
        }

        // 内部の文字コードに無い文字や読めないバイトがあれば、1 文字ずつ変換し、変換できないものは '?' にする
        std::string sys_str;
        for (size_t pos = 0; pos < str.length();) {
            const auto length = std::max(utf8_next_char_byte_length(str.substr(pos)), 1);
            sys_str.append(utf8_to_sys(str.substr(pos, length)).value_or("?"));
            pos += length;
        }

        return sys_str;
    }

    return *legacy_to_sys(str, encoding);
#endif
}

#ifndef UTF8
/*!
 * @brief 文字列の文字コードがASCIIかどうかを判定する
 * @param str 判定する文字列
 * @return 文字列の文字コードがASCIIならTRUE、そうでなければFALSE
 */
static bool is_ascii_str(std::string_view str)
{
    return std::ranges::all_of(str, [](char ch) {
        const auto byte = static_cast<unsigned char>(ch);
        return (0x00 < byte) && (byte <= 0x7f);
    });
}
#endif

#if defined(EUC)

// UTF-8 の文字列長は必ずしも3バイトとは限らないが、変愚蛮怒の仕様範囲では3固定.
constexpr auto ENCODING_LENGTH = 3;
class EncodingConverter {
public:
    EncodingConverter(const std::initializer_list<unsigned char> from, const std::initializer_list<unsigned char> to)
        : from(from)
        , to(to)
    {
    }

    bool equals(const unsigned char *p) const
    {
        return std::equal(from.begin(), from.end(), p);
    }

    void replace(unsigned char *p) const
    {
        std::copy_n(to.begin(), ENCODING_LENGTH, p);
    }

private:
    std::vector<unsigned char> from;
    std::vector<unsigned char> to;
};

const std::vector<EncodingConverter> encoding_characters = {
    { { 0xef, 0xbd, 0x9e }, { 0xe3, 0x80, 0x9c } }, /* FULLWIDTH TILDE -> WAVE DASH (全角チルダ → 波ダッシュ) */
    { { 0xef, 0xbc, 0x8d }, { 0xe2, 0x88, 0x92 } }, /* FULLWIDTH HYPHEN-MINUS -> MINUS SIGN (全角ハイフン → マイナス記号) */
};

/*!
 * @brief 受け取ったUTF-8文字列を調べ、特定のコードポイントの文字の置き換えを行う
 *
 * '～'と'－'は、Windows環境(CP932)とLinux/UNIX環境(EUC-JP)でUTF-8に対応する
 * 文字としてそれぞれ別のコードポイントが割り当てられており、別の環境の
 * UTF-8からシステムの文字コードに変換した時に、これらの文字は変換できず
 * 文字化けが起きてしまう。
 *
 * Linux/UNIX環境(EUC-JP)ではUTF-8→EUC-JPの変換を行う前に該当するコードポイントの
 * 文字をLinux/UNIX環境のものに置き換えてから変換を行う。
 *
 * @param str コードポイントの置き換えを行う文字列へのポインタ
 */
static void ms_to_jis_unicode(char *str)
{
    for (auto *p = (unsigned char *)str; *p; p++) {
        auto subseq_num = 0;
        if (0x00 < *p && *p <= 0x7f) {
            continue;
        }

        if ((*p & 0xe0) == 0xc0) {
            subseq_num = 1;
        }

        if ((*p & 0xf0) == 0xe0) {
            for (const auto &converter : encoding_characters) {
                if (converter.equals(p)) {
                    converter.replace(p);
                }
            }

            subseq_num = 2;
        }

        if ((*p & 0xf8) == 0xf0) {
            subseq_num = 3;
        }

        p += subseq_num;
    }
}

#endif

#ifdef EUC
/*!
 * @brief 文字列の文字コードをUTF-8からEUC-JPに変換する
 * @param utf8_str 変換元の文字列へのポインタ
 * @param utf8_str_len 変換元の文字列の長さ(文字数ではなくバイト数)
 * @param euc_buf 変換した文字列を格納するバッファへのポインタ
 * @param euc_buf_len 変換した文字列を格納するバッファのサイズ
 * @return 変換に成功した場合変換後の文字列の長さを返す
 *         変換に失敗した場合-1を返す
 */
int utf8_to_euc(char *utf8_str, size_t utf8_str_len, char *euc_buf, size_t euc_buf_len)
{
    static iconv_t cd = nullptr;
    if (!cd) {
        cd = iconv_open("EUC-JP", "UTF-8");
    }

    ms_to_jis_unicode(utf8_str);

    size_t inlen_left = utf8_str_len;
    size_t outlen_left = euc_buf_len;
    char *in = utf8_str;
    char *out = euc_buf;

    if (iconv(cd, &in, &inlen_left, &out, &outlen_left) == (size_t)-1) {
        return -1;
    }

    return euc_buf_len - outlen_left;
}

/*!
 * @brief 文字列の文字コードをEUC-JPからUTF-8に変換する
 * @param euc_str 変換元の文字列へのポインタ
 * @param euc_str_len 変換元の文字列の長さ(文字数ではなくバイト数)
 * @param utf8_buf 変換した文字列を格納するバッファへのポインタ
 * @param utf8_buf_len 変換した文字列を格納するバッファのサイズ
 * @return 変換に成功した場合変換後の文字列の長さを返す
 *         変換に失敗した場合-1を返す
 */
int euc_to_utf8(const char *euc_str, size_t euc_str_len, char *utf8_buf, size_t utf8_buf_len)
{
    static iconv_t cd = nullptr;
    if (!cd) {
        cd = iconv_open("UTF-8", "EUC-JP");
    }

    size_t inlen_left = euc_str_len;
    size_t outlen_left = utf8_buf_len;
    const char *in = euc_str;
    char *out = utf8_buf;

    // iconv は入力バッファを書き換えないのでキャストで const を外してよい
    if (iconv(cd, (char **)&in, &inlen_left, &out, &outlen_left) == (size_t)-1) {
        return -1;
    }

    return utf8_buf_len - outlen_left;
}
#endif

/*!
 * @brief 文字コードがUTF-8の文字列をシステムの文字コードに変換する (内部バッファ版)
 * @param str 変換するUTF-8の文字列
 * @param sys_str_buffer 変換したシステムの文字コードの文字列を格納するバッファへのポインタ
 * @param sys_str_buflen 変換したシステムの文字コードの文字列を格納するバッファの長さ
 * @return 変換に成功した場合TRUE、失敗した場合FALSEを返す
 */
#ifndef UTF8
static bool utf8_to_sys(std::string_view str, char *sys_str_buffer, size_t sys_str_buflen)
{
    std::string utf8_str(str);

#if defined(EUC)

    /* length() + 1 を渡して文字列終端('\0')を含めて変換する */
    return utf8_to_euc(utf8_str.data(), utf8_str.length() + 1, sys_str_buffer, sys_str_buflen) >= 0;

#elif defined(SJIS) && defined(WINDOWS)

    int input_len = utf8_str.length() + 1; /* include termination character */

    std::vector<WCHAR> utf16buf(input_len);

    /* UTF-8 -> UTF-16 */
    if (MultiByteToWideChar(CP_UTF8, 0, utf8_str.data(), input_len, utf16buf.data(), input_len) == 0) {
        return false;
    }

    /* CP932 は U+301C を変換できず '?' になるため、波ダッシュを 0x8160 に対応する U+FF5E へ寄せる */
    std::ranges::replace(utf16buf, L'\x301C', L'\xFF5E');

    /* UTF-8 -> SJIS(CP932) */
    if (WideCharToMultiByte(932, 0, utf16buf.data(), -1, sys_str_buffer, sys_str_buflen, nullptr, nullptr) == 0) {
        return false;
    }

    return true;

#else
    return false;
#endif
}
#endif

/*!
 * @brief システムの文字コードからUTF-8に変換する
 * @param str システムの文字コードの文字列
 * @return UTF-8に変換した文字列
 *         変換に失敗した場合はtl::nullopt
 */
tl::optional<std::string> sys_to_utf8(std::string_view str)
{
#if defined(EUC)
    std::string utf8str(str.length() * 2 + 1, '\0');
    const auto len = euc_to_utf8(str.data(), str.length(), utf8str.data(), utf8str.size());

    return (len >= 0) ? tl::make_optional(std::move(utf8str.erase(len))) : tl::nullopt;
#elif defined(UTF8)
    // 内部の文字コードが UTF-8 なら変換しない。ほかの文字コードと同じく、不正な並びは変換に失敗したものとする
    return is_utf8_str(str) ? tl::make_optional<std::string>(str) : tl::nullopt;
#elif defined(SJIS) && defined(WINDOWS)
    /* SJIS(CP932) -> UTF-16 */
    std::vector<WCHAR> utf16buf(str.length());
    const auto utf16_len = MultiByteToWideChar(932, 0, str.data(), str.size(), utf16buf.data(), utf16buf.size());
    if (utf16_len == 0) {
        return tl::nullopt;
    }

    /* UTF-16 -> UTF-8 */
    // SJIS の半角カナ (1 バイト) は UTF-8 で 3 バイトに増えるため、str.length() * 2 + 1 では足りない。
    // CP932 の文字はすべて BMP なので、1 バイトあたり最大 3 バイト確保すればよい。
    std::vector<char> utf8buf(str.length() * 3 + 1);
    const auto utf8_len = WideCharToMultiByte(CP_UTF8, 0, utf16buf.data(), utf16_len, utf8buf.data(), utf8buf.size(), nullptr, nullptr);
    if (utf8_len == 0) {
        return tl::nullopt;
    }

    return tl::make_optional<std::string>(utf8buf.data(), utf8_len);
#else
    return tl::nullopt;
#endif
}

/*!
 * @brief UTF-8からシステムの文字コードに変換する
 *
 * @param str UTF-8の文字列
 * @return システムの文字コードに変換した文字列
 *         変換に失敗した場合はtl::nullopt
 */
tl::optional<std::string> utf8_to_sys(std::string_view str)
{
#ifdef UTF8
    return is_utf8_str(str) ? tl::make_optional<std::string>(str) : tl::nullopt;
#else
    // UTF-8 -> SJIS or EUC では概ねバイト長は増えないが、EUC-JP の補助漢字 (JIS X 0212) は
    // UTF-8 で 2 バイトの文字 (例: U+00A1 '¡') が 3 バイト (0x8F + 2 バイト) になる。
    // 1 文字あたりの伸びは高々 1.5 倍なので、余裕をみて 2 倍 + 終端文字分を確保する。
    std::vector<char> sys_str_buf(str.length() * 2 + 1);

    if (!utf8_to_sys(str, sys_str_buf.data(), sys_str_buf.size())) {
        return tl::nullopt;
    }

    return tl::make_optional<std::string>(sys_str_buf.data());
#endif
}

/*!
 * @brief 文字列が内部の文字コードのままでよく、変換が要らないかを返す
 * @param str 文字列
 * @return 変換が要らなければ true
 * @details 内部の文字コードが UTF-8 なら、UTF-8 として読める文字列 (ASCII だけのものを含む) は変換しない。
 * EUC-JP・Shift_JIS なら、ASCII だけの文字列と、UTF-8 として読めない文字列 (内部の文字コードとみなす) は変換しない。
 */
static bool is_system_encoding_text(std::string_view str)
{
#ifdef UTF8
    return is_utf8_str(str);
#else
    return is_ascii_str(str) || !is_utf8_str(str);
#endif
}

/*!
 * @brief 内部の文字コードではない文字列の文字コードを推定し、内部の文字コードに変換する
 * @param str 変換する文字列 (is_system_encoding_text() が false のもの)
 * @return 内部の文字コードに変換した文字列。変換に失敗した場合は tl::nullopt
 * @details 内部の文字コードが UTF-8 なら、旧版の文字コードとみなして推定する。推定できない文字列や読めないバイトを含む文字列も、
 * 不正な UTF-8 を持ち込まないよう置き換えて変換するので、失敗しない。EUC-JP・Shift_JIS なら UTF-8 から変換する。
 */
static tl::optional<std::string> convert_to_system_encoding(std::string_view str)
{
#ifdef UTF8
    return legacy_to_sys_replacing_invalid(str, guess_legacy_encoding(str));
#else
    // EUC-JP の変換は 1 文字でも変換できないと全体が失敗するので、失敗時は変換できない文字だけを '?' に置き換える
    if (auto sys_str = utf8_to_sys(str)) {
        return sys_str;
    }

    return utf8_to_sys_replacing_unconvertible(str);
#endif
}

/*!
 * @brief 文字コードの変換に失敗したことを警告する
 */
static void warn_conversion_failure()
{
    msg_print("警告:文字コードの変換に失敗しました");
    msg_erase();
}

/*!
 * @brief 受け取った文字列の文字コードを推定し、システムの文字コードへ変換する
 * @param str 変換する文字列
 * @return システムの文字コードに変換した文字列。変換が要らない場合と、変換に失敗した場合 (警告を表示する) は元の文字列を返す
 */
std::string guess_convert_to_system_encoding(std::string str)
{
    if (is_system_encoding_text(str)) {
        return str;
    }

    if (auto sys_str = convert_to_system_encoding(str)) {
        return std::move(*sys_str);
    }

    warn_conversion_failure();
    return str;
}

/*!
 * @brief UTF-8からシステムの文字コードに変換し、変換できない文字は '?' に置き換える
 * @param str UTF-8の文字列 (is_utf8_str() が true であること)
 * @return システムの文字コードに変換した文字列
 * @details
 * Windows (CP932) の WideCharToMultiByte() は変換できない文字を既定で '?' に置き換えて成功を返すが、
 * EUC-JP の変換は 1 文字でも変換できないと全体が失敗する。両者の振る舞いを揃えるため、1 文字ずつ変換して
 * 変換できない文字だけを '?' にする。
 */
std::string utf8_to_sys_replacing_unconvertible(std::string_view str)
{
    std::string result;
    while (!str.empty()) {
        const auto byte_length = std::max(utf8_next_char_byte_length(str), 1);
        const auto ch = str.substr(0, byte_length);
        str.remove_prefix(byte_length);
        const auto sys_ch = utf8_to_sys(ch);
        result += sys_ch ? *sys_ch : "?";
    }

    return result;
}

/*!
 * @brief 受け取った文字列の文字コードを推定し、システムの文字コードへ変換する
 * @param strbuf 変換する文字列を格納したバッファへのポインタ。
 *               バッファは変換した文字列で上書きされる。
 *               UTF-8からSJISもしくはEUCへの変換を想定しているのでバッファの長さが足りなくなることはない。
 * @param buflen バッファの長さ。
 * @return 変換後の文字列の長さ（終端文字は含まない）
 */
size_t guess_convert_to_system_encoding(char *strbuf, int buflen)
{
    const std::string_view str(strbuf);
    if (is_system_encoding_text(str)) {
        return str.length();
    }

    const auto sys_str = convert_to_system_encoding(str);
    if (!sys_str || std::ssize(*sys_str) >= buflen) {
        warn_conversion_failure();
        return str.length();
    }

    std::copy(sys_str->begin(), sys_str->end(), strbuf);
    strbuf[sys_str->length()] = '\0';
    return sys_str->length();
}

#endif /* JP */

/*!
 * @brief UTF-8文字列をローカルエンコーディング（Shift-JIS/EUC-JP）に変換する
 * @param str_utf8 変換元のUTF-8文字列
 * @return ローカルエンコーディングに変換した文字列
 */
std::string utf8_to_local(std::string_view str_utf8)
{
    if (str_utf8.empty()) {
        return "";
    }

#ifdef JP
#ifdef WIN32
    // UTF-8 -> UTF-16 (wide string)
    auto utf8_length = static_cast<int>(str_utf8.length());
    const auto wide_length = MultiByteToWideChar(CP_UTF8, 0, str_utf8.data(), utf8_length, NULL, 0);
    if (wide_length == 0) {
        THROW_EXCEPTION(std::runtime_error, "Failed to convert UTF-8 to wide string");
    }

    std::wstring wide_str(wide_length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str_utf8.data(), utf8_length, wide_str.data(), wide_length);

    // CP932 は U+301C を変換できず '?' になるため、波ダッシュを 0x8160 に対応する U+FF5E へ寄せる
    std::ranges::replace(wide_str, L'\x301C', L'\xFF5E');

    // UTF-16 -> Shift-JIS (CP932)
    const auto sjis_length = WideCharToMultiByte(932, 0, wide_str.data(), wide_length, NULL, 0, NULL, NULL);
    if (sjis_length == 0) {
        THROW_EXCEPTION(std::runtime_error, "Failed to convert UTF-16 to Shift-JIS");
    }

    std::string str_sjis(sjis_length, '\0');
    WideCharToMultiByte(932, 0, wide_str.data(), wide_length, str_sjis.data(), sjis_length, NULL, NULL);
    return str_sjis;
#else
    // Unix-like systems implementation for UTF-8 to local encoding conversion
    const auto cd = iconv_open("EUC-JP", "UTF-8");
    const auto finalizer = util::make_finalizer([&cd] {
        if (cd != reinterpret_cast<iconv_t>(-1)) {
            iconv_close(cd);
        }
    });
    if (cd == reinterpret_cast<iconv_t>(-1)) {
        THROW_EXCEPTION(std::runtime_error, "iconv_open failed: cannot open UTF-8 to EUC-JP converter");
    }

    auto *in_buf = const_cast<char *>(str_utf8.data());
    const auto in_length = str_utf8.length();
    auto in_bytes = in_length;

    std::string str_eucjp;
    str_eucjp.resize(str_utf8.length() * 2 + 4); //!< 変換途中の一時領域も含め、予め十分なサイズを確保しておく.
    auto *out_buf = str_eucjp.data();
    const auto out_length = str_eucjp.size();
    auto out_bytes = out_length;

    const auto iconv_result = iconv(cd, &in_buf, &in_bytes, &out_buf, &out_bytes);
    if (iconv_result == static_cast<size_t>(-1)) {
        if (errno == EILSEQ) {
            THROW_EXCEPTION(std::runtime_error, "iconv: invalid sequence (EUC-JPに変換できない文字)");
        } else if (errno == E2BIG) {
            THROW_EXCEPTION(std::runtime_error, "iconv: output buffer too small");
        } else {
            THROW_EXCEPTION(std::runtime_error, "iconv conversion failed");
        }
    }

    // 実際に使った長さに調整する.
    str_eucjp.resize(str_eucjp.size() - out_bytes);
    str_eucjp.shrink_to_fit();
    return str_eucjp;
#endif
#else
    return std::string(str_utf8);
#endif
}
