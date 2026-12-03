#pragma once
// OpenGW Toolbox: the client's own windows as a dev playtest starts (author, 3 Dec): the compass at half its size (its top right corner kept),
// the weapon-set bar hidden, the bags window closed. Done once a client session, a moment after the first map is in, so whatever the player
// then opens or drags stays theirs. Nothing is sent to the server: these are the client's window positions.
#include <ToolboxModule.h>

class OpenGWLayout : public ToolboxModule {
    OpenGWLayout() = default;
    ~OpenGWLayout() override = default;

public:
    static OpenGWLayout& Instance()
    {
        static OpenGWLayout instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Layout"; }
    [[nodiscard]] const char* Description() const override { return "Starts a playtest with a small compass, no weapon-set bar and the bags closed"; }
    bool HasSettings() override { return false; }

    void Update(float delta) override;

private:
    float loaded_for = 0.f;
    bool done = false, bar_done = false;
};
