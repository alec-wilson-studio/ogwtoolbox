#pragma once
// OpenGW Toolbox: the loopback guard. Kept free of Windows and GWCA so opengw/tests/guard_test.cpp runs natively.
// Toolbox runs only while this GW client talks to our own server on this machine. GW's auth and game servers are on TCP 6112,
// live and OpenTyria alike. Three outcomes, kept apart (the lead, 11-09):
//   Unreadable   the TCP table could not be read                       -> Toolbox terminates (fail closed)
//   Remote6112   an established 6112 connection off 127.0.0.0/8        -> Toolbox terminates, and the latch keeps it so
//   No6112       no established 6112 connection (before the game connects, a zone change) -> inert, keep checking
//   Loopback6112 at least one established 6112 connection, all on 127/8 -> on
// Other ports are not looked at. What it cannot tell: a live session relayed through a loopback proxy would pass; and it reads
// IPv4 rows only, so a non-loopback 6112 connection over IPv6 is unseen (alone it reads No6112, inert; beside our loopback IPv4
// one it would read Loopback6112). Live GW is IPv4. Bundle-only install (its own DLL name and settings folder) is the first
// layer; this is the second.
#include <cstdint>
#include <optional>
#include <vector>

namespace OpenGWGuard {
    constexpr uint16_t GW_PORT = 6112;
    constexpr uint64_t RECHECK_MS = 2000;

    struct Conn {
        uint32_t remote_ip;   // host order: 127.0.0.1 is 0x7F000001
        uint16_t remote_port; // host order
        bool established;
    };

    enum class Outcome { Unreadable, Remote6112, No6112, Loopback6112 };
    enum class Action { Terminate, Inert, On };

    inline bool IsLoopback(const uint32_t ip) { return (ip >> 24) == 127; }

    struct Latch {
        bool seen_remote = false; // a non-loopback game connection was seen: Remote6112 for the rest of the session
    };

    // conns is nullopt when the table could not be read.
    inline Outcome Classify(const std::optional<std::vector<Conn>>& conns, Latch& latch)
    {
        if (!conns) {
            return Outcome::Unreadable;
        }
        bool loopback = false;
        for (const auto& c : *conns) {
            if (!c.established || c.remote_port != GW_PORT) {
                continue;
            }
            if (IsLoopback(c.remote_ip)) {
                loopback = true;
            }
            else {
                latch.seen_remote = true;
            }
        }
        if (latch.seen_remote) {
            return Outcome::Remote6112;
        }
        return loopback ? Outcome::Loopback6112 : Outcome::No6112;
    }

    constexpr Action ActionFor(const Outcome o)
    {
        switch (o) {
            case Outcome::Loopback6112:
                return Action::On;
            case Outcome::No6112:
                return Action::Inert;
            default:
                return Action::Terminate;
        }
    }

    constexpr const char* Name(const Outcome o)
    {
        switch (o) {
            case Outcome::Unreadable:
                return "UNREADABLE";
            case Outcome::Remote6112:
                return "REMOTE_6112";
            case Outcome::No6112:
                return "NO_6112";
            default:
                return "LOOPBACK_6112";
        }
    }

    // The re-read cadence, on a millisecond clock: due at the first call, then every RECHECK_MS.
    struct Every {
        uint64_t every_ms = RECHECK_MS;
        std::optional<uint64_t> last_ms;
        bool Due(const uint64_t now_ms)
        {
            if (last_ms && now_ms - *last_ms < every_ms) return false;
            last_ms = now_ms;
            return true;
        }
    };
}
