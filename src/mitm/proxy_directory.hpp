#pragma once

#include <switch.h>
#include <dirent.h>
#include <mutex>
#include <string>

class ProxyDirectory {
private:
    DIR* m_dir;
    std::string m_path; // Store the original path for getting entry count or resetting
    std::mutex m_mutex;

public:
    ProxyDirectory(DIR* dir, const std::string& path);
    ~ProxyDirectory();

    Result read(FsDirectoryEntry* out_entries, s64 max_entries, s64* out_entry_count);
    Result get_entry_count(s64* out_count);
};
