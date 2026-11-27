// Native test of the dialog layouts' id rules (opengw/tests/run.sh). The boxes below are the engine's own, by its button ids.
#include "OpenGW/DialogRules.h"
#include <cstdio>
using namespace OpenGWDialogRules;
static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static std::vector<Button> Box(std::initializer_list<Button> b) { return b; }
int main()
{
    const Button close{CLOSE_ID, KIND_CLOSE, "Close"};
    // a hero in the city: Join or Leave, and Close. Two buttons, an accept and a decline icon, and still the generic box.
    CHECK(LayoutOf(Box({{HERO_BASE + 1, KIND_PLAIN, "Join my party"}, close})) == Layout::Generic);
    CHECK(LayoutOf(Box({{HERO_BASE + HERO_LEAVE + 1, KIND_PLAIN, "Leave my party"}, close})) == Layout::Generic);
    CHECK(LayoutOf(Box({close})) == Layout::Generic && LayoutOf({}) == Layout::Generic);
    CHECK(LayoutOf(Box({{12345, KIND_PLAIN, "Tell me more"}, {12346, KIND_PLAIN, "Farewell"}})) == Layout::Generic);
    // the Paused box
    CHECK(LayoutOf(Box({{PAUSE_RESUME_ID, KIND_PLAIN, "Resume"}})) == Layout::Paused);
    CHECK(LayoutOf(Box({{PAUSE_RESUME_ID, KIND_PLAIN, "Resume"}, close})) == Layout::Generic);
    // the Reaper: stage choices and Return; with lead rows and a revive; Onward alone; the act's end
    CHECK(LayoutOf(Box({{REAPER_CHOICE_ID, KIND_PLAIN, "Onward to A"}, {REAPER_CHOICE_ID + 1, KIND_PLAIN, "Onward to B"}, {REAPER_RETURN_ID, KIND_PLAIN, "Return to C"}})) == Layout::Reaper);
    CHECK(LayoutOf(Box({{REAPER_CHOICE_ID, KIND_PLAIN, ""}, {REAPER_RETURN_ID, KIND_PLAIN, ""}, {REAPER_LEAD_ID, KIND_PLAIN, ""}, {REAPER_LEAD_ID + 4, KIND_PLAIN, ""}, {REAPER_REVIVE_ID + 1, KIND_PLAIN, ""}})) == Layout::Reaper);
    CHECK(LayoutOf(Box({{REAPER_ONWARD_ID, KIND_PLAIN, "Onward"}, {REAPER_RETURN_ID, KIND_PLAIN, "Return"}})) == Layout::Reaper);
    CHECK(LayoutOf(Box({{REAPER_REST_ID, KIND_PLAIN, "Rest"}, {REAPER_AGAIN_ID, KIND_PLAIN, "Onward"}})) == Layout::Reaper);
    CHECK(FamilyOf(REAPER_ONWARD_ID) == Family::Stage && FamilyOf(REAPER_AGAIN_ID) == Family::Stage && FamilyOf(REAPER_CHOICE_ID + 9) == Family::Stage && FamilyOf(REAPER_REST_ID) == Family::Rest);
    CHECK(FamilyOf(REAPER_RETURN_ID) == Family::Return && FamilyOf(REAPER_REVIVE_ID) == Family::Revive && FamilyOf(REAPER_REVIVE_ID + 3) == Family::Revive && FamilyOf(REAPER_REVIVE_ID + 4) == Family::Other);
    CHECK(FamilyOf(REAPER_LEAD_ID + 7) == Family::Lead && FamilyOf(REAPER_LEAD_ID + 8) == Family::Other);
    // cards: the secondary profession (five of them and Close), a capture's offer, the elite she keeps
    std::vector<Button> prof;
    for (uint32_t p = 2; p <= 6; p++) prof.push_back({TRAINER_BASE + p, KIND_PLAIN, "Profession"});
    prof.push_back(close);
    CHECK(LayoutOf(prof) == Layout::Cards);
    CHECK(LayoutOf(Box({{CAPTURE_BASE + 317, KIND_PLAIN, "A skill"}, close})) == Layout::Cards);
    CHECK(LayoutOf(Box({{CAPTURE_KEEP + 317, KIND_PLAIN, "Keep A"}, {CAPTURE_KEEP + 12, KIND_PLAIN, "Keep B"}})) == Layout::Cards);
    CHECK(LayoutOf(Box({{CAPTURE_BASE + 317, KIND_PLAIN, "A skill"}, {CAPTURE_KEEP + 12, KIND_PLAIN, "Keep B"}})) == Layout::Generic); // two kinds: not one pick
    CHECK(LayoutOf(Box({{CAPTURE_BASE + 317, KIND_PLAIN, "A skill"}, {12345, KIND_PLAIN, "Other"}})) == Layout::Generic);
    std::vector<Button> many;
    for (uint32_t i = 0; i < MOST_CARDS + 1; i++) many.push_back({CAPTURE_BASE + i, KIND_PLAIN, "A skill"});
    CHECK(LayoutOf(many) == Layout::Generic);
    many.pop_back();
    CHECK(LayoutOf(many) == Layout::Cards);
    CHECK(FamilyOf(CAPTURE_BASE + CAPTURE_SPAN - 1) == Family::Skill && FamilyOf(CAPTURE_KEEP) == Family::Keep && FamilyOf(CAPTURE_KEEP + CAPTURE_SPAN) == Family::Other);
    CHECK(FamilyOf(TRAINER_BASE) == Family::Profession && FamilyOf(SHRINE_BASE - 1) == Family::Profession && FamilyOf(SHRINE_BASE) == Family::Shrine && FamilyOf(HERO_BASE - 1) == Family::Shrine);
    CHECK(FamilyOf(HERO_BASE) == Family::HeroJoin && FamilyOf(HERO_BASE + HERO_LEAVE) == Family::HeroLeave && FamilyOf(HERO_BASE + 2 * HERO_LEAVE) == Family::Other);
    // confirm: a shrine's one offer; a yes and a no
    const auto shrine = Box({{SHRINE_BASE + 1, KIND_PLAIN, "Pay 100 gold"}});
    CHECK(LayoutOf(shrine) == Layout::Confirm && ConfirmYes(shrine) == 0);
    const auto shrine2 = Box({close, {SHRINE_BASE + 2, KIND_PLAIN, "Give blood"}});
    CHECK(LayoutOf(shrine2) == Layout::Confirm && ConfirmYes(shrine2) == 1);
    const auto yn = Box({{901, 0, "No."}, {900, 0, " Yes "}});
    CHECK(LayoutOf(yn) == Layout::Confirm && ConfirmYes(yn) == 1);
    CHECK(LayoutOf(Box({{900, 0, "Accept"}, {901, 0, "Decline"}})) == Layout::Confirm);
    CHECK(LayoutOf(Box({{900, 0, "Yes"}, {901, 0, "Yes"}})) == Layout::Generic && LayoutOf(Box({{900, 0, "Yes"}, {901, 0, "No"}, {902, 0, "Maybe"}})) == Layout::Generic);
    CHECK(LayoutOf(Box({{900, 0, "Yes, take me there"}, {901, 0, "No"}})) == Layout::Generic);
    CHECK(SaysYes("OK") && SaysNo("Not now.") && !SaysYes("") && !SaysNo("Nothing"));
    // the marks
    CHECK(IconOf(HERO_BASE + 1, KIND_PLAIN) == Icon::Accept && IconOf(CLOSE_ID, KIND_CLOSE) == Icon::Decline && IconOf(CLOSE_ID, 0) == Icon::Decline && IconOf(9999, KIND_CLOSE) == Icon::Decline);
    CHECK(IconOf(0x800107, KIND_REWARD) == Icon::Reward && IconOf(9999, 0) == Icon::Dot && IconOf(9999, 0xb) == Icon::Accept);
    CHECK(IconOf(REAPER_CHOICE_ID, KIND_PLAIN) == Icon::Onward && IconOf(REAPER_RETURN_ID, KIND_PLAIN) == Icon::Back && IconOf(HERO_BASE + HERO_LEAVE, KIND_PLAIN) == Icon::Leave);
    CHECK(IconOf(REAPER_REVIVE_ID, KIND_PLAIN) == Icon::Revive && IconOf(PAUSE_RESUME_ID, KIND_PLAIN) == Icon::Resume && IconOf(REAPER_REST_ID, KIND_PLAIN) == Icon::Accept);
    // a stage row's text
    auto t = StageParts("Onward to Regent Valley");
    CHECK(t.kicker == "Onward to" && t.name == "Regent Valley" && t.sub.empty());
    t = StageParts("Onward to Regent Valley, leading Althea");
    CHECK(t.kicker == "Onward to" && t.name == "Regent Valley" && t.sub == "Leading Althea");
    t = StageParts("Onward");
    CHECK(t.kicker.empty() && t.name == "Onward" && t.sub.empty());
    t = StageParts("Onward to ");
    CHECK(t.kicker.empty() && t.name == "Onward to ");
    CHECK(std::string(Numeral(1)) == "I" && std::string(Numeral(4)) == "IV" && std::string(Numeral(6)) == "VI" && std::string(Numeral(7)).empty() && std::string(Numeral(0)).empty());
    printf("dialog_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
