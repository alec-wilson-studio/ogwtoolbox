#include "stdafx.h"

#include <atomic>
#include <filesystem>
#include <fstream>

#include <Logger.h>
#include <Modules/Resources.h>

#include "KitCueLine.h"
#include "KitDraw.h"
#include "OpenGWKitTools.h"

// OpenGW Toolbox: the cue workbench, a dev tool (/kit workbench). One window to design a cue live: pick a kind, edit every key that kind
// reads (KitCueLine.h holds the keys and their defaults), Play it through the kit player, Loop it, and copy the exact cue line for
// reel.txt, director.txt or the engine's `cues` row. It lists the cues of kit/reel.txt, kit/cues.txt (the engine's events), kit/director.txt
// and <toolbox settings folder>/kit-presets.txt to load into the editor; Save as preset appends the line to that last file.
// It sends nothing: Play is OpenGWKitDraw::Play, the same as /kit <cue>.

namespace {
    using namespace OpenGWKitDraw;

    struct Listed {
        std::string name, line; // the event's name or the director's key, if any; the line as its file has it
        Cue cue;
    };

    struct Workbench : Feature {
        std::atomic<int> want = -1; // from /kit: 0 close, 1 open, 2 toggle
        bool open = false;
        std::string kind = "toast";
        std::map<std::string, std::string> values = CueDefaults("toast");
        bool loop = false;
        double clock = 0.0, replay_at = -1.0;
        std::string status = "Play draws the cue over the game.";
        std::vector<Listed> reel, events, director, presets;
        int places_due = 0; // frames until the widgets' places go to the log (a test clicks by them)

        static std::filesystem::path PresetFile() { return Resources::GetPath(L"kit-presets.txt"); }

        static void ReadList(const std::filesystem::path& path, std::vector<Listed>& out)
        {
            out.clear();
            std::ifstream file(path);
            std::string raw;
            while (file && std::getline(file, raw)) {
                Listed l;
                if (!ListedCue(raw, l.cue, l.name)) continue;
                l.line = Trim(raw); // shown as the file has it
                out.push_back(l);
            }
        }

        void Reload()
        {
            ReadList(Dir() / "reel.txt", reel);
            ReadList(Dir() / "cues.txt", events);
            ReadList(Dir() / "director.txt", director);
            ReadList(PresetFile(), presets);
            for (size_t i = 0; i < director.size(); i++) director[i].name = i < static_cast<size_t>(DIRECTOR_KEYS) ? "F" + std::to_string(i + 1) : "-";
            Log::Log("OpenGW kit: workbench lists: %u reel, %u events, %u director, %u presets\n", static_cast<uint32_t>(reel.size()), static_cast<uint32_t>(events.size()),
                     static_cast<uint32_t>(director.size()), static_cast<uint32_t>(presets.size()));
        }

        [[nodiscard]] std::string Line() const { return CueLine(kind, values); }

        void Load(const Listed& l)
        {
            if (!KindOf(l.cue.kind)) {
                status = "'" + l.cue.kind + "' is not a kind the workbench edits.";
                return;
            }
            kind = l.cue.kind;
            values = CueValues(l.cue);
            places_due = 3;
            status = "Loaded" + (l.name.empty() ? std::string() : " " + l.name) + ".";
            Log::Log("OpenGW kit: workbench loaded: %s\n", Line().c_str());
        }

        void PlayNow()
        {
            Cue cue;
            const std::string line = Line();
            if (!ParseCue("0|" + line, cue)) return;
            Play(cue);
            replay_at = clock + static_cast<double>(CueLength(cue)) + 0.6;
            Log::Log("OpenGW kit: workbench play: %s\n", line.c_str());
        }

        bool Command(const std::string& line) override
        {
            if (line == "workbench") want = 2;
            else if (line == "workbench on") want = 1;
            else if (line == "workbench off") want = 0;
            else return false;
            return true;
        }

        void Place(const char* what, const std::string& name) const
        {
            if (places_due != 1) return;
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            Log::Log("OpenGW kit: workbench place %s %s at %d,%d (x %d to %d)\n", what, name.c_str(), static_cast<int>((a.x + b.x) * 0.5f), static_cast<int>((a.y + b.y) * 0.5f), static_cast<int>(a.x), static_cast<int>(b.x));
        }

        void DrawKey(const CueKey& key)
        {
            std::string& value = values[key.key];
            ImGui::PushID(key.key);
            if (key.type == 't') {
                char buf[256];
                snprintf(buf, sizeof(buf), "%s", value.c_str());
                if (ImGui::InputText(key.key, buf, sizeof(buf))) value = buf;
                Place("field", key.key);
            }
            else if (key.type == 'c') {
                for (const auto* name : TINT_NAMES) {
                    const Tint tint = TintOf(name);
                    const bool picked = value == name;
                    const ImVec4 col(static_cast<float>((tint.mid >> 16) & 255) / 255.f, static_cast<float>((tint.mid >> 8) & 255) / 255.f, static_cast<float>(tint.mid & 255) / 255.f, 1.f);
                    if (ImGui::ColorButton(name, col, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoAlpha, ImVec2(30.f, 20.f))) value = name;
                    if (picked) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), Col(0xf0f0f0, 1.f), 0.f, 0, 2.f); // the picked one: the client's pale outline (level 3)
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", name);
                    Place("tint", name);
                    ImGui::SameLine();
                }
                ImGui::Text("tint: %s", value.c_str());
            }
            else if (key.type == 'm') {
                if (ImGui::BeginCombo(key.key, value.c_str())) {
                    for (const auto* name : MOTION_NAMES) {
                        if (ImGui::Selectable(name, value == name)) value = name;
                    }
                    ImGui::EndCombo();
                }
            }
            else if (key.type == 'i') {
                int v = static_cast<int>(std::strtof(value.c_str(), nullptr));
                if (ImGui::SliderInt(key.key, &v, static_cast<int>(key.lo), static_cast<int>(key.hi))) value = std::to_string(v);
                Place("slider", key.key);
            }
            else {
                float v = std::strtof(value.c_str(), nullptr);
                if (ImGui::SliderFloat(key.key, &v, key.lo, key.hi, key.hi > 100.f ? "%.0f" : "%.2f")) value = Num(v);
                Place("slider", key.key);
            }
            ImGui::PopID();
        }

        void DrawList(const char* title, const std::vector<Listed>& list, const bool name = false)
        {
            char head[96];
            snprintf(head, sizeof(head), "%s (%u)###%s", title, static_cast<uint32_t>(list.size()), title);
            if (!ImGui::CollapsingHeader(head, ImGuiTreeNodeFlags_DefaultOpen)) return;
            ImGui::PushID(title);
            for (size_t i = 0; i < list.size(); i++) {
                const auto& l = list[i];
                const bool editable = KindOf(l.cue.kind) != nullptr;
                const std::string label = (name ? l.name + "  " : std::string()) + l.line + "##" + std::to_string(i);
                if (!editable) ImGui::BeginDisabled();
                if (ImGui::Selectable(label.c_str())) Load(l);
                if (!editable) ImGui::EndDisabled();
                if (i == 0) Place("first", title);
            }
            ImGui::PopID();
        }

        void Draw(const Frame& f, IDirect3DDevice9*) override
        {
            clock += static_cast<double>(ImGui::GetIO().DeltaTime);
            if (const int w = want.exchange(-1); w >= 0) {
                open = w == 2 ? !open : w == 1;
                if (open) {
                    Reload();
                    places_due = 3;
                }
                else loop = false;
                Log::Log("OpenGW kit: workbench %s\n", open ? "open" : "closed");
            }
            if (!open || OpenGWKitTools::DirectorOn()) return;
            if (loop && replay_at >= 0.0 && clock >= replay_at) PlayNow();

            ImGui::SetNextWindowPos(ImVec2(f.w - 490.f, 30.f), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(470.f, std::min(720.f, f.h - 60.f)), ImGuiCond_FirstUseEver);
            bool keep = true;
            if (ImGui::Begin("Kit cue workbench", &keep)) {
                const auto* k = KindOf(kind);
                ImGui::PushItemWidth(-90.f);
                if (ImGui::BeginCombo("kind", kind.c_str())) {
                    for (const auto& each : CueKinds()) {
                        if (ImGui::Selectable(each.kind, kind == each.kind) && kind != each.kind) {
                            kind = each.kind;
                            values = CueDefaults(kind);
                            places_due = 3;
                        }
                    }
                    ImGui::EndCombo();
                }
                Place("combo", "kind");
                if (k) {
                    for (const auto& key : k->keys) DrawKey(key);
                }
                ImGui::PopItemWidth();
                ImGui::Separator();
                if (ImGui::Button("Play")) PlayNow();
                Place("button", "play");
                ImGui::SameLine();
                if (ImGui::Checkbox("Loop", &loop) && loop) PlayNow();
                Place("button", "loop");
                ImGui::SameLine();
                if (ImGui::Button("Defaults")) values = CueDefaults(kind);
                Place("button", "defaults");
                ImGui::SameLine();
                if (ImGui::Button("Save as preset")) {
                    std::ofstream out(PresetFile(), std::ios::app);
                    out << Line() << "\n";
                    out.close();
                    status = out ? "Saved to " + PresetFile().filename().string() + " in the Toolbox settings folder." : "Could not write " + PresetFile().string();
                    Log::Log("OpenGW kit: workbench preset %s: %s\n", out ? "saved" : "NOT saved", Line().c_str());
                    ReadList(PresetFile(), presets);
                }
                Place("button", "save");

                // the exact line, read only, and its copy
                std::string line = Line();
                ImGui::PushItemWidth(-90.f);
                ImGui::InputText("##line", line.data(), line.size() + 1, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_AutoSelectAll);
                ImGui::PopItemWidth();
                Place("field", "line");
                ImGui::SameLine();
                if (ImGui::Button("Copy")) {
                    ImGui::SetClipboardText(line.c_str());
                    const char* back = ImGui::GetClipboardText();
                    const bool ok = back && line == back;
                    status = ok ? "Copied the cue line to the clipboard." : "The clipboard did not take the line.";
                    Log::Log("OpenGW kit: workbench copied (%s): %s\n", ok ? "read back the same" : "NOT read back", back ? back : "");
                }
                Place("button", "copy");
                const auto length = Letters(line).size() - 1;
                ImGui::TextDisabled("%u characters%s", static_cast<uint32_t>(length), length > 113 ? " (an engine cue: 113 at most after the fill)" : "");
                ImGui::TextWrapped("%s", status.c_str());
                ImGui::Separator();
                if (ImGui::SmallButton("Reload lists")) Reload();
                ImGui::SameLine();
                ImGui::TextDisabled("click a cue to load it");
                ImGui::BeginChild("##lists");
                DrawList("reel.txt", reel);
                DrawList("cues.txt: the engine's events", events);
                DrawList("director.txt", director, true);
                DrawList("kit-presets.txt", presets);
                ImGui::EndChild();
            }
            ImGui::End();
            if (places_due > 0) places_due--;
            if (!keep) want = 0;
        }
    };

    Workbench workbench;
    const struct WorkbenchStart {
        WorkbenchStart() { Register(&workbench); }
    } workbench_start;
}
