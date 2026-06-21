#include "proxy_directory.hpp"
#include "logger.hpp"
#include <cstring>
#include <sys/stat.h>

ProxyDirectory::ProxyDirectory(DIR* dir, const std::string& path)
    : m_dir(dir), m_path(path) {}

ProxyDirectory::~ProxyDirectory() {
    if (m_dir) {
        closedir(m_dir);
    }
}

Result ProxyDirectory::read(FsDirectoryEntry* out_entries, s64 max_entries, s64* out_entry_count) {
    if (!m_dir) return MAKERESULT(Module_Libnx, 101);
    std::lock_guard<std::mutex> lock(m_mutex);

    s64 count = 0;
    struct dirent* entry;

    while (count < max_entries && (entry = readdir(m_dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue; // Skip relative descriptors
        }

        FsDirectoryEntry& dest = out_entries[count];
        std::memset(&dest, 0, sizeof(FsDirectoryEntry));

        // Copy name (safe bounds copy)
        std::strncpy(dest.name, entry->d_name, sizeof(dest.name) - 1);
        dest.name[sizeof(dest.name) - 1] = '\0';

        // Check entry type
        bool resolved_type = false;
        if (entry->d_type == DT_DIR) {
            dest.type = FsDirEntryType_Dir;
            dest.file_size = 0;
            resolved_type = true;
        } else if (entry->d_type == DT_REG) {
            dest.type = FsDirEntryType_File;
            resolved_type = true;
        }

        // Fallback to stat if type is unknown or we need file size
        if (!resolved_type || dest.type == FsDirEntryType_File) {
            std::string full_path = m_path + "/" + entry->d_name;
            struct stat st;
            if (stat(full_path.c_str(), &st) == 0) {
                if (!resolved_type) {
                    dest.type = S_ISDIR(st.st_mode) ? FsDirEntryType_Dir : FsDirEntryType_File;
                }
                dest.file_size = S_ISDIR(st.st_mode) ? 0 : st.st_size;
            } else {
                dest.file_size = 0;
            }
        }

        count++;
    }

    *out_entry_count = count;
    return 0;
}

Result ProxyDirectory::get_entry_count(s64* out_count) {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    // Open a temporary handle to list and count without affecting current read seek cursor
    DIR* temp_dir = opendir(m_path.c_str());
    if (!temp_dir) return MAKERESULT(Module_Libnx, 101);

    s64 count = 0;
    struct dirent* entry;
    while ((entry = readdir(temp_dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        count++;
    }

    closedir(temp_dir);
    *out_count = count;
    return 0;
}
