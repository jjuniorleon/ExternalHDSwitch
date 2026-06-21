#include <switch.h>
#include <usbhsfs.h>
#include "logger.hpp"
#include "usb_manager.hpp"
#include "mitm/fsp_srv_mitm.hpp"

extern "C" {
    // Set applet type to None to designate this process as a background sysmodule
    u32 __nx_applet_type = AppletType_None;

    // Configure number of FS sessions
    u32 __nx_fs_num_sessions = 4;

    // Allocate heap statically inside the .bss segment (8MB)
    alignas(16) static u8 g_sysmodule_heap[8 * 1024 * 1024];

    // Override the weak __libnx_initheap to assign our static heap
    void __libnx_initheap(void) {
        extern void* fake_heap_start;
        extern void* fake_heap_end;

        fake_heap_start = g_sysmodule_heap;
        fake_heap_end   = g_sysmodule_heap + sizeof(g_sysmodule_heap);
    }

    // Override __appInit to initialize only the services we need and have permission for
    void __appInit(void) {
        Result rc = smInitialize();
        if (R_FAILED(rc)) {
            diagAbortWithResult(rc);
        }
    }

    // Override __appExit to clean up services
    void __appExit(void) {
        fsExit();
        smExit();
    }
}

int main(int argc, char **argv) {
    // Sleep for 10 seconds at startup to let Atmosphere and system services load
    svcSleepThread(10000000000ULL); // 10 seconds

    // Initialize fs service with retries
    Result rc = -1;
    for (int retry = 0; retry < 30; retry++) {
        rc = fsInitialize();
        if (R_SUCCEEDED(rc)) {
            break;
        }
        svcSleepThread(1000000000ULL); // 1 second
    }
    if (R_FAILED(rc)) {
        return -1;
    }

    // Mount SD Card with retries
    for (int retry = 0; retry < 30; retry++) {
        rc = fsdevMountSdmc();
        if (R_SUCCEEDED(rc)) {
            break;
        }
        svcSleepThread(1000000000ULL); // 1 second
    }
    if (R_FAILED(rc)) {
        fsExit();
        return -1;
    }

    // Initialize FspMitm (loads config and sets up Logger)
    FspMitm::initialize();
    Logger::info("sys-usbredir daemon: SD card successfully mounted.");

    // Initialize USB High-Speed library
    rc = usbHsFsInitialize(0);
    if (R_SUCCEEDED(rc)) {
        Logger::info("sys-usbredir daemon: USB High-Speed service successfully initialized.");
        USBStorageManager::initialize();
    } else {
        Logger::error("Failed to initialize libusbhsfs: 0x%x", rc);
    }

    Logger::info("sys-usbredir daemon: entering main session loop.");

    // Run the service interception loop
    FspMitm::handle_mitm_sessions();

    // Cleanup when stopping (unreachable under normal operation)
    FspMitm::finalize();
    USBStorageManager::finalize();
    fsdevUnmountDevice("sdmc");
    fsExit();

    return 0;
}
