#pragma once
// OpenGW Toolbox: the loopback guard's hooks into GWToolbox (see Guard.h for the three outcomes).
namespace OpenGWGuard {
    // First thing in UpdateInitialising: read once and log the outcome. false = it terminated Toolbox (stop initialising).
    bool Startup();
    // Every frame in Draw: re-reads every RECHECK_MS. false = it terminated Toolbox this frame.
    bool Tick();
    // The last read was Loopback6112. Anything else keeps Toolbox disabled (inert): no window, no hotkey, no hooks.
    bool IsOn();
    // Read now, whatever the cadence, and say IsOn(): right before the controls act (it may terminate, as Tick does).
    bool Recheck();
    // The guard terminated Toolbox: the terminate path saves nothing (saving re-initialises modules and writes the settings).
    bool Closed();
    // Logs "OpenGW thread: <where> on thread <id>" the first time (logged: the caller's own flag), so a take shows the threads.
    void LogThreadOnce(const char* where, bool& logged);
}
