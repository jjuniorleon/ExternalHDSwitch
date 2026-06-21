#include "config.hpp"
#include <fstream>
#include <algorithm>
#include <sstream>

// Helper to trim whitespaces from a string
static std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, (last - first + 1));
}

// Helper to sanitize path (ensure starts with / and no trailing / unless root)
static std::string sanitize_path(const std::string& path) {
    std::string clean = trim(path);
    if (clean.empty()) return "/";
    if (clean[0] != '/') {
        clean = "/" + clean;
    }
    if (clean.length() > 1 && clean.back() == '/') {
        clean.pop_back();
    }
    return clean;
}

bool Config::load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }

    std::string line;
    std::string current_section = "";

    while (std::getline(file, line)) {
        line = trim(line);
        
        // Skip comments and empty lines
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }

        // Section header
        if (line[0] == '[' && line.back() == ']') {
            current_section = trim(line.substr(1, line.length() - 2));
            std::transform(current_section.begin(), current_section.end(), current_section.begin(), ::tolower);
            continue;
        }

        // Key-Value pairs
        size_t equal_pos = line.find('=');
        if (equal_pos == std::string::npos) {
            continue;
        }

        std::string key = trim(line.substr(0, equal_pos));
        std::string val = trim(line.substr(equal_pos + 1));

        if (current_section == "settings") {
            std::string key_lower = key;
            std::transform(key_lower.begin(), key_lower.end(), key_lower.begin(), ::tolower);

            if (key_lower == "enable_mitm") {
                std::string val_lower = val;
                std::transform(val_lower.begin(), val_lower.end(), val_lower.begin(), ::tolower);
                enable_mitm = (val_lower == "true" || val_lower == "1" || val_lower == "yes");
            } else if (key_lower == "fallback_on_failure") {
                std::string val_lower = val;
                std::transform(val_lower.begin(), val_lower.end(), val_lower.begin(), ::tolower);
                fallback_on_failure = (val_lower == "true" || val_lower == "1" || val_lower == "yes");
            } else if (key_lower == "log_level") {
                int lvl = std::atoi(val.c_str());
                if (lvl >= 0 && lvl <= 3) {
                    log_level = static_cast<LogLevel>(lvl);
                }
            } else if (key_lower == "debug_ip") {
                debug_ip = val;
            } else if (key_lower == "debug_port") {
                debug_port = std::atoi(val.c_str());
            }
        } else if (current_section == "mappings") {
            // Mapping rules are added
            MappingRule rule;
            rule.sd_path = sanitize_path(key);
            rule.usb_path = sanitize_path(val);
            mappings.push_back(rule);
        }
    }

    file.close();
    return true;
}
