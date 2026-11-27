#pragma once
// OpenGW Toolbox: what the kit's two full-screen menus show (the run map, the party sheet), and the text file that fills it for now.
// Pure (no Windows, GWCA or ImGui) so menus_test.cpp runs it natively. The engine will fill the same structs later.
//
// kit/menus.txt, one record a line, "<kind>|key=value|key=value" ('#' starts a comment line; unknown keys are ignored):
//   run|seed=48213|loop=1|gold=140|act=1          the run's facts; act = the act being played (1 is the first)
//   act|name=Pre-Searing Ascalon                  an act, in order; the stage lines after it are its stages, in order
//   stage|id=lake|name=Lakeside County|type=fight|state=done|to=camp,barrow
//       type: fight elite shrine outpost boss.  state: done here next locked.  to: the ids of the stages this one leads to.
//   party|max=2                                   how many the built maps allow (1 to MAX_PARTY)
//   member|name=Devona|prof=Warrior|sec=Monk|level=3|hp=80|hpmax=100|state=hero|drive=1|skills=Sever Artery;Gash;;Sprint
//       state: you hero henchman fallen.  drive=1: the player may drive this one.  skills: up to 8 names, ';' between, empty = empty slot.
// A line that cannot be read is left out and named in Menus::errors; so is a `to` that names no stage of its act.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Kit.h"

namespace OpenGWKitMenus {
    using OpenGWKitLogic::Arg;
    using OpenGWKitLogic::Cue;
    using OpenGWKitLogic::Trim;

    constexpr int MAX_PARTY = 4, SKILLS = 8;

    enum class StageType { Fight, Elite, Shrine, Outpost, Boss };
    enum class StageState { Done, Here, Next, Locked };
    enum class MemberState { You, Hero, Henchman, Fallen };

    struct Stage {
        std::string id, name;
        StageType type = StageType::Fight;
        StageState state = StageState::Locked;
        std::vector<std::string> to;
    };
    struct Act {
        std::string name;
        std::vector<Stage> stages; // none: an act not reached yet, known by name only
    };
    struct Run {
        uint32_t seed = 0;
        int loop = 1, gold = 0, act = 1;
        std::vector<Act> acts;
    };
    struct Member {
        std::string name, prof, sec;
        int level = 1, hp = 0, hp_max = 0;
        std::array<std::string, SKILLS> skills;
        MemberState state = MemberState::Hero;
        bool drive = false;
    };
    struct Party {
        int max = 2;
        std::vector<Member> members;
    };
    struct Menus {
        Run run;
        Party party;
        std::vector<std::string> errors;
    };

    constexpr const char* TypeWord(const StageType t) { return t == StageType::Fight ? "fight" : t == StageType::Elite ? "elite" : t == StageType::Shrine ? "shrine" : t == StageType::Outpost ? "outpost" : "boss"; }
    constexpr const char* StateWord(const StageState s) { return s == StageState::Done ? "done" : s == StageState::Here ? "here" : s == StageState::Next ? "next" : "locked"; }
    constexpr const char* MemberWord(const MemberState s) { return s == MemberState::You ? "you" : s == MemberState::Hero ? "hero" : s == MemberState::Henchman ? "henchman" : "fallen"; }

    inline bool TypeOf(const std::string& w, StageType& out)
    {
        for (const auto t : {StageType::Fight, StageType::Elite, StageType::Shrine, StageType::Outpost, StageType::Boss}) {
            if (w == TypeWord(t)) return out = t, true;
        }
        return false;
    }
    inline bool StateOf(const std::string& w, StageState& out)
    {
        for (const auto s : {StageState::Done, StageState::Here, StageState::Next, StageState::Locked}) {
            if (w == StateWord(s)) return out = s, true;
        }
        return false;
    }
    inline bool MemberOf(const std::string& w, MemberState& out)
    {
        for (const auto s : {MemberState::You, MemberState::Hero, MemberState::Henchman, MemberState::Fallen}) {
            if (w == MemberWord(s)) return out = s, true;
        }
        return false;
    }

    inline std::vector<std::string> Split(const std::string& s, const char sep, const bool keep_empty)
    {
        std::vector<std::string> out;
        size_t from = 0;
        while (true) {
            const auto at = s.find(sep, from);
            const std::string part = Trim(s.substr(from, at == std::string::npos ? std::string::npos : at - from));
            if (keep_empty || !part.empty()) out.push_back(part);
            if (at == std::string::npos) break;
            from = at + 1;
        }
        return out;
    }

    inline int ArgI(const Cue& cue, const char* key, const int fallback, const int lo, const int hi)
    {
        const auto it = cue.arg.find(key);
        if (it == cue.arg.end()) return fallback;
        char* end = nullptr;
        const long v = std::strtol(it->second.c_str(), &end, 10);
        return end == it->second.c_str() ? fallback : static_cast<int>(std::clamp(v, static_cast<long>(lo), static_cast<long>(hi)));
    }

    // One line into the model. False: the line was empty, a comment, or could not be read (then it is named in m.errors).
    inline bool ParseLine(const std::string& raw, Menus& m)
    {
        const std::string line = Trim(raw);
        if (line.empty() || line[0] == '#') return false;
        Cue c;
        if (!OpenGWKitLogic::ParseCue("0|" + line, c)) {
            m.errors.push_back("not a record: " + line);
            return false;
        }
        const auto fail = [&](const std::string& why) {
            m.errors.push_back(why + ": " + line);
            return false;
        };
        if (c.kind == "run") {
            m.run.seed = static_cast<uint32_t>(std::strtoul(Arg(c, "seed", "0").c_str(), nullptr, 10));
            m.run.loop = ArgI(c, "loop", 1, 1, 9999);
            m.run.gold = ArgI(c, "gold", 0, 0, 99999999);
            m.run.act = ArgI(c, "act", 1, 1, 99);
            return true;
        }
        if (c.kind == "act") {
            m.run.acts.push_back({Arg(c, "name"), {}});
            return true;
        }
        if (c.kind == "stage") {
            if (m.run.acts.empty()) return fail("a stage before any act");
            Stage s;
            s.id = Arg(c, "id");
            s.name = Arg(c, "name", s.id.c_str());
            if (s.id.empty()) return fail("a stage with no id");
            for (const auto& other : m.run.acts.back().stages) {
                if (other.id == s.id) return fail("a stage id used twice");
            }
            if (!TypeOf(Arg(c, "type"), s.type)) return fail("no such stage type");
            if (!StateOf(Arg(c, "state"), s.state)) return fail("no such stage state");
            s.to = Split(Arg(c, "to"), ',', false);
            m.run.acts.back().stages.push_back(s);
            return true;
        }
        if (c.kind == "party") {
            m.party.max = ArgI(c, "max", 2, 1, MAX_PARTY);
            return true;
        }
        if (c.kind == "member") {
            Member p;
            p.name = Arg(c, "name");
            if (p.name.empty()) return fail("a member with no name");
            if (!MemberOf(Arg(c, "state"), p.state)) return fail("no such member state");
            if (m.party.members.size() >= static_cast<size_t>(m.party.max)) return fail("more members than the party holds");
            p.prof = Arg(c, "prof");
            p.sec = Arg(c, "sec");
            p.level = ArgI(c, "level", 1, 1, 20);
            p.hp_max = ArgI(c, "hpmax", 0, 0, 99999);
            p.hp = ArgI(c, "hp", p.hp_max, 0, p.hp_max);
            p.drive = ArgI(c, "drive", 0, 0, 1) == 1;
            const auto names = Split(Arg(c, "skills"), ';', true);
            for (size_t i = 0; i < names.size() && i < p.skills.size(); i++) p.skills[i] = names[i];
            m.party.members.push_back(p);
            return true;
        }
        return fail("no such record");
    }

    inline const Stage* Find(const Act& act, const std::string& id)
    {
        for (const auto& s : act.stages) {
            if (s.id == id) return &s;
        }
        return nullptr;
    }

    // A whole file. Afterwards every `to` names a stage of its own act (the others are dropped and named in errors).
    inline Menus Parse(const std::string& text)
    {
        Menus m;
        for (const auto& line : Split(text, '\n', false)) ParseLine(line, m);
        for (auto& act : m.run.acts) {
            for (auto& s : act.stages) {
                std::erase_if(s.to, [&](const std::string& id) {
                    if (id != s.id && Find(act, id)) return false;
                    m.errors.push_back("stage " + s.id + " leads to no stage called " + id);
                    return true;
                });
            }
        }
        return m;
    }

    // The act being played; nullptr when the file names none.
    inline const Act* Current(const Run& run) { return run.act >= 1 && static_cast<size_t>(run.act) <= run.acts.size() ? &run.acts[static_cast<size_t>(run.act) - 1] : nullptr; }

    inline int Count(const Act& act, const StageState state)
    {
        int n = 0;
        for (const auto& s : act.stages) n += s.state == state;
        return n;
    }
    inline const Stage* Here(const Act& act)
    {
        for (const auto& s : act.stages) {
            if (s.state == StageState::Here) return &s;
        }
        return nullptr;
    }

    // Where each stage sits on the map: its column is the longest way to it from a stage nothing leads to, its row is its place among the
    // stages of that column in file order. A loop in the `to` links cannot hang it: a column never goes past the number of stages.
    struct Spot {
        int col = 0, row = 0, rows = 1;
    };
    inline std::vector<Spot> Layout(const Act& act)
    {
        const size_t n = act.stages.size();
        std::vector<Spot> at(n);
        for (size_t pass = 0; pass < n; pass++) {
            bool moved = false;
            for (size_t i = 0; i < n; i++) {
                for (const auto& id : act.stages[i].to) {
                    const auto* to = Find(act, id);
                    if (!to) continue;
                    auto& spot = at[static_cast<size_t>(to - act.stages.data())];
                    if (spot.col < at[i].col + 1 && at[i].col + 1 < static_cast<int>(n)) spot.col = at[i].col + 1, moved = true;
                }
            }
            if (!moved) break;
        }
        for (size_t i = 0; i < n; i++) {
            for (size_t j = 0; j < n; j++) {
                if (at[j].col != at[i].col) continue;
                at[i].rows++;
                if (j < i) at[i].row++;
            }
            at[i].rows--;
        }
        return at;
    }
    inline int Columns(const std::vector<Spot>& at)
    {
        int cols = 0;
        for (const auto& s : at) cols = std::max(cols, s.col + 1);
        return cols;
    }

    inline std::string Roman(int n)
    {
        static constexpr std::pair<int, const char*> parts[] = {{10, "X"}, {9, "IX"}, {5, "V"}, {4, "IV"}, {1, "I"}};
        std::string out;
        for (const auto& [v, s] : parts) {
            while (n >= v) out += s, n -= v;
        }
        return out;
    }

    // The two menus: asking for the open one closes it, asking for the other swaps them (never both).
    enum class Menu { None, Map, Sheet };
    constexpr Menu Toggle(const Menu open, const Menu asked) { return open == asked ? Menu::None : asked; }

    // A skill name set on at most two lines of `width`: where to break it (a byte offset at a space), or npos for one line.
    // `measure` gives the width of a piece of text.
    template <typename Measure>
    size_t BreakAt(const std::string& name, const float width, Measure measure)
    {
        if (measure(name) <= width) return std::string::npos;
        size_t best = std::string::npos;
        for (size_t i = 0; i < name.size(); i++) {
            if (name[i] != ' ') continue;
            if (measure(name.substr(0, i)) <= width) best = i;
        }
        return best == std::string::npos ? name.find(' ') : best;
    }
}
