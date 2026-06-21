#pragma once

#include <switch.h>
#include <cstdio>
#include <mutex>

class ProxyFile {
private:
    FILE* m_file;
    std::mutex m_mutex;
    bool m_writable;

public:
    ProxyFile(FILE* file, bool writable);
    ~ProxyFile();

    Result read(s64 offset, void* buf, s64 size, s64* out_read_size);
    Result write(s64 offset, const void* buf, s64 size);
    Result flush();
    Result get_size(s64* out_size);
    Result set_size(s64 size);
};
