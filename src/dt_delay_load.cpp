// What the player is told when Windows has no Direct3D 12.
//
// d3d12.dll and dxgi.dll are loaded at their first use (CMakeLists.txt, src/dt_exe_path.cpp).
// Were they imported in the ordinary way, Windows would name a missing one by itself before the
// program starts; loaded late, a missing one is an exception nobody catches, which looks like a
// crash. The linker's helper asks this hook first: it says what is missing and ends the program.
//
// DT_TEST_NO_DLL=d3d12.dll (or dxgi.dll) does as if that one was not there.

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <delayimp.h>

#include <ports_menu_files/self_update.h>   // BoxesOff: it only reads the environment

#include <rex/logging.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

// The program's exit code then. recomplauncher.json has words for it (exit_codes).
constexpr int kNoDirect3D12 = 22;
constexpr const wchar_t* kGameWide = L"Daytona USA";   // this port's own

[[noreturn]] void Missing(const DelayLoadInfo& info) {
    const std::string what = info.dlp.fImportByName
                                 ? std::string(info.dlp.szProcName != nullptr ? info.dlp.szProcName : "")
                                 : "number " + std::to_string(info.dlp.dwOrdinal);
    const std::string text = "Daytona USA cannot draw: this PC has no Direct3D 12, or a part of it is missing (" +
                             std::string(info.szDll) + ").\n\nThe game needs Windows 10 or 11 and a graphics card with "
                             "Direct3D 12. Run Windows Update, install your graphics card's driver, and start the game again.";
    REXLOG_ERROR("Direct3D 12 is missing: {} ({}), Windows error {}", info.szDll, what, info.dwLastError);
    rex::FlushLogging();
    std::string flat = text;
    for (char& c : flat) {
        if (c == '\n') c = ' ';
    }
    std::fprintf(stderr, "error: %s\n", flat.c_str());
    std::fflush(stderr);
    if (!pmenu::update::BoxesOff()) {
        MessageBoxW(nullptr, std::wstring(text.begin(), text.end()).c_str(), kGameWide,   // (the text is ASCII)
                    MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }
    std::_Exit(kNoDirect3D12);
}

FARPROC WINAPI OnFailure(unsigned note, PDelayLoadInfo info) {
    if (info != nullptr && (note == dliFailLoadLib || note == dliFailGetProc)) Missing(*info);
    return nullptr;
}

FARPROC WINAPI OnLoad(unsigned note, PDelayLoadInfo info) {
    if (note == dliNotePreLoadLibrary && info != nullptr) {
        const char* test = std::getenv("DT_TEST_NO_DLL");
        if (test != nullptr && _stricmp(test, info->szDll) == 0) {
            info->dwLastError = ERROR_MOD_NOT_FOUND;
            return OnFailure(dliFailLoadLib, info);
        }
    }
    return nullptr;   // the helper goes on as usual
}

}  // namespace

// The names the linker's helper looks for (delayimp.h).
extern "C" const PfnDliHook __pfnDliNotifyHook2 = OnLoad;
extern "C" const PfnDliHook __pfnDliFailureHook2 = OnFailure;

#endif
