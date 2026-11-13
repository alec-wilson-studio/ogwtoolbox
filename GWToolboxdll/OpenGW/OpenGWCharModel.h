#pragma once
#include <ToolboxModule.h>

class OpenGWCharModel : public ToolboxModule {
    OpenGWCharModel() = default;
    ~OpenGWCharModel() override = default;

public:
    static OpenGWCharModel& Instance()
    {
        static OpenGWCharModel instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Character Model"; }
    [[nodiscard]] const char* Description() const override { return "The character screen draws a hero's own body"; }
    bool HasSettings() override { return false; }

    void Initialize() override;
    void Terminate() override;
};
