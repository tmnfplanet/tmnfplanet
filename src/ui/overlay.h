#pragma once

#include <string>
#include <unordered_map>

struct ImFont;

namespace op {

struct HudWidgetState {
    float x = 0.0f;
    float y = 0.0f;
    float defaultX = 0.0f;
    float defaultY = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    bool initialized = false;
    bool dragging = false;
};

class Overlay {
public:
    static Overlay& Instance();

    void RenderFrame(void* d3dDevice, void* gameHwnd);
    void OnDeviceLost();
    void OnDeviceReset();
    void Shutdown();

    bool IsInitialized() const { return initialized_; }
    bool IsOverlayVisible() const { return overlayVisible_; }
    void SetOverlayVisible(bool visible) {
        overlayVisible_ = visible;
        if (!visible) {
            hudEditMode_ = false;
        }
    }
    void ToggleOverlay() { SetOverlayVisible(!overlayVisible_); }

    bool IsHudEditMode() const { return hudEditMode_; }
    void SetHudEditMode(bool enabled) { hudEditMode_ = enabled; }
    void ToggleHudEditMode() { hudEditMode_ = !hudEditMode_; }

    bool IsHudInteractiveHovered() const { return hudInteractiveHovered_; }
    void SetHudInteractiveHovered(bool hovered) {
        if (hovered) hudInteractiveHovered_ = true;
    }

    // Registers/updates a moveable HUD widget and returns its current screen position.
    void UpdateHudWidget(
        const std::string& id,
        float defaultX,
        float defaultY,
        float width,
        float height,
        float& outX,
        float& outY
    );
    void SetHudWidgetPos(const std::string& id, float x, float y);
    void ResetHudWidgetPos(const std::string& id);
    void ResetAllHudPositions();

    ImFont* GetDefaultFont() const { return fontDefault_; }
    ImFont* GetBoldFont() const { return fontBold_; }
    ImFont* GetBigBoldFont() const { return fontBigBold_; }
    ImFont* GetMonoFont() const { return fontMono_; }

private:
    Overlay() = default;

    bool InitImGui(void* d3dDevice, void* gameHwnd);
    void LoadFonts();
    void ApplyTMNFPlanetTheme();
    void LoadHudLayout();
    void SaveHudLayout() const;

    void RenderTopMenuBar();
    void RenderHudEditBanner();
    void RenderPluginManagerWindow();
    void RenderLogWindow();
    void RenderInspectorWindow();
    void RenderScriptConsoleWindow();
    void RenderAboutWindow();

    bool initialized_ = false;
    bool overlayVisible_ = true; // Starts visible on first launch so user immediately sees TMNFPlanet
    bool hudEditMode_ = false;
    bool hudInteractiveHovered_ = false;

    ImFont* fontDefault_ = nullptr;
    ImFont* fontBold_ = nullptr;
    ImFont* fontBigBold_ = nullptr;
    ImFont* fontMono_ = nullptr;

    std::unordered_map<std::string, HudWidgetState> hudWidgets_;

    bool showPluginManager_ = false;
    bool showLogWindow_ = false;
    bool showInspector_ = false;
    bool showScriptConsole_ = false;
    bool showAbout_ = false;

    // Log window state
    bool logAutoScroll_ = true;
    bool logShowDebug_ = true;
    bool logShowInfo_ = true;
    bool logShowWarn_ = true;
    bool logShowError_ = true;
    char logFilter_[128] = {};

    // Memory inspector state
    char memAddrBuf_[32] = "00D6A2A4";
    char patternBuf_[128] = "8B 0D ? ? ? ? 85 C9";
    std::string patternResult_;

    // Script console state
    char scriptBuf_[4096] = "print(\"Hello from TMNFPlanet console! FPS: \" + Game::GetFPS());\n";
    std::string scriptLastStatus_;
};

} // namespace op
