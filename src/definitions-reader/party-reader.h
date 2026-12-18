#pragma once

#include "definitions-reader/parse-error-types.h"
#include "system/angband.h"
#include <nlohmann/json_fwd.hpp>
#include <string_view>

ParseErrorType parse_creature_parties_info(nlohmann::json &party_data, int &previous_id);
