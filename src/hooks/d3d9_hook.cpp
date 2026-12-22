#include "hooks/d3d9_hook.h"

#include "core/logger.h"
#include "core/runtime.h"
#include "ui/overlay.h"

#include <MinHook.h>
#include <imgui.h>
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace op {

D3D9Hook& D3D9Hook::Instance() {
    static D3D9Hook instance;
    return instance;
}

bool D3D9Hook::FindD3D9VTableAddresses(void*& outPresent, void*& outReset) {
    // Wait briefly until d3d9.dll is loaded by TmForever.exe
    HMODULE d3d9Mod = nullptr;
    for (int i = 0; i < 100 && !d3d9Mod; ++i) {
        d3d9Mod = GetModuleHandleA("d3d9.dll");
        if (!d3d9Mod) {
            Sleep(50);
        }
    }
    if (!d3d9Mod) {
        d3d9Mod = LoadLibraryA("d3d9.dll");
    }
    if (!d3d9Mod) {
        Logger::Instance().Error("D3D9Hook", "Could not locate d3d9.dll.");
        return false;
    }

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(WNDCLASSEXA);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "TMNFPlanet_DummyD3D9";
    RegisterClassExA(&wc);

    HWND dummyHwnd = CreateWindowA(
        wc.lpszClassName,
        "TMNFPlanet_Dummy",
        WS_OVERLAPPEDWINDOW,
        0, 0, 100, 100,
        nullptr, nullptr, wc.hInstance, nullptr
    );
    if (!dummyHwnd) {
        UnregisterClassA(wc.lpszClassName, wc.hInstance);
        Logger::Instance().Error("D3D9Hook", "Failed to create dummy window for D3D9 vtable lookup.");
        return false;
    }

    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d) {
        DestroyWindow(dummyHwnd);
        UnregisterClassA(wc.lpszClassName, wc.hInstance);
        Logger::Instance().Error("D3D9Hook", "Direct3DCreate9 failed.");
        return false;
    }

    D3DPRESENT_PARAMETERS d3dpp{};
    d3dpp.Windowed = TRUE;
    d3dpp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    d3dpp.hDeviceWindow = dummyHwnd;

    IDirect3DDevice9* dummyDevice = nullptr;
    HRESULT hr = d3d->CreateDevice(
        D3DADAPTER_DEFAULT,
        D3DDEVTYPE_HAL,
        dummyHwnd,
        D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_DISABLE_DRIVER_MANAGEMENT,
        &d3dpp,
        &dummyDevice
    );

    if (FAILED(hr) || !dummyDevice) {
        // Fallback to NULLREF if HAL fails on headless/special configs
        hr = d3d->CreateDevice(
            D3DADAPTER_DEFAULT,
            D3DDEVTYPE_NULLREF,
            dummyHwnd,
            D3DCREATE_SOFTWARE_VERTEXPROCESSING,
            &d3dpp,
            &dummyDevice
        );
    }

    bool ok = false;
    if (SUCCEEDED(hr) && dummyDevice) {
        void** vtable = *reinterpret_cast<void***>(dummyDevice);
        // IDirect3DDevice9 vtable indices: 16 = Reset, 17 = Present
        outReset = vtable[16];
        outPresent = vtable[17];
        dummyDevice->Release();
        ok = true;
    } else {
        Logger::Instance().Error("D3D9Hook", "CreateDevice failed while resolving D3D9 vtable.");
    }

    d3d->Release();
    DestroyWindow(dummyHwnd);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    return ok;
}

bool D3D9Hook::Init() {
    if (initialized_) {
        return true;
    }

    if (!FindD3D9VTableAddresses(targetPresent_, targetReset_)) {
        return false;
    }

    if (MH_Initialize() != MH_OK) {
        Logger::Instance().Error("D3D9Hook", "MH_Initialize failed.");
        return false;
    }

    if (MH_CreateHook(targetPresent_, reinterpret_cast<void*>(&D3D9Hook::HookedPresent), reinterpret_cast<void**>(&origPresent_)) != MH_OK) {
        Logger::Instance().Error("D3D9Hook", "Failed to create Present hook.");
        return false;
    }

    if (MH_CreateHook(targetReset_, reinterpret_cast<void*>(&D3D9Hook::HookedReset), reinterpret_cast<void**>(&origReset_)) != MH_OK) {
        Logger::Instance().Error("D3D9Hook", "Failed to create Reset hook.");
        return false;
    }

    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        Logger::Instance().Error("D3D9Hook", "MH_EnableHook failed.");
        return false;
    }

    initialized_ = true;
    return true;
}

void D3D9Hook::Shutdown() {
    if (!initialized_) {
        return;
    }

    if (gameHwnd_ && origWndProc_) {
        SetWindowLongPtrA(gameHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origWndProc_));
        origWndProc_ = nullptr;
        gameHwnd_ = nullptr;
    }

    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    initialized_ = false;
}

void D3D9Hook::EnsureWndProcHooked(IDirect3DDevice9* device) {
    if (gameHwnd_) {
        return;
    }

    D3DDEVICE_CREATION_PARAMETERS params{};
    if (SUCCEEDED(device->GetCreationParameters(&params)) && params.hFocusWindow) {
        gameHwnd_ = params.hFocusWindow;
        origWndProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrA(gameHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&D3D9Hook::HookedWndProc))
        );
        Logger::Instance().Info("D3D9Hook", "Hooked game window WndProc.");
    }
}

LRESULT CALLBACK D3D9Hook::HookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto& self = D3D9Hook::Instance();

    if (msg == WM_KEYDOWN && wParam == VK_F3 && !(lParam & (1 << 30))) {
        Overlay::Instance().ToggleOverlay();
        return 0;
    }

    if (msg == WM_KEYDOWN && wParam == VK_F4 && !(lParam & (1 << 30))) {
        Overlay::Instance().ToggleHudEditMode();
        return 0;
    }

    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && !(lParam & (1 << 30)) &&
        Overlay::Instance().IsHudEditMode()) {
        Overlay::Instance().SetHudEditMode(false);
        return 0;
    }

    if (Overlay::Instance().IsInitialized()) {
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam);

        bool isMouseMsg = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_SETCURSOR;
        bool isKeyMsg = (msg >= WM_KEYFIRST && msg <= WM_KEYLAST);
        if (isMouseMsg && Overlay::Instance().IsHudInteractiveHovered()) {
            return 0;
        }
        if (Overlay::Instance().IsOverlayVisible() || Overlay::Instance().IsHudEditMode()) {
            ImGuiIO& io = ImGui::GetIO();
            if ((isMouseMsg && io.WantCaptureMouse) || (isKeyMsg && io.WantCaptureKeyboard)) {
                return 0;
            }
        }
    }

    return CallWindowProcA(self.origWndProc_, hwnd, msg, wParam, lParam);
}

HRESULT APIENTRY D3D9Hook::HookedPresent(
    IDirect3DDevice9* device,
    const RECT* srcRect,
    const RECT* dstRect,
    HWND dstWindowOverride,
    const RGNDATA* dirtyRegion
) {
    auto& self = D3D9Hook::Instance();
    if (device && Runtime::Instance().IsRunning()) {
        self.EnsureWndProcHooked(device);
        Runtime::Instance().OnFrame(device, self.gameHwnd_);
    }
    return self.origPresent_(device, srcRect, dstRect, dstWindowOverride, dirtyRegion);
}

HRESULT APIENTRY D3D9Hook::HookedReset(
    IDirect3DDevice9* device,
    D3DPRESENT_PARAMETERS* presentationParameters
) {
    auto& self = D3D9Hook::Instance();
    Overlay::Instance().OnDeviceLost();
    HRESULT hr = self.origReset_(device, presentationParameters);
    if (SUCCEEDED(hr)) {
        Overlay::Instance().OnDeviceReset();
    }
    return hr;
}

} // namespace op
