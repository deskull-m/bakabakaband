#pragma once

#include "system/angband.h"
#include <filesystem>
#include <istream>
#include <string>
#include <string_view>
#include <tl/optional.hpp>
#include <vector>
#include <xoshiro.h>

extern std::filesystem::path savefile; //!< セーブファイルのフルパス
extern std::filesystem::path savefile_base; //!< セーブファイル名

extern std::filesystem::path ANGBAND_DIR;
extern std::filesystem::path ANGBAND_DIR_APEX;
extern std::filesystem::path ANGBAND_DIR_BONE;
extern std::filesystem::path ANGBAND_DIR_DATA;
extern std::filesystem::path ANGBAND_DIR_EDIT;
extern std::filesystem::path ANGBAND_DIR_SCRIPT;
extern std::filesystem::path ANGBAND_DIR_FILE;
extern std::filesystem::path ANGBAND_DIR_HELP;
extern std::filesystem::path ANGBAND_DIR_INFO;
extern std::filesystem::path ANGBAND_DIR_PREF;
extern std::filesystem::path ANGBAND_DIR_SAVE;
extern std::filesystem::path ANGBAND_DIR_USER;
extern std::filesystem::path ANGBAND_DIR_XTRA;

class CreatureEntity;
typedef void (*update_playtime_pf)(void);

void file_character(CreatureEntity &creature, std::string_view filename);
tl::optional<std::string> get_random_line(concptr file_name, int entry);
tl::optional<std::string> get_random_line(xso::rng32 &rng, concptr file_name, int entry);
void read_dead_file(bool world_end);

#ifdef JP
tl::optional<std::string> get_random_line_ja_only(concptr file_name, int entry, int count);
#endif
errr counts_write(CreatureEntity &creature, int where, uint32_t count);
uint32_t counts_read(CreatureEntity &creature, int where);
tl::optional<std::vector<std::string>> read_lines_to_write_back_or_report(std::istream &is, const std::filesystem::path &path);
bool write_back_lines_or_report(const std::filesystem::path &path, const std::vector<std::string> &lines);
