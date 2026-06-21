#pragma once

#include <switch.h>
#include <string>
#include "config.hpp"

class ProxyFileSystem {
private:
    FsFileSystem m_real_fs;
    bool m_is_sd;
    Config m_config;

public:
    ProxyFileSystem(FsFileSystem real_fs, bool is_sd, const Config& config);
    ~ProxyFileSystem();

    // Resolves a path from the application (e.g. "/games/test") 
    // to a real device path (e.g. "ums0:/games/test") if mapping matches.
    std::string resolve_path(const char* path, bool& out_should_redirect);

    Result create_file(const char* path, s64 size, u32 flags);
    Result delete_file(const char* path);
    Result create_directory(const char* path);
    Result delete_directory(const char* path);
    Result delete_directory_recursively(const char* path);
    Result rename_file(const char* src, const char* dst);
    Result rename_directory(const char* src, const char* dst);
    Result get_entry_type(FsDirEntryType* out_type, const char* path);
    Result open_file(FsFile* out_file, const char* path, u32 mode);
    Result open_directory(FsDir* out_dir, const char* path, u32 mode);
    Result get_free_space_size(s64* out_size, const char* path);
    Result get_total_space_size(s64* out_size, const char* path);
};
