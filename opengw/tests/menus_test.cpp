// Native test of the kit menus' pure part (opengw/tests/run.sh): the menus.txt reader, the map's layout, the toggle.
// Usage: menus_test <opengw/kit/menus.txt> (the shipped sample must read clean).
#include "OpenGW/KitMenus.h"
#include <cstdio>
#include <fstream>
#include <sstream>
using namespace OpenGWKitMenus;
static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
int main(int argc, char** argv)
{
    Menus m = Parse("# a comment\n\nrun|seed=4000000000|loop=2|gold=75|act=1\nact|name=One\n"
                    "stage|id=a|name=Gate|type=outpost|state=done|to=b\n"
                    "stage|id=b|name=Field|type=fight|state=here|to= c , d \n"
                    "stage|id=c|type=elite|state=next|to=e\n"
                    "stage|id=d|name=Altar|type=shrine|state=next|to=e\n"
                    "stage|id=e|name=End|type=boss|state=locked\n"
                    "act|name=Two\nparty|max=2\n"
                    "member|name=Ann|prof=Monk|sec=Ranger|level=4|hp=30|hpmax=120|state=you|skills=One;Two;;Four\n"
                    "member|name=Bo|prof=Warrior|level=99|hp=500|hpmax=200|state=hero|drive=1|skills=1;2;3;4;5;6;7;8;9\n");
    CHECK(m.errors.empty());
    CHECK(m.run.seed == 4000000000u && m.run.loop == 2 && m.run.gold == 75 && m.run.act == 1 && m.run.acts.size() == 2);
    const Act* act = Current(m.run);
    CHECK(act && act->name == "One" && act->stages.size() == 5 && m.run.acts[1].stages.empty());
    CHECK(act->stages[0].type == StageType::Outpost && act->stages[0].state == StageState::Done && act->stages[0].to == std::vector<std::string>{"b"});
    CHECK(act->stages[1].to == (std::vector<std::string>{"c", "d"}) && act->stages[2].name == "c" && act->stages[4].type == StageType::Boss && act->stages[4].to.empty());
    CHECK(Count(*act, StageState::Done) == 1 && Count(*act, StageState::Next) == 2 && Here(*act) == &act->stages[1] && Find(*act, "d")->name == "Altar" && !Find(*act, "z"));
    CHECK(m.party.max == 2 && m.party.members.size() == 2);
    const Member& ann = m.party.members[0];
    const Member& bo = m.party.members[1];
    CHECK(ann.name == "Ann" && ann.prof == "Monk" && ann.sec == "Ranger" && ann.level == 4 && ann.hp == 30 && ann.hp_max == 120 && ann.state == MemberState::You && !ann.drive);
    CHECK(ann.skills[0] == "One" && ann.skills[2].empty() && ann.skills[3] == "Four" && ann.skills[7].empty());
    CHECK(bo.level == 20 && bo.hp == 200 && bo.drive && bo.sec.empty() && bo.skills[7] == "8" && bo.state == MemberState::Hero); // clamped; a ninth skill is dropped

    // the layout: a column per step of the longest way, rows where the road forks
    const auto at = Layout(*act);
    CHECK(Columns(at) == 4 && at[0].col == 0 && at[1].col == 1 && at[2].col == 2 && at[3].col == 2 && at[4].col == 3);
    CHECK(at[0].rows == 1 && at[2].rows == 2 && at[2].row == 0 && at[3].row == 1 && at[4].rows == 1 && at[4].row == 0);
    const Menus skip = Parse("act|name=A\nstage|id=a|type=fight|state=done|to=b,c\nstage|id=b|type=fight|state=next|to=c\nstage|id=c|type=boss|state=locked\n");
    CHECK(Layout(skip.run.acts[0])[2].col == 2); // the longest way, not the shortest
    const Menus ring = Parse("act|name=A\nstage|id=a|type=fight|state=done|to=b\nstage|id=b|type=fight|state=next|to=a\n");
    CHECK(ring.errors.empty() && Columns(Layout(ring.run.acts[0])) <= 2); // a loop in the links ends
    CHECK(Layout(Act{}).empty() && Columns({}) == 0);

    // lines that cannot be read are left out and named
    Menus bad = Parse("nonsense\nstage|id=x|type=fight|state=done\nact|name=A\nstage|id=a|type=dragon|state=done\nstage|id=a|type=fight|state=asleep\n"
                      "stage|type=fight|state=done\nstage|id=a|type=fight|state=done|to=a,ghost\nstage|id=a|type=fight|state=done\nbanner|x=1\n"
                      "party|max=9\nmember|prof=Monk|state=you\nmember|name=A|state=king\n");
    CHECK(bad.errors.size() == 11 && bad.run.acts.size() == 1 && bad.run.acts[0].stages.size() == 1 && bad.run.acts[0].stages[0].to.empty());
    CHECK(bad.party.max == MAX_PARTY && bad.party.members.empty());
    Menus full = Parse("party|max=2\nmember|name=A|state=you\nmember|name=B|state=hero\nmember|name=C|state=henchman\n");
    CHECK(full.party.members.size() == 2 && full.errors.size() == 1); // the built maps hold two: a third is not shown
    CHECK(Parse("").run.acts.empty() && !Current(Parse("run|act=3\nact|name=A\n").run));

    CHECK(Toggle(Menu::None, Menu::Map) == Menu::Map && Toggle(Menu::Map, Menu::Map) == Menu::None && Toggle(Menu::Map, Menu::Sheet) == Menu::Sheet && Toggle(Menu::Sheet, Menu::Map) == Menu::Map);
    CHECK(Roman(1) == "I" && Roman(4) == "IV" && Roman(8) == "VIII" && Roman(9) == "IX" && Roman(14) == "XIV");
    const auto ten = [](const std::string& s) { return 10.f * static_cast<float>(s.size()); };
    CHECK(BreakAt("Gash", 100.f, ten) == std::string::npos && BreakAt("Reversal of Fortune", 120.f, ten) == 11 && BreakAt("Healing Signet", 60.f, ten) == 7 && BreakAt("Supercalifragilistic", 60.f, ten) == std::string::npos);
    CHECK(std::string(TypeWord(StageType::Shrine)) == "shrine" && std::string(StateWord(StageState::Here)) == "here" && std::string(MemberWord(MemberState::Fallen)) == "fallen");

    // the shipped sample: clean, one act under way of about six stages with one "here", a party of two (the player and one hero)
    if (argc > 1) {
        std::ifstream file(argv[1]);
        std::stringstream text;
        text << file.rdbuf();
        const Menus s = Parse(text.str());
        for (const auto& e : s.errors) printf("sample: %s\n", e.c_str());
        const Act* a = Current(s.run);
        CHECK(file && s.errors.empty() && a && a->stages.size() >= 5 && a->stages.size() <= 8 && Count(*a, StageState::Here) == 1 && Count(*a, StageState::Done) >= 1);
        CHECK(s.party.max == 2 && s.party.members.size() == 2 && s.party.members[0].state == MemberState::You && s.party.members[1].state == MemberState::Hero && s.party.members[1].drive);
        int types = 0;
        for (const auto t : {StageType::Fight, StageType::Elite, StageType::Shrine, StageType::Outpost, StageType::Boss}) {
            for (const auto& st : a->stages) {
                if (st.type == t) { types++; break; }
            }
        }
        CHECK(types == 5); // every icon is on the sample map
    }
    else CHECK(!"no sample file given");
    printf("menus_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
