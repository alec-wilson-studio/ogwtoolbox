#include "stdafx.h"

#include <mutex>

#include <GWToolbox.h>
#include <Logger.h>

#include "GuardWin.h"
#include "OpenGWGuard.h"

namespace {
    // Tick runs in Draw, Recheck in Update (the game thread callback): one lock over the guard's state, whether or not GW runs
    // them on one thread (each entry point logs its thread id once, so a take shows which).
    std::mutex state_mutex;
    OpenGWGuard::Latch latch;
    OpenGWGuard::Every every;
    std::optional<OpenGWGuard::Outcome> last;
    bool closed = false;

    // Reads the table, logs the outcome when it changes (log.txt is buffered, so flush), and terminates Toolbox on a Terminate outcome.
    // The lock covers the state only: decided under it, then released before any log or Toolbox call (opengw/tests/sourcecheck.py pins it).
    bool Check()
    {
        unsigned long result = 0;
        const auto conns = OpenGWGuard::OwnConnections(result); // the OS table read, no shared state
        OpenGWGuard::Outcome outcome;
        bool changed;
        bool terminate;
        {
            std::lock_guard lock(state_mutex);
            outcome = OpenGWGuard::Classify(conns, latch);
            changed = outcome != last;
            last = outcome;
            terminate = OpenGWGuard::ActionFor(outcome) == OpenGWGuard::Action::Terminate;
            if (terminate) closed = true;
        }
        if (changed) {
            Log::Log("OpenGW guard: %s (call result %lu, %d own rows)\n", OpenGWGuard::Name(outcome), result, conns ? static_cast<int>(conns->size()) : -1);
            Log::FlushFile();
        }
        if (!terminate) {
            return true;
        }
        Log::Error("OpenGW guard: %s, Toolbox is closing (it runs only against our own server on 127.0.0.1)", OpenGWGuard::Name(outcome));
        Log::FlushFile();
        GWToolbox::SignalTerminate();
        return false;
    }
}

void OpenGWGuard::LogThreadOnce(const char* where, bool& logged)
{
    if (logged) return;
    logged = true;
    Log::Log("OpenGW thread: %s on thread %lu\n", where, GetCurrentThreadId());
}

bool OpenGWGuard::Startup()
{
    static bool logged = false;
    LogThreadOnce("guard Startup (UpdateInitialising)", logged);
    {
        std::lock_guard lock(state_mutex);
        every.Due(GetTickCount64());
    }
    return Check();
}

bool OpenGWGuard::Tick()
{
    static bool logged = false;
    LogThreadOnce("guard Tick (Draw)", logged);
    {
        std::lock_guard lock(state_mutex);
        if (!every.Due(GetTickCount64())) {
            return true;
        }
    }
    return Check();
}

bool OpenGWGuard::IsOn()
{
    std::lock_guard lock(state_mutex);
    return last && ActionFor(*last) == Action::On;
}

bool OpenGWGuard::Recheck()
{
    static bool logged = false;
    LogThreadOnce("guard Recheck (Update)", logged);
    return Check() && IsOn();
}

bool OpenGWGuard::Closed()
{
    std::lock_guard lock(state_mutex);
    return closed;
}
