#pragma once

#include <string>
#include <vector>
#include "logger.hpp"

struct MappingRule {
    std::string sd_path;
    std::string usb_path;
};

struct Config {
    bool enable_mitm = false;
    bool fallback_on_failure = true;
    LogLevel log_level = LogLevel::Info;
    std::string debug_ip = "";
    int debug_port = 0;
    std::vector<MappingRule> mappings;

    // Load configurations from config.ini
    bool load(const std::string& path);
};
