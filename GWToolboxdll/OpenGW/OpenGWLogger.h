#pragma once
// OpenGW Toolbox (spec): the live PassiveLogger, built in. Records what the client receives (server messages, decoded with the
// game's own descriptors, text hashed), periodic snapshots, agent positions and vitals (A7) to <toolbox folder>/logs/PassiveLogger/<UTC>/.
// Passive: it sends nothing and changes no message. Record is on by default.
#include <ToolboxModule.h>

class OpenGWLogger : public ToolboxModule {
    OpenGWLogger() = default;
    ~OpenGWLogger() override = default;

public:
    static OpenGWLogger& Instance()
    {
        static OpenGWLogger instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Logger"; }
    [[nodiscard]] const char* Description() const override { return "the PassiveLogger: server messages, snapshots and positions to logs/PassiveLogger"; }

    struct Settings {
        bool enabled = true;      // Record; the plugin's default was off, the bundle records from the first start
        int snapshot_seconds = 10; // the plugin's default
        int pos_ms = 250;          // OpenGW: positions record interval, 0 = off
        int vit_ms = 1000;         // OpenGW (A7): vitals and party state record interval, 0 = off
        int rotate_mb = 64;        // the plugin's default
    };
    static Settings settings;

    void Initialize() override;
    void LoadSettings(SettingsDoc& doc, ToolboxIni* legacy) override;
    void SaveSettings(SettingsDoc& doc) override;
    void Update(float) override;
    void DrawSettingsInternal() override;
    void SignalTerminate() override;
    bool CanTerminate() override;
    void Terminate() override;
};
