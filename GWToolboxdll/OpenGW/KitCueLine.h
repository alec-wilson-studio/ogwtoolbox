#pragma once
// OpenGW Toolbox: the kit's dev tools' pure part (the cue workbench and director mode), free of Windows, GWCA and ImGui so
// opengw/tests/cueline_test.cpp runs it natively. It knows which keys each kind of cue reads and their defaults (as OpenGWKit.cpp draws
// them: change a default there, change it here), and writes a set of values back as the one line a reel, the engine's `cues` row or
// /kit takes: "kind|key=value|...", a key left at its default left out.
#include <cstdio>

#include "Kit.h"

namespace OpenGWKitLogic {
    // type: 't' a text, 'c' a tint name, 'm' an image's motion, 'f' a number, 'i' a whole number. lo..hi: the slider's range.
    struct CueKey {
        const char* key;
        char type;
        const char* def;
        float lo, hi;
    };
    struct CueKind {
        const char* kind;
        std::vector<CueKey> keys;
    };

    constexpr const char* TINT_NAMES[] = {"violet", "green", "wine", "ochre", "steel", "teal"};
    constexpr const char* MOTION_NAMES[] = {"fade", "rise", "stamp"};

    // A toast with no y is stacked by the player in the first free slot down the left edge (ToastY(0) = 250): that is its default here.
    inline const std::vector<CueKind>& CueKinds()
    {
        static const std::vector<CueKind> kinds = {
            {"toast", {{"label", 't', "Skill learned"}, {"title", 't', "Sever Artery"}, {"sub", 't', "Sword attack"}, {"tint", 'c', "violet"}, {"hold", 'f', "3.2", 0.f, 15.f}, {"x", 'f', "56", 0.f, 1300.f}, {"y", 'f', "250", 0.f, 960.f}}},
            {"band", {{"label", 't', "Stage cleared"}, {"title", 't', "Lakeside County"}, {"sub", 't', "A tome skill awaits."}, {"tint", 'c', "green"}, {"hold", 'f', "2.8", 0.f, 15.f}, {"y", 'f', "470", 100.f, 900.f}}},
            {"card", {{"kicker", 't', "Zone complete"}, {"title", 't', "Lakeside County"}, {"sub", 't', "The stage boss has fallen."}, {"tint", 'c', "green"}, {"hold", 'f', "2.6", 0.f, 15.f}}},
            {"wipe", {{"title", 't', "All fall to me, in time."}, {"sub", 't', "Rise. The act begins again."}, {"by", 't', "Grenth"}, {"tint", 'c', "steel"}, {"hold", 'f', "3", 0.f, 15.f}}},
            {"image", {{"file", 't', ""}, {"motion", 'm', "fade"}, {"in", 'f', "0.5", 0.f, 3.f}, {"hold", 'f', "3", 0.f, 15.f}, {"out", 'f', "0.5", 0.f, 3.f}, {"scale", 'f', "1", 0.1f, 3.f}, {"cx", 'f', "960", 0.f, 1920.f}, {"cy", 'f', "540", 0.f, 1080.f}}},
            {"seq", {{"dir", 't', ""}, {"n", 'i', "0", 0.f, 240.f}, {"fps", 'f', "30", 1.f, 60.f}, {"hold", 'f', "1.2", 0.f, 15.f}, {"out", 'f', "0.4", 0.f, 3.f}, {"scale", 'f', "1", 0.1f, 3.f}, {"cx", 'f', "960", 0.f, 1920.f}, {"cy", 'f', "540", 0.f, 1080.f}}},
        };
        return kinds;
    }

    inline const CueKind* KindOf(const std::string& kind)
    {
        for (const auto& k : CueKinds()) {
            if (kind == k.kind) return &k;
        }
        return nullptr;
    }

    // A number as a cue line holds it: at most three decimals, no trailing zeros ("3.2", "56", "0.055").
    inline std::string Num(const float v)
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(v));
        std::string s = buf;
        s.erase(s.find_last_not_of('0') + 1);
        if (!s.empty() && s.back() == '.') s.pop_back();
        return s == "-0" ? "0" : s;
    }

    // A text as a cue line can hold it: '|' parts the line and a line break ends it, so neither stays; the ends are trimmed as ParseCue does.
    inline std::string CueText(std::string s)
    {
        for (auto& c : s) {
            if (c == '|') c = '/';
            if (c == '\n' || c == '\r') c = ' ';
        }
        return Trim(s);
    }

    inline bool SameValue(const CueKey& key, const std::string& a, const std::string& b)
    {
        if (key.type != 'f' && key.type != 'i') return a == b;
        char *ea = nullptr, *eb = nullptr;
        const float fa = std::strtof(a.c_str(), &ea), fb = std::strtof(b.c_str(), &eb);
        return ea != a.c_str() && eb != b.c_str() ? std::fabs(fa - fb) < 0.0005f : a == b;
    }

    // Every key of the kind at its default: what the editor starts from.
    inline std::map<std::string, std::string> CueDefaults(const std::string& kind)
    {
        std::map<std::string, std::string> values;
        if (const auto* k = KindOf(kind)) {
            for (const auto& key : k->keys) values[key.key] = key.def;
        }
        return values;
    }

    // A parsed cue as the editor holds it: the kind's defaults with the cue's own values over them (keys the kind does not read are kept).
    inline std::map<std::string, std::string> CueValues(const Cue& cue)
    {
        auto values = CueDefaults(cue.kind);
        for (const auto& [key, value] : cue.arg) values[key] = value;
        return values;
    }

    // The cue line: the kind, then its keys in the kind's own order, then any other key; a key at its default is left out.
    inline std::string CueLine(const std::string& kind, const std::map<std::string, std::string>& values)
    {
        std::string line = kind;
        const auto* k = KindOf(kind);
        if (k) {
            for (const auto& key : k->keys) {
                const auto it = values.find(key.key);
                if (it == values.end()) continue;
                const std::string value = CueText(it->second);
                if (!SameValue(key, value, key.def)) line += std::string("|") + key.key + "=" + value;
            }
        }
        for (const auto& [name, value] : values) {
            const bool known = k && std::any_of(k->keys.begin(), k->keys.end(), [&](const CueKey& key) { return name == key.key; });
            if (!known && !name.empty()) line += "|" + name + "=" + CueText(value);
        }
        return line;
    }

    // How long the player draws a cue, as its Draw function ends it (the workbench's Loop replays it then). 0: a kind it does not know.
    inline float CueLength(const Cue& cue)
    {
        const auto f = [&](const char* key) {
            const auto* k = KindOf(cue.kind);
            float def = 0.f;
            for (size_t i = 0; k && i < k->keys.size(); i++) {
                if (std::string(key) == k->keys[i].key) def = std::strtof(k->keys[i].def, nullptr);
            }
            return ArgF(cue, key, def);
        };
        if (cue.kind == "toast") return 0.45f + f("hold") + 0.35f;
        if (cue.kind == "band") return 0.5f + f("hold") + 0.45f;
        if (cue.kind == "card") return 1.9f + f("hold") + 0.7f;
        if (cue.kind == "wipe") return 1.f + 0.055f * static_cast<float>(Letters(Arg(cue, "title", "All fall to me, in time.")).size()) + 1.5f + f("hold") + 0.9f;
        if (cue.kind == "image") return f("in") + f("hold") + f("out");
        if (cue.kind == "seq") return (f("fps") > 0.f ? f("n") / f("fps") : 0.f) + f("hold") + f("out");
        return 0.f;
    }

    // One line of a list the workbench shows, as a cue: a reel line ("4|toast|..."), a bare cue line ("toast|...": a preset, director.txt)
    // or an event's row ("level_up|toast|...": kit/cues.txt, the engine's `cues` row). name: the event's, else empty. False: not a cue.
    inline bool ListedCue(const std::string& raw, Cue& cue, std::string& name)
    {
        const std::string line = Trim(raw);
        name.clear();
        if (line.empty() || line[0] == '#') return false;
        if (ParseCue(line, cue)) return true; // it starts with its time
        const auto bar = line.find('|');
        if (bar != std::string::npos) {
            const auto bar2 = line.find('|', bar + 1);
            if (KindOf(Trim(line.substr(bar + 1, bar2 == std::string::npos ? bar2 : bar2 - bar - 1)))) { // its second part is a kind: the first is a name
                name = Trim(line.substr(0, bar));
                return ParseCue("0|" + line.substr(bar + 1), cue);
            }
        }
        return ParseCue("0|" + line, cue); // it starts with its kind
    }

    // Director mode's keys: F1 to F8 (VK 0x70 to 0x77) pressed, not held down (bit 30: a repeat). The cue's index, or -1.
    constexpr int DIRECTOR_KEYS = 8;
    constexpr int DirectorKey(const unsigned msg, const unsigned key, const long lparam)
    {
        return msg == 0x0100 /* WM_KEYDOWN */ && key >= 0x70 && key < 0x70 + DIRECTOR_KEYS && (lparam & (1L << 30)) == 0 ? static_cast<int>(key - 0x70) : -1;
    }
    // A held key's repeats and its release are the director's too while it is on (the client must not see half a press).
    constexpr bool IsDirectorKey(const unsigned msg, const unsigned key) { return (msg == 0x0100 || msg == 0x0101) && key >= 0x70 && key < 0x70 + DIRECTOR_KEYS; }
}
