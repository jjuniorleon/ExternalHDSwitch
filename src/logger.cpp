#include "logger.hpp"
#include <switch.h>
#include <cstdio>
#include <cstdarg>
#include <ctime>

std::mutex Logger::s_mutex;
LogLevel Logger::s_level = LogLevel::Info;
std::string Logger::s_log_path = "sdmc:/config/usbredir/logs/log.txt";

void Logger::initialize(LogLevel level, const std::string& log_path) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_level = level;
    s_log_path = log_path;

    write_to_file("\n--- Logger Initialized ---\n");
}

void Logger::finalize() {
    // No-op for file logger
}

void Logger::set_level(LogLevel level) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_level = level;
}

void Logger::write_to_file(const std::string& formatted) {
    FILE* f = fopen(s_log_path.c_str(), "a");
    if (f) {
        fputs(formatted.c_str(), f);
        fclose(f);
        fsdevCommitDevice("sdmc");
    } else {
        // Fallback: write directly to the root of the SD card
        FILE* f_fallback = fopen("sdmc:/log_usbredir.txt", "a");
        if (f_fallback) {
            fputs("[FALLBACK] ", f_fallback);
            fputs(formatted.c_str(), f_fallback);
            fclose(f_fallback);
            fsdevCommitDevice("sdmc");
        }
    }
}

void Logger::log_v(LogLevel level, const char* format, va_list args) {
    if (level > s_level) return;

    char buffer[512];
    vsnprintf(buffer, sizeof(buffer), format, args);

    time_t rawtime;
    struct tm* timeinfo;
    char time_str[32] = "";

    time(&rawtime);
    timeinfo = localtime(&rawtime);
    if (timeinfo) {
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", timeinfo);
    }

    const char* level_name = "INFO";
    if (level == LogLevel::Error) level_name = "ERROR";
    else if (level == LogLevel::Debug) level_name = "DEBUG";

    std::string formatted = std::string("[") + time_str + "] [" + level_name + "] " + buffer + "\n";

    std::lock_guard<std::mutex> lock(s_mutex);
    write_to_file(formatted);
}

void Logger::log(LogLevel level, const char* format, ...) {
    va_list args;
    va_start(args, format);
    log_v(level, format, args);
    va_end(args);
}

void Logger::error(const char* format, ...) {
    va_list args;
    va_start(args, format);
    log_v(LogLevel::Error, format, args);
    va_end(args);
}

void Logger::info(const char* format, ...) {
    va_list args;
    va_start(args, format);
    log_v(LogLevel::Info, format, args);
    va_end(args);
}

void Logger::debug(const char* format, ...) {
    va_list args;
    va_start(args, format);
    log_v(LogLevel::Debug, format, args);
    va_end(args);
}
