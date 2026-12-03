#pragma once
// OpenGW Toolbox: the kit player's pure part (cue lines, timing, tints), free of Windows, GWCA and ImGui so kit_test.cpp runs it natively.
// A cue is one line: "<seconds>|<kind>|key=value|key=value"; the seconds are when a reel plays it. '#' starts a comment line.
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace OpenGWKitLogic {
    struct Cue {
        float at = 0.f;
        std::string kind;
        std::map<std::string, std::string> arg;
    };

    inline std::string Trim(const std::string& s)
    {
        const auto a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return {};
        return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
    }

    // False for an empty line, a comment, a line with no kind or a time that is not a number.
    inline bool ParseCue(const std::string& raw, Cue& cue)
    {
        const std::string line = Trim(raw);
        if (line.empty() || line[0] == '#') return false;
        std::vector<std::string> parts;
        size_t from = 0;
        while (true) {
            const auto bar = line.find('|', from);
            parts.push_back(Trim(line.substr(from, bar == std::string::npos ? std::string::npos : bar - from)));
            if (bar == std::string::npos) break;
            from = bar + 1;
        }
        if (parts.size() < 2 || parts[1].empty()) return false;
        char* end = nullptr;
        const float at = std::strtof(parts[0].c_str(), &end);
        if (parts[0].empty() || end == parts[0].c_str() || *end != 0 || at < 0.f) return false;
        cue = Cue{};
        cue.at = at;
        cue.kind = parts[1];
        for (size_t i = 2; i < parts.size(); i++) {
            const auto eq = parts[i].find('=');
            if (eq == std::string::npos || eq == 0) continue;
            cue.arg[Trim(parts[i].substr(0, eq))] = Trim(parts[i].substr(eq + 1));
        }
        return true;
    }

    inline std::string Arg(const Cue& cue, const char* key, const char* fallback = "")
    {
        const auto it = cue.arg.find(key);
        return it == cue.arg.end() ? std::string(fallback) : it->second;
    }

    inline float ArgF(const Cue& cue, const char* key, const float fallback)
    {
        const auto it = cue.arg.find(key);
        if (it == cue.arg.end()) return fallback;
        char* end = nullptr;
        const float v = std::strtof(it->second.c_str(), &end);
        return end == it->second.c_str() ? fallback : v;
    }

    constexpr float Clamp01(const float v) { return v < 0.f ? 0.f : v > 1.f ? 1.f : v; }

    // 0 before `from`, 1 after `from + len`, linear between.
    constexpr float Span(const float t, const float from, const float len) { return len <= 0.f ? (t >= from ? 1.f : 0.f) : Clamp01((t - from) / len); }

    // The kit's move: quick out of the gate, settling (no bounce).
    inline float EaseOut(const float p)
    {
        const float q = 1.f - Clamp01(p);
        return 1.f - q * q * q;
    }

    // In, hold, out as one 0..1 level; Over() says the cue has finished.
    inline float Envelope(const float t, const float in, const float hold, const float out) { return std::min(EaseOut(Span(t, 0.f, in)), 1.f - Span(t, in + hold, out)); }
    constexpr bool Over(const float t, const float in, const float hold, const float out) { return t >= in + hold + out; }

    // The site's page tints as the kit uses them: a dark plate, the tint itself, a light ink that reads on dark. 0xRRGGBB.
    struct Tint {
        uint32_t plate, mid, ink;
    };
    inline Tint TintOf(const std::string& name)
    {
        if (name == "green") return {0x0b160c, 0x1d3d1f, 0xa3d6a0};
        if (name == "wine") return {0x1a090d, 0x4f1a24, 0xf2a3ab};
        if (name == "ochre") return {0x171005, 0x4a3a12, 0xf0cc6e};
        if (name == "steel") return {0x07121c, 0x13324f, 0x9fc8ea};
        if (name == "teal") return {0x0a0809, 0x1a1124, 0xa7d4d0};
        return {0x140d24, 0x2b1d52, 0xbdaaf2}; // violet, the default
    }
    constexpr uint32_t GOLD = 0xc9a24d, CREAM = 0xe9e2cf, CREAM2 = 0xcfc6ae, NIGHT = 0x0a0809, BLACK = 0x040304;

    // The byte offsets where each UTF-8 character of `s` starts, then s.size(): letters are set one at a time.
    inline std::vector<size_t> Letters(const std::string& s)
    {
        std::vector<size_t> at;
        for (size_t i = 0; i < s.size(); i++) {
            if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) at.push_back(i);
        }
        at.push_back(s.size());
        return at;
    }

    inline std::string Upper(std::string s)
    {
        for (auto& c : s) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        }
        return s;
    }

    // The engine's event feed: a chat text (the client's wchar_t message[n]) that is a literal (0x108, 0x107, the characters, 0x1) starting
    // "#kit|" holds one cue, played at once. False for any other chat text, which is the client's to show.
    inline bool FeedCue(const uint16_t* message, const size_t n, Cue& cue)
    {
        if (!message || n < 3 || message[0] != 0x108 || message[1] != 0x107) return false;
        std::string text;
        for (size_t i = 2; i < n && message[i] > 1; i++) { // UTF-16 to UTF-8 (a surrogate pair goes as two 3-byte units: no cue text has one)
            const uint32_t c = message[i];
            if (c < 0x80) text += static_cast<char>(c);
            else if (c < 0x800) text += {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 0x3F))};
            else text += {static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
        }
        return text.rfind("#kit|", 0) == 0 && ParseCue("0|" + text.substr(5), cue);
    }

    // Which of the engine's events are shown (the kit's feed.txt: one "<kind>" or "<kind>|<label>" a line, '#' a comment).
    // Only the pieces that draw are held back; a cue that carries state (any other kind) always passes. No list: everything shows.
    inline bool FeedShows(const Cue& cue, const std::vector<std::string>& allow, const bool have_list)
    {
        static const char* const drawn[] = {"toast", "band", "card", "wipe", "image", "seq", "buttons"};
        if (!have_list || std::find_if(std::begin(drawn), std::end(drawn), [&](const char* k) { return cue.kind == k; }) == std::end(drawn)) return true;
        for (const auto& row : allow) {
            const auto bar = row.find('|');
            if (Trim(row.substr(0, bar)) != cue.kind) continue;
            if (bar == std::string::npos || Trim(row.substr(bar + 1)) == Arg(cue, "label")) return true;
        }
        return false;
    }

    // Toasts that give no place stack down the left edge: the first slot no live toast holds.
    inline int FreeSlot(const std::vector<int>& held)
    {
        int slot = 0;
        while (std::find(held.begin(), held.end(), slot) != held.end()) slot++;
        return slot;
    }
    constexpr float ToastY(const int slot) { return 250.f + 142.f * static_cast<float>(slot); }

    // Which frame of an n-frame sequence shows at t (it holds its last frame).
    constexpr int FrameAt(const float t, const float fps, const int n) { return n <= 0 ? -1 : std::min(n - 1, std::max(0, static_cast<int>(t * fps))); }

    // Standing state channel (#kit|s|v=1|st=<a>/<b>|lp=<n>|pt=<a>/<b>|g=<n>|sk=<n>|p=<0|1>|z=<zone>).
    struct StandingState {
        bool valid = false;
        int version = 0;
        int stage = 0;
        int stage_total = 0;
        int loops = 0;
        int party_alive = 0;
        int party_total = 0;
        int gold = 0;
        int streak = 0;
        bool paused = false;
        std::string zone;
    };

    inline int ArgI(const Cue& cue, const char* key, const int fallback = 0)
    {
        const auto it = cue.arg.find(key);
        if (it == cue.arg.end() || it->second.empty()) return fallback;
        errno = 0;
        char* end = nullptr;
        const long v = std::strtol(it->second.c_str(), &end, 10);
        return errno != 0 || end == it->second.c_str() || *end != 0 ? fallback : static_cast<int>(v);
    }

    inline bool ParsePair(const std::string& s, int& first, int& second)
    {
        first = 0;
        second = 0;
        const auto slash = s.find('/');
        if (slash == std::string::npos || slash == 0 || slash + 1 >= s.size()) return false;
        errno = 0;
        char* e1 = nullptr;
        const long a = std::strtol(s.c_str(), &e1, 10);
        if (errno != 0 || e1 != s.c_str() + slash) return false;
        errno = 0;
        char* e2 = nullptr;
        const long b = std::strtol(s.c_str() + slash + 1, &e2, 10);
        if (errno != 0 || e2 != s.c_str() + s.size()) return false;
        first = static_cast<int>(a);
        second = static_cast<int>(b);
        return true;
    }

    inline bool ParseStandingState(const Cue& cue, StandingState& out)
    {
        if (cue.kind != "s") return false;
        const int v = ArgI(cue, "v", 0);
        if (v != 1) return false;
        if (!cue.arg.count("st") || !cue.arg.count("lp") || !cue.arg.count("pt") || !cue.arg.count("g") || !cue.arg.count("sk") || !cue.arg.count("p"))
            return false;
        StandingState st;
        st.valid = true;
        st.version = v;
        if (!ParsePair(Arg(cue, "st"), st.stage, st.stage_total)) return false;
        st.loops = ArgI(cue, "lp", 0);
        if (!ParsePair(Arg(cue, "pt"), st.party_alive, st.party_total)) return false;
        st.gold = ArgI(cue, "g", 0);
        st.streak = ArgI(cue, "sk", 0);
        st.paused = ArgI(cue, "p", 0) != 0;
        st.zone = Arg(cue, "z");
        out = std::move(st);
        return true;
    }
}
