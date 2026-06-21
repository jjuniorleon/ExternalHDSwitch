#include "proxy_file.hpp"
#include "logger.hpp"
#include <unistd.h>

ProxyFile::ProxyFile(FILE* file, bool writable)
    : m_file(file), m_writable(writable) {}

ProxyFile::~ProxyFile() {
    if (m_file) {
        fclose(m_file);
    }
}

Result ProxyFile::read(s64 offset, void* buf, s64 size, s64* out_read_size) {
    if (!m_file) return MAKERESULT(Module_Libnx, 101);
    std::lock_guard<std::mutex> lock(m_mutex);

    // Seek to the requested offset
    if (fseek(m_file, offset, SEEK_SET) != 0) {
        Logger::error("ProxyFile: Failed to seek to offset %lld for read", offset);
        return MAKERESULT(Module_Libnx, 104); // Seek error
    }

    size_t read_bytes = fread(buf, 1, size, m_file);
    *out_read_size = static_cast<s64>(read_bytes);

    return 0; // Success
}

Result ProxyFile::write(s64 offset, const void* buf, s64 size) {
    if (!m_file) return MAKERESULT(Module_Libnx, 101);
    if (!m_writable) return MAKERESULT(Module_Libnx, 105); // Write-protection / read-only error
    
    std::lock_guard<std::mutex> lock(m_mutex);

    // Seek to offset
    if (fseek(m_file, offset, SEEK_SET) != 0) {
        Logger::error("ProxyFile: Failed to seek to offset %lld for write", offset);
        return MAKERESULT(Module_Libnx, 104);
    }

    size_t written_bytes = fwrite(buf, 1, size, m_file);
    if (written_bytes < static_cast<size_t>(size)) {
        Logger::error("ProxyFile: Failed to write all bytes (wrote %zu of %lld)", written_bytes, size);
        return MAKERESULT(Module_Libnx, 102); // Write/disk-full error
    }

    return 0;
}

Result ProxyFile::flush() {
    if (!m_file) return MAKERESULT(Module_Libnx, 101);
    std::lock_guard<std::mutex> lock(m_mutex);

    if (fflush(m_file) != 0) {
        return MAKERESULT(Module_Libnx, 106); // Flush error
    }

    return 0;
}

Result ProxyFile::get_size(s64* out_size) {
    if (!m_file) return MAKERESULT(Module_Libnx, 101);
    std::lock_guard<std::mutex> lock(m_mutex);

    // Save current offset
    long current = ftell(m_file);
    
    if (fseek(m_file, 0, SEEK_END) != 0) {
        return MAKERESULT(Module_Libnx, 104);
    }

    *out_size = ftell(m_file);

    // Restore original offset
    fseek(m_file, current, SEEK_SET);

    return 0;
}

Result ProxyFile::set_size(s64 size) {
    if (!m_file) return MAKERESULT(Module_Libnx, 101);
    if (!m_writable) return MAKERESULT(Module_Libnx, 105);
    
    std::lock_guard<std::mutex> lock(m_mutex);

    int fd = fileno(m_file);
    if (ftruncate(fd, size) != 0) {
        Logger::error("ProxyFile: Failed to set file size to %lld", size);
        return MAKERESULT(Module_Libnx, 102);
    }

    return 0;
}
