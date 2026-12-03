#pragma once
// OpenGW Toolbox: the kit player. It draws the video kit's interface pieces over the game: toasts, a stage band, full-screen cards
// (drawn here from the kit's fonts and colours), and the kit's own rendered PNGs as stills, frame sequences and buttons.
// Everything it shows comes from kit/ beside the DLL: fonts/, the PNGs and reel.txt (one timed cue a line, Kit.h). With no kit/ it does nothing.
// The engine feeds it: at each load it says "/knob overlay 1", and from then the engine's events come as chat texts starting "#kit|", one cue
// each, taken here before the client shows them. /kit <cue without its time> plays one cue by hand; /kit reel plays reel.txt.
#include <ToolboxModule.h>

#include <GWCA/Utilities/Hook.h>

#include <d3d9.h>

class OpenGWKit : public ToolboxModule {
    OpenGWKit() = default;
    ~OpenGWKit() override = default;

public:
    static OpenGWKit& Instance()
    {
        static OpenGWKit instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Kit"; }
    [[nodiscard]] const char* Description() const override { return "Plays the kit's toasts, cards and buttons over the game"; }
    bool HasSettings() override { return false; }

    void Initialize() override;
    void Terminate() override;
    void Draw(IDirect3DDevice9* device) override;
    bool WndProc(UINT msg, WPARAM wparam, LPARAM lparam) override; // handed to each Feature (KitDraw.h)

private:
    GW::HookEntry command_entry;
};
