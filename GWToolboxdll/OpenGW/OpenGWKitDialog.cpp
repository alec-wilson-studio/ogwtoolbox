#include "stdafx.h"

#include <GWCA/Managers/AgentMgr.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/UIMgr.h>

#include <atomic>
#include <sstream>

#include <Logger.h>
#include <Modules/DialogModule.h>
#include <Utils/EncString.h>

#include "DialogRules.h"
#include "KitDraw.h"

// The client's own dialog box, drawn by the kit at level 3 (KitDraw.h L3: the look of the client's own windows). /kit dialog on: while a dialog is open (DialogModule holds its body and buttons) the
// client's box is hidden and one of the kit's is drawn in its place; a click sends the same dialog id the client's button would
// (DialogModule::SendDialog, the only send here). /kit dialog off: the client's box again. The choice lasts the session: it is saved nowhere
// and every start is off. Which layout draws a box is DialogRules.h's answer from the button ids; anything it does not know is the generic box.
// /kit dialog sample generic|cards|reaper|paused|confirm|off shows a made-up box of that layout (dev: its clicks send nothing).
namespace {
    using namespace OpenGWKitDraw;
    using namespace OpenGWDialogRules;

    constexpr float IN_S = 0.22f; // the fade and rise in

    struct Box {
        std::vector<Button> buttons;
        std::string body, name;
        bool sample = false;
    };

    std::atomic<bool> dialog_on = false;
    GuiUtils::EncString body_text, name_text;
    bool drawn = false, hid = false, places_logged = false;
    std::string shown_key;
    double now_s = 0.0, shown_at = 0.0, gone_at = -10.0;
    Box sample;

    // The frame being drawn: the window's draw list, the scale, the fade's level, the panel's corners.
    struct Pen {
        Frame f{};
        ImDrawList* dl = nullptr;
        float s = 1.f, a = 1.f;
        ImVec2 at, end;
        bool log = false;
    } pen;

    ImU32 C(const uint32_t rgb, const float alpha = 1.f) { return Col(rgb, alpha * pen.a); }

    // One line, with the client's drop shadow.
    void Say(ImFont* font, const float size, const float x, const float y, const uint32_t rgb, const std::string& text, const float align = 0.f) { L3::Label(pen.f, font, size, x, y, rgb, pen.a, text, align); }

    std::vector<std::string> Wrap(ImFont* font, const float size, const std::string& text, const float width)
    {
        std::vector<std::string> lines;
        std::string line, word;
        std::istringstream words(text);
        while (words >> word) {
            const std::string longer = line.empty() ? word : line + " " + word;
            if (!line.empty() && TextWidth(font, size, longer) > width) {
                lines.push_back(line);
                line = word;
            }
            else line = longer;
        }
        if (!line.empty()) lines.push_back(line);
        return lines;
    }

    // Lines set from y down, each aligned on x; returns the height they took.
    float Set(ImFont* font, const float size, const std::vector<std::string>& lines, const float x, const float y, const uint32_t rgb, const float align, const float leading = 1.4f)
    {
        for (size_t i = 0; i < lines.size(); i++) Say(font, size, x, y + static_cast<float>(i) * size * leading, rgb, lines[i], align);
        return static_cast<float>(lines.size()) * size * leading;
    }

    // The largest size up to `size` at which the text fits the width (never under 60% of it).
    float Fit(ImFont* font, float size, const std::string& text, const float width)
    {
        const float least = size * 0.6f;
        while (size > least && TextWidth(font, size, text) > width) size *= 0.95f;
        return size;
    }

    void Mark(const Icon icon, const ImVec2 c, const float r, const ImU32 col, const float thick)
    {
        const auto p = [&](const float x, const float y) { return ImVec2(c.x + x * r, c.y + y * r); };
        auto* dl = pen.dl;
        switch (icon) {
            case Icon::Accept:
                dl->AddLine(p(-0.52f, 0.02f), p(-0.14f, 0.4f), col, thick);
                dl->AddLine(p(-0.14f, 0.4f), p(0.54f, -0.4f), col, thick);
                break;
            case Icon::Decline:
                dl->AddLine(p(-0.4f, -0.4f), p(0.4f, 0.4f), col, thick);
                dl->AddLine(p(-0.4f, 0.4f), p(0.4f, -0.4f), col, thick);
                break;
            case Icon::Leave: // out of a doorway
                dl->AddLine(p(-0.08f, -0.48f), p(-0.52f, -0.48f), col, thick);
                dl->AddLine(p(-0.52f, -0.48f), p(-0.52f, 0.48f), col, thick);
                dl->AddLine(p(-0.52f, 0.48f), p(-0.08f, 0.48f), col, thick);
                dl->AddLine(p(-0.16f, 0.f), p(0.56f, 0.f), col, thick);
                dl->AddLine(p(0.28f, -0.28f), p(0.56f, 0.f), col, thick);
                dl->AddLine(p(0.28f, 0.28f), p(0.56f, 0.f), col, thick);
                break;
            case Icon::Onward:
                dl->AddLine(p(-0.55f, 0.f), p(0.5f, 0.f), col, thick);
                dl->AddLine(p(0.14f, -0.36f), p(0.5f, 0.f), col, thick);
                dl->AddLine(p(0.14f, 0.36f), p(0.5f, 0.f), col, thick);
                break;
            case Icon::Back:
                dl->AddLine(p(0.55f, 0.f), p(-0.5f, 0.f), col, thick);
                dl->AddLine(p(-0.14f, -0.36f), p(-0.5f, 0.f), col, thick);
                dl->AddLine(p(-0.14f, 0.36f), p(-0.5f, 0.f), col, thick);
                break;
            case Icon::Revive:
                dl->AddLine(p(0.f, -0.48f), p(0.f, 0.48f), col, thick);
                dl->AddLine(p(-0.48f, 0.f), p(0.48f, 0.f), col, thick);
                break;
            case Icon::Resume:
                dl->AddTriangleFilled(p(-0.3f, -0.46f), p(0.5f, 0.f), p(-0.3f, 0.46f), col);
                break;
            case Icon::Reward: // a coin
                dl->AddCircle(c, r * 0.5f, col, 0, thick);
                dl->AddCircleFilled(c, r * 0.18f, col);
                break;
            case Icon::Dot:
                dl->AddCircleFilled(c, r * 0.24f, col);
                break;
        }
    }
    // A choice's meaning is its icon's colour: go, danger, the way on, or plain.
    uint32_t MarkInk(const Icon icon)
    {
        return icon == Icon::Accept || icon == Icon::Revive || icon == Icon::Resume ? L3::GO : icon == Icon::Decline || icon == Icon::Leave ? L3::DANGER : icon == Icon::Onward || icon == Icon::Reward ? L3::HEAD : L3::GLYPH;
    }

    struct Hit {
        ImVec2 p0, p1;
        bool hot = false, down = false;
    };

    // Button i of the box as a control over this rectangle: logs where it is (once a box), and sends its id on a click.
    Hit Press(const Box& box, const size_t i, const ImVec2 p0, const ImVec2 size)
    {
        ImGui::SetCursorScreenPos(p0);
        ImGui::PushID(static_cast<int>(i));
        const bool clicked = ImGui::InvisibleButton("##pick", size);
        const Hit h{ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::IsItemHovered(), ImGui::IsItemActive()};
        ImGui::PopID();
        const auto& b = box.buttons[i];
        if (pen.log) Log::Log("OpenGW kit: dialog button %u at %d,%d\n", b.id, static_cast<int>((h.p0.x + h.p1.x) * 0.5f), static_cast<int>((h.p0.y + h.p1.y) * 0.5f));
        if (clicked && box.sample) {
            Log::Log("OpenGW kit: dialog sample pick %u (%s): nothing sent\n", b.id, b.label.c_str());
            sample = Box{};
        }
        else if (clicked) {
            Log::Log("OpenGW kit: dialog pick %u (%s)\n", b.id, b.label.c_str());
            DialogModule::SendDialog(b.id);
        }
        return h;
    }

    // A button's role tint by its icon: go is green, a way out wine; anything else takes the box's theme.
    uint32_t RoleOf(const Icon icon, const uint32_t theme)
    {
        return icon == Icon::Accept || icon == Icon::Revive || icon == Icon::Resume ? L3::GREEN : icon == Icon::Decline || icon == Icon::Leave ? L3::WINE : theme;
    }

    // A button as the client's dialogs set one: a hollow cell the width of the box, its icon first, the label left aligned. role: its wash.
    void Row(const Hit& h, const std::string& label, const Icon icon, float size, const uint32_t role)
    {
        const float s = pen.s, dy = h.down ? 1.f : 0.f, cy = (h.p0.y + h.p1.y) * 0.5f + dy, mark = size * 0.6f, x = h.p0.x + 18.f * s;
        L3::Cell(pen.dl, h.p0, h.p1, s, pen.a, h.hot, h.down, false, false, role);
        Mark(icon, ImVec2(x + mark, cy), mark, C(MarkInk(icon)), std::max(1.8f, 2.6f * s));
        const std::string text = label.empty() ? "..." : label;
        const float tx = x + 2.f * mark + 14.f * s;
        size = Fit(L3::Sans(), size, text, h.p1.x - tx - 16.f * s);
        Say(L3::Sans(), size, tx, cy - size * 0.54f, L3::CellInk(h.hot, h.down), text);
    }

    constexpr float PAD = 30.f, TOP = 22.f, FOOT = 28.f, ROW = 52.f, ROW_GAP = 8.f, HEAD_SIZE = 34.f, BODY_SIZE = 23.f, LABEL_SIZE = 21.f; // on the kit's canvas

    // The window a layout draws in: a panel w by h (screen pixels) centred on cx, cy, risen into place as it fades in. False: nothing to draw in.
    bool Open(const Frame& f, const float w, const float h, const float cx, const float cy)
    {
        const float rise = (1.f - pen.a) * 16.f * f.s;
        pen.at = ImVec2(std::round(std::clamp(cx - w * 0.5f, 8.f, std::max(8.f, f.w - w - 8.f))), std::round(std::clamp(cy - h * 0.5f, 8.f, std::max(8.f, f.h - h - 8.f)) + rise));
        pen.end = ImVec2(pen.at.x + w, pen.at.y + h);
        ImGui::SetNextWindowPos(pen.at, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        const bool ok = ImGui::Begin("##OpenGWKitDialog", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
        pen.dl = ImGui::GetWindowDrawList();
        pen.f = Frame{pen.dl, f.w, f.h, f.s};
        pen.dl->PushClipRectFullScreen(); // the frame's halo stands outside the panel
        return ok;
    }
    void Close()
    {
        pen.dl->PopClipRect();
        ImGui::End();
        ImGui::PopStyleVar(3);
    }

    // The head of a box: a small label over it (if any), then the heading, left aligned, nothing ruled under it. Returns the y below it.
    float Head(const std::string& label, const std::vector<std::string>& heading, const float x, float y)
    {
        const float s = pen.s;
        if (!label.empty()) {
            Say(L3::Sans(), LABEL_SIZE * s, x, y, L3::INK2, label);
            y += 28.f * s;
        }
        if (!heading.empty()) y += Set(L3::Head(), HEAD_SIZE * s, heading, x, y, L3::HEAD, 0.f, 1.15f) + 10.f * s;
        return y;
    }
    float HeadHeight(const std::string& label, const std::vector<std::string>& heading)
    {
        return (label.empty() ? 0.f : 28.f * pen.s) + (heading.empty() ? 0.f : static_cast<float>(heading.size()) * HEAD_SIZE * pen.s * 1.15f + 10.f * pen.s);
    }
    std::vector<std::string> One(const std::string& line) { return line.empty() ? std::vector<std::string>{} : std::vector<std::string>{line}; }

    // ---- the generic box: the speaker's name, the body, a row a button with its mark ------------------------------------------
    void DrawGeneric(const Frame& f, const Box& box)
    {
        const float s = f.s, pad = PAD * s, w = 660.f * s, row = ROW * s, gap = ROW_GAP * s, body_size = BODY_SIZE * s;
        const auto body = Wrap(L3::Sans(), body_size, box.body, w - 2.f * pad);
        const auto name = One(box.name.empty() ? std::string() : Wrap(L3::Head(), HEAD_SIZE * s, box.name, w - 2.f * pad).front());
        const float body_h = static_cast<float>(body.size()) * body_size * 1.4f + (body.empty() ? 0.f : 14.f * s), n = static_cast<float>(box.buttons.size());
        const float h = TOP * s + HeadHeight({}, name) + body_h + n * (row + gap) - gap + FOOT * s;
        if (Open(f, w, h, f.X(930.f), f.h * 0.47f)) {
            const ImVec2 at = pen.at;
            L3::Window(pen.dl, pen.at, pen.end, s, pen.a, L3::VIOLET);
            float y = Head({}, name, at.x + pad, at.y + TOP * s);
            y += Set(L3::Sans(), body_size, body, at.x + pad, y, L3::INK, 0.f) + (body.empty() ? 0.f : 14.f * s);
            for (size_t i = 0; i < box.buttons.size(); i++) {
                const auto& b = box.buttons[i];
                Row(Press(box, i, ImVec2(at.x + pad, y), ImVec2(w - 2.f * pad, row)), b.label, IconOf(b.id, b.icon), BODY_SIZE * s, RoleOf(IconOf(b.id, b.icon), L3::VIOLET));
                y += row + gap;
            }
        }
        Close();
    }

    // ---- the Paused box: the word as the heading and one way on -------------------------------------------------------------
    void DrawPaused(const Frame& f, const Box& box)
    {
        const float s = f.s, pad = PAD * s, w = 440.f * s, row = ROW * s;
        const auto word = One(box.body.empty() ? "Paused" : box.body);
        const float h = TOP * s + HeadHeight({}, word) + 6.f * s + row + FOOT * s;
        if (Open(f, w, h, f.w * 0.5f, f.h * 0.3f)) {
            L3::Window(pen.dl, pen.at, pen.end, s, pen.a, L3::STEEL);
            const float y = Head({}, word, pen.at.x + pad, pen.at.y + TOP * s) + 6.f * s;
            Row(Press(box, 0, ImVec2(pen.at.x + pad, y), ImVec2(w - 2.f * pad, row)), box.buttons[0].label, Icon::Resume, BODY_SIZE * s, L3::GREEN);
        }
        Close();
    }

    // ---- a confirm: the name, the offer, then the way ahead and the way back under it ----------------------------------------
    void DrawConfirm(const Frame& f, const Box& box)
    {
        const float s = f.s, w = 700.f * s, pad = PAD * s, body_size = BODY_SIZE * s, row = ROW * s, gap = ROW_GAP * s;
        const size_t yes = ConfirmYes(box.buttons);
        const bool two = box.buttons.size() > 1;
        const auto body = Wrap(L3::Sans(), body_size, box.body, w - 2.f * pad);
        const auto name = One(box.name.empty() ? std::string() : Wrap(L3::Head(), HEAD_SIZE * s, box.name, w - 2.f * pad).front());
        const float body_h = static_cast<float>(body.size()) * body_size * 1.4f + 14.f * s;
        const float h = TOP * s + HeadHeight({}, name) + body_h + row + (two ? gap + row : 12.f * s + LABEL_SIZE * s) + FOOT * s;
        if (Open(f, w, h, f.w * 0.5f, f.h * 0.45f)) {
            const ImVec2 at = pen.at;
            L3::Window(pen.dl, pen.at, pen.end, s, pen.a, L3::VIOLET);
            float y = Head({}, name, at.x + pad, at.y + TOP * s);
            y += Set(L3::Sans(), body_size, body, at.x + pad, y, L3::INK, 0.f) + 14.f * s;
            const auto& go = box.buttons[yes];
            Row(Press(box, yes, ImVec2(at.x + pad, y), ImVec2(w - 2.f * pad, row)), go.label, IconOf(go.id, go.icon), BODY_SIZE * s, L3::OCHRE); // the one main action
            y += row;
            if (two) {
                const auto& no = box.buttons[1 - yes];
                Row(Press(box, 1 - yes, ImVec2(at.x + pad, y + gap), ImVec2(w - 2.f * pad, row)), no.label, IconOf(no.id, no.icon), BODY_SIZE * s, RoleOf(IconOf(no.id, no.icon), L3::VIOLET));
            }
            else Say(L3::Sans(), LABEL_SIZE * s, at.x + pad, y + 12.f * s, L3::INK2, "Esc leaves it be.");
        }
        Close();
    }

    // ---- cards: one upright cell a pick, side by side; a Close is a row at the foot -----------------------------------------
    void DrawCards(const Frame& f, const Box& box)
    {
        const float s = f.s, pad = PAD * s, gap = 12.f * s, row = ROW * s;
        std::vector<size_t> picks;
        size_t close = box.buttons.size();
        for (size_t i = 0; i < box.buttons.size(); i++) {
            if (FamilyOf(box.buttons[i].id) == Family::Close) close = i;
            else picks.push_back(i);
        }
        const auto n = static_cast<float>(picks.size());
        const bool keep = FamilyOf(box.buttons[picks[0]].id) == Family::Keep;
        const uint32_t theme = FamilyOf(box.buttons[picks[0]].id) == Family::Profession ? L3::OCHRE : L3::VIOLET; // the kit's roles: the profession pick is ochre, a skill Grenth's violet
        const float card_w = std::min(372.f * s, (1210.f * s - (n - 1.f) * gap) / n), inner = std::max(n * card_w + (n - 1.f) * gap, 780.f * s), w = inner + 2.f * pad;
        const float name_size = (card_w > 300.f * s ? 26.f : 24.f) * s, numeral_size = 24.f * s, take_size = 22.f * s;
        std::vector<std::vector<std::string>> names;
        size_t most = 1;
        for (const size_t i : picks) {
            std::string label = box.buttons[i].label.empty() ? "..." : box.buttons[i].label;
            if (keep && label.rfind("Keep ", 0) == 0 && label.size() > 5) label = label.substr(5); // the engine's "Keep <skill>": the card names the skill, its foot says Keep
            names.push_back(Wrap(L3::Sans(), name_size, label, card_w - 30.f * s));
            most = std::max(most, names.back().size());
        }
        const float names_h = static_cast<float>(most) * name_size * 1.25f, card_h = 14.f * s + numeral_size + 12.f * s + names_h + 12.f * s + take_size * 1.3f + 16.f * s;
        const std::string count = picks.size() > 1 ? std::string("One of ") + std::vector<const char*>{"", "one", "two", "three", "four", "five", "six"}[picks.size()] : std::string();
        const float count_w = count.empty() ? 0.f : TextWidth(L3::Sans(), LABEL_SIZE * s, count) + 30.f * s;
        const auto title = Wrap(L3::Head(), HEAD_SIZE * s, box.body, inner - count_w);
        const float head = HeadHeight(box.name, title) + 6.f * s, foot = close < box.buttons.size() ? gap + row : 0.f, h = TOP * s + head + card_h + foot + FOOT * s;
        if (Open(f, w, h, f.w * 0.5f, f.h * 0.46f)) {
            const ImVec2 at = pen.at;
            L3::Window(pen.dl, pen.at, pen.end, s, pen.a, theme);
            float y = Head(box.name, title, at.x + pad, at.y + TOP * s) + 6.f * s;
            if (!count.empty()) Say(L3::Sans(), LABEL_SIZE * s, pen.end.x - pad, y - 16.f * s - LABEL_SIZE * s * 1.3f, L3::INK2, count, 1.f);
            float x = at.x + (w - (n * card_w + (n - 1.f) * gap)) * 0.5f;
            for (size_t k = 0; k < picks.size(); k++) {
                const Hit hit = Press(box, picks[k], ImVec2(x, y), ImVec2(card_w, card_h));
                const float dy = hit.down ? 1.f : 0.f, cx = std::round(x + card_w * 0.5f), top = hit.p0.y + dy;
                L3::Cell(pen.dl, hit.p0, hit.p1, s, pen.a, hit.hot, hit.down, false, false, theme);
                Say(L3::Head(), numeral_size, cx, top + 14.f * s, L3::INK2, Numeral(k + 1), 0.5f);
                float ny = top + 14.f * s + numeral_size + 12.f * s + (names_h - static_cast<float>(names[k].size()) * name_size * 1.25f) * 0.5f;
                for (const auto& line : names[k]) {
                    Say(L3::Sans(), Fit(L3::Sans(), name_size, line, card_w - 24.f * s), cx, ny, L3::CellInk(hit.hot, hit.down), line, 0.5f);
                    ny += name_size * 1.25f;
                }
                // the foot: the tick and what a click does
                const std::string take = keep ? "Keep" : "Take";
                const float mark = take_size * 0.5f, tw = TextWidth(L3::Sans(), take_size, take), fx = cx - (2.f * mark + 8.f * s + tw) * 0.5f, fy = hit.p1.y + dy - 16.f * s - take_size * 0.65f;
                Mark(Icon::Accept, ImVec2(fx + mark, fy), mark, C(L3::GO), std::max(1.5f, 2.2f * s));
                Say(L3::Sans(), take_size, fx + 2.f * mark + 8.f * s, fy - take_size * 0.54f, hit.hot ? 0xffffff : L3::INK2, take);
                x += card_w + gap;
            }
            if (close < box.buttons.size()) {
                const auto& b = box.buttons[close];
                Row(Press(box, close, ImVec2(at.x + pad, y + card_h + gap), ImVec2(w - 2.f * pad, row)), b.label, IconOf(b.id, b.icon), BODY_SIZE * s, RoleOf(IconOf(b.id, b.icon), theme));
            }
        }
        Close();
    }

    // ---- the Reaper: a tall row a stage on offer, then the ways that are not onward, each a row ------------------------------
    void DrawReaper(const Frame& f, const Box& box)
    {
        const float s = f.s, pad = PAD * s, w = 840.f * s, inner = w - 2.f * pad, stage_h = 76.f * s, row = ROW * s, gap = ROW_GAP * s;
        std::vector<size_t> stages, others;
        for (size_t i = 0; i < box.buttons.size(); i++) {
            const Family fam = FamilyOf(box.buttons[i].id);
            (fam == Family::Stage || fam == Family::Lead ? stages : others).push_back(i);
        }
        const auto title = Wrap(L3::Head(), HEAD_SIZE * s, box.body, inner);
        const float rows_h = static_cast<float>(stages.size()) * (stage_h + gap) + static_cast<float>(others.size()) * (row + gap) - gap;
        const float h = TOP * s + HeadHeight(box.name, title) + 6.f * s + rows_h + FOOT * s;
        if (Open(f, w, h, f.w * 0.5f, f.h * 0.45f)) {
            const ImVec2 at = pen.at;
            L3::Window(pen.dl, pen.at, pen.end, s, pen.a, L3::VIOLET);
            float y = Head(box.name, title, at.x + pad, at.y + TOP * s) + 6.f * s;
            for (const size_t i : stages) {
                const auto& b = box.buttons[i];
                const Hit hit = Press(box, i, ImVec2(at.x + pad, y), ImVec2(inner, stage_h));
                const float dy = hit.down ? 1.f : 0.f, top = hit.p0.y + dy, cy = (hit.p0.y + hit.p1.y) * 0.5f + dy, mark = 14.f * s, x = hit.p0.x + 20.f * s;
                L3::Cell(pen.dl, hit.p0, hit.p1, s, pen.a, hit.hot, hit.down, false, false, L3::VIOLET);
                Mark(Icon::Onward, ImVec2(x + mark, cy), mark, C(MarkInk(Icon::Onward)), std::max(1.5f, 2.4f * s));
                const StageText t = StageParts(b.label.empty() ? "..." : b.label);
                const float sub_w = t.sub.empty() ? 0.f : TextWidth(L3::Sans(), LABEL_SIZE * s, t.sub) + 30.f * s, tx = x + 2.f * mark + 16.f * s, room = hit.p1.x - tx - sub_w - 20.f * s;
                const float size = Fit(L3::Sans(), 27.f * s, t.name, room);
                const uint32_t ink = L3::CellInk(hit.hot, hit.down);
                if (t.kicker.empty()) Say(L3::Sans(), size, tx, cy - size * 0.54f, ink, t.name);
                else {
                    Say(L3::Sans(), LABEL_SIZE * s, tx, top + 10.f * s, L3::INK2, t.kicker);
                    Say(L3::Sans(), size, tx, top + 36.f * s + (27.f * s - size) * 0.5f, ink, t.name);
                }
                if (!t.sub.empty()) Say(L3::Sans(), LABEL_SIZE * s, hit.p1.x - 20.f * s, cy - LABEL_SIZE * s * 0.54f, L3::INK2, t.sub, 1.f);
                y += stage_h + gap;
            }
            for (const size_t i : others) {
                const auto& b = box.buttons[i];
                Row(Press(box, i, ImVec2(at.x + pad, y), ImVec2(inner, row)), b.label, IconOf(b.id, b.icon), BODY_SIZE * s, RoleOf(IconOf(b.id, b.icon), L3::VIOLET));
                y += row + gap;
            }
        }
        Close();
    }

    constexpr const char* LayoutName(const Layout l) { return l == Layout::Cards ? "cards" : l == Layout::Reaper ? "reaper" : l == Layout::Paused ? "paused" : l == Layout::Confirm ? "confirm" : "generic"; }

    // A made-up box of each layout, for looking at one the game is not showing (/kit dialog sample <layout>).
    bool Sample(const std::string& which, Box& box)
    {
        box = Box{};
        box.sample = true;
        if (which == "generic") {
            box.name = "A sample";
            box.body = "A made-up box. Its buttons send nothing.";
            box.buttons = {{HERO_BASE + 1, KIND_PLAIN, "Join my party"}, {HERO_BASE + HERO_LEAVE + 1, KIND_PLAIN, "Leave my party"}, {0x800107, KIND_REWARD, "Reward"}, {12345, 0, "Tell me more"}, {CLOSE_ID, KIND_CLOSE, "Close"}};
        }
        else if (which == "cards") {
            box.name = "A sample";
            box.body = "Take one for the rest of the run.";
            box.buttons = {{CAPTURE_BASE + 1, KIND_PLAIN, "The first skill"}, {CAPTURE_BASE + 2, KIND_PLAIN, "A second, longer skill name"}, {CAPTURE_BASE + 3, KIND_PLAIN, "The third"}, {CLOSE_ID, KIND_CLOSE, "Close"}};
        }
        else if (which == "reaper") {
            box.name = "A sample";
            box.body = "Where next?";
            box.buttons = {{REAPER_CHOICE_ID, KIND_PLAIN, "Onward to the first stage"}, {REAPER_CHOICE_ID + 1, KIND_PLAIN, "Onward to the second stage"}, {REAPER_LEAD_ID, KIND_PLAIN, "Onward to the first stage, leading a hero"},
                           {REAPER_RETURN_ID, KIND_PLAIN, "Return to the city"}, {REAPER_REST_ID, KIND_PLAIN, "Rest"}, {REAPER_REVIVE_ID, KIND_PLAIN, "Revive a hero (120 gold)"}};
        }
        else if (which == "paused") {
            box.body = "Paused";
            box.buttons = {{PAUSE_RESUME_ID, KIND_PLAIN, "Resume"}};
        }
        else if (which == "confirm") {
            box.name = "A sample";
            box.body = "A made-up offer that costs something. Go ahead?";
            box.buttons = {{90000, KIND_PLAIN, "Yes"}, {90001, KIND_CLOSE, "No"}};
        }
        else return false;
        return true;
    }

    struct DialogFeature : Feature {
        bool Command(const std::string& line) override
        {
            if (line == "dialog on" || line == "dialog off") {
                dialog_on = line == "dialog on";
                Log::Log("OpenGW kit: dialog boxes %s for this session\n", dialog_on ? "drawn by the kit" : "left to the client");
                return true;
            }
            if (line.rfind("dialog sample", 0) == 0) {
                const std::string which = Trim(line.substr(13));
                if (!Sample(which, sample)) sample = Box{};
                Log::Log("OpenGW kit: dialog sample %s\n", sample.sample ? which.c_str() : "off");
                return true;
            }
            return false;
        }

        void Draw(const Frame& f, IDirect3DDevice9*) override
        {
            now_s += ImGui::GetIO().DeltaTime;
            const auto& buttons = DialogModule::GetDialogButtons();
            const auto& labels = DialogModule::GetDialogButtonMessages();
            const bool open = dialog_on && !buttons.empty();
            if (open != drawn) {
                drawn = open;
                Log::Log("OpenGW kit: dialog %s (%u buttons)\n", open ? "drawn by the kit, the client's box hidden" : "left to the client", static_cast<uint32_t>(buttons.size()));
                if (!open) {
                    gone_at = now_s;
                }
            }
            // Only a box this code hid is shown again: the client's own hiding is not ours to undo.
            if (auto* box = GW::UI::GetFrameByLabel(L"NPCInteract"); box && box->IsCreated() && (open ? box->IsVisible() : hid && !box->IsVisible())) {
                GW::GameThread::Enqueue([open] {
                    if (auto* b = GW::UI::GetFrameByLabel(L"NPCInteract")) GW::UI::SetFrameVisible(b, !open);
                });
            }
            hid = open;
            Box box;
            if (open) {
                const uint32_t agent = DialogModule::GetDialogAgent();
                std::string key = std::to_string(agent) + ":";
                for (size_t i = 0; i < buttons.size(); i++) {
                    box.buttons.push_back({buttons[i]->dialog_id, buttons[i]->button_icon, i < labels.size() && labels[i] ? labels[i]->string() : std::string()});
                    key += std::to_string(buttons[i]->dialog_id) + ",";
                }
                if (const wchar_t* body = DialogModule::GetDialogBody(); body && body_text.encoded() != body) body_text.reset(body);
                box.body = body_text.string();
                // the speaker, as the client's box titles it: the agent's encoded name through Toolbox's own decode (empty until it lands)
                const wchar_t* enc = agent ? GW::Agents::GetAgentEncName(agent) : nullptr;
                if (enc && *enc) {
                    if (name_text.encoded() != enc) name_text.reset(enc);
                    box.name = name_text.string();
                }
                if (key != shown_key) {
                    if (now_s - gone_at > 0.3) shown_at = now_s; // the same box sent again (the Paused box is, at each refused input) does not rise in again
                    shown_key = key;
                    places_logged = false;
                }
                // Esc: the client does not close a box it is not showing (take dialog1), so the kit closes it, the way the server does: the
                // client's own "dialog body" message with no body (DialogModule reads the same message as the close). Nothing is sent.
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                    Log::Log("OpenGW kit: dialog: Esc, the box is closed\n");
                    GW::GameThread::Enqueue([agent] {
                        GW::UI::DialogBodyInfo none{};
                        none.agent_id = agent;
                        GW::UI::SendUIMessage(GW::UI::UIMessage::kDialogBody, &none);
                    });
                }
            }
            else {
                if (!sample.sample) {
                    if (now_s - gone_at > 0.3) shown_key.clear();
                    return;
                }
                box = sample;
                if (const std::string key = "sample:" + box.body; shown_key != key) {
                    shown_key = key;
                    shown_at = now_s;
                    places_logged = false;
                }
            }
            const auto t = static_cast<float>(now_s - shown_at);
            const Layout layout = LayoutOf(box.buttons);
            pen = Pen{};
            pen.s = f.s;
            pen.a = EaseOut(Span(t, 0.f, IN_S));
            pen.log = !places_logged && t > IN_S + 0.15f; // where the buttons came to rest, once a box (a test clicks by these lines)
            if (pen.log) {
                places_logged = true;
                Log::Log("OpenGW kit: dialog layout %s%s, speaker \"%s\"\n", LayoutName(layout), box.sample ? " (sample)" : "", box.name.c_str());
            }
            switch (layout) {
                case Layout::Paused: DrawPaused(f, box); break;
                case Layout::Confirm: DrawConfirm(f, box); break;
                case Layout::Cards: DrawCards(f, box); break;
                case Layout::Reaper: DrawReaper(f, box); break;
                case Layout::Generic: DrawGeneric(f, box); break;
            }
        }
    } feature;

    const struct Registrar {
        Registrar() { Register(&feature); }
    } registrar;
}
