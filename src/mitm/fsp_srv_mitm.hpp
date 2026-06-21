#pragma once

#include <switch.h>

namespace FspMitm {
    // Install the fsp-srv MitM service hook
    Result initialize();
    
    // Cleanup and uninstall the hook
    void finalize();

    // The dispatch loop for managing intercepted sessions
    void handle_mitm_sessions();

    // Check if initialization is complete
    bool is_initialized();
}
