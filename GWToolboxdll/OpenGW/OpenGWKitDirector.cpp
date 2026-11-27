#include "stdafx.h"

#include <GWCA/Managers/ChatMgr.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/MemoryMgr.h>
#include <GWCA/Managers/UIMgr.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>

#include <GWToolbox.h>
#include <Logger.h>
#include <ToolboxUIElement.h>

#include "Controls.h"
#include "KitCueLine.h"
#include "KitDraw.h"
#include "KitP3.h"
#include "OpenGWKitTools.h"

// OpenGW Toolbox: director mode, for recording video (/kit director on|off). On: the Toolbox's own windows and the client's HUD are hidden,
// so only the world and the kit's cues show; F1 to F8 each play one cue line of kit/director.txt (its bindings show for 3 seconds, then
// nothing). Off: exactly what this code hid is shown again.
// How it hides (the client's own "hide the interface" switch will not do: the Toolbox draws nothing while GW::UI::GetIsUIDrawn() is false,
// the kit's cues included):
// - the Toolbox: every ToolboxUIElement's `visible` (and its breakout button) is remembered and cleared; the kit player is a module, not
//   one of those, so it still draws;
// - the client: every visible child frame of the game view ("Game" -> child 6, OpenGWControls' frame map) is hidden with GWCA's
//   SetFrameVisible, and looked for again four times a second (the client makes and shows frames as things happen). Off shows every
//   frame it hid. The chat is the exception while a line is typed: with its frame hidden the client opens no chat line at all (the letters
//   go to the game as hotkeys: take tools3), so Enter or / shows the chat frame again before the client gets the key, and the scan waits
//   until the line is sent. That is how /kit director off is typed.
//   What it cannot see: a frame it hid that the client itself would have hidden meanwhile (a target let go) is shown again too.
//   Not the game view frame itself: hidden, the client stops drawing altogether and takes no keys (take tools2, 12-02).
//   What stays: the target's marker (the arrow and health bar over it, and its ring). No frame holds it ("Game" has the game view as
//   its only child, and the marker is still there with every child of the view hidden: take tools5): the view draws it itself.
// It sends nothing to the server.

namespace {
    using namespace OpenGWKitDraw;

    constexpr uint32_t MAX_CHILDREN = 1024;

    // The child codes under a frame, read from the client's own list (GWCA maps it but nothing in GWCA or the Toolbox walks it: so this
    // reads with care, in a function with nothing to unwind, and every code is then looked up again through GetChildFrame).
    uint32_t ChildCodes(GW::UI::Frame* parent, uint32_t* codes) noexcept
    {
        uint32_t n = 0;
        __try {
            auto* link = parent->relation.children.Get();
            for (auto* node = link->Next(); node && n < MAX_CHILDREN; node = link->Next()) {
                codes[n++] = node->child_offset_id;
                link = link->NextLink();
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0xffffffff;
        }
        return n;
    }

    struct Director : Feature {
        struct Hidden {
            ToolboxUIElement* element;
            bool visible, breakout;
        };
        std::atomic<int> want = -1; // from /kit: 0 off, 1 on, 2 toggle
        std::atomic<bool> on = false, scanning = false;
        std::vector<Hidden> windows;
        std::mutex mutex;            // guards cues (WndProc reads them) and hud
        std::vector<Cue> cues;       // director.txt's first eight
        std::vector<std::string> lines;
        std::set<uint32_t> hud;      // the game view's child codes this code hid (touched on the game thread only, under the mutex)
        bool walk_failed = false;
        bool typing_was = false;
        std::atomic<uint64_t> typing_until = 0; // GetTickCount64: the scan waits at least until then after the key that opens the chat
        uint32_t logged = 0;         // HideHud's lines since it turned on (a frame the client keeps showing would fill the log)
        double clock = 0.0, on_at = -10.0, scan_at = 0.0;

        void LoadCues()
        {
            std::vector<Cue> read;
            std::vector<std::string> read_lines;
            std::ifstream file(Dir() / "director.txt");
            std::string raw, name;
            while (file && std::getline(file, raw) && read.size() < static_cast<size_t>(DIRECTOR_KEYS)) {
                Cue cue;
                if (!ListedCue(raw, cue, name)) continue;
                if (cue.kind == "image") Texture(Arg(cue, "file")); // asked for now, so the first press shows it at once
                read.push_back(cue);
                read_lines.push_back(Trim(raw)); // as the file has it: what the bindings show
            }
            const std::lock_guard lock(mutex);
            cues = read;
            lines = read_lines;
        }

        // On the game thread. Hides what is visible now and remembers it; returns how many it hid this time.
        uint32_t HideHud()
        {
            auto* root = GW::UI::GetFrameByLabel(L"Game");
            auto* game = root ? GW::UI::GetChildFrame(root, OpenGWControlsLogic::GAME_VIEW) : nullptr;
            if (!game || !game->IsCreated()) return 0;
            const bool typing = GW::Chat::GetIsTyping() || GetTickCount64() < typing_until;
            if (typing != typing_was) {
                typing_was = typing;
                Log::Log("OpenGW kit: director: %s\n", typing ? "a chat line is being typed: the chat shows, the HUD scan waits" : "the chat line is over: the HUD scan goes on");
            }
            if (typing) return 0;
            const std::lock_guard lock(mutex);
            static uint32_t codes[MAX_CHILDREN];
            const uint32_t n = ChildCodes(game, codes);
            if (n == 0xffffffff) {
                if (!walk_failed) Log::Log("OpenGW kit: director: the game view's child list could not be read; only the known HUD frames are hidden\n");
                walk_failed = true;
            }
            uint32_t hid = 0;
            std::string which;
            const auto hide = [&](const uint32_t code) {
                auto* frame = GW::UI::GetChildFrame(game, code);
                if (!frame || !frame->IsCreated() || !frame->IsVisible()) return;
                GW::UI::SetFrameVisible(frame, false);
                hud.insert(code);
                hid++;
                which += (which.empty() ? "" : " ") + std::to_string(code);
            };
            if (walk_failed) {
                for (uint32_t code = 0; code < 256; code++) hide(code); // the published map's codes are all below this
            }
            else {
                for (uint32_t i = 0; i < n; i++) hide(codes[i]);
            }
            if (hid && logged++ < 40) Log::Log("OpenGW kit: director: %u HUD frames hidden of %u under the game view (child codes %s)\n", hid, n, which.c_str());
            return hid;
        }

        // Enter or / while director mode is on (in WndProc: the game's thread, before the client has the key): the chat frame is shown again
        // if this code hid it, so the client can open its line. It stays in `hud`: the scan hides it again when the line is over.
        void OpenChat()
        {
            typing_until = GetTickCount64() + 1500;
            auto* root = GW::UI::GetFrameByLabel(L"Game");
            auto* game = root ? GW::UI::GetChildFrame(root, OpenGWControlsLogic::GAME_VIEW) : nullptr;
            auto* chat = game ? GW::UI::GetChildFrame(game, OpenGWControlsLogic::GameView::Chat) : nullptr;
            const std::lock_guard lock(mutex);
            if (chat && chat->IsCreated() && !chat->IsVisible() && hud.count(OpenGWControlsLogic::GameView::Chat)) GW::UI::SetFrameVisible(chat, true);
        }

        void ShowHud()
        {
            auto* root = GW::UI::GetFrameByLabel(L"Game");
            auto* game = root ? GW::UI::GetChildFrame(root, OpenGWControlsLogic::GAME_VIEW) : nullptr;
            const std::lock_guard lock(mutex);
            uint32_t shown = 0, gone = 0;
            for (const uint32_t code : hud) {
                auto* frame = game ? GW::UI::GetChildFrame(game, code) : nullptr;
                if (frame && frame->IsCreated() && !frame->IsVisible()) shown += GW::UI::SetFrameVisible(frame, true);
                else gone++;
            }
            Log::Log("OpenGW kit: director off: %u HUD frames shown again (%u of those it hid are gone or already shown)\n", shown, gone);
            hud.clear();
        }

        // dev (/kit director frames): the frames this mode chooses among, to the log: code:state(hex):children, for the root, "Game" and its game view.
        static void LogFrames()
        {
            static uint32_t codes[MAX_CHILDREN], sub[MAX_CHILDREN];
            auto* game_root = GW::UI::GetFrameByLabel(L"Game");
            auto* top = GW::UI::GetRootFrame();
            const auto list = [&](const char* name, GW::UI::Frame* parent) {
                if (!parent) {
                    Log::Log("OpenGW kit: director frames: %s: none\n", name);
                    return;
                }
                const uint32_t n = ChildCodes(parent, codes);
                std::string out;
                for (uint32_t i = 0; i < n && n != 0xffffffff; i++) {
                    auto* frame = GW::UI::GetChildFrame(parent, codes[i]);
                    char item[64];
                    snprintf(item, sizeof(item), " %u:%x:%d", codes[i], frame ? frame->frame_state : 0xffffffffu, frame ? static_cast<int>(ChildCodes(frame, sub)) : -1);
                    out += item;
                    if (out.size() > 700) {
                        Log::Log("OpenGW kit: director frames: %s (id %u):%s\n", name, parent->frame_id, out.c_str());
                        out.clear();
                    }
                }
                Log::Log("OpenGW kit: director frames: %s (id %u, state %x, %u children):%s\n", name, parent->frame_id, parent->frame_state, n, out.c_str());
            };
            list("root", top);
            list("Game", game_root);
            list("game view", game_root ? GW::UI::GetChildFrame(game_root, OpenGWControlsLogic::GAME_VIEW) : nullptr);
        }

        void TurnOn()
        {
            LoadCues();
            windows.clear();
            for (auto* element : GWToolbox::GetUIElements()) {
                if (!element || (!element->visible && !element->show_breakout_button)) continue;
                windows.push_back({element, element->visible, element->show_breakout_button});
                element->visible = false;
                element->show_breakout_button = false;
            }
            on = true;
            logged = 0;
            on_at = clock;
            scan_at = 0.0;
            std::string names;
            for (const auto& w : windows) names += std::string(names.empty() ? "" : ", ") + w.element->Name();
            Log::Log("OpenGW kit: director on: %u Toolbox windows hidden (%s), %u keys bound\n", static_cast<uint32_t>(windows.size()), names.c_str(), static_cast<uint32_t>(lines.size()));
            for (size_t i = 0; i < lines.size(); i++) Log::Log("OpenGW kit: director F%u: %s\n", static_cast<uint32_t>(i + 1), lines[i].c_str());
        }

        void TurnOff()
        {
            on = false;
            for (const auto& w : windows) {
                w.element->visible = w.visible;
                w.element->show_breakout_button = w.breakout;
            }
            Log::Log("OpenGW kit: director off: %u Toolbox windows as they were\n", static_cast<uint32_t>(windows.size()));
            windows.clear();
            GW::GameThread::Enqueue([this] { ShowHud(); });
        }

        void Terminate() override
        {
            if (on) TurnOff();
        }

        bool Command(const std::string& line) override
        {
            if (line == "director") want = 2;
            else if (line == "director on") want = 1;
            else if (line == "director frames") GW::GameThread::Enqueue([this] { LogFrames(); });
            else if (line == "director off") want = 0;
            else if (line.size() == 14 && line.rfind("director key ", 0) == 0 && line[13] >= '1' && line[13] <= '8') {
                // dev, for a scripted take whose input tool may not press F keys: the key's own window messages, posted to the client's
                // window, so they come in by the Toolbox's WndProc as a press does. Only while director mode is on: then they are never the client's.
                const WPARAM vk = 0x70 + static_cast<WPARAM>(line[13] - '1');
                if (const HWND window = on ? GW::MemoryMgr::GetGWWindowHandle() : nullptr) {
                    PostMessageW(window, WM_KEYDOWN, vk, 1);
                    PostMessageW(window, WM_KEYUP, vk, static_cast<LPARAM>(0xC0000001));
                }
                else Log::Log("OpenGW kit: director key: director mode is off, nothing posted\n");
            }
            else return false;
            return true;
        }

        bool WndProc(const UINT msg, const WPARAM wparam, const LPARAM lparam) override
        {
            if (!on) return false;
            if (msg == WM_KEYDOWN && (wparam == VK_RETURN || wparam == VK_OEM_2) && !GW::Chat::GetIsTyping()) OpenChat();
            const int key = DirectorKey(msg, static_cast<unsigned>(wparam), static_cast<long>(lparam));
            if (key >= 0) {
                Cue cue;
                std::string line;
                {
                    const std::lock_guard lock(mutex);
                    if (static_cast<size_t>(key) < cues.size()) {
                        cue = cues[static_cast<size_t>(key)];
                        line = lines[static_cast<size_t>(key)];
                    }
                }
                if (cue.kind.empty()) Log::Log("OpenGW kit: director F%d: no line in director.txt\n", key + 1);
                else {
                    Play(cue);
                    Log::Log("OpenGW kit: director F%d: %s\n", key + 1, line.c_str());
                }
            }
            return IsDirectorKey(msg, static_cast<unsigned>(wparam)); // F1 to F8 are the director's while it is on, not the client's
        }

        // The bindings, for 3 seconds after it turns on: a small window in the client's look (level 3, KitP3.h), bottom left.
        void DrawBindings(const Frame& f, const float t)
        {
            namespace P3 = OpenGWKitP3;
            const float a = Envelope(t, 0.3f, 2.4f, 0.3f);
            if (a <= 0.f) return;
            const std::lock_guard lock(mutex);
            auto* sans = P3::SansFont();
            const float s = f.s, row = 30.f * s, pad = 20.f * s;
            float w = 420.f * s;
            for (const auto& l : lines) w = std::max(w, P3::Width(sans, 19.f * s, l) + 2.f * pad + 50.f * s);
            w = std::min(w, f.w - 80.f * s);
            const float h = pad * 2.f + 44.f * s + row * static_cast<float>(lines.size());
            const ImVec2 p0(std::round(40.f * s), std::round(f.h - 40.f * s - h)), p1(std::round(p0.x + w), std::round(p0.y + h));
            P3::Window(f.dl, p0, p1, s, a, P3::STEEL);
            P3::Label(f.dl, P3::HeadFont(), 28.f * s, ImVec2(p0.x + pad, p0.y + pad - 8.f * s), P3::HEAD, "Director mode", a);
            P3::Label(f.dl, sans, 20.f * s, ImVec2(p1.x - pad, p0.y + pad - 2.f * s), P3::TEXT2, "/kit director off", a, 1.f);
            f.dl->PushClipRect(p0, ImVec2(p1.x - pad, p1.y), true);
            for (size_t i = 0; i < lines.size(); i++) {
                const float y = p0.y + pad + 40.f * s + row * static_cast<float>(i);
                P3::Label(f.dl, sans, 20.f * s, ImVec2(p0.x + pad, y), P3::HEAD, "F" + std::to_string(i + 1), a);
                P3::Label(f.dl, sans, 19.f * s, ImVec2(p0.x + pad + 50.f * s, y + 1.f * s), P3::TEXT, lines[i], a);
            }
            f.dl->PopClipRect();
        }

        void Draw(const Frame& f, IDirect3DDevice9*) override
        {
            clock += static_cast<double>(ImGui::GetIO().DeltaTime);
            if (const int w = want.exchange(-1); w >= 0) {
                const bool to = w == 2 ? !on : w == 1;
                if (to && !on) TurnOn();
                if (!to && on) TurnOff();
            }
            if (!on) return;
            if (clock >= scan_at && !scanning.exchange(true)) { // the client shows frames as things happen: hide what is visible again
                scan_at = clock + 0.25;
                GW::GameThread::Enqueue([this] {
                    if (on) HideHud();
                    scanning = false;
                });
            }
            DrawBindings(f, static_cast<float>(clock - on_at));
        }
    };

    Director director;
    const struct DirectorStart {
        DirectorStart() { Register(&director); }
    } director_start;
}

bool OpenGWKitTools::DirectorOn() { return director.on; }
