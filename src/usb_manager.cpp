#include "usb_manager.hpp"
#include "logger.hpp"
#include <usbhsfs.h>
#include <chrono>

std::thread USBStorageManager::s_monitor_thread;
std::atomic<bool> USBStorageManager::s_running(false);
std::atomic<bool> USBStorageManager::s_available(false);
std::string USBStorageManager::s_root_path = "";
std::mutex USBStorageManager::s_mutex;
bool USBStorageManager::initialize() {
    s_running = true;
    s_monitor_thread = std::thread(monitor_loop);
    Logger::info("USB Storage Manager successfully initialized.");
    return true;
}

void USBStorageManager::finalize() {
    s_running = false;
    if (s_monitor_thread.joinable()) {
        s_monitor_thread.join();
    }
    usbHsFsExit();
    s_available = false;
    s_root_path = "";
    Logger::info("USB Storage Manager finalized.");
}

bool USBStorageManager::is_available() {
    return s_available;
}

std::string USBStorageManager::get_root_path() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_root_path;
}

void USBStorageManager::monitor_loop() {
    UsbHsFsDevice devices[4];

    // Check for up to 5 seconds (10 retries of 500ms)
    for (int i = 0; i < 10 && s_running; i++) {
        s32 count = usbHsFsGetMountedDeviceCount();
        if (count > 0) {
            s32 listed = usbHsFsListMountedDevices(devices, 4);
            if (listed > 0) {
                std::lock_guard<std::mutex> lock(s_mutex);
                s_root_path = std::string(devices[0].name) + "/";
                s_available = true;
                Logger::info("USB Device connected and mounted at %s. Thread exiting.", s_root_path.c_str());
                return; // Exit thread, keep USB mounted
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    // If we reached here, no USB device was detected within 5 seconds
    Logger::info("No USB device detected within timeout. Releasing USB controller.");
    std::lock_guard<std::mutex> lock(s_mutex);
    s_available = false;
    s_root_path = "";
    usbHsFsExit();
}
