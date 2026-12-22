#include "ui/overlay.h"

#include "core/logger.h"
#include "core/paths.h"
#include "game/memory.h"
#include "game/tmnf_state.h"
#include "scripting/plugin_manager.h"
#include "scripting/script_engine.h"

#include <Windows.h>
#include <d3d9.h>
#include <shellapi.h>
#include <imgui.h>
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace op {

namespace {

// Resets D3D9 fixed-function, rasterizer, texture-stage, sampler, and stream states that
// ImGui_ImplDX9_SetupRenderState does not touch. During TMNF's post-race replay / finish
// camera, TMNF draws no 2D UI pass before Present(), leaving 3D / post-processing states
// active (e.g. texture transforms, texcoord generation, clip planes, color write masks,
// multisample masks, or offscreen render targets).
void SanitizeD3D9StateForOverlay(IDirect3DDevice9* device) {
    device->SetPixelShader(nullptr);
    device->SetVertexShader(nullptr);
    device->SetVertexDeclaration(nullptr);
    device->SetNPatchMode(0.0f);

    device->SetStreamSourceFreq(0, 1);
    for (UINT stream = 1; stream < 4; ++stream) {
        device->SetStreamSource(stream, nullptr, 0, 0);
        device->SetStreamSourceFreq(stream, 1);
    }

    // Output merger & color-write states not reset by ImGui_ImplDX9_SetupRenderState
    const DWORD kAllColorChannels =
        D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
        D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA;
    device->SetRenderState(D3DRS_COLORWRITEENABLE, kAllColorChannels);
    device->SetRenderState(D3DRS_COLORWRITEENABLE1, kAllColorChannels);
    device->SetRenderState(D3DRS_COLORWRITEENABLE2, kAllColorChannels);
    device->SetRenderState(D3DRS_COLORWRITEENABLE3, kAllColorChannels);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);

    // Clipping, vertex blending, point sprites, material/vertex color sources, fog modes
    device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    device->SetRenderState(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    device->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_TWEENFACTOR, 0);
    device->SetRenderState(D3DRS_POINTSPRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_POINTSCALEENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORVERTEX, TRUE);
    device->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
    device->SetRenderState(D3DRS_SPECULARMATERIALSOURCE, D3DMCS_COLOR2);
    device->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_MATERIAL);
    device->SetRenderState(D3DRS_EMISSIVEMATERIALSOURCE, D3DMCS_MATERIAL);
    device->SetRenderState(D3DRS_NORMALIZENORMALS, FALSE);
    device->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
    device->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);

    // Rasterizer, multisample mask, depth bias, and tessellation states
    device->SetRenderState(D3DRS_LASTPIXEL, TRUE);
    device->SetRenderState(D3DRS_DITHERENABLE, FALSE);
    device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, FALSE);
    device->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xFFFFFFFFu);
    device->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, FALSE);
    device->SetRenderState(D3DRS_DEPTHBIAS, 0);
    device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    device->SetRenderState(D3DRS_ENABLEADAPTIVETESSELLATION, FALSE);
    device->SetRenderState(D3DRS_PATCHEDGESTYLE, D3DPATCHEDGE_DISCRETE);

    // Disable texture coordinate wrapping across stages 0..7
    for (DWORD rs = D3DRS_WRAP0; rs <= D3DRS_WRAP7; ++rs) {
        device->SetRenderState(static_cast<D3DRENDERSTATETYPE>(rs), 0);
    }

    // Stage 0 texture coordinate generation, transform, and destination register
    device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    device->SetTextureStageState(0, D3DTSS_RESULTARG, D3DTA_CURRENT);
    device->SetTextureStageState(0, D3DTSS_COLORARG0, D3DTA_CURRENT);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG0, D3DTA_CURRENT);

    // Sampler 0 mip, wrap, anisotropy, and sRGB states
    device->SetSamplerState(0, D3DSAMP_ADDRESSW, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    device->SetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, 0);
    device->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, 0);
    device->SetSamplerState(0, D3DSAMP_MAXANISOTROPY, 1);
    device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
    device->SetSamplerState(0, D3DSAMP_ELEMENTINDEX, 0);

    // Unbind and disable secondary texture stages 1..7
    for (DWORD stage = 1; stage < 8; ++stage) {
        device->SetTexture(stage, nullptr);
        device->SetTextureStageState(stage, D3DTSS_COLOROP, D3DTOP_DISABLE);
        device->SetTextureStageState(stage, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        device->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, stage);
        device->SetTextureStageState(stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        device->SetTextureStageState(stage, D3DTSS_RESULTARG, D3DTA_CURRENT);
    }

    static constexpr D3DMATRIX kIdentity = { { {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    } } };
    device->SetTransform(D3DTS_TEXTURE0, &kIdentity);
}

} // namespace

Overlay& Overlay::Instance() {
    static Overlay instance;
    return instance;
}

bool Overlay::InitImGui(void* d3dDevice, void* gameHwnd) {
    if (!d3dDevice || !gameHwnd) {
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    static std::string iniPath = Paths::ImGuiIniFile().string();
    io.IniFilename = iniPath.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    LoadFonts();
    ApplyTMNFPlanetTheme();

    if (!ImGui_ImplWin32_Init(static_cast<HWND>(gameHwnd))) {
        Logger::Instance().Error("Overlay", "ImGui_ImplWin32_Init failed.");
        return false;
    }
    if (!ImGui_ImplDX9_Init(static_cast<IDirect3DDevice9*>(d3dDevice))) {
        Logger::Instance().Error("Overlay", "ImGui_ImplDX9_Init failed.");
        ImGui_ImplWin32_Shutdown();
        return false;
    }

    LoadHudLayout();

    initialized_ = true;
    Logger::Instance().Info("Overlay", "ImGui DX9 overlay initialized.");
    return true;
}

void Overlay::LoadHudLayout() {
    std::ifstream ifs(Paths::HudLayoutFile());
    if (!ifs.is_open()) {
        return;
    }

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string id = line.substr(0, eq);
        std::string coords = line.substr(eq + 1);
        size_t comma = coords.find(',');
        if (id.empty() || comma == std::string::npos) {
            continue;
        }
        try {
            float x = std::stof(coords.substr(0, comma));
            float y = std::stof(coords.substr(comma + 1));
            if (std::isfinite(x) && std::isfinite(y)) {
                auto& w = hudWidgets_[id];
                w.x = x;
                w.y = y;
                w.initialized = true;
            }
        } catch (...) {
            continue;
        }
    }
}

void Overlay::SaveHudLayout() const {
    std::ofstream ofs(Paths::HudLayoutFile(), std::ios::trunc);
    if (!ofs.is_open()) {
        return;
    }
    ofs << "# TMNFPlanet HUD widget positions (id=x,y)\n";
    for (const auto& [id, w] : hudWidgets_) {
        if (w.initialized) {
            ofs << id << "=" << std::fixed << std::setprecision(1) << w.x << "," << w.y << "\n";
        }
    }
}

void Overlay::UpdateHudWidget(
    const std::string& id,
    float defaultX,
    float defaultY,
    float width,
    float height,
    float& outX,
    float& outY
) {
    if (id.empty()) {
        outX = defaultX;
        outY = defaultY;
        return;
    }

    auto& w = hudWidgets_[id];
    w.defaultX = defaultX;
    w.defaultY = defaultY;
    w.width = (width > 16.0f) ? width : 16.0f;
    w.height = (height > 16.0f) ? height : 16.0f;

    if (!w.initialized) {
        w.x = defaultX;
        w.y = defaultY;
        w.initialized = true;
    }

    ImGuiIO& io = ImGui::GetIO();
    float dispW = (io.DisplaySize.x > 64.0f) ? io.DisplaySize.x : static_cast<float>(TMNFState::Instance().GetWindowWidth());
    float dispH = (io.DisplaySize.y > 64.0f) ? io.DisplaySize.y : static_cast<float>(TMNFState::Instance().GetWindowHeight());
    float maxX = std::max(0.0f, dispW - w.width);
    float maxY = std::max(0.0f, dispH - w.height);

    w.x = std::clamp(w.x, 0.0f, maxX);
    w.y = std::clamp(w.y, 0.0f, maxY);

    if (hudEditMode_) {
        ImGui::SetNextWindowPos(ImVec2(w.x, w.y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(w.width, w.height), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(16.0f, 16.0f));

        ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav;

        std::string winName = "##hud_edit_" + id;
        bool hovered = false;
        if (ImGui::Begin(winName.c_str(), nullptr, flags)) {
            ImGui::InvisibleButton("##drag_area", ImVec2(w.width, w.height));
            hovered = ImGui::IsItemHovered();
            if (hovered || w.dragging) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            }

            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
                w.dragging = true;
                w.x = std::clamp(w.x + io.MouseDelta.x, 0.0f, maxX);
                w.y = std::clamp(w.y + io.MouseDelta.y, 0.0f, maxY);
            } else if (w.dragging && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                w.dragging = false;
                if (io.KeyShift) {
                    w.x = std::clamp(std::round(w.x / 8.0f) * 8.0f, 0.0f, maxX);
                    w.y = std::clamp(std::round(w.y / 8.0f) * 8.0f, 0.0f, maxY);
                }
                SaveHudLayout();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(3);

        float drawX = w.x;
        float drawY = w.y;
        if (w.dragging && io.KeyShift) {
            drawX = std::clamp(std::round(w.x / 8.0f) * 8.0f, 0.0f, maxX);
            drawY = std::clamp(std::round(w.y / 8.0f) * 8.0f, 0.0f, maxY);
        }

        ImDrawList* dl = overlayVisible_ ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
        if (dl) {
            ImVec2 pMin(drawX, drawY);
            ImVec2 pMax(drawX + w.width, drawY + w.height);
            ImU32 fillCol = w.dragging
                ? IM_COL32(0, 214, 143, 44)
                : (hovered ? IM_COL32(56, 189, 248, 34) : IM_COL32(255, 255, 255, 14));
            ImU32 borderCol = w.dragging
                ? IM_COL32(0, 214, 143, 255)
                : (hovered ? IM_COL32(56, 189, 248, 245) : IM_COL32(235, 240, 248, 185));
            dl->AddRectFilled(pMin, pMax, fillCol, 8.0f);
            dl->AddRect(pMin, pMax, borderCol, 8.0f, 0, (w.dragging || hovered) ? 2.0f : 1.25f);

            char labelBuf[128];
            if (w.dragging || hovered) {
                std::snprintf(labelBuf, sizeof(labelBuf), "Locator: %s  (%.0f, %.0f)", id.c_str(), drawX, drawY);
            } else {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s", id.c_str());
            }
            ImFont* tagFont = fontBold_ ? fontBold_ : ImGui::GetFont();
            float tagFontSize = 13.0f;
            ImVec2 txtSize = tagFont->CalcTextSizeA(tagFontSize, FLT_MAX, 0.0f, labelBuf);
            float tagY = (drawY >= txtSize.y + 10.0f) ? (drawY - txtSize.y - 8.0f) : (drawY + 3.0f);
            ImVec2 tagMin(drawX, tagY);
            ImVec2 tagMax(drawX + txtSize.x + 14.0f, tagY + txtSize.y + 6.0f);
            dl->AddRectFilled(tagMin, tagMax, IM_COL32(14, 16, 21, 235), 4.0f);
            dl->AddRect(tagMin, tagMax, borderCol, 4.0f, 0, 1.0f);
            dl->AddText(tagFont, tagFontSize, ImVec2(tagMin.x + 7.0f, tagMin.y + 3.0f), IM_COL32(242, 246, 252, 255), labelBuf);
        }

        outX = drawX;
        outY = drawY;
        return;
    }

    outX = w.x;
    outY = w.y;
}

void Overlay::SetHudWidgetPos(const std::string& id, float x, float y) {
    if (id.empty()) {
        return;
    }
    auto& w = hudWidgets_[id];
    w.x = x;
    w.y = y;
    w.initialized = true;
    SaveHudLayout();
}

void Overlay::ResetHudWidgetPos(const std::string& id) {
    auto it = hudWidgets_.find(id);
    if (it != hudWidgets_.end()) {
        it->second.x = it->second.defaultX;
        it->second.y = it->second.defaultY;
        it->second.initialized = true;
        SaveHudLayout();
    }
}

void Overlay::ResetAllHudPositions() {
    for (auto& [id, w] : hudWidgets_) {
        w.x = w.defaultX;
        w.y = w.defaultY;
        w.initialized = true;
    }
    SaveHudLayout();
}

void Overlay::LoadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    auto findFont = [](std::initializer_list<const char*> candidates) -> std::string {
        char winDir[MAX_PATH] = {};
        GetWindowsDirectoryA(winDir, MAX_PATH);
        std::filesystem::path fontsDir = std::filesystem::path(winDir) / "Fonts";
        for (const char* name : candidates) {
            std::filesystem::path p = fontsDir / name;
            std::error_code ec;
            if (std::filesystem::exists(p, ec)) {
                return p.string();
            }
        }
        return {};
    };

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    std::string regularPath = findFont({"segoeui.ttf", "arial.ttf", "tahoma.ttf"});
    std::string boldPath = findFont({"segoeuib.ttf", "arialbd.ttf", "tahomabd.ttf"});
    std::string monoPath = findFont({"consola.ttf", "lucon.ttf", "cour.ttf"});

    if (!regularPath.empty()) {
        fontDefault_ = io.Fonts->AddFontFromFileTTF(regularPath.c_str(), 15.5f, &cfg);
    }
    if (!fontDefault_) {
        fontDefault_ = io.Fonts->AddFontDefault();
    }

    if (!boldPath.empty()) {
        fontBold_ = io.Fonts->AddFontFromFileTTF(boldPath.c_str(), 15.5f, &cfg);
        fontBigBold_ = io.Fonts->AddFontFromFileTTF(boldPath.c_str(), 28.0f, &cfg);
    }
    if (!fontBold_) fontBold_ = fontDefault_;
    if (!fontBigBold_) fontBigBold_ = fontBold_;

    if (!monoPath.empty()) {
        fontMono_ = io.Fonts->AddFontFromFileTTF(monoPath.c_str(), 14.0f, &cfg);
    }
    if (!fontMono_) fontMono_ = fontDefault_;

    io.FontDefault = fontDefault_;
}

void Overlay::ApplyTMNFPlanetTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();

    // Clean dark overlay geometry & spacing
    style.WindowPadding     = ImVec2(12.0f, 10.0f);
    style.FramePadding      = ImVec2(8.0f, 5.0f);
    style.CellPadding       = ImVec2(8.0f, 5.0f);
    style.ItemSpacing       = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing  = ImVec2(6.0f, 4.0f);
    style.ScrollbarSize     = 12.0f;
    style.GrabMinSize       = 10.0f;

    style.WindowRounding    = 6.0f;
    style.ChildRounding     = 5.0f;
    style.FrameRounding     = 4.0f;
    style.PopupRounding     = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding      = 4.0f;
    style.TabRounding       = 4.0f;

    style.WindowBorderSize  = 1.0f;
    style.ChildBorderSize   = 1.0f;
    style.PopupBorderSize   = 1.0f;
    style.FrameBorderSize   = 0.0f;
    style.TabBorderSize     = 0.0f;
    style.WindowTitleAlign  = ImVec2(0.0f, 0.5f);

    // TMNFPlanet dark carbon + stadium emerald + turbo cyan accents
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                  = ImVec4(0.94f, 0.96f, 0.99f, 1.00f);
    c[ImGuiCol_TextDisabled]          = ImVec4(0.54f, 0.58f, 0.65f, 1.00f);
    c[ImGuiCol_WindowBg]              = ImVec4(0.07f, 0.08f, 0.10f, 0.90f);
    c[ImGuiCol_ChildBg]               = ImVec4(0.06f, 0.07f, 0.09f, 0.65f);
    c[ImGuiCol_PopupBg]               = ImVec4(0.09f, 0.10f, 0.12f, 0.96f);
    c[ImGuiCol_Border]                = ImVec4(1.00f, 1.00f, 1.00f, 0.11f);
    c[ImGuiCol_BorderShadow]          = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);

    c[ImGuiCol_FrameBg]               = ImVec4(0.13f, 0.15f, 0.19f, 0.95f);
    c[ImGuiCol_FrameBgHovered]        = ImVec4(0.18f, 0.21f, 0.27f, 1.00f);
    c[ImGuiCol_FrameBgActive]         = ImVec4(0.22f, 0.26f, 0.34f, 1.00f);

    c[ImGuiCol_TitleBg]               = ImVec4(0.05f, 0.06f, 0.08f, 0.96f);
    c[ImGuiCol_TitleBgActive]         = ImVec4(0.07f, 0.09f, 0.12f, 0.98f);
    c[ImGuiCol_TitleBgCollapsed]      = ImVec4(0.05f, 0.06f, 0.08f, 0.80f);
    c[ImGuiCol_MenuBarBg]             = ImVec4(0.055f, 0.06f, 0.078f, 0.92f);

    c[ImGuiCol_ScrollbarBg]           = ImVec4(0.05f, 0.06f, 0.08f, 0.50f);
    c[ImGuiCol_ScrollbarGrab]         = ImVec4(0.24f, 0.28f, 0.36f, 0.85f);
    c[ImGuiCol_ScrollbarGrabHovered]  = ImVec4(0.32f, 0.38f, 0.48f, 0.95f);
    c[ImGuiCol_ScrollbarGrabActive]   = ImVec4(0.24f, 0.48f, 0.84f, 1.00f);

    c[ImGuiCol_CheckMark]             = ImVec4(0.32f, 0.66f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrab]            = ImVec4(0.22f, 0.48f, 0.86f, 0.95f);
    c[ImGuiCol_SliderGrabActive]      = ImVec4(0.30f, 0.58f, 0.98f, 1.00f);

    c[ImGuiCol_Button]                = ImVec4(0.18f, 0.40f, 0.74f, 0.88f);
    c[ImGuiCol_ButtonHovered]         = ImVec4(0.24f, 0.49f, 0.88f, 0.98f);
    c[ImGuiCol_ButtonActive]          = ImVec4(0.29f, 0.55f, 0.95f, 1.00f);

    c[ImGuiCol_Header]                = ImVec4(0.22f, 0.36f, 0.76f, 0.78f);
    c[ImGuiCol_HeaderHovered]         = ImVec4(0.26f, 0.42f, 0.86f, 0.92f);
    c[ImGuiCol_HeaderActive]          = ImVec4(0.30f, 0.48f, 0.94f, 1.00f);

    c[ImGuiCol_Separator]             = ImVec4(1.00f, 1.00f, 1.00f, 0.12f);
    c[ImGuiCol_SeparatorHovered]      = ImVec4(0.28f, 0.52f, 0.90f, 0.78f);
    c[ImGuiCol_SeparatorActive]       = ImVec4(0.34f, 0.60f, 1.00f, 1.00f);

    c[ImGuiCol_ResizeGrip]            = ImVec4(0.28f, 0.52f, 0.90f, 0.25f);
    c[ImGuiCol_ResizeGripHovered]     = ImVec4(0.28f, 0.52f, 0.90f, 0.65f);
    c[ImGuiCol_ResizeGripActive]      = ImVec4(0.34f, 0.60f, 1.00f, 0.95f);

    c[ImGuiCol_Tab]                   = ImVec4(0.11f, 0.13f, 0.17f, 0.90f);
    c[ImGuiCol_TabHovered]            = ImVec4(0.22f, 0.44f, 0.82f, 0.90f);
    c[ImGuiCol_TabSelected]           = ImVec4(0.18f, 0.41f, 0.76f, 1.00f);
    c[ImGuiCol_TabDimmed]             = ImVec4(0.08f, 0.10f, 0.13f, 0.88f);
    c[ImGuiCol_TabDimmedSelected]     = ImVec4(0.14f, 0.28f, 0.54f, 1.00f);

    c[ImGuiCol_TableHeaderBg]         = ImVec4(0.10f, 0.12f, 0.16f, 1.00f);
    c[ImGuiCol_TableBorderStrong]     = ImVec4(1.00f, 1.00f, 1.00f, 0.12f);
    c[ImGuiCol_TableBorderLight]      = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
    c[ImGuiCol_TableRowBg]            = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_TableRowBgAlt]         = ImVec4(1.00f, 1.00f, 1.00f, 0.025f);

    c[ImGuiCol_TextSelectedBg]        = ImVec4(0.24f, 0.50f, 0.90f, 0.45f);
    c[ImGuiCol_NavHighlight]          = ImVec4(0.00f, 0.84f, 0.56f, 0.90f);
}

void Overlay::RenderFrame(void* d3dDevice, void* gameHwnd) {
    if (!initialized_) {
        if (!InitImGui(d3dDevice, gameHwnd)) {
            return;
        }
    }

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    hudInteractiveHovered_ = false;

    // Always render plugin HUDs (Render() callback)
    PluginManager::Instance().RenderAll();

    ImGui::GetIO().MouseDrawCursor = overlayVisible_ || hudEditMode_;

    // Render TMNFPlanet menu bar, built-in tools, and plugin interfaces when overlay is open
    if (overlayVisible_) {
        RenderTopMenuBar();
        PluginManager::Instance().RenderInterfaceAll();

        if (showPluginManager_) RenderPluginManagerWindow();
        if (showLogWindow_)     RenderLogWindow();
        if (showInspector_)     RenderInspectorWindow();
        if (showScriptConsole_) RenderScriptConsoleWindow();
        if (showAbout_)         RenderAboutWindow();
    }

    if (hudEditMode_) {
        RenderHudEditBanner();
    }

    ImGui::EndFrame();

    auto* device = static_cast<IDirect3DDevice9*>(d3dDevice);
    if (device) {
        IDirect3DStateBlock9* stateBlock = nullptr;
        if (SUCCEEDED(device->CreateStateBlock(D3DSBT_ALL, &stateBlock)) && stateBlock) {
            stateBlock->Capture();
        }

        // Save states not covered (or inconsistently restored) by D3DSBT_ALL:
        // render targets, depth-stencil surface, texture transform, N-patch mode, vertex decl.
        IDirect3DSurface9* prevRT[4] = { nullptr, nullptr, nullptr, nullptr };
        for (DWORD i = 0; i < 4; ++i) {
            if (FAILED(device->GetRenderTarget(i, &prevRT[i]))) {
                prevRT[i] = nullptr;
            }
        }
        IDirect3DSurface9* prevDS = nullptr;
        if (FAILED(device->GetDepthStencilSurface(&prevDS))) {
            prevDS = nullptr;
        }
        IDirect3DVertexDeclaration9* prevDecl = nullptr;
        if (FAILED(device->GetVertexDeclaration(&prevDecl))) {
            prevDecl = nullptr;
        }
        D3DMATRIX prevTex0{};
        const bool hasPrevTex0 = SUCCEEDED(device->GetTransform(D3DTS_TEXTURE0, &prevTex0));
        const float prevNPatch = device->GetNPatchMode();

        // Always render the overlay onto swap chain backbuffer 0 with MRTs and depth unbound.
        // Without this, when TMNF draws no 2D UI before Present() (such as the post-race
        // finish replay camera), ImGui can draw into a leftover offscreen post-process target.
        IDirect3DSurface9* backBuffer = nullptr;
        bool switchedRT0 = false;
        if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer)) && backBuffer) {
            if (backBuffer != prevRT[0]) {
                if (SUCCEEDED(device->SetRenderTarget(0, backBuffer))) {
                    switchedRT0 = true;
                }
            }
        }
        for (DWORD i = 1; i < 4; ++i) {
            if (prevRT[i]) {
                device->SetRenderTarget(i, nullptr);
            }
        }
        if (prevDS) {
            device->SetDepthStencilSurface(nullptr);
        }

        SanitizeD3D9StateForOverlay(device);

        if (SUCCEEDED(device->BeginScene())) {
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            device->EndScene();
        }

        // Restore render targets and depth-stencil BEFORE applying the state block, because
        // SetRenderTarget resets the viewport to the full dimensions of the newly bound target.
        if (switchedRT0 && prevRT[0]) {
            device->SetRenderTarget(0, prevRT[0]);
        }
        for (DWORD i = 1; i < 4; ++i) {
            if (prevRT[i]) {
                device->SetRenderTarget(i, prevRT[i]);
            }
        }
        if (prevDS) {
            device->SetDepthStencilSurface(prevDS);
        }

        if (stateBlock) {
            stateBlock->Apply();
            stateBlock->Release();
        }
        if (prevDecl) {
            device->SetVertexDeclaration(prevDecl);
            prevDecl->Release();
        }
        if (hasPrevTex0) {
            device->SetTransform(D3DTS_TEXTURE0, &prevTex0);
        }
        device->SetNPatchMode(prevNPatch);

        if (backBuffer) backBuffer->Release();
        for (DWORD i = 0; i < 4; ++i) {
            if (prevRT[i]) prevRT[i]->Release();
        }
        if (prevDS) prevDS->Release();
    }
}

void Overlay::OnDeviceLost() {
    if (initialized_) {
        ImGui_ImplDX9_InvalidateDeviceObjects();
    }
}

void Overlay::OnDeviceReset() {
    if (initialized_) {
        ImGui_ImplDX9_CreateDeviceObjects();
    }
}

void Overlay::Shutdown() {
    if (!initialized_) {
        return;
    }
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    initialized_ = false;
}

static void DrawTMNFPlanetLogo(ImDrawList* dl, ImVec2 center, float radius) {
    if (!dl) return;
    // TMNFPlanet hexagonal stadium badge with boost double-chevron
    float r = radius;
    float dx = r * 0.866f;
    float dy = r * 0.50f;
    ImVec2 hex[6] = {
        ImVec2(center.x,      center.y - r),
        ImVec2(center.x + dx, center.y - dy),
        ImVec2(center.x + dx, center.y + dy),
        ImVec2(center.x,      center.y + r),
        ImVec2(center.x - dx, center.y + dy),
        ImVec2(center.x - dx, center.y - dy),
    };
    dl->AddConvexPolyFilled(hex, 6, IM_COL32(10, 18, 26, 245));
    dl->AddPolyline(hex, 6, IM_COL32(0, 224, 152, 255), ImDrawFlags_Closed, 1.4f);

    // First chevron (stadium emerald)
    ImU32 emerald = IM_COL32(0, 229, 155, 255);
    ImVec2 c1[3] = {
        ImVec2(center.x - r * 0.40f, center.y - r * 0.38f),
        ImVec2(center.x - r * 0.02f, center.y),
        ImVec2(center.x - r * 0.40f, center.y + r * 0.38f),
    };
    dl->AddPolyline(c1, 3, emerald, 0, 1.6f);

    // Second chevron (crisp ice-white)
    ImU32 bright = IM_COL32(230, 255, 247, 255);
    ImVec2 c2[3] = {
        ImVec2(center.x + r * 0.04f, center.y - r * 0.38f),
        ImVec2(center.x + r * 0.42f, center.y),
        ImVec2(center.x + r * 0.04f, center.y + r * 0.38f),
    };
    dl->AddPolyline(c2, 3, bright, 0, 1.6f);
}

void Overlay::RenderTopMenuBar() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (!ImGui::BeginMainMenuBar()) {
        ImGui::PopStyleVar(2);
        return;
    }

    // Subtle bottom accent hairline under the top bar
    ImDrawList* barDl = ImGui::GetWindowDrawList();
    if (barDl) {
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        barDl->AddLine(ImVec2(wp.x, wp.y + ws.y - 1.0f), ImVec2(wp.x + ws.x, wp.y + ws.y - 1.0f), IM_COL32(255, 255, 255, 24), 1.0f);

        // TMNFPlanet stadium hex-chevron badge on the far left
        ImVec2 iconPos = ImGui::GetCursorScreenPos();
        float barH = ImGui::GetFrameHeight();
        DrawTMNFPlanetLogo(barDl, ImVec2(iconPos.x + 8.0f, iconPos.y + barH * 0.5f), 7.5f);
        ImGui::Dummy(ImVec2(17.0f, 0.0f));
    }

    if (ImGui::BeginMenu("TMNFPlanet")) {
        if (ImGui::MenuItem("Hide Overlay", "F3")) {
            SetOverlayVisible(false);
        }
        if (ImGui::MenuItem("Edit HUD Layout", "F4", hudEditMode_)) {
            ToggleHudEditMode();
        }
        if (ImGui::MenuItem("Reset All HUD Positions")) {
            ResetAllHudPositions();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Reload All Plugins")) {
            PluginManager::Instance().ReloadAll();
        }
        if (ImGui::MenuItem("Open Plugins Folder")) {
            ShellExecuteA(nullptr, "open", Paths::PluginsDir().string().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("About TMNFPlanet")) {
            showAbout_ = true;
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Plugins")) {
        if (ImGui::MenuItem("Plugin Manager...", nullptr, showPluginManager_)) {
            showPluginManager_ = !showPluginManager_;
        }
        ImGui::Separator();
        PluginManager::Instance().RenderMenuAll();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Developer")) {
        if (ImGui::MenuItem("Log", nullptr, showLogWindow_)) {
            showLogWindow_ = !showLogWindow_;
        }
        if (ImGui::MenuItem("Game State & Memory Inspector", nullptr, showInspector_)) {
            showInspector_ = !showInspector_;
        }
        if (ImGui::MenuItem("AngelScript Console", nullptr, showScriptConsole_)) {
            showScriptConsole_ = !showScriptConsole_;
        }
        ImGui::EndMenu();
    }

    ImGui::Spacing();
    if (hudEditMode_) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.04f, 0.62f, 0.44f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.07f, 0.72f, 0.52f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.03f, 0.52f, 0.36f, 1.00f));
        if (ImGui::SmallButton("Done Editing HUD (F4)")) {
            hudEditMode_ = false;
        }
        ImGui::PopStyleColor(3);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.19f, 0.25f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.46f, 0.84f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.28f, 0.54f, 0.94f, 1.00f));
        if (ImGui::SmallButton("Edit HUD (F4)")) {
            hudEditMode_ = true;
        }
        ImGui::PopStyleColor(3);
    }

    // Right-aligned clock + FPS + shortcut hints
    std::time_t nowT = std::time(nullptr);
    std::tm localTm{};
    localtime_s(&localTm, &nowT);
    char rightText[160];
    std::snprintf(
        rightText,
        sizeof(rightText),
        "%.0f FPS   |   %02d:%02d:%02d   |   F3 Overlay  F4 HUD",
        TMNFState::Instance().GetFPS(),
        localTm.tm_hour,
        localTm.tm_min,
        localTm.tm_sec
    );
    float textWidth = ImGui::CalcTextSize(rightText).x;
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail > textWidth + 16.0f) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - textWidth - 8.0f);
    }
    ImGui::TextColored(ImVec4(0.68f, 0.74f, 0.82f, 0.95f), "%s", rightText);

    ImGui::EndMainMenuBar();
    ImGui::PopStyleVar(2);
}

void Overlay::RenderHudEditBanner() {
    ImGuiIO& io = ImGui::GetIO();
    float dispW = (io.DisplaySize.x > 64.0f) ? io.DisplaySize.x : static_cast<float>(TMNFState::Instance().GetWindowWidth());
    float topY = overlayVisible_ ? 34.0f : 12.0f;

    ImGui::SetNextWindowPos(ImVec2(dispW * 0.5f, topY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.92f);

    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing;

    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.00f, 0.84f, 0.56f, 0.80f));
    if (ImGui::Begin("##hud_edit_banner", nullptr, flags)) {
        if (fontBold_) ImGui::PushFont(fontBold_);
        ImGui::TextColored(ImVec4(0.06f, 0.90f, 0.61f, 1.0f), "HUD LOCATOR MODE");
        if (fontBold_) ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.76f, 0.80f, 0.86f, 1.0f), "Drag any widget (hold Shift to snap 8px)");
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset All")) {
            ResetAllHudPositions();
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.04f, 0.62f, 0.44f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.07f, 0.72f, 0.52f, 1.00f));
        if (ImGui::SmallButton("Done (F4)")) {
            hudEditMode_ = false;
        }
        ImGui::PopStyleColor(2);
    }
    ImGui::End();
    ImGui::PopStyleColor();
}

void Overlay::RenderPluginManagerWindow() {
    ImGui::SetNextWindowSize(ImVec2(700, 440), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Plugin Manager", &showPluginManager_)) {
        ImGui::End();
        return;
    }

    auto& pm = PluginManager::Instance();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.56f, 0.34f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.66f, 0.40f, 1.00f));
    if (ImGui::Button("Reload All")) {
        pm.ReloadAll();
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button("Rescan Folder")) {
        pm.LoadAllFromDirectory(Paths::PluginsDir());
    }
    ImGui::SameLine();
    bool hotReload = pm.IsHotReloadEnabled();
    if (ImGui::Checkbox("Auto Hot-Reload", &hotReload)) {
        pm.SetHotReloadEnabled(hotReload);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGuiTableFlags tblFlags =
        ImGuiTableFlags_BordersInnerH |
        ImGuiTableFlags_RowBg |
        ImGuiTableFlags_Resizable |
        ImGuiTableFlags_PadOuterX |
        ImGuiTableFlags_ScrollY;

    if (ImGui::BeginTable("PluginsTable", 6, tblFlags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, 42.0f);
        ImGui::TableSetupColumn("Plugin", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 76.0f);
        ImGui::TableSetupColumn("Author", ImGuiTableColumnFlags_WidthFixed, 128.0f);
        ImGui::TableSetupColumn("Version", ImGuiTableColumnFlags_WidthFixed, 68.0f);
        ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 76.0f);
        ImGui::TableHeadersRow();

        auto ids = pm.GetPluginIds();
        for (const auto& id : ids) {
            const PluginInfo* info = pm.GetPluginInfo(id);
            if (!info) continue;

            ImGui::TableNextRow();
            ImGui::PushID(id.c_str());

            ImGui::TableSetColumnIndex(0);
            bool enabled = info->enabled;
            if (ImGui::Checkbox("##en", &enabled)) {
                pm.SetPluginEnabled(id, enabled);
            }

            ImGui::TableSetColumnIndex(1);
            if (fontBold_) ImGui::PushFont(fontBold_);
            if (!info->lastError.empty()) {
                ImGui::TextColored(ImVec4(0.96f, 0.36f, 0.36f, 1.0f), "%s", info->name.c_str());
            } else if (info->enabled) {
                ImGui::TextUnformatted(info->name.c_str());
            } else {
                ImGui::TextColored(ImVec4(0.55f, 0.59f, 0.66f, 1.0f), "%s", info->name.c_str());
            }
            if (fontBold_) ImGui::PopFont();
            if (!info->lastError.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Error: %s", info->lastError.c_str());
            } else if (!info->description.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", info->description.c_str());
            }

            ImGui::TableSetColumnIndex(2);
            if (!info->lastError.empty()) {
                ImGui::TextColored(ImVec4(0.96f, 0.36f, 0.36f, 1.0f), "Error");
            } else if (info->enabled) {
                ImGui::TextColored(ImVec4(0.24f, 0.84f, 0.48f, 1.0f), "Active");
            } else {
                ImGui::TextColored(ImVec4(0.54f, 0.58f, 0.64f, 1.0f), "Paused");
            }

            ImGui::TableSetColumnIndex(3);
            ImGui::TextColored(ImVec4(0.72f, 0.76f, 0.82f, 1.0f), "%s", info->author.c_str());

            ImGui::TableSetColumnIndex(4);
            ImGui::TextColored(ImVec4(0.62f, 0.68f, 0.76f, 1.0f), "%s", info->version.c_str());

            ImGui::TableSetColumnIndex(5);
            if (ImGui::SmallButton("Reload")) {
                pm.ReloadPlugin(id);
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::End();
}

void Overlay::RenderLogWindow() {
    ImGui::SetNextWindowSize(ImVec2(760, 420), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("TMNFPlanet Log", &showLogWindow_)) {
        ImGui::End();
        return;
    }

    if (ImGui::Button("Clear")) {
        Logger::Instance().Clear();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &logAutoScroll_);
    ImGui::SameLine();
    ImGui::Checkbox("Debug", &logShowDebug_);
    ImGui::SameLine();
    ImGui::Checkbox("Info", &logShowInfo_);
    ImGui::SameLine();
    ImGui::Checkbox("Warn", &logShowWarn_);
    ImGui::SameLine();
    ImGui::Checkbox("Error", &logShowError_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0f);
    ImGui::InputTextWithHint("##filter", "Filter...", logFilter_, sizeof(logFilter_));

    ImGui::Separator();

    ImGui::BeginChild("LogScroll", ImVec2(0, 0), true, ImGuiWindowFlags_HorizontalScrollbar);
    if (fontMono_) ImGui::PushFont(fontMono_);
    auto entries = Logger::Instance().GetEntriesSnapshot();
    std::string filterStr(logFilter_);
    std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(), ::tolower);

    for (const auto& e : entries) {
        if (e.level == LogLevel::Debug && !logShowDebug_) continue;
        if (e.level == LogLevel::Info && !logShowInfo_) continue;
        if (e.level == LogLevel::Warn && !logShowWarn_) continue;
        if (e.level == LogLevel::Error && !logShowError_) continue;

        if (!filterStr.empty()) {
            std::string hay = e.source + " " + e.message;
            std::transform(hay.begin(), hay.end(), hay.begin(), ::tolower);
            if (hay.find(filterStr) == std::string::npos) continue;
        }

        ImVec4 col(0.86f, 0.90f, 0.95f, 1.0f);
        if (e.level == LogLevel::Debug) col = ImVec4(0.54f, 0.59f, 0.67f, 1.0f);
        else if (e.level == LogLevel::Warn) col = ImVec4(0.98f, 0.78f, 0.26f, 1.0f);
        else if (e.level == LogLevel::Error) col = ImVec4(0.96f, 0.36f, 0.38f, 1.0f);

        ImGui::TextColored(col, "[%s] [%s] %s", e.timestamp.c_str(), e.source.c_str(), e.message.c_str());
    }

    if (fontMono_) ImGui::PopFont();
    if (logAutoScroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 10.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

void Overlay::RenderInspectorWindow() {
    ImGui::SetNextWindowSize(ImVec2(560, 440), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Game State & Memory Inspector", &showInspector_)) {
        ImGui::End();
        return;
    }

    const auto& st = TMNFState::Instance();
    const auto& tel = st.GetTelemetry();

    ImGui::Text("Process: TmForever.exe (Base: 0x%08X, Size: 0x%X)", st.GetModuleBase(), st.GetModuleSize());
    ImGui::Text("Window: %s (%dx%d)", st.GetWindowTitle().c_str(), st.GetWindowWidth(), st.GetWindowHeight());
    ImGui::Text("FPS: %.1f (dt: %.2f ms)", st.GetFPS(), st.GetDeltaTime() * 1000.0f);

    ImGui::Separator();
    ImGui::Text("Live Telemetry (TMNF 2.11.26):");
    ImGui::Text("App: 0x%08X (static @ 0x%08X) | Challenge: 0x%08X", tel.appPtr, st.GetAppStaticAddress(), tel.challengePtr);
    ImGui::Text("Playground: 0x%08X | Player: 0x%08X | PlayerInfo: 0x%08X", tel.playgroundPtr, tel.playerPtr, tel.playerInfoPtr);
    ImGui::Text("Vehicle: 0x%08X | DynaState: 0x%08X | In Race: %s", tel.vehiclePtr, tel.dynaStatePtr, tel.inRace ? "Yes" : "No");
    if (!tel.mapName.empty()) {
        ImGui::Text("Map:             %s", tel.mapName.c_str());
    }
    if (!tel.playerName.empty()) {
        ImGui::Text("Player:          %s", tel.playerName.c_str());
    }
    ImGui::Text("Speed:           %.1f km/h (Front: %.1f, HUD: %d)", tel.speedKmh, tel.frontSpeedKmh, tel.displaySpeedKmh);
    ImGui::Text("RPM / Gear:      %.0f RPM / Gear %d%s", tel.rpm, tel.gear, tel.isReverse ? " (R)" : "");
    ImGui::Text("Inputs:          Gas=%.2f  Brake=%.2f  Steer=%.2f", tel.inputGas, tel.inputBrake, tel.inputSteer);
    ImGui::Text("Position:        (%.2f, %.2f, %.2f)", tel.posX, tel.posY, tel.posZ);
    ImGui::Text("Velocity (m/s):  (%.2f, %.2f, %.2f)", tel.velX, tel.velY, tel.velZ);
    ImGui::Text("Race:            State=%d | Time=%d ms | Best=%d ms | CP=%d/%d | Lap=%d/%d | Respawns=%d",
        tel.raceState, tel.raceTimeMs, tel.bestTimeMs, tel.curCheckpoint, tel.checkpointCount, tel.curLap, tel.lapCount, tel.nbRespawns);

    ImGui::Separator();
    ImGui::Text("Safe Memory Reader (Hex Address):");
    ImGui::SetNextItemWidth(160.0f);
    ImGui::InputText("Address (hex)", memAddrBuf_, sizeof(memAddrBuf_), ImGuiInputTextFlags_CharsHexadecimal);

    uint32_t addr = 0;
    try {
        if (memAddrBuf_[0] != '\0') {
            addr = static_cast<uint32_t>(std::stoul(memAddrBuf_, nullptr, 16));
        }
    } catch (...) {
        addr = 0;
    }

    if (addr != 0) {
        uint32_t u32 = 0;
        int32_t i32 = 0;
        float f32 = 0.0f;
        bool okU = mem::ReadUInt32(addr, u32);
        bool okI = mem::ReadInt32(addr, i32);
        bool okF = mem::ReadFloat(addr, f32);
        if (okU && okI && okF) {
            ImGui::Text("uint32: 0x%08X (%u)", u32, u32);
            ImGui::Text("int32:  %d", i32);
            ImGui::Text("float:  %.4f", f32);
            std::string str = mem::ReadCString(addr, 64);
            ImGui::Text("cstr:   \"%s\"", str.c_str());
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "Unreadable memory address.");
        }
    }

    ImGui::Separator();
    ImGui::Text("IDA Pattern Scanner:");
    ImGui::InputText("Pattern", patternBuf_, sizeof(patternBuf_));
    if (ImGui::Button("Scan TmForever.exe")) {
        uint32_t found = mem::FindPattern(patternBuf_);
        if (found != 0) {
            std::ostringstream oss;
            oss << "Found at 0x" << std::hex << std::uppercase << found
                << " (RVA +0x" << (found - st.GetModuleBase()) << ")";
            patternResult_ = oss.str();
        } else {
            patternResult_ = "Pattern not found.";
        }
    }
    if (!patternResult_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.0f), "%s", patternResult_.c_str());
    }

    ImGui::End();
}

void Overlay::RenderScriptConsoleWindow() {
    ImGui::SetNextWindowSize(ImVec2(600, 320), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("AngelScript Console", &showScriptConsole_)) {
        ImGui::End();
        return;
    }

    ImGui::TextColored(ImVec4(0.72f, 0.78f, 0.86f, 1.0f), "Execute one-off AngelScript code (runs inside a temporary function):");
    if (fontMono_) ImGui::PushFont(fontMono_);
    ImGui::InputTextMultiline("##as_console", scriptBuf_, sizeof(scriptBuf_), ImVec2(-FLT_MIN, 180.0f));
    if (fontMono_) ImGui::PopFont();

    if (ImGui::Button("Run")) {
        std::string err;
        if (ScriptEngine::Instance().ExecuteSnippet(scriptBuf_, err)) {
            scriptLastStatus_ = "Executed successfully (check Developer -> Log).";
        } else {
            scriptLastStatus_ = "Error: " + err;
        }
    }
    if (!scriptLastStatus_.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", scriptLastStatus_.c_str());
    }

    ImGui::End();
}

void Overlay::RenderAboutWindow() {
    ImGui::SetNextWindowSize(ImVec2(420, 200), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("About TMNFPlanet", &showAbout_)) {
        ImGui::End();
        return;
    }

    if (fontBold_) ImGui::PushFont(fontBold_);
    ImGui::TextColored(ImVec4(0.06f, 0.90f, 0.61f, 1.0f), "TMNFPlanet v%s", TMNFPLANET_VERSION);
    if (fontBold_) ImGui::PopFont();
    ImGui::Separator();
    ImGui::TextWrapped(
        "An AngelScript modding, overlay, and plugin platform for TrackMania Nations Forever (Direct3D 9, 32-bit x86)."
    );
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.72f, 0.78f, 0.86f, 1.0f), "Overlay: F3   |   HUD Locator Mode: F4");
    ImGui::TextColored(ImVec4(0.62f, 0.68f, 0.76f, 1.0f), "Plugins: %s", Paths::PluginsDir().string().c_str());
    ImGui::End();
}

} // namespace op
