#include "config.h"

#include <stdlib.h>

#include <fstream>
#include <sstream>

namespace core {

std::vector<CfgRule> ReadConfigFile() {
    std::vector<CfgRule> rules;
    std::ifstream ifs(CFG_PATH);
    if (!ifs.is_open()) return rules;
    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty()) continue;
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string tok;
        while (std::getline(ss, tok, '\t')) cols.push_back(tok);
        if (cols.size() < 8) continue;
        CfgRule r;
        r.id = cols[0];
        r.label = cols[1];
        r.type = cols[2];
        r.lib = cols[3].empty() ? "libil2cpp.so" : cols[3];
        r.offsetStr = cols[4];
        if (r.offsetStr.rfind("sym:", 0) != 0) {
            r.offset = (uintptr_t)strtoull(r.offsetStr.c_str(), nullptr, 0);
        }
        r.hex = cols[5];
        r.value = strtod(cols[6].c_str(), nullptr);
        r.enabled = (cols[7] == "1" || cols[7] == "true");
        rules.push_back(r);
    }
    return rules;
}

} // namespace core
