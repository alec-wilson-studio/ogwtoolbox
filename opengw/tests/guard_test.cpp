// OpenGW Toolbox: native test of the loopback guard's three outcomes (no game, no Windows). Run by opengw/tests/run.sh:
// c++ -std=c++23 -Wall -I../../GWToolboxdll guard_test.cpp -o guard_test && ./guard_test
// The pause-clock cases of the CP2.1 plugin's guard_test come back with the controls module (milestone step 2).
#include "OpenGW/Guard.h"
#include <cstdio>

using namespace OpenGWGuard;

static int fails = 0;
static void ok(const char* what, const bool cond)
{
    std::printf("%s %s\n", cond ? "ok  " : "FAIL", what);
    fails += !cond;
}

static Outcome Read(const std::vector<Conn>& conns)
{
    Latch l;
    return Classify(conns, l);
}

int main()
{
    constexpr uint32_t LO = 0x7F000001, LO2 = 0x7F000002, LAN = 0xC0A80105, NET = 0x22C3A1F0; // 127.0.0.1, 127.0.0.2, 192.168.1.5, 34.195.161.240

    // The three outcomes, one test each, and what each does.
    {
        Latch l;
        const auto o = Classify(std::nullopt, l);
        ok("UNREADABLE: the table could not be read -> terminate (fail closed)", o == Outcome::Unreadable && ActionFor(o) == Action::Terminate);
    }
    {
        const auto o = Read({{NET, 6112, true}});
        ok("REMOTE_6112: a live server on 6112 -> terminate", o == Outcome::Remote6112 && ActionFor(o) == Action::Terminate);
    }
    {
        const auto o = Read({});
        ok("NO_6112: no connection yet (a launch before the game connects, a zone change) -> inert, not terminate",
           o == Outcome::No6112 && ActionFor(o) == Action::Inert);
    }
    {
        const auto o = Read({{LO, 6112, true}});
        ok("LOOPBACK_6112: our server on 127.0.0.1:6112 -> on", o == Outcome::Loopback6112 && ActionFor(o) == Action::On);
    }

    // The plugin's guard cases, as outcomes.
    ok("any 127/8 address is loopback: on", Read({{LO2, 6112, true}}) == Outcome::Loopback6112);
    ok("a LAN server on 6112: REMOTE_6112", Read({{LAN, 6112, true}}) == Outcome::Remote6112);
    ok("loopback and live 6112 together: REMOTE_6112", Read({{LO, 6112, true}, {NET, 6112, true}}) == Outcome::Remote6112);
    ok("a non-6112 port beside our server (443): on", Read({{LO, 6112, true}, {NET, 443, true}}) == Outcome::Loopback6112);
    ok("loopback, not the game port (the logic's 6620): NO_6112 (inert)", Read({{LO, 6620, true}}) == Outcome::No6112);
    ok("loopback 6112 not yet established: NO_6112 (inert)", Read({{LO, 6112, false}}) == Outcome::No6112);
    ok("a live 6112 row not established: NO_6112 (only established rows count)", Read({{NET, 6112, false}}) == Outcome::No6112);
    {
        Latch l;
        Classify(std::vector<Conn>{{NET, 6112, true}}, l);
        ok("the latch: a live server once, then our server: still REMOTE_6112", Classify(std::vector<Conn>{{LO, 6112, true}}, l) == Outcome::Remote6112);
        ok("the latch: a live server once, then no connection: still REMOTE_6112", Classify(std::vector<Conn>{}, l) == Outcome::Remote6112);
    }
    {
        Latch l;
        Classify(std::vector<Conn>{}, l);
        ok("no latch from NO_6112: inert, then our server: on", Classify(std::vector<Conn>{{LO, 6112, true}}, l) == Outcome::Loopback6112);
        Classify(std::nullopt, l);
        ok("no latch from UNREADABLE (Toolbox is already terminating; the latch is for REMOTE only)", !l.seen_remote);
    }

    // The re-read cadence on Draw's millisecond clock: 3 s of 16 ms frames -> at 0, 2000 ms: 2 reads.
    {
        Every every;
        int reads = 0;
        for (uint64_t t = 1000; t < 4000; t += 16) reads += every.Due(t);
        ok("the guard re-reads every 2 s (2 reads in 3 s of frames, the first at once)", reads == 2);
        Every first;
        ok("the first call is always due (Startup reads at once)", first.Due(123456));
    }

    std::printf("%s (%d failed)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
