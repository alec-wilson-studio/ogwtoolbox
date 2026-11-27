// Native test of the kit player's pure part (opengw/tests/run.sh).
#include "OpenGW/Kit.h"
#include <cstdio>
using namespace OpenGWKitLogic;
static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main()
{
    Cue c;
    CHECK(ParseCue("3.5|toast|title=Sever Artery|sub = Sword attack |tint=wine", c));
    CHECK(Near(c.at, 3.5f) && c.kind == "toast" && Arg(c, "title") == "Sever Artery" && Arg(c, "sub") == "Sword attack" && Arg(c, "tint") == "wine");
    CHECK(Arg(c, "missing", "x") == "x" && Near(ArgF(c, "missing", 2.f), 2.f) && Near(ArgF(c, "title", 7.f), 7.f));
    CHECK(ParseCue("  0|wipe  ", c) && c.kind == "wipe" && c.arg.empty());
    CHECK(ParseCue("2|card|title=a=b", c) && Arg(c, "title") == "a=b");
    CHECK(!ParseCue("", c) && !ParseCue("# 1|toast", c) && !ParseCue("toast", c) && !ParseCue("x|toast", c) && !ParseCue("1|", c) && !ParseCue("-1|toast", c) && !ParseCue("1s|toast", c));
    CHECK(ParseCue("4|seq|n=58|fps=30", c) && Near(ArgF(c, "n", 0), 58.f));
    { // feed.txt: which of the engine's events show
        const std::vector<std::string> allow = {"wipe", "toast | Skill learned"};
        Cue w, t1, t2, b, st;
        CHECK(ParseCue("0|wipe|title=x", w) && ParseCue("0|toast|label=Skill learned|title=Gash", t1) && ParseCue("0|toast|label=Level up|title=Level 3", t2) && ParseCue("0|band|label=Stage cleared", b) && ParseCue("0|s|k=v", st));
        CHECK(FeedShows(w, allow, true) && FeedShows(t1, allow, true) && !FeedShows(t2, allow, true) && !FeedShows(b, allow, true));
        CHECK(FeedShows(st, allow, true));                              // a state cue is never held back
        CHECK(FeedShows(t2, allow, false) && FeedShows(b, {}, false));  // no list: everything
        CHECK(!FeedShows(w, {}, true));                                 // an empty list: nothing drawn
    }
    CHECK(Near(Span(0.f, 1.f, 2.f), 0.f) && Near(Span(2.f, 1.f, 2.f), 0.5f) && Near(Span(9.f, 1.f, 2.f), 1.f) && Near(Span(1.f, 1.f, 0.f), 1.f) && Near(Span(0.5f, 1.f, 0.f), 0.f));
    CHECK(Near(EaseOut(0.f), 0.f) && Near(EaseOut(1.f), 1.f) && EaseOut(0.5f) > 0.5f && Near(EaseOut(2.f), 1.f) && Near(EaseOut(-1.f), 0.f));
    for (float p = 0.f; p < 1.f; p += 0.05f) CHECK(EaseOut(p + 0.05f) >= EaseOut(p)); // never back: no bounce
    CHECK(Near(Envelope(0.f, 0.5f, 2.f, 0.5f), 0.f) && Near(Envelope(1.f, 0.5f, 2.f, 0.5f), 1.f) && Near(Envelope(2.75f, 0.5f, 2.f, 0.5f), 0.5f) && Near(Envelope(3.f, 0.5f, 2.f, 0.5f), 0.f));
    CHECK(!Over(2.9f, 0.5f, 2.f, 0.5f) && Over(3.f, 0.5f, 2.f, 0.5f));
    CHECK(TintOf("wine").mid == 0x4f1a24 && TintOf("steel").mid == 0x13324f && TintOf("green").mid == 0x1d3d1f && TintOf("ochre").mid == 0x4a3a12 && TintOf("nonsense").mid == 0x2b1d52);
    const auto l = Letters("a\xC3\xA9z"); // a, e-acute (two bytes), z
    CHECK(l.size() == 4 && l[0] == 0 && l[1] == 1 && l[2] == 3 && l[3] == 4 && Letters("").size() == 1);
    CHECK(Upper("Stage cleared 2") == "STAGE CLEARED 2");
    CHECK(FrameAt(0.f, 30.f, 58) == 0 && FrameAt(1.f, 30.f, 58) == 30 && FrameAt(99.f, 30.f, 58) == 57 && FrameAt(-1.f, 30.f, 58) == 0 && FrameAt(1.f, 30.f, 0) == -1);
    const uint16_t fed[] = {0x108, 0x107, '#', 'k', 'i', 't', '|', 't', 'o', 'a', 's', 't', '|', 't', 'i', 't', 'l', 'e', '=', 'L', 0xE9, 1, 'x', 0};
    CHECK(FeedCue(fed, std::size(fed), c) && c.kind == "toast" && Arg(c, "title") == "L\xC3\xA9" && Near(c.at, 0.f)); // ends at the 0x1; e-acute as UTF-8
    const uint16_t chat[] = {0x108, 0x107, 'k', 'i', 't', '|', 't', 'o', 'a', 's', 't', 1}, coded[] = {0x8101, 0x2A3B, 1}, bare[] = {0x108, 0x107, '#', 'k', 'i', 't', '|', 1};
    CHECK(!FeedCue(chat, std::size(chat), c) && !FeedCue(coded, std::size(coded), c) && !FeedCue(bare, std::size(bare), c) && !FeedCue(nullptr, 9, c) && !FeedCue(fed, 2, c)); // a plain line, a coded string, a tag with no kind
    CHECK(FreeSlot({}) == 0 && FreeSlot({0, 1}) == 2 && FreeSlot({1, 2}) == 0 && FreeSlot({0, 2}) == 1 && Near(ToastY(0), 250.f) && Near(ToastY(2), 534.f));
    const char* s_raw = "#kit|s|v=1|st=2/5|lp=1|pt=2/3|g=450|sk=5|p=1|z=Lakeside";
    std::vector<uint16_t> s_msg = {0x108, 0x107};
    for (const char* p = s_raw; *p; p++) s_msg.push_back(static_cast<uint16_t>(*p));
    s_msg.push_back(1);
    StandingState st;
    CHECK(FeedCue(s_msg.data(), s_msg.size(), c) && ParseStandingState(c, st));
    CHECK(st.valid && st.version == 1 && st.stage == 2 && st.stage_total == 5 && st.loops == 1 && st.party_alive == 2 && st.party_total == 3 && st.gold == 450 && st.streak == 5 && st.paused && st.zone == "Lakeside");
    Cue bad_s;
    CHECK(ParseCue("0|s|v=0|g=10", bad_s) && !ParseStandingState(bad_s, st));
    CHECK(ParseCue("0|toast|title=x", bad_s) && !ParseStandingState(bad_s, st));
    printf("kit_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
