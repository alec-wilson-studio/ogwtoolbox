#include "stdafx.h"

#include <GWCA/Managers/MemoryMgr.h>

#include <Logger.h>

#include "OpenGWGuard.h"
#include "OpenGWPointer.h"

void OpenGWPointer::Update(float)
{
    static const bool off = [] { // DEMO_POINTER_HOLD=0 in the launcher's environment turns this off
        char v[8] = {};
        return GetEnvironmentVariableA("DEMO_POINTER_HOLD", v, sizeof(v)) == 1 && v[0] == '0';
    }();
    bool want = false;
    if (!off && OpenGWGuard::IsOn()) {
        const HWND gw = GW::MemoryMgr::GetGWWindowHandle();
        CURSORINFO ci{};
        ci.cbSize = sizeof(ci);
        const bool hidden = GetCursorInfo(&ci) && !(ci.flags & CURSOR_SHOWING);
        const bool down = ((GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_LBUTTON)) & 0x8000) != 0;
        want = gw && GetForegroundWindow() == gw && hidden && down;
    }
    if (want) {
        if (!held) {
            held = true;
            GetCursorPos(&at);
            if (holds++ < 20) Log::Log("OpenGW pointer: held at %ld,%ld\n", at.x, at.y);
        }
        const RECT one{at.x, at.y, at.x + 1, at.y + 1};
        ClipCursor(&one); // each frame: the client lifts the clip itself as the drag starts
    }
    else if (held) {
        held = false;
        ClipCursor(nullptr);
        if (holds <= 20) Log::Log("OpenGW pointer: let go\n");
    }
}

void OpenGWPointer::Terminate()
{
    if (held) ClipCursor(nullptr);
    held = false;
    ToolboxModule::Terminate();
}
