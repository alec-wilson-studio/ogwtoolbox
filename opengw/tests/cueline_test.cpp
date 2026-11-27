// Native test of the kit dev tools' pure part: the workbench's cue lines and director mode's keys (opengw/tests/run.sh).
#include "OpenGW/KitCueLine.h"
#include <cstdio>
using namespace OpenGWKitLogic;
static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }
int main()
{
    // every kind at its defaults is its bare name, and comes back from ParseCue with nothing set
    for (const auto& k : CueKinds()) {
        Cue c;
        const std::string line = CueLine(k.kind, CueDefaults(k.kind));
        CHECK(line == k.kind);
        CHECK(ParseCue("0|" + line, c) && c.kind == k.kind && c.arg.empty());
    }
    // the round trip: every key of every kind changed, written, parsed, read back as the editor holds it, written again
    for (const auto& k : CueKinds()) {
        auto values = CueDefaults(k.kind);
        for (const auto& key : k.keys) values[key.key] = key.type == 't' ? std::string("New ") + key.key : key.type == 'c' ? "wine" : key.type == 'm' ? "stamp" : Num(std::strtof(key.def, nullptr) + 1.5f);
        const std::string line = CueLine(k.kind, values);
        Cue c;
        CHECK(ParseCue("0|" + line, c) && c.kind == k.kind && c.arg.size() == k.keys.size());
        for (const auto& key : k.keys) CHECK(Arg(c, key.key) == values[key.key]);
        CHECK(CueValues(c) == values && CueLine(c.kind, CueValues(c)) == line);
    }
    // only what differs is written, in the kind's order; a number equal to the default in another spelling is the default
    auto v = CueDefaults("toast");
    v["title"] = "Level 3";
    v["hold"] = "3.20";
    v["y"] = "392";
    CHECK(CueLine("toast", v) == "toast|title=Level 3|y=392");
    v["tint"] = "green";
    v["label"] = "";
    CHECK(CueLine("toast", v) == "toast|label=|title=Level 3|tint=green|y=392"); // an emptied text is written: empty is not the default
    Cue c;
    CHECK(ParseCue("0|" + CueLine("toast", v), c) && c.arg.count("label") && Arg(c, "label", "x").empty());
    // a text cannot part the line or end it; keys the kind does not read are kept, after its own
    v = CueDefaults("band");
    v["title"] = " A|B\nC ";
    v["slot"] = "2";
    CHECK(CueLine("band", v) == "band|title=A/B C|slot=2");
    CHECK(ParseCue("0|band|title={zone}|sub=The boss has fallen.|tint=green|zz=1", c) && CueLine(c.kind, CueValues(c)) == "band|title={zone}|sub=The boss has fallen.|zz=1"); // green is a band's default
    CHECK(CueLine("buttons", {{"states", "1"}}) == "buttons|states=1" && CueDefaults("buttons").empty() && !KindOf("buttons") && KindOf("seq"));
    CHECK(Num(3.2f) == "3.2" && Num(56.f) == "56" && Num(0.f) == "0" && Num(1.6667f) == "1.667" && Num(-0.0001f) == "0" && Num(0.055f) == "0.055" && Num(100.f) == "100");
    // the lengths are the Draw functions' own
    CHECK(ParseCue("0|toast", c) && Near(CueLength(c), 4.f) && ParseCue("0|toast|hold=1", c) && Near(CueLength(c), 1.8f));
    CHECK(ParseCue("0|band", c) && Near(CueLength(c), 3.75f) && ParseCue("0|card", c) && Near(CueLength(c), 5.2f));
    CHECK(ParseCue("0|wipe|title=abc|hold=1", c) && Near(CueLength(c), 1.f + 0.055f * 4 + 1.5f + 1.f + 0.9f));
    CHECK(ParseCue("0|image|file=x.png", c) && Near(CueLength(c), 4.f) && ParseCue("0|seq|dir=kneel|n=58|fps=30|hold=1.5", c) && Near(CueLength(c), 58.f / 30.f + 1.5f + 0.4f));
    CHECK(ParseCue("0|buttons", c) && CueLength(c) == 0.f);
    // the lists: a reel line, a bare line, an event's row
    std::string name;
    CHECK(ListedCue("4|toast|title=A", c, name) && name.empty() && c.kind == "toast" && Near(c.at, 4.f) && Arg(c, "title") == "A");
    CHECK(ListedCue("toast|title=B", c, name) && name.empty() && c.kind == "toast" && Arg(c, "title") == "B");
    CHECK(ListedCue("level_up|toast|label=Level up|title=Level {level}", c, name) && name == "level_up" && c.kind == "toast" && Arg(c, "title") == "Level {level}");
    CHECK(ListedCue("wipe|wipe|title=T", c, name) && name == "wipe" && c.kind == "wipe" && Arg(c, "title") == "T");
    CHECK(ListedCue("wipe", c, name) && name.empty() && c.kind == "wipe" && ListedCue("35|buttons|states=1", c, name) && c.kind == "buttons");
    CHECK(!ListedCue("", c, name) && !ListedCue("# toast|title=A", c, name) && !ListedCue("  ", c, name));
    // director mode's keys: F1..F8 down once; a repeat and the release are held back but fire nothing; F9 and other messages are not its own
    CHECK(DirectorKey(0x100, 0x70, 0) == 0 && DirectorKey(0x100, 0x77, 0) == 7 && DirectorKey(0x100, 0x78, 0) == -1 && DirectorKey(0x100, 0x6F, 0) == -1);
    CHECK(DirectorKey(0x100, 0x70, 1L << 30) == -1 && DirectorKey(0x101, 0x70, 0) == -1 && DirectorKey(0x104, 0x70, 0) == -1);
    CHECK(IsDirectorKey(0x100, 0x70) && IsDirectorKey(0x101, 0x77) && !IsDirectorKey(0x100, 0x78) && !IsDirectorKey(0x102, 0x70) && !IsDirectorKey(0x100, 0x13));
    printf("cueline_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
