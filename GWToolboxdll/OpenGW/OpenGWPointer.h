#pragma once
// OpenGW Toolbox: the pointer stays where it was pressed while the game turns the camera (author, 3 Dec).
// The client does not hold the pointer itself: on a right-button drag it hides the cursor, lets it travel, and on release puts it back
// with SetCursorPos. Under Wine on a Wayland desktop that last move is refused once the hidden pointer has left the game's window (a small
// window makes that easy), so the pointer comes back wherever it wandered. While a mouse button is down and the game has the cursor
// hidden, this clips the cursor to the one pixel it was pressed at: Wine then grabs the pointer, the desktop locks it, and the game
// still gets its relative motion. Released (or the cursor shown again), the clip is lifted. Nothing is sent to the server.
#include <ToolboxModule.h>

class OpenGWPointer : public ToolboxModule {
    OpenGWPointer() = default;
    ~OpenGWPointer() override = default;

public:
    static OpenGWPointer& Instance()
    {
        static OpenGWPointer instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Pointer"; }
    [[nodiscard]] const char* Description() const override { return "Holds the pointer in place while the camera is turned"; }
    bool HasSettings() override { return false; }

    void Update(float delta) override;
    void Terminate() override;

private:
    bool held = false;
    POINT at{};
    int holds = 0;
};
