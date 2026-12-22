#include "core/runtime.h"

#include <Windows.h>
#include <Unknwn.h>
#include <mutex>
#include <string>

namespace {

HMODULE g_realDInput8 = nullptr;
std::once_flag g_loadOnce;

using FnDirectInput8Create  = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
using FnDllCanUnloadNow     = HRESULT(WINAPI*)();
using FnDllGetClassObject   = HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
using FnDllRegisterServer   = HRESULT(WINAPI*)();
using FnDllUnregisterServer = HRESULT(WINAPI*)();
using FnGetdfDIJoystick     = const void*(WINAPI*)();

FnDirectInput8Create  g_DirectInput8Create  = nullptr;
FnDllCanUnloadNow     g_DllCanUnloadNow     = nullptr;
FnDllGetClassObject   g_DllGetClassObject   = nullptr;
FnDllRegisterServer   g_DllRegisterServer   = nullptr;
FnDllUnregisterServer g_DllUnregisterServer = nullptr;
FnGetdfDIJoystick     g_GetdfDIJoystick     = nullptr;

void EnsureRealDInput8Loaded() {
    std::call_once(g_loadOnce, []() {
        char sysDir[MAX_PATH] = {};
        if (GetSystemDirectoryA(sysDir, MAX_PATH) == 0) {
            return;
        }
        std::string fullPath = std::string(sysDir) + "\\dinput8.dll";
        g_realDInput8 = LoadLibraryA(fullPath.c_str());
        if (!g_realDInput8) {
            return;
        }
        g_DirectInput8Create  = reinterpret_cast<FnDirectInput8Create>(GetProcAddress(g_realDInput8, "DirectInput8Create"));
        g_DllCanUnloadNow     = reinterpret_cast<FnDllCanUnloadNow>(GetProcAddress(g_realDInput8, "DllCanUnloadNow"));
        g_DllGetClassObject   = reinterpret_cast<FnDllGetClassObject>(GetProcAddress(g_realDInput8, "DllGetClassObject"));
        g_DllRegisterServer   = reinterpret_cast<FnDllRegisterServer>(GetProcAddress(g_realDInput8, "DllRegisterServer"));
        g_DllUnregisterServer = reinterpret_cast<FnDllUnregisterServer>(GetProcAddress(g_realDInput8, "DllUnregisterServer"));
        g_GetdfDIJoystick     = reinterpret_cast<FnGetdfDIJoystick>(GetProcAddress(g_realDInput8, "GetdfDIJoystick"));
    });
}

} // namespace

extern "C" HRESULT WINAPI DirectInput8Create(
    HINSTANCE hinst,
    DWORD dwVersion,
    REFIID riidltf,
    LPVOID* ppvOut,
    LPUNKNOWN punkOuter
) {
    EnsureRealDInput8Loaded();
    if (!g_DirectInput8Create) {
        return E_FAIL;
    }
    return g_DirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter);
}

extern "C" HRESULT WINAPI DllCanUnloadNow() {
    EnsureRealDInput8Loaded();
    if (!g_DllCanUnloadNow) {
        return S_FALSE;
    }
    return g_DllCanUnloadNow();
}

extern "C" HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    EnsureRealDInput8Loaded();
    if (!g_DllGetClassObject) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    return g_DllGetClassObject(rclsid, riid, ppv);
}

extern "C" HRESULT WINAPI DllRegisterServer() {
    EnsureRealDInput8Loaded();
    if (!g_DllRegisterServer) {
        return E_FAIL;
    }
    return g_DllRegisterServer();
}

extern "C" HRESULT WINAPI DllUnregisterServer() {
    EnsureRealDInput8Loaded();
    if (!g_DllUnregisterServer) {
        return E_FAIL;
    }
    return g_DllUnregisterServer();
}

extern "C" const void* WINAPI GetdfDIJoystick() {
    EnsureRealDInput8Loaded();
    if (!g_GetdfDIJoystick) {
        return nullptr;
    }
    return g_GetdfDIJoystick();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID /*lpReserved*/) {
    switch (ul_reason_for_call) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hModule);
            op::Runtime::Instance().Start(hModule);
            break;
        case DLL_PROCESS_DETACH:
            op::Runtime::Instance().Shutdown();
            if (g_realDInput8) {
                FreeLibrary(g_realDInput8);
                g_realDInput8 = nullptr;
            }
            break;
        default:
            break;
    }
    return TRUE;
}
