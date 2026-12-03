// =====================================================================
//  src/hobbycad/softwaregl.cpp — software OpenGL that must load early (Windows)
//  Repository: ayourk/hobbycad
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
#include "softwaregl.h"

#include "gui/settingvalue.h"

#include <hobbycad/settings_schema.h>

#include <cstdlib>

namespace hobbycad {
namespace softwaregl {

bool allowed()
{
    const char* force = std::getenv("HOBBYCAD_GL_SOFTWARE");
    return (force && force[0] == '1') || settingBool(settings::keys::AllowSoftwareGL);
}

}  // namespace softwaregl
}  // namespace hobbycad

#ifdef _WIN32

#include <QCoreApplication>
#include <QSettings>
#include <QString>

#include <string>

#include <windows.h>
#ifdef _MSC_VER
#include <delayimp.h>
#endif

namespace {

HMODULE g_mesaGL = nullptr;

/// bin\mesa\ beside hobbycad.exe, with the trailing separator.
std::wstring mesaDir()
{
    wchar_t path[MAX_PATH * 2];
    const DWORD n = ::GetModuleFileNameW(nullptr, path, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2)
        return {};
    std::wstring dir(path, n);
    const auto slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos)
        return {};
    return dir.substr(0, slash + 1) + L"mesa\\";
}

bool fileExists(const std::wstring& path)
{
    const DWORD attrs = ::GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

HMODULE loadByPath(const std::wstring& path)
{
    // Altered search path: Mesa's own dependencies resolve from bin\mesa.
    return ::LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
}

#ifdef _MSC_VER
/// hobbycad.exe delay-loads opengl32.dll. When Mesa is loaded, its first
/// OpenGL call binds to Mesa's module by handle rather than by name, so
/// the result never depends on which same-named module the loader finds.
FARPROC WINAPI delayLoadHook(unsigned notify, PDelayLoadInfo info)
{
    if (notify == dliNotePreLoadLibrary && g_mesaGL && info && info->szDll
        && ::_stricmp(info->szDll, "opengl32.dll") == 0)
        return reinterpret_cast<FARPROC>(g_mesaGL);
    return nullptr;
}
#endif

}  // namespace

#ifdef _MSC_VER
extern "C" const PfnDliHook __pfnDliNotifyHook2 = delayLoadHook;
#endif

namespace hobbycad {
namespace softwaregl {

bool available()
{
#ifdef _MSC_VER
    const std::wstring dir = mesaDir();
    return !dir.empty() && fileExists(dir + L"opengl32.dll")
        && fileExists(dir + L"libgallium_wgl.dll");
#else
    // Without delay-loading (MinGW) opengl32.dll is bound before main(),
    // too early for Mesa to be the first.
    return false;
#endif
}

bool preloadIfAllowed()
{
    const char* force = std::getenv("HOBBYCAD_GL_SOFTWARE");
    bool allowed = force && force[0] == '1';
    if (!allowed) {
        // Before the QApplication: the organization and application names
        // QSettings() would take from it are spelled out instead.
        QSettings store(QSettings::NativeFormat, QSettings::UserScope,
                        QStringLiteral("HobbyCAD"), QStringLiteral("HobbyCAD"));
        allowed = store.value(QLatin1String(settings::keys::AllowSoftwareGL),
                              settings::defaultBool(settings::keys::AllowSoftwareGL)).toBool();
    }
    if (!allowed || !available())
        return false;

    // Mesa picks its Direct3D 12 driver when it can, which would put a GPU
    // machine on a translation layer; the fallback is llvmpipe. Set before
    // Mesa loads: it reads the variable at load time. A value already set
    // by the person is left alone.
    wchar_t current[32];
    if (::GetEnvironmentVariableW(L"GALLIUM_DRIVER", current, 32) == 0)
        ::SetEnvironmentVariableW(L"GALLIUM_DRIVER", L"llvmpipe");

    const std::wstring dir = mesaDir();
    if (!loadByPath(dir + L"libgallium_wgl.dll"))
        return false;
    g_mesaGL = loadByPath(dir + L"opengl32.dll");
    if (!g_mesaGL)
        return false;
    // Qt's software OpenGL mode loads "opengl32sw.dll" by name: the copy in
    // bin\mesa, loaded here, is what it finds, so Qt's contexts and OCCT's
    // both draw with Mesa. GDI still loads the system's opengl32.dll by its
    // System32 path for its pixel-format calls; it is present but does not
    // draw (the About dialog names llvmpipe).
    loadByPath(dir + L"opengl32sw.dll");
    QCoreApplication::setAttribute(Qt::AA_UseSoftwareOpenGL);
    return true;
}

bool loaded()
{
    return g_mesaGL != nullptr;
}

bool switchesLive()
{
    return loaded();
}

}  // namespace softwaregl
}  // namespace hobbycad

#else  // !_WIN32

namespace hobbycad {
namespace softwaregl {

bool preloadIfAllowed() { return false; }
bool loaded() { return false; }
bool available() { return true; }
bool switchesLive() { return true; }

}  // namespace softwaregl
}  // namespace hobbycad

#endif
