#pragma once

#include <string>
#include <mutex>

enum class LogLevel {
    None = 0,
    Error = 1,
    Info = 2,
    Debug = 3
};

class Logger {
private:
    static std::mutex s_mutex;
    static LogLevel s_level;
    static std::string s_log_path;

    static void write_to_file(const std::string& formatted);
    static void log_v(LogLevel level, const char* format, va_list args);

public:
    static void initialize(LogLevel level, const std::string& log_path);
    static void finalize();

    static void set_level(LogLevel level);
    static LogLevel get_level() { return s_level; }

    static void log(LogLevel level, const char* format, ...);
    
    // Convenience wrappers
    static void error(const char* format, ...);
    static void info(const char* format, ...);
    static void debug(const char* format, ...);
};
