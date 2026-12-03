#include "stdafx.h"

#include <GWCA/Constants/Constants.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/UIMgr.h>

#include <Logger.h>

#include "OpenGWGuard.h"
#include "OpenGWLayout.h"

namespace {
    // A window's position is two points whose meaning depends on its anchoring (state): rather than decode that, ask the client's own
    // reading of a copy (xAxis / yAxis) how each point moves each edge, and solve for the edges wanted. One axis at a time: it is linear.
    bool Solve(const float l0, const float r0, const float la, const float ra, const float lb, const float rb, const float want_l, const float want_r, float& da, float& db)
    {
        const float a11 = la - l0, a12 = lb - l0, a21 = ra - r0, a22 = rb - r0, det = a11 * a22 - a12 * a21;
        if (std::fabs(det) < 1e-4f) return false;
        const float bl = want_l - l0, br = want_r - r0;
        da = (bl * a22 - a12 * br) / det;
        db = (a11 * br - bl * a21) / det;
        return true;
    }

    // The weapon-set bar: its saved state to hidden, and the frame that is up hidden too. The client puts it back at each map load,
    // so this runs at each.
    void HideWeaponBar()
    {
        GW::UI::SetWindowVisible(GW::UI::WindowID_WeaponBar, false);
        if (auto* f = GW::UI::GetFrameByLabel(L"WeaponBar")) GW::UI::SetFrameVisible(f, false);
    }

    void Apply()
    {
        if (auto* pos = GW::UI::GetWindowPosition(GW::UI::WindowID_Compass)) {
            GW::UI::WindowPosition p = *pos, a = p, b = p;
            const float l = p.left(1.f, false), r = p.right(1.f, false), t = p.top(1.f, false), bt = p.bottom(1.f, false);
            const float w = r - l, h = bt - t;
            float dax = 0.f, dbx = 0.f, day = 0.f, dby = 0.f;
            a.p1.x += 1.f;
            b.p2.x += 1.f;
            const bool okx = Solve(l, r, a.left(1.f, false), a.right(1.f, false), b.left(1.f, false), b.right(1.f, false), r - w * 0.5f, r, dax, dbx);
            a = p, b = p;
            a.p1.y += 1.f;
            b.p2.y += 1.f;
            const bool oky = Solve(t, bt, a.top(1.f, false), a.bottom(1.f, false), b.top(1.f, false), b.bottom(1.f, false), t, t + h * 0.5f, day, dby);
            if (okx && oky && w > 60.f && h > 60.f) {
                GW::UI::WindowPosition n = p;
                n.p1.x += dax, n.p2.x += dbx, n.p1.y += day, n.p2.y += dby;
                const bool set = GW::UI::SetWindowPosition(GW::UI::WindowID_Compass, &n);
                Log::Log("OpenGW layout: compass %.0fx%.0f at %.0f,%.0f -> %.0fx%.0f at %.0f,%.0f (state %x, set %d)\n", w, h, l, t, n.width(), n.height(), n.left(1.f, false), n.top(1.f, false), p.state, set ? 1 : 0);
            }
            else {
                Log::Log("OpenGW layout: compass left as it is (%.0fx%.0f, state %x, solved %d %d)\n", w, h, p.state, okx ? 1 : 0, oky ? 1 : 0);
            }
        }
        HideWeaponBar();
        // The bags: the saved state says closed while the window stands open, so the window itself is looked for by its label and, found
        // and showing, closed with the client's own key action (a toggle: used only when it is seen open).
        GW::UI::Frame* bags = nullptr;
        const wchar_t* found = L"-";
        for (const wchar_t* label : {L"InventoryBags", L"InvBags", L"Bags", L"InvAggregate", L"InventoryAggregate", L"InvBag"}) {
            if (auto* f = GW::UI::GetFrameByLabel(label)) {
                bags = f;
                found = label;
                break;
            }
        }
        const auto* saved = GW::UI::GetWindowPosition(GW::UI::WindowID_InventoryBags);
        const bool open = bags && bags->IsCreated() && bags->IsVisible();
        if (open) GW::UI::Keypress(GW::UI::ControlAction_ToggleAllBags);
        Log::Log("OpenGW layout: bags frame %ls %u, saved state %x: %s\n", found, bags ? bags->frame_id : 0, saved ? saved->state : 0, open ? "open, closed with the bags key" : "not seen open");
    }
}

void OpenGWLayout::Update(const float delta)
{
    if (!OpenGWGuard::IsOn() || !GW::Map::GetIsMapLoaded() || GW::Map::GetInstanceType() == GW::Constants::InstanceType::Loading) {
        loaded_for = 0.f;
        bar_done = false;
        return;
    }
    loaded_for += delta; // Toolbox's delta is in seconds
    if (loaded_for < 3.f) return;
    if (!done) { // once a session: the compass and the bags
        done = bar_done = true;
        GW::GameThread::Enqueue([] { Apply(); });
    }
    else if (!bar_done) { // each map: the weapon-set bar
        bar_done = true;
        GW::GameThread::Enqueue([] { HideWeaponBar(); });
    }
}
