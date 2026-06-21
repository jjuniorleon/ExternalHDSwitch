#include "fsp_srv_mitm.hpp"
#include "proxy_filesystem.hpp"
#include "proxy_file.hpp"
#include "proxy_directory.hpp"
#include "logger.hpp"
#include "config.hpp"
#include "usb_manager.hpp"
#include <cstring>
#include <thread>
#include <atomic>
#include <map>
#include <set>
#include <mutex>
#include <string>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <usbhsfs.h>

namespace FspMitm {
    static Service g_mitm_service;
    static Service g_real_service;
    static Service g_usb_mitm_service;
    static Service g_usb_real_service;
    static std::thread g_usb_mitm_thread;
    static bool g_initialized = false;
    static Config g_config;

    struct MitMProcessInfo {
        u64 program_id;
        u64 process_id;
    };

    struct ProxyFileEntry {
        ProxyFile* file;
        std::string path;
        Handle session;
    };

    struct ProxyDirEntry {
        ProxyDirectory* dir;
        std::string path;
        Handle session;
    };

    static std::mutex g_proxy_mutex;
    static std::map<u32, ProxyFileEntry> g_domain_files;
    static std::map<u32, ProxyDirEntry> g_domain_dirs;
    static std::set<u32> g_sd_filesystem_object_ids;

    static std::map<Handle, ProxyFileEntry> g_session_files;
    static std::map<Handle, ProxyDirEntry> g_session_dirs;
    static std::set<Handle> g_sd_filesystem_handles;

    // Atmosphere custom Service Manager extensions implemented via raw IPC
    static Result smMitmInstall(const char* service_name, Service* out_port, Service* out_real_srv) {
        u64 name_u64 = 0;
        std::strncpy((char*)&name_u64, service_name, 8);
        
        Handle handles[2] = {0};
        
        // AtmosphereInstallMitm (cmd 65000)
        Result rc = serviceDispatchIn(smGetServiceSession(), 65000, name_u64,
            .out_handle_attrs = { SfOutHandleAttr_HipcMove, SfOutHandleAttr_HipcMove },
            .out_handles = handles,
        );
        
        if (R_SUCCEEDED(rc)) {
            serviceCreate(out_port, handles[0]);
            serviceCreate(out_real_srv, handles[1]);
        }
        return rc;
    }

    static Result smMitmUninstall(const char* service_name) {
        u64 name_u64 = 0;
        std::strncpy((char*)&name_u64, service_name, 8);
        
        // AtmosphereUninstallMitm (cmd 65001)
        return serviceDispatchIn(smGetServiceSession(), 65001, name_u64);
    }

    static Result smMitmAcknowledgeSession(Service* query_srv, const char* service_name, MitMProcessInfo* out_info, Handle* out_fwd_handle) {
        u64 name_u64 = 0;
        std::strncpy((char*)&name_u64, service_name, 8);

        Handle fwd_h = 0;
        MitMProcessInfo info = {0};
        
        // AtmosphereAcknowledgeMitmSession (cmd 65003)
        Result rc = serviceDispatchInOut(query_srv, 65003, name_u64, info,
            .out_handle_attrs = { SfOutHandleAttr_HipcMove },
            .out_handles = &fwd_h,
        );

        if (R_SUCCEEDED(rc)) {
            *out_info = info;
            *out_fwd_handle = fwd_h;
        }
        return rc;
    }

    static inline void* get_pointer_descriptor_address(const u32* desc) {
        u64 low = desc[1];
        u64 high = (desc[2] >> 20) & 0xFFF;
        return (void*)(low | (high << 32));
    }

    static inline u64 get_pointer_descriptor_size(const u32* desc) {
        u64 low = desc[0];
        u64 high = desc[2] & 0xFFFF;
        return low | (high << 32);
    }

    static inline void* get_type_b_descriptor_address(const u32* desc) {
        return get_pointer_descriptor_address(desc);
    }

    static inline u64 get_type_b_descriptor_size(const u32* desc) {
        return get_pointer_descriptor_size(desc);
    }

    static inline void set_pointer_descriptor(u32* desc, const void* addr, u64 size) {
        u64 val = reinterpret_cast<u64>(addr);
        desc[0] = static_cast<u32>(size & 0xFFFFFFFF);
        desc[1] = static_cast<u32>(val & 0xFFFFFFFF);
        desc[2] = (desc[2] & 0x000F0000) | 
                  (static_cast<u32>((size >> 32) & 0xFFFF)) | 
                  (static_cast<u32>(((val >> 32) & 0xFFF) << 20));
    }

    static u32* get_pointer_descriptor(u32* tls, u32 index) {
        u32 ctrl1 = tls[1];
        u32 handle_desc_size = ctrl1 & 0x3FF;
        u32 pointer_count = (ctrl1 >> 10) & 0xF;
        if (index >= pointer_count) return nullptr;
        u32 offset = 2;
        if (handle_desc_size > 0) {
            offset += handle_desc_size;
        }
        return &tls[offset + index * 3];
    }

    static u32* get_type_b_descriptor(u32* tls, u32 index) {
        u32 ctrl1 = tls[1];
        u32 handle_desc_size = ctrl1 & 0x3FF;
        u32 pointer_a_count = (ctrl1 >> 10) & 0xF;
        u32 pointer_b_count = (ctrl1 >> 14) & 0xF;
        if (index >= pointer_b_count) return nullptr;
        u32 offset = 2;
        if (handle_desc_size > 0) {
            offset += handle_desc_size;
        }
        offset += pointer_a_count * 3;
        return &tls[offset + index * 3];
    }

    static u32* get_cmif_header(u32* tls, bool& is_domain, u32*& domain_hdr) {
        is_domain = false;
        domain_hdr = nullptr;
        u32 ctrl0 = tls[0];
        u32 ctrl1 = tls[1];
        u32 type = ctrl0 & 0xFFFF;
        if (type != 4 && type != 5) {
            return nullptr;
        }
        u32 handle_desc_size = ctrl1 & 0x3FF;
        u32 offset = 2;
        if (handle_desc_size > 0) {
            offset += handle_desc_size;
        }
        if (offset < 64 && tls[offset] == 0x49434653) { // "SFCI"
            return &tls[offset];
        } else if (offset + 4 < 64 && tls[offset + 4] == 0x49434653) {
            is_domain = true;
            domain_hdr = &tls[offset];
            return &tls[offset + 4];
        }
        return nullptr;
    }

    static u32* get_cmif_response_header(u32* tls, bool& is_domain, u32*& domain_hdr) {
        is_domain = false;
        domain_hdr = nullptr;
        u32 ctrl1 = tls[1];
        u32 handle_desc_size = ctrl1 & 0x3FF;
        u32 offset = 2;
        if (handle_desc_size > 0) {
            offset += handle_desc_size;
        }
        if (offset < 64 && tls[offset] == 0x4f434653) { // "SFCO"
            return &tls[offset];
        } else if (offset + 4 < 64 && tls[offset + 4] == 0x4f434653) {
            is_domain = true;
            domain_hdr = &tls[offset];
            return &tls[offset + 4];
        }
        return nullptr;
    }

    static Handle get_returned_handle(const u32* tls) {
        u32 ctrl0 = tls[0];
        u32 ctrl1 = tls[1];
        u32 num_move_handles = (ctrl0 >> 20) & 0xF;
        if (num_move_handles == 0) return 0;
        u32 handle_desc_size = ctrl1 & 0x3FF;
        if (handle_desc_size == 0) return 0;
        u32 desc_header = tls[2];
        u32 offset = 3;
        if (desc_header & 1) {
            offset += 2;
        }
        return tls[offset];
    }

    static std::string resolve_path(const char* path, bool& out_should_redirect) {
        out_should_redirect = false;
        if (!path) return "";
        
        std::string request_path = path;
        if (request_path.empty()) return "";
        
        if (request_path[0] != '/') {
            request_path = "/" + request_path;
        }
        
        for (const auto& mapping : g_config.mappings) {
            std::string sd_prefix = mapping.sd_path;
            
            if (request_path == sd_prefix || 
                (request_path.length() > sd_prefix.length() && 
                 request_path.compare(0, sd_prefix.length(), sd_prefix) == 0 && 
                 request_path[sd_prefix.length()] == '/')) 
            {
                if (USBStorageManager::is_available()) {
                    std::string usb_root = USBStorageManager::get_root_path();
                    std::string relative_part = request_path.substr(sd_prefix.length());
                    std::string mapped_usb = mapping.usb_path;
                    
                    if (!mapped_usb.empty() && mapped_usb[0] == '/') {
                        mapped_usb = mapped_usb.substr(1);
                    }
                    if (!relative_part.empty() && relative_part[0] == '/') {
                        relative_part = relative_part.substr(1);
                    }
                    
                    std::string resolved = usb_root + mapped_usb;
                    if (!resolved.empty() && resolved.back() != '/' && !relative_part.empty()) {
                        resolved += "/";
                    }
                    resolved += relative_part;
                    
                    out_should_redirect = true;
                    return resolved;
                } else {
                    break;
                }
            }
        }
        return "";
    }

    static void send_cmif_response(u32* tls, Result result, const void* data, size_t data_size, bool is_domain, u32 domain_object_count = 0) {
        std::memset(tls, 0, 0x100);
        
        u32 offset = 2;
        if (is_domain) {
            tls[offset] = 1 | (domain_object_count << 8);
            tls[offset + 1] = 0;
            tls[offset + 2] = 0;
            tls[offset + 3] = 0;
            offset += 4;
        }
        
        tls[offset] = 0x4f434653; // "SFCO"
        tls[offset + 1] = 0;
        tls[offset + 2] = result;
        tls[offset + 3] = 0;
        offset += 4;
        
        if (data && data_size > 0) {
            std::memcpy(&tls[offset], data, data_size);
            offset += (data_size + 3) / 4;
        }
        
        tls[0] = 0;
        tls[1] = offset - 2;
    }

    static void session_relay_thread(Handle client, Handle server) {
        Result rc = 0;
        s32 out_index = 0;
        Handle reply_target = 0;
        u32* tls = reinterpret_cast<u32*>(armGetTls());

        std::set<u32> local_domain_objects;

        while (g_initialized) {
            rc = svcReplyAndReceive(&out_index, &client, 1, reply_target, -1ULL);
            
            if (rc == 0xf601 || rc == 0xf201 || rc == 0xf801) {
                break;
            }
            if (R_FAILED(rc)) {
                break;
            }

            bool is_domain = false;
            u32* dom_hdr = nullptr;
            u32* cmif = get_cmif_header(tls, is_domain, dom_hdr);
            
            bool local_handled = false;
            Result local_result = 0;

            if (cmif) {
                u32 cmd_id = cmif[2];
                u32 target_object_id = is_domain ? dom_hdr[1] : 0;
                
                if (is_domain && dom_hdr[0] == 2) { // CloseVirtualHandle
                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                    if (g_domain_files.count(target_object_id)) {
                        delete g_domain_files[target_object_id].file;
                        g_domain_files.erase(target_object_id);
                        Logger::info("Closed domain File Object ID: %u", target_object_id);
                    } else if (g_domain_dirs.count(target_object_id)) {
                        delete g_domain_dirs[target_object_id].dir;
                        g_domain_dirs.erase(target_object_id);
                        Logger::info("Closed domain Directory Object ID: %u", target_object_id);
                    }
                    g_sd_filesystem_object_ids.erase(target_object_id);
                    local_domain_objects.erase(target_object_id);
                }
                
                bool is_proxy_file = false;
                ProxyFileEntry file_entry;
                {
                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                    if (is_domain) {
                        if (g_domain_files.count(target_object_id)) {
                            is_proxy_file = true;
                            file_entry = g_domain_files[target_object_id];
                        }
                    } else {
                        if (g_session_files.count(client)) {
                            is_proxy_file = true;
                            file_entry = g_session_files[client];
                        }
                    }
                }
                
                bool is_proxy_dir = false;
                ProxyDirEntry dir_entry;
                {
                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                    if (is_domain) {
                        if (g_domain_dirs.count(target_object_id)) {
                            is_proxy_dir = true;
                            dir_entry = g_domain_dirs[target_object_id];
                        }
                    } else {
                        if (g_session_dirs.count(client)) {
                            is_proxy_dir = true;
                            dir_entry = g_session_dirs[client];
                        }
                    }
                }

                bool is_sd_fs = false;
                {
                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                    if (is_domain) {
                        is_sd_fs = g_sd_filesystem_object_ids.count(target_object_id) > 0;
                    } else {
                        is_sd_fs = g_sd_filesystem_handles.count(client) > 0;
                    }
                }

                if (is_proxy_file) {
                    local_handled = true;
                    if (cmd_id == 0) { // Read
                        u64 offset = *reinterpret_cast<const u64*>(&cmif[6]);
                        u64 size = *reinterpret_cast<const u64*>(&cmif[8]);
                        u32* desc_b = get_type_b_descriptor(tls, 0);
                        if (desc_b) {
                            void* addr = get_type_b_descriptor_address(desc_b);
                            u64 max_size = get_type_b_descriptor_size(desc_b);
                            if (size > max_size) size = max_size;
                            s64 read_size = 0;
                            local_result = file_entry.file->read(offset, addr, size, &read_size);
                            if (R_SUCCEEDED(local_result)) {
                                send_cmif_response(tls, 0, &read_size, sizeof(read_size), is_domain);
                            } else {
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            }
                        } else {
                            send_cmif_response(tls, 0x202, nullptr, 0, is_domain);
                        }
                    } else if (cmd_id == 1) { // Write
                        u64 offset = *reinterpret_cast<const u64*>(&cmif[6]);
                        u64 size = *reinterpret_cast<const u64*>(&cmif[8]);
                        u32* desc_a = get_pointer_descriptor(tls, 0);
                        if (desc_a) {
                            const void* addr = get_pointer_descriptor_address(desc_a);
                            u64 max_size = get_pointer_descriptor_size(desc_a);
                            if (size > max_size) size = max_size;
                            local_result = file_entry.file->write(offset, addr, size);
                            send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                        } else {
                            send_cmif_response(tls, 0x202, nullptr, 0, is_domain);
                        }
                    } else if (cmd_id == 2) { // Flush
                        local_result = file_entry.file->flush();
                        send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                    } else if (cmd_id == 3) { // SetSize
                        u64 size = *reinterpret_cast<const u64*>(&cmif[4]);
                        local_result = file_entry.file->set_size(size);
                        send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                    } else if (cmd_id == 4) { // GetSize
                        s64 size = 0;
                        local_result = file_entry.file->get_size(&size);
                        if (R_SUCCEEDED(local_result)) {
                            send_cmif_response(tls, 0, &size, sizeof(size), is_domain);
                        } else {
                            send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                        }
                    } else {
                        local_result = MAKERESULT(2, 1);
                        send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                    }
                } else if (is_proxy_dir) {
                    local_handled = true;
                    if (cmd_id == 0) { // Read
                        u32* desc_b = get_type_b_descriptor(tls, 0);
                        if (desc_b) {
                            void* addr = get_type_b_descriptor_address(desc_b);
                            u64 max_bytes = get_type_b_descriptor_size(desc_b);
                            s64 max_entries = max_bytes / sizeof(FsDirectoryEntry);
                            s64 read_count = 0;
                            local_result = dir_entry.dir->read(static_cast<FsDirectoryEntry*>(addr), max_entries, &read_count);
                            if (R_SUCCEEDED(local_result)) {
                                send_cmif_response(tls, 0, &read_count, sizeof(read_count), is_domain);
                            } else {
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            }
                        } else {
                            send_cmif_response(tls, 0x202, nullptr, 0, is_domain);
                        }
                    } else if (cmd_id == 1) { // GetEntryCount
                        s64 count = 0;
                        local_result = dir_entry.dir->get_entry_count(&count);
                        if (R_SUCCEEDED(local_result)) {
                            send_cmif_response(tls, 0, &count, sizeof(count), is_domain);
                        } else {
                            send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                        }
                    } else {
                        local_result = MAKERESULT(2, 1);
                        send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                    }
                } else if (is_sd_fs) {
                    u32* path_desc = get_pointer_descriptor(tls, 0);
                    std::string usb_resolved_path = "";
                    bool should_redirect_cmd = false;
                    
                    if (path_desc) {
                        const char* path_ptr = static_cast<const char*>(get_pointer_descriptor_address(path_desc));
                        u64 path_len = get_pointer_descriptor_size(path_desc);
                        std::string path_str(path_ptr, strnlen(path_ptr, path_len));
                        usb_resolved_path = resolve_path(path_str.c_str(), should_redirect_cmd);
                    }
                    
                    if (should_redirect_cmd) {
                        if (cmd_id == 8 || cmd_id == 9) { // OpenFile or OpenDirectory
                            static char dummy_file[1024] = "sdmc:/config/usbredir/dummy.bin";
                            static char dummy_dir[1024] = "sdmc:/config/usbredir/logs";
                            char* dummy_path = (cmd_id == 8) ? dummy_file : dummy_dir;
                            
                            u64 orig_size = get_pointer_descriptor_size(path_desc);
                            set_pointer_descriptor(path_desc, dummy_path, orig_size);
                            
                            rc = svcSendSyncRequest(server);
                            
                            if (R_SUCCEEDED(rc)) {
                                bool resp_is_domain = false;
                                u32* resp_dom_hdr = nullptr;
                                u32* resp_cmif = get_cmif_response_header(tls, resp_is_domain, resp_dom_hdr);
                                
                                if (resp_cmif && resp_cmif[2] == 0) {
                                    if (resp_is_domain) {
                                        u32 new_obj_id = resp_cmif[4];
                                        if (cmd_id == 8) {
                                            u32 mode = cmif[4];
                                            const char* fopen_mode = "rb";
                                            if (mode & FsOpenMode_Write) {
                                                fopen_mode = (mode & FsOpenMode_Read) ? "rb+" : "wb";
                                            }
                                            FILE* f = fopen(usb_resolved_path.c_str(), fopen_mode);
                                            if (!f && (mode & FsOpenMode_Write)) {
                                                f = fopen(usb_resolved_path.c_str(), "wb+");
                                            }
                                            if (f) {
                                                ProxyFile* pf = new ProxyFile(f, (mode & FsOpenMode_Write) != 0);
                                                std::lock_guard<std::mutex> lock(g_proxy_mutex);
                                                g_domain_files[new_obj_id] = {pf, usb_resolved_path, client};
                                                local_domain_objects.insert(new_obj_id);
                                                Logger::info("Created proxy domain File (Object ID: %u) for %s", new_obj_id, usb_resolved_path.c_str());
                                            } else {
                                                Logger::error("Failed to open USB file: %s", usb_resolved_path.c_str());
                                                resp_cmif[2] = 0x202;
                                            }
                                        } else {
                                            DIR* d = opendir(usb_resolved_path.c_str());
                                            if (d) {
                                                ProxyDirectory* pd = new ProxyDirectory(d, usb_resolved_path);
                                                std::lock_guard<std::mutex> lock(g_proxy_mutex);
                                                g_domain_dirs[new_obj_id] = {pd, usb_resolved_path, client};
                                                local_domain_objects.insert(new_obj_id);
                                                Logger::info("Created proxy domain Directory (Object ID: %u) for %s", new_obj_id, usb_resolved_path.c_str());
                                            } else {
                                                Logger::error("Failed to open USB directory: %s", usb_resolved_path.c_str());
                                                resp_cmif[2] = 0x202;
                                            }
                                        }
                                    } else {
                                        Handle real_handle = get_returned_handle(tls);
                                        if (real_handle) {
                                            Handle our_server = 0, our_client = 0;
                                            svcCreateSession(&our_server, &our_client, 0, 0);
                                            u32 desc_header = tls[2];
                                            u32 h_offset = 3;
                                            if (desc_header & 1) h_offset += 2;
                                            tls[h_offset] = our_client;
                                            
                                            if (cmd_id == 8) {
                                                u32 mode = cmif[4];
                                                const char* fopen_mode = "rb";
                                                if (mode & FsOpenMode_Write) {
                                                    fopen_mode = (mode & FsOpenMode_Read) ? "rb+" : "wb";
                                                }
                                                FILE* f = fopen(usb_resolved_path.c_str(), fopen_mode);
                                                if (!f && (mode & FsOpenMode_Write)) {
                                                    f = fopen(usb_resolved_path.c_str(), "wb+");
                                                }
                                                if (f) {
                                                    ProxyFile* pf = new ProxyFile(f, (mode & FsOpenMode_Write) != 0);
                                                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                                                    g_session_files[our_server] = {pf, usb_resolved_path, client};
                                                    Logger::info("Created proxy session File (Handle: 0x%x) for %s", our_client, usb_resolved_path.c_str());
                                                } else {
                                                    Logger::error("Failed to open USB file: %s", usb_resolved_path.c_str());
                                                    resp_cmif[2] = 0x202;
                                                }
                                            } else {
                                                DIR* d = opendir(usb_resolved_path.c_str());
                                                if (d) {
                                                    ProxyDirectory* pd = new ProxyDirectory(d, usb_resolved_path);
                                                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                                                    g_session_dirs[our_server] = {pd, usb_resolved_path, client};
                                                    Logger::info("Created proxy session Directory (Handle: 0x%x) for %s", our_client, usb_resolved_path.c_str());
                                                } else {
                                                    Logger::error("Failed to open USB directory: %s", usb_resolved_path.c_str());
                                                    resp_cmif[2] = 0x202;
                                                }
                                            }
                                            std::thread(session_relay_thread, our_server, real_handle).detach();
                                        }
                                    }
                                }
                            }
                            local_handled = true;
                        } else {
                            local_handled = true;
                            if (cmd_id == 0) { // CreateFile
                                u64 size = *reinterpret_cast<const u64*>(&cmif[4]);
                                u32 flags = cmif[6];
                                FILE* f = fopen(usb_resolved_path.c_str(), "wb");
                                if (f) {
                                    if (size > 0) ftruncate(fileno(f), size);
                                    fclose(f);
                                    local_result = 0;
                                } else {
                                    local_result = 0x202;
                                }
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            } else if (cmd_id == 1) { // DeleteFile
                                if (unlink(usb_resolved_path.c_str()) == 0) {
                                    local_result = 0;
                                } else {
                                    local_result = 0x202;
                                }
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            } else if (cmd_id == 2) { // CreateDirectory
                                if (mkdir(usb_resolved_path.c_str(), 0777) == 0) {
                                    local_result = 0;
                                } else {
                                    local_result = 0x202;
                                }
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            } else if (cmd_id == 3) { // DeleteDirectory
                                if (rmdir(usb_resolved_path.c_str()) == 0) {
                                    local_result = 0;
                                } else {
                                    local_result = 0x202;
                                }
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            } else if (cmd_id == 7) { // GetEntryType
                                struct stat st;
                                u32 entry_type = 0;
                                if (stat(usb_resolved_path.c_str(), &st) == 0) {
                                    entry_type = S_ISDIR(st.st_mode) ? 2 : 1;
                                    local_result = 0;
                                    send_cmif_response(tls, local_result, &entry_type, sizeof(entry_type), is_domain);
                                } else {
                                    local_result = 0x202;
                                    send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                                }
                            } else {
                                local_result = MAKERESULT(2, 1);
                                send_cmif_response(tls, local_result, nullptr, 0, is_domain);
                            }
                        }
                    }
                } else if (cmd_id == 18) { // OpenSdCardFileSystem
                    rc = svcSendSyncRequest(server);
                    if (R_SUCCEEDED(rc)) {
                        bool resp_is_domain = false;
                        u32* resp_dom_hdr = nullptr;
                        u32* resp_cmif = get_cmif_response_header(tls, resp_is_domain, resp_dom_hdr);
                        
                        if (resp_cmif && resp_cmif[2] == 0) {
                            if (resp_is_domain) {
                                u32 new_obj_id = resp_cmif[4];
                                std::lock_guard<std::mutex> lock(g_proxy_mutex);
                                g_sd_filesystem_object_ids.insert(new_obj_id);
                                local_domain_objects.insert(new_obj_id);
                                Logger::info("Intercepted OpenSdCardFileSystem! Registered domain Object ID: %u", new_obj_id);
                            } else {
                                Handle real_handle = get_returned_handle(tls);
                                if (real_handle) {
                                    Handle our_server = 0, our_client = 0;
                                    svcCreateSession(&our_server, &our_client, 0, 0);
                                    u32 desc_header = tls[2];
                                    u32 h_offset = 3;
                                    if (desc_header & 1) h_offset += 2;
                                    tls[h_offset] = our_client;
                                    
                                    std::lock_guard<std::mutex> lock(g_proxy_mutex);
                                    g_sd_filesystem_handles.insert(our_server);
                                    Logger::info("Intercepted OpenSdCardFileSystem! Registered session client Handle: 0x%x", our_client);
                                    
                                    std::thread(session_relay_thread, our_server, real_handle).detach();
                                }
                            }
                        }
                    }
                    local_handled = true;
                }
            }

            if (!local_handled) {
                rc = svcSendSyncRequest(server);
                if (R_FAILED(rc)) {
                    break;
                }
            }

            reply_target = client;
        }

        Logger::info("Relay thread exiting for session client Handle: 0x%x", client);
        
        std::lock_guard<std::mutex> lock(g_proxy_mutex);
        
        if (g_session_files.count(client)) {
            delete g_session_files[client].file;
            g_session_files.erase(client);
        }
        if (g_session_dirs.count(client)) {
            delete g_session_dirs[client].dir;
            g_session_dirs.erase(client);
        }
        g_sd_filesystem_handles.erase(client);

        for (u32 obj_id : local_domain_objects) {
            if (g_domain_files.count(obj_id)) {
                delete g_domain_files[obj_id].file;
                g_domain_files.erase(obj_id);
            }
            if (g_domain_dirs.count(obj_id)) {
                delete g_domain_dirs[obj_id].dir;
                g_domain_dirs.erase(obj_id);
            }
            g_sd_filesystem_object_ids.erase(obj_id);
        }

        svcCloseHandle(client);
        svcCloseHandle(server);
    }

    static std::atomic<int> g_usb_client_count(0);
    static std::mutex g_usb_claim_mutex;

    static void release_usb_ownership() {
        std::lock_guard<std::mutex> lock(g_usb_claim_mutex);
        Logger::info("Releasing USB ownership (active clients: %d)...", g_usb_client_count.load());
        USBStorageManager::finalize();
    }

    static void reclaim_usb_ownership() {
        std::lock_guard<std::mutex> lock(g_usb_claim_mutex);
        Logger::info("Reclaiming USB ownership...");
        Result rc = usbHsFsInitialize(0);
        if (R_SUCCEEDED(rc)) {
            USBStorageManager::initialize();
        } else {
            Logger::error("Failed to re-initialize libusbhsfs: 0x%x", rc);
        }
    }

    static void usb_relay_thread(Handle client, Handle server) {
        if (g_usb_client_count.fetch_add(1) == 0) {
            release_usb_ownership();
        }

        Logger::info("Started usb:hs relay thread (client handle: 0x%x, server handle: 0x%x)", client, server);

        Result rc = 0;
        s32 out_index = 0;
        Handle reply_target = 0;
        u32* tls = reinterpret_cast<u32*>(armGetTls());

        while (g_initialized) {
            rc = svcReplyAndReceive(&out_index, &client, 1, reply_target, -1ULL);
            
            if (rc == 0xf601 || rc == 0xf201 || rc == 0xf801) {
                break;
            }
            if (R_FAILED(rc)) {
                break;
            }

            rc = svcSendSyncRequest(server);
            if (R_FAILED(rc)) {
                break;
            }

            reply_target = client;
        }

        svcCloseHandle(client);
        svcCloseHandle(server);

        Logger::info("usb:hs relay thread exiting");

        if (g_usb_client_count.fetch_sub(1) == 1) {
            reclaim_usb_ownership();
        }
    }

    static void usb_mitm_loop() {
        while (g_initialized) {
            Handle client_session_handle = 0;
            Result rc = svcAcceptSession(&client_session_handle, g_usb_mitm_service.own_handle);
            if (R_SUCCEEDED(rc)) {
                MitMProcessInfo client_info = {0};
                Handle fwd_handle = 0;
                rc = smMitmAcknowledgeSession(&g_usb_real_service, "usb:hs", &client_info, &fwd_handle);
                if (R_SUCCEEDED(rc)) {
                    Logger::info("Intercepted usb:hs connection from program 0x%016llx", client_info.program_id);
                    std::thread(usb_relay_thread, client_session_handle, fwd_handle).detach();
                } else {
                    Logger::error("Failed to acknowledge usb:hs MitM session: 0x%x", rc);
                    svcCloseHandle(client_session_handle);
                }
            } else {
                svcSleepThread(100000000ULL); // 100ms
            }
        }
    }

    Result initialize() {
        if (g_initialized) return 0;

        g_config.load("sdmc:/config/usbredir/config.ini");
        
        Logger::initialize(g_config.log_level, "sdmc:/config/usbredir/logs/log.txt");
        Logger::info("Initializing fsp-srv MitM hook...");

        FILE* dummy = fopen("sdmc:/config/usbredir/dummy.bin", "rb");
        if (!dummy) {
            dummy = fopen("sdmc:/config/usbredir/dummy.bin", "wb");
            if (dummy) {
                Logger::info("Created dummy file at sdmc:/config/usbredir/dummy.bin");
                fclose(dummy);
            } else {
                Logger::error("Failed to create dummy file at sdmc:/config/usbredir/dummy.bin");
            }
        } else {
            fclose(dummy);
        }

        if (!g_config.enable_mitm) {
            Logger::info("MitM service hook is disabled in config.ini. Skipping installation.");
            g_initialized = true;
            return 0;
        }

        Result rc = smMitmInstall("fsp-srv", &g_mitm_service, &g_real_service);
        if (R_FAILED(rc)) {
            Logger::error("Failed to install MitM for fsp-srv: 0x%x", rc);
            return rc;
        }

        /*
        rc = smMitmInstall("usb:hs", &g_usb_mitm_service, &g_usb_real_service);
        if (R_SUCCEEDED(rc)) {
            Logger::info("usb:hs MitM hook installed successfully.");
            g_initialized = true;
            g_usb_mitm_thread = std::thread(usb_mitm_loop);
        } else {
            Logger::error("Failed to install MitM for usb:hs: 0x%x", rc);
            smMitmUninstall("fsp-srv");
            serviceClose(&g_mitm_service);
            serviceClose(&g_real_service);
            return rc;
        }
        */

        g_initialized = true;
        Logger::info("fsp-srv MitM hook installed successfully.");
        return 0;
    }

    void finalize() {
        if (!g_initialized) return;
        
        if (g_config.enable_mitm) {
            smMitmUninstall("fsp-srv");
            serviceClose(&g_mitm_service);
            serviceClose(&g_real_service);
            
            smMitmUninstall("usb:hs");
            serviceClose(&g_usb_mitm_service);
            serviceClose(&g_usb_real_service);
        }
        
        g_initialized = false;
        
        if (g_usb_mitm_thread.joinable()) {
            g_usb_mitm_thread.join();
        }
        
        Logger::info("fsp-srv MitM hook finalized.");
        Logger::finalize();
    }

    void handle_mitm_sessions() {
        if (!g_initialized) return;

        if (!g_config.enable_mitm) {
            while (g_initialized) {
                svcSleepThread(1000000000ULL);
            }
            return;
        }

        while (g_initialized) {
            Handle client_session_handle = 0;
            Result rc = svcAcceptSession(&client_session_handle, g_mitm_service.own_handle);
            if (R_SUCCEEDED(rc)) {
                MitMProcessInfo client_info = {0};
                Handle fwd_handle = 0;

                rc = smMitmAcknowledgeSession(&g_real_service, "fsp-srv", &client_info, &fwd_handle);
                if (R_SUCCEEDED(rc)) {
                    Logger::info("Intercepted fsp-srv connection: Program ID 0x%016llx (Process ID %lld)", 
                                 client_info.program_id, client_info.process_id);
                    
                    std::thread(session_relay_thread, client_session_handle, fwd_handle).detach();
                } else {
                    Logger::error("Failed to acknowledge MitM session: 0x%x", rc);
                    svcCloseHandle(client_session_handle);
                }
            }
        }
    }

    bool is_initialized() {
        return g_initialized;
    }
}

