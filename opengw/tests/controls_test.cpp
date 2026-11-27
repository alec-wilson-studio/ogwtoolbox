// OpenGW Toolbox: native test of the controls' pure part (no game, no Windows). Run by opengw/tests/run.sh.
// The pause-clock cases come from the CP2.1 plugin's guard_test.
#include "OpenGW/Controls.h"
#include <cstdio>
#include <vector>

using namespace OpenGWControlsLogic;

static int fails = 0;
static void ok(const char* what, const bool cond)
{
    std::printf("%s %s\n", cond ? "ok  " : "FAIL", what);
    fails += !cond;
}

int main()
{
    {
        Clock c;
        bool paused = false;
        c.Paused(1000, 16.f, true);
        for (int i = 0; i < 30; ++i) paused = c.Paused(1000, 16.f, true);
        ok("the clock held 480 ms on a loaded map: paused", paused);
        ok("the clock moves: running", !c.Paused(1016, 16.f, true));
        Clock d;
        for (int i = 0; i < 30; ++i) paused = d.Paused(1000, 16.f, false);
        ok("no map loaded (a load): not paused", !paused);
        Clock e;
        for (int i = 0; i < 10; ++i) paused = e.Paused(2000, 16.f, true);
        ok("held 160 ms (one slow frame or two): not yet paused", !paused);
    }
    {
        // Toolbox's own call (GWToolbox.cpp 8.34): delta = (GetTickCount() - last) / 1000.f, handed to Update as is. 3 s of 16 ms frames.
        Clock clock;
        int first_paused_ms = -1;
        for (uint32_t tick = 16; tick <= 3000; tick += 16) {
            if (clock.Paused(5000, DeltaMs(16.f / 1000.f), true) && first_paused_ms < 0) first_paused_ms = static_cast<int>(tick);
        }
        ok("Toolbox's seconds: a held clock reads Paused after about 400 ms, not 400 s", first_paused_ms > 300 && first_paused_ms < 600);
    }
    {
        // The label reads GW's own Paused box first (lag frames: from the clock alone it flipped 3.5 s after the box).
        const std::vector<uint32_t> paused_box = {PAUSE_RESUME_DIALOG_ID};
        const std::vector<uint32_t> other_dialog = {0x800001, 0x84}; // a quest offer, any other NPC dialog
        const std::vector<uint32_t> none;
        ok("GW's Paused box open (its Resume button id): the box is seen", PausedBoxOpen(paused_box));
        ok("another NPC dialog open: not the Paused box", !PausedBoxOpen(other_dialog));
        ok("no dialog: not the Paused box", !PausedBoxOpen(none));
        // The lag case: the box is up in the frame of the /pause while the client's instance clock still runs (~3 s).
        Clock c;
        bool stalled = false;
        for (uint32_t t = 1000; t < 1400; t += 16) stalled = c.Paused(t, 16.f, true);
        ok("box up, clock still moving (the first ~3 s of a pause): Paused at once", ShowPaused(PausedBoxOpen(paused_box), stalled));
        ok("box closed by a world click, clock stalled: still Paused (the fallback)", ShowPaused(PausedBoxOpen(none), true));
        ok("no box, clock moving: Running", !ShowPaused(PausedBoxOpen(none), stalled));
        ok("the resume closes the box and the clock moves: Running at once", !ShowPaused(false, false));
    }
    {
        constexpr unsigned KEYDOWN = 0x0100, KEYUP = 0x0101, SPACE = 0x20;
        ok("Pause/Break pressed: a press", IsPausePress(KEYDOWN, PAUSE_KEY, 0x00450001));
        ok("Pause/Break held (bit 30, a repeat): not a press", !IsPausePress(KEYDOWN, PAUSE_KEY, 0x40450001));
        ok("Pause/Break released: not a press", !IsPausePress(KEYUP, PAUSE_KEY, 0xC0450001));
        ok("Space (GW's attack): never ours", !IsPausePress(KEYDOWN, SPACE, 0x00390001));
        ok("WM_MOUSEMOVE with left, right and middle held (wparam 0x13 = VK_PAUSE, bit 30 clear): not a press",
           !IsPausePress(0x0200, 0x13, 0x00100010));
    }
    {
        // Her name for /drive: what may go into the chat command.
        ok("Althea: as is", CleanName(L"Althea") == L"Althea");
        ok("spaces around: trimmed", CleanName(L"  Me1 Althea ") == L"Me1 Althea");
        ok("a character a chat command must not carry (/): none", CleanName(L"A/b").empty());
        ok("GW tags left in (<c=...>): none, never a guess", CleanName(L"<c=@ItemCommon>Althea</c>").empty());
        ok("only spaces: none", CleanName(L"   ").empty());
        ok("longer than the fork's 24: none", CleanName(L"Abcdefghijklmnopqrstuvwxy").empty());
    }
    {
        // Gate take 1: no button. The name is GW's ENCODED agent name (her npc's or player record's, not a literal), decoded
        // asynchronously, and the hero, the name and the decode may each come late. Re-read every frame until it resolves.
        struct FakeDecoder { // GuiUtils::EncString's contract: reset restarts only on a changed string; wstring() empty while pending
            std::wstring enc, out;
            int resets = 0, frames_left = 0;
            void reset(const wchar_t* e)
            {
                const std::wstring next = e ? e : L"";
                if (next == enc) return;
                enc = next;
                out.clear();
                ++resets;
                frames_left = 2; // the async decode answers two frames later
            }
            const std::wstring& wstring()
            {
                if (!enc.empty() && out.empty() && frames_left-- <= 0) out = enc == L"\x8102\x5A3F" ? L"Althea" : L"<c=@x>?</c>";
                return out;
            }
        } dec;
        const wchar_t coded[] = {0x8102, 0x5A3F, 0};
        std::wstring name;
        std::vector<NameState> seen;
        // frames 0-1: no hero yet; 2-3: her agent, no name yet; 4-: the encoded name, decoded 2 frames later
        for (int frame = 0; frame < 9; ++frame) {
            const uint32_t hero = frame < 2 ? 0 : 90;
            const wchar_t* enc = frame < 4 ? nullptr : coded;
            seen.push_back(ReadDriveName(dec, hero, enc, name));
        }
        ok("before the hero: NoHero, then NoName, then Decoding, then Ready (each frame re-read, no give-up)",
           seen[0] == NameState::NoHero && seen[1] == NameState::NoHero && seen[2] == NameState::NoName && seen[3] == NameState::NoName &&
           seen[4] == NameState::Decoding && seen[5] == NameState::Decoding && seen[6] == NameState::Ready && seen[8] == NameState::Ready);
        ok("an encoded name that arrives late resolves: Althea, the button's /drive name", name == L"Althea");
        ok("one decode started for one unchanged name (not restarted every frame)", dec.resets == 1);
        const wchar_t other[] = {0x8103, 0, 0};
        NameState s = NameState::Ready;
        for (int frame = 0; frame < 4; ++frame) s = ReadDriveName(dec, 90, other, name);
        ok("a name that decodes to something a command must not carry: Unusable, no button", s == NameState::Unusable && name.empty());
        ok("the hero leaves the party: NoHero and the name is dropped", ReadDriveName(dec, 0, nullptr, name) == NameState::NoHero && name.empty() && dec.enc.empty());
    }
    {
        // regression test: the HUD's player number at a switch (UI 0x10000021). The player is number 1, the hero 3, a henchman 4.
        const HudStep first = HudPlan(1, 3, NO_PLAYER);
        ok("the first switch to her: write 3, remember his 1", first.write && first.home == 1);
        const HudStep onward = HudPlan(3, 4, 1);
        ok("her to the henchman: write 4, still come back to HIS 1 (not hers)", onward.write && onward.home == 1);
        const HudStep back = HudPlan(4, 1, 1);
        ok("back to him: write 1", back.write && back.home == 1);
        ok("the same number again (a load's 0x22 naming him): nothing", !HudPlan(1, 1, NO_PLAYER).write);
        ok("number 0 or none: never written", !HudPlan(1, 0, NO_PLAYER).write && !HudPlan(1, NO_PLAYER, NO_PLAYER).write);
        ok("on the way out while she is shown: put his 1 back", HudRestore(3, 1) == 1);
        ok("on the way out on his own: nothing", HudRestore(1, 1) == NO_PLAYER && HudRestore(1, NO_PLAYER) == NO_PLAYER);
    }
    {
        // Playtest 11-30: the Drive button follows the client's control, whoever moved it. The player's agent is 1, the hero's 90.
        ok("a party-row double click gave her the control: driven is her agent", DrivenAgent(90, 1) == 90);
        ok("his own body: not driven", DrivenAgent(1, 1) == 0);
        ok("no controlled agent or no own agent yet (between maps): not driven", DrivenAgent(0, 1) == 0 && DrivenAgent(90, 0) == 0);
    }
    std::printf("%s (%d failed)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
