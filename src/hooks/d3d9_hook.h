#pragma once

#include <d3d9.h>
#include <Windows.h>

namespace op {

class D3D9Hook {
public:
    static D3D9Hook& Instance();

    bool Init();
    void Shutdown();

    HWND GetGameHwnd() const { return gameHwnd_; }

private:
    D3D9Hook() = default;

    static HRESULT APIENTRY HookedPresent(
        IDirect3DDevice9* device,
        const RECT* srcRect,
        const RECT* dstRect,
        HWND dstWindowOverride,
        const RGNDATA* dirtyRegion
    );

    static HRESULT APIENTRY HookedReset(
        IDirect3DDevice9* device,
        D3DPRESENT_PARAMETERS* presentationParameters
    );

    static LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void EnsureWndProcHooked(IDirect3DDevice9* device);
    bool FindD3D9VTableAddresses(void*& outPresent, void*& outReset);

    using FnPresent = HRESULT(APIENTRY*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
    using FnReset   = HRESULT(APIENTRY*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);

    FnPresent origPresent_ = nullptr;
    FnReset origReset_ = nullptr;
    void* targetPresent_ = nullptr;
    void* targetReset_ = nullptr;

    HWND gameHwnd_ = nullptr;
    WNDPROC origWndProc_ = nullptr;
    bool initialized_ = false;
};

} // namespace op
