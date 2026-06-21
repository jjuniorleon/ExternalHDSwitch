#pragma once

#include <string>
#include <thread>
#include <atomic>
#include <mutex>

class USBStorageManager {
private:
    static std::thread s_monitor_thread;
    static std::atomic<bool> s_running;
    static std::atomic<bool> s_available;
    static std::string s_root_path; // e.g. "ums0:/"
    static std::mutex s_mutex;

    static void monitor_loop();

public:
    static bool initialize();
    static void finalize();

    static bool is_available();
    static std::string get_root_path();
};
