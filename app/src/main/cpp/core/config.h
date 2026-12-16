#pragma once

#include <stdint.h>
#include <string>
#include <vector>

namespace core {

constexpr const char* CFG_PATH = "/data/user/0/top.niunaijun.blackbox/files/active_native.cfg";

struct CfgRule {
    std::string id;
    std::string label;
    std::string type;
    std::string lib;
    std::string offsetStr;
    uintptr_t offset = 0;
    std::string hex;
    double value = 0.0;
    bool enabled = false;
};

std::vector<CfgRule> ReadConfigFile();

} // namespace core
