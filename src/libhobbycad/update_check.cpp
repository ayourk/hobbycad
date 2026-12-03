// =====================================================================
//  src/libhobbycad/update_check.cpp — Is there a newer HobbyCAD?
// =====================================================================
//
//  See hobbycad/update_check.h. The comparison and the feed parsing are
//  plain C++; the fetch is libcurl, compiled in when the library was
//  configured with it (HOBBYCAD_HAS_CURL).
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "hobbycad/update_check.h"
#include "hobbycad/translate.h"

#include "hobbycad_version_info.h"   // generated: the feed, cmake/HobbyCADUpdates.cmake

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>

#ifdef HOBBYCAD_HAS_CURL
#include <curl/curl.h>
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#else
#include <unistd.h>
#endif

namespace hobbycad {
namespace updates {

using json = nlohmann::json;
namespace fs = std::filesystem;

// ---- Messages ------------------------------------------------------
//
// Every sentence a front end shows, marked for the catalogs under one
// context. Message::text() translates and then fills in %1, %2.

namespace msg {
constexpr const char* NotChecked =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "Not checked yet.");
constexpr const char* NotFound =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "The release feed was not found (HTTP 404).");
constexpr const char* RateLimited = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "The release feed's limit on checks is reached; try again after %1.");
constexpr const char* NetworkError =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "Couldn't reach the release feed: %1");
constexpr const char* HttpError =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "The release feed answered HTTP %1.");
constexpr const char* Malformed =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "The release feed's answer couldn't be read.");
constexpr const char* NoReleases =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "No releases published yet.");
constexpr const char* NothingOnChannel =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "Nothing published on this channel yet.");
constexpr const char* NightlyNewer =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "Nightly from %1 is newer than this build.");
constexpr const char* NightlyCommitNewer = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "Nightly from %1 (%2) is newer than this build.");
constexpr const char* PreReleaseAvailable = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "HobbyCAD %1 (pre-release) is available (you have %2).");
constexpr const char* ReleaseAvailable =
    HOBBYCAD_TRANSLATE_NOOP("hobbycad::Updates", "HobbyCAD %1 is available (you have %2).");
constexpr const char* NightlyUnknown = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates",
    "Nightly from %1 is available; this build's commit is unknown, so it can't be compared.");
constexpr const char* UpToDate = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "Up to date (the newest on this channel is %1).");
constexpr const char* NotAskedRateLimit = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "Not asked again: the release feed's limit hasn't reset yet.");
constexpr const char* NotAskedTooSoon = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "Not asked again: the last check was less than %1 s ago.");
constexpr const char* NoCurl = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "This build has no update check (it was built without libcurl).");
constexpr const char* NoFeed = HOBBYCAD_TRANSLATE_NOOP(
    "hobbycad::Updates", "This build has no update check (no release feed is configured).");
}  // namespace msg

namespace {

std::string substitute(std::string text, const std::vector<std::string>& args)
{
    // One pass, highest number first is unnecessary: each %N is replaced
    // where it stands and the inserted value is never searched again.
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1]))) {
            std::size_t j = i + 1;
            int n = 0;
            while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j]))) {
                n = n * 10 + (text[j] - '0');
                ++j;
            }
            if (n >= 1 && static_cast<std::size_t>(n) <= args.size()) {
                out += args[static_cast<std::size_t>(n - 1)];
                i = j - 1;
                continue;
            }
        }
        out += text[i];
    }
    return out;
}

}  // namespace

std::string Message::english() const
{
    return empty() ? std::string() : substitute(source, args);
}

std::string Message::text() const
{
    return empty() ? std::string() : substitute(translate("hobbycad::Updates", source), args);
}

// ---- Time ----------------------------------------------------------

namespace {

/// Days from 1970-01-01 to a civil date (Howard Hinnant's algorithm).
std::int64_t daysFromCivil(int y, int m, int d)
{
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = static_cast<unsigned>((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civilFromDays(std::int64_t z, int& y, int& m, int& d)
{
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    y = static_cast<int>(static_cast<std::int64_t>(yoe) + era * 400 + (m <= 2));
}

bool validDate(int y, int m, int d)
{
    if (y < 1 || m < 1 || m > 12 || d < 1) return false;
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return d <= days[m - 1] + (m == 2 && leap ? 1 : 0);
}

}  // namespace

Time parseIsoTime(const std::string& text)
{
    static const std::regex re(
        R"(^\s*(\d{4})-(\d{2})-(\d{2})[Tt ](\d{2}):(\d{2}):(\d{2})(?:\.\d+)?(Z|z|[+-]\d{2}:?\d{2})\s*$)");
    std::smatch m;
    if (!std::regex_match(text, m, re)) return 0;
    const int y = std::stoi(m[1]), mo = std::stoi(m[2]), d = std::stoi(m[3]);
    const int h = std::stoi(m[4]), mi = std::stoi(m[5]), s = std::stoi(m[6]);
    if (!validDate(y, mo, d) || h > 23 || mi > 59 || s > 60) return 0;
    Time t = daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
    const std::string zone = m[7];
    if (zone != "Z" && zone != "z") {
        const int sign = zone[0] == '-' ? -1 : 1;
        const std::string digits = zone[3] == ':' ? zone.substr(1, 2) + zone.substr(4, 2) : zone.substr(1, 4);
        const int oh = std::stoi(digits.substr(0, 2)), om = std::stoi(digits.substr(2, 2));
        t -= sign * (oh * 3600 + om * 60);
    }
    return t;
}

std::string isoTime(Time t)
{
    if (t == 0) return {};
    std::int64_t days = t / 86400;
    std::int64_t rem = t % 86400;
    if (rem < 0) {
        rem += 86400;
        --days;
    }
    int y = 0, m = 0, d = 0;
    civilFromDays(days, y, m, d);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", y, m, d,
                  static_cast<int>(rem / 3600), static_cast<int>(rem % 3600 / 60), static_cast<int>(rem % 60));
    return buf;
}

Time now()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

namespace {

/// "15:04" in the computer's own time zone, for "try again after".
std::string localClock(Time t)
{
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &tt);
#else
    localtime_r(&tt, &local);
#endif
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M", &local);
    return buf;
}

}  // namespace

// ---- Versions ------------------------------------------------------

std::optional<Version> Version::parse(const std::string& text)
{
    static const std::regex re(R"(^\s*v?(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8}))"
                               R"((?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?\s*$)");
    std::smatch m;
    if (!std::regex_match(text, m, re)) return std::nullopt;
    Version v;
    v.major = std::stoi(m[1]);
    v.minor = std::stoi(m[2]);
    v.patch = std::stoi(m[3]);
    v.pre = m[4];
    return v;
}

std::string Version::toString() const
{
    std::string s = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    return pre.empty() ? s : s + "-" + pre;
}

namespace {

/// One pre-release identifier against another: digit runs as numbers, the
/// rest as ASCII (rc2 < rc10, alpha < beta).
int compareIdentifier(const std::string& a, const std::string& b)
{
    std::size_t i = 0, j = 0;
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            std::size_t ie = i, je = j;
            while (ie < a.size() && digit(a[ie])) ++ie;
            while (je < b.size() && digit(b[je])) ++je;
            const unsigned long long x = std::stoull(a.substr(i, ie - i));
            const unsigned long long y = std::stoull(b.substr(j, je - j));
            if (x != y) return x < y ? -1 : 1;
            i = ie;
            j = je;
            continue;
        }
        if (a[i] != b[j]) return a[i] < b[j] ? -1 : 1;
        ++i;
        ++j;
    }
    return static_cast<int>(i < a.size()) - static_cast<int>(j < b.size());
}

std::vector<std::string> split(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(cur);
    return out;
}

}  // namespace

int compare(const Version& a, const Version& b)
{
    const int x0[] = {a.major, a.minor, a.patch}, y0[] = {b.major, b.minor, b.patch};
    for (int k = 0; k < 3; ++k)
        if (x0[k] != y0[k]) return x0[k] < y0[k] ? -1 : 1;
    if (a.pre.empty() || b.pre.empty())   // a release after its pre-releases
        return a.pre.empty() == b.pre.empty() ? 0 : (a.pre.empty() ? 1 : -1);
    const std::vector<std::string> x = split(a.pre, '.'), y = split(b.pre, '.');
    for (std::size_t k = 0; k < std::min(x.size(), y.size()); ++k)
        if (const int c = compareIdentifier(x[k], y[k])) return c;
    return static_cast<int>(x.size() > y.size()) - static_cast<int>(x.size() < y.size());
}

std::optional<Stamp> Stamp::parse(const std::string& text)
{
    static const std::regex re(R"(^\s*([0-9]{4})\.([0-9]{2})\.([0-9]{2})(?:\.([1-9][0-9]{0,5}))?\s*$)");
    std::smatch m;
    if (!std::regex_match(text, m, re)) return std::nullopt;
    Stamp s;
    s.year = std::stoi(m[1]);
    s.month = std::stoi(m[2]);
    s.day = std::stoi(m[3]);
    s.build = m[4].matched ? std::stoi(m[4]) : 0;
    if (!validDate(s.year, s.month, s.day)) return std::nullopt;
    return s;
}

std::string Stamp::date() const
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", year, month, day);
    return buf;
}

int compare(const Stamp& a, const Stamp& b)
{
    const int x[] = {a.year, a.month, a.day, a.build}, y[] = {b.year, b.month, b.day, b.build};
    for (int k = 0; k < 4; ++k)
        if (x[k] != y[k]) return x[k] < y[k] ? -1 : 1;
    return 0;
}

// ---- The feed ------------------------------------------------------

std::optional<FeedFormat> parseFeedFormat(const std::string& name)
{
    if (name == "github") return FeedFormat::GitHub;
    return std::nullopt;
}

Feed Feed::defaultFeed()
{
    Feed f;
    f.url = HOBBYCAD_GEN_UPDATE_FEED_URL;
    f.pageUrl = HOBBYCAD_GEN_UPDATE_PAGE_URL;
    f.format = parseFeedFormat(HOBBYCAD_GEN_UPDATE_FEED_FORMAT).value_or(FeedFormat::GitHub);
    return f;
}

namespace {

std::string stringAt(const json& o, const char* key)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}

bool boolAt(const json& o, const char* key)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_boolean() && it->get<bool>();
}

std::int64_t intAt(const json& o, const char* key)
{
    const auto it = o.find(key);
    return it != o.end() && it->is_number() ? it->get<std::int64_t>() : 0;
}

std::optional<std::vector<Release>> parseGitHub(const std::string& body)
{
    const json doc = json::parse(body, nullptr, /*allow_exceptions=*/false);
    if (doc.is_discarded() || !doc.is_array()) return std::nullopt;
    std::vector<Release> out;
    for (const json& o : doc) {
        if (!o.is_object() || !o.contains("tag_name") || !o["tag_name"].is_string())
            return std::nullopt;   // not a release object
        Release r;
        r.tag = stringAt(o, "tag_name");
        r.name = stringAt(o, "name");
        r.body = stringAt(o, "body");
        r.pageUrl = stringAt(o, "html_url");
        r.commitish = stringAt(o, "target_commitish");
        r.draft = boolAt(o, "draft");
        r.prerelease = boolAt(o, "prerelease");
        const std::string when = stringAt(o, "published_at");
        r.published = parseIsoTime(when.empty() ? stringAt(o, "created_at") : when);
        const auto assets = o.find("assets");
        if (assets != o.end() && assets->is_array()) {
            for (const json& a : *assets) {
                if (!a.is_object()) continue;
                Asset as{stringAt(a, "name"), stringAt(a, "browser_download_url"), intAt(a, "size")};
                if (!as.empty()) r.assets.push_back(as);
            }
        }
        out.push_back(r);
    }
    return out;
}

}  // namespace

std::optional<std::vector<Release>> parseReleases(const std::string& body, FeedFormat format)
{
    switch (format) {
    case FeedFormat::GitHub: return parseGitHub(body);
    }
    return std::nullopt;
}

// ---- Which file ----------------------------------------------------

std::string installKindName(InstallKind kind)
{
    switch (kind) {
    case InstallKind::Unknown: return "unknown";
    case InstallKind::AppImage: return "appimage";
    case InstallKind::Flatpak: return "flatpak";
    case InstallKind::Deb: return "deb";
    case InstallKind::Rpm: return "rpm";
    case InstallKind::Arch: return "arch";
    case InstallKind::MacDmg: return "macos";
    case InstallKind::WindowsInstaller: return "windows-installer";
    case InstallKind::WindowsMsi: return "windows-msi";
    case InstallKind::WindowsZip: return "windows-zip";
    }
    return "unknown";
}

bool packageManaged(InstallKind kind)
{
    return kind == InstallKind::Deb || kind == InstallKind::Rpm || kind == InstallKind::Arch;
}

namespace {

bool startsWith(const std::string& s, const std::string& p)
{
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool endsWith(const std::string& s, const std::string& p)
{
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

bool contains(const std::string& s, const std::string& p)
{
    return s.find(p) != std::string::npos;
}

std::string lower(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string withoutDots(std::string s)
{
    s.erase(std::remove(s.begin(), s.end(), '.'), s.end());
    return s;
}

std::string firstComponent(const std::string& s)
{
    return s.substr(0, s.find('.'));
}

const char* compiledCpu()
{
#if defined(_M_ARM64) || defined(__aarch64__) || defined(__arm64__)
    return "arm64";
#elif defined(_M_X64) || defined(__x86_64__) || defined(__amd64__)
    return "x86_64";
#else
    return "";
#endif
}

#if !defined(_WIN32) && !defined(__APPLE__)
/// /etc/os-release (or /usr/lib/os-release) KEY=value, quotes removed.
std::map<std::string, std::string> osRelease()
{
    std::map<std::string, std::string> out;
    for (const char* path : {"/etc/os-release", "/usr/lib/os-release"}) {
        std::ifstream in(path);
        if (!in) continue;
        std::string line;
        while (std::getline(in, line)) {
            const std::size_t eq = line.find('=');
            if (eq == std::string::npos || line.empty() || line[0] == '#') continue;
            std::string value = line.substr(eq + 1);
            if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
                value = value.substr(1, value.size() - 2);
            out[line.substr(0, eq)] = value;
        }
        break;
    }
    return out;
}

bool anyEntry(const fs::path& dir, const std::function<bool(const std::string&)>& match)
{
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (match(it->path().filename().string())) return true;
    return false;
}
#endif

}  // namespace

Platform Platform::detect()
{
    Platform p;
    p.cpu = compiledCpu();
#if defined(_WIN32)
    // The Inno Setup installer leaves its uninstaller beside bin\, the MSI
    // installs under Program Files, and the portable zip is anywhere else.
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof buf / sizeof buf[0]));
    if (n > 0 && n < sizeof buf / sizeof buf[0]) {
        const fs::path exe(std::wstring(buf, n));
        const fs::path appDir = exe.parent_path().parent_path();
        std::error_code ec;
        if (fs::exists(appDir / "unins000.exe", ec)) {
            p.kind = InstallKind::WindowsInstaller;
        } else {
            p.kind = InstallKind::WindowsZip;
            for (const wchar_t* var : {L"ProgramW6432", L"ProgramFiles", L"ProgramFiles(x86)"}) {
                wchar_t dir[MAX_PATH];
                const DWORD len = GetEnvironmentVariableW(var, dir, MAX_PATH);
                if (len == 0 || len >= MAX_PATH) continue;
                const std::wstring root = fs::path(dir).lexically_normal().wstring();
                const std::wstring here = appDir.lexically_normal().wstring();
                if (here.size() > root.size()
                    && CompareStringOrdinal(here.c_str(), static_cast<int>(root.size()), root.c_str(),
                                            static_cast<int>(root.size()), TRUE) == CSTR_EQUAL) {
                    p.kind = InstallKind::WindowsMsi;
                    break;
                }
            }
        }
    }
#elif defined(__APPLE__)
    p.kind = InstallKind::MacDmg;
#else
    const std::map<std::string, std::string> os = osRelease();
    const auto osIt = os.find("ID");
    const auto verIt = os.find("VERSION_ID");
    p.osId = osIt != os.end() ? osIt->second : std::string();
    p.osVersion = verIt != os.end() ? verIt->second : std::string();
    std::error_code ec;
    if (std::getenv("FLATPAK_ID") || fs::exists("/.flatpak-info", ec)) {
        p.kind = InstallKind::Flatpak;
    } else if (const char* appimage = std::getenv("APPIMAGE"); appimage && *appimage) {
        p.kind = InstallKind::AppImage;
    } else {
        const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
        if (!ec && exe == fs::path("/usr/bin/hobbycad")) {
            // The package manager that owns it, by the file lists each keeps.
            if (anyEntry("/var/lib/dpkg/info", [](const std::string& n) {
                    return n == "hobbycad.list" || (startsWith(n, "hobbycad:") && endsWith(n, ".list"));
                })) {
                p.kind = InstallKind::Deb;
            } else if (anyEntry("/var/lib/pacman/local", [](const std::string& n) {
                           return startsWith(n, "hobbycad-") && n.size() > 9
                                  && std::isdigit(static_cast<unsigned char>(n[9]));
                       })) {
                p.kind = InstallKind::Arch;
            } else if (fs::exists("/usr/lib/sysimage/rpm", ec) || fs::exists("/var/lib/rpm", ec)) {
                p.kind = InstallKind::Rpm;
            }
        }
    }
#endif
    return p;
}

Asset appAsset(const std::vector<Asset>& assets, const Platform& platform)
{
    const bool arm = platform.cpu == "arm64" || platform.cpu == "aarch64";
    const bool x86 = platform.cpu == "x86_64" || platform.cpu == "amd64";
    if (!arm && !x86 && platform.kind != InstallKind::MacDmg) return {};
    const std::string gnu = arm ? "aarch64" : "x86_64";   // rpm, Arch, AppImage, Flatpak
    const std::string deb = arm ? "arm64" : "amd64";
    const std::string win = arm ? "arm64" : "x64";
    const auto debugFile = [](const std::string& n) {
        return contains(n, "dbgsym") || contains(n, "debuginfo") || contains(n, "debugsource")
               || contains(n, "-debug-") || endsWith(n, ".ddeb");
    };
    std::vector<Asset> matches;
    for (const Asset& a : assets) {
        const std::string& n = a.name;
        if (debugFile(n)) continue;
        bool ok = false;
        switch (platform.kind) {
        case InstallKind::Unknown: break;
        case InstallKind::AppImage:
            ok = contains(n, "HobbyCAD") && endsWith(n, "-" + gnu + ".AppImage");
            break;
        case InstallKind::Flatpak:
            ok = contains(n, "HobbyCAD") && endsWith(n, "-" + gnu + ".flatpak");
            break;
        case InstallKind::Deb:
            ok = contains(n, "hobbycad_") && !contains(n, "libhobbycad") && endsWith(n, "_" + deb + ".deb");
            break;
        case InstallKind::Rpm:
            ok = contains(n, "hobbycad-") && !contains(n, "libhobbycad") && endsWith(n, "." + gnu + ".rpm");
            break;
        case InstallKind::Arch:
            ok = contains(n, "hobbycad-") && !contains(n, "libhobbycad")
                 && endsWith(n, "-" + gnu + ".pkg.tar.zst");
            break;
        case InstallKind::MacDmg:
            ok = contains(n, "HobbyCAD") && endsWith(n, "-universal.dmg");
            break;
        case InstallKind::WindowsInstaller:
            ok = contains(n, "HobbyCAD") && endsWith(n, "-Setup.exe");
            break;
        case InstallKind::WindowsMsi:
            ok = contains(n, "HobbyCAD") && endsWith(n, "-" + win + ".msi");
            break;
        case InstallKind::WindowsZip:
            ok = contains(n, "HobbyCAD") && endsWith(n, "-windows-" + win + ".zip");
            break;
        }
        if (ok) matches.push_back(a);
    }
    if (matches.empty() && platform.kind == InstallKind::MacDmg) {
        // A release with per-architecture images only.
        for (const Asset& a : assets)
            if (contains(a.name, "HobbyCAD") && endsWith(a.name, std::string("-") + (arm ? "arm64" : "x86_64") + ".dmg"))
                matches.push_back(a);
    }
    if (matches.empty()) return {};
    // A .deb built by two legs carries its leg as a prefix
    // (ubuntu2404-amd64-hobbycad_...), an rpm its distribution's tag
    // (.fc40., .el9.): this system's first.
    if (platform.kind == InstallKind::Deb && !platform.osId.empty()) {
        const std::string leg = lower(platform.osId) + withoutDots(platform.osVersion) + "-";
        for (const Asset& a : matches)
            if (startsWith(a.name, leg)) return a;
    }
    if (platform.kind == InstallKind::Rpm && !platform.osId.empty()) {
        const std::string id = lower(platform.osId);
        const std::string major = firstComponent(platform.osVersion);
        const std::string tag = id == "fedora" ? "fc" + major : "el" + major;
        for (const Asset& a : matches)
            if (contains(a.name, "." + tag + ".")) return a;
    }
    return matches.front();
}

// ---- Names ---------------------------------------------------------

std::string channelName(Channel channel)
{
    switch (channel) {
    case Channel::Releases: return "releases";
    case Channel::PreReleases: return "prereleases";
    case Channel::Nightly: return "nightly";
    }
    return "releases";
}

std::optional<Channel> parseChannel(const std::string& name)
{
    for (Channel c : {Channel::Releases, Channel::PreReleases, Channel::Nightly})
        if (channelName(c) == lower(name)) return c;
    return std::nullopt;
}

std::string autoCheckName(AutoCheck mode)
{
    switch (mode) {
    case AutoCheck::Off: return "off";
    case AutoCheck::AtStart: return "at_start";
    case AutoCheck::Daily: return "daily";
    }
    return "off";
}

std::optional<AutoCheck> parseAutoCheck(const std::string& name)
{
    std::string n = lower(name);
    std::replace(n.begin(), n.end(), '-', '_');
    for (AutoCheck a : {AutoCheck::Off, AutoCheck::AtStart, AutoCheck::Daily})
        if (autoCheckName(a) == n) return a;
    return std::nullopt;
}

std::string statusName(Status status)
{
    switch (status) {
    case Status::NotChecked: return "not_checked";
    case Status::Ok: return "ok";
    case Status::NotFound: return "not_found";
    case Status::RateLimited: return "rate_limited";
    case Status::NetworkError: return "network_error";
    case Status::HttpError: return "http_error";
    case Status::Malformed: return "malformed";
    }
    return "not_checked";
}

// ---- Found, CheckResult ----------------------------------------------

namespace {

std::string shortCommit(const std::string& commit)
{
    return commit.substr(0, 7);
}

json timeJson(Time t)
{
    return t ? json(isoTime(t)) : json(nullptr);
}

Time timeFrom(const json& o, const char* key)
{
    return parseIsoTime(stringAt(o, key));
}

json assetJson(const Asset& a)
{
    if (a.empty()) return nullptr;
    return json{{"name", a.name}, {"url", a.url}, {"size", a.size}};
}

Asset assetFrom(const json& o, const char* key)
{
    const auto it = o.find(key);
    if (it == o.end() || !it->is_object()) return {};
    return {stringAt(*it, "name"), stringAt(*it, "url"), intAt(*it, "size")};
}

json foundJson(const Found& f)
{
    json o{{"tag", f.tag},
           {"name", f.name},
           {"page_url", f.pageUrl},
           {"published", timeJson(f.published)},
           {"asset", assetJson(f.app)},
           {"label", f.label()}};
    if (f.isNightly()) {
        o["stamp"] = f.stamp.empty() ? json(nullptr) : json(f.stamp);
        o["commit"] = f.commit.empty() ? json(nullptr) : json(f.commit);
        o["base_version"] = f.version ? json(f.version->toString()) : json(nullptr);
    } else {
        o["version"] = f.version ? json(f.version->toString()) : json(nullptr);
        o["prerelease"] = f.prerelease;
    }
    return o;
}

json foundJson(const std::optional<Found>& f)
{
    return f ? foundJson(*f) : json(nullptr);
}

std::optional<Found> foundFrom(const json& o, const char* key)
{
    const auto it = o.find(key);
    if (it == o.end() || !it->is_object()) return std::nullopt;
    const json& v = *it;
    Found f;
    f.tag = stringAt(v, "tag");
    f.name = stringAt(v, "name");
    f.pageUrl = stringAt(v, "page_url");
    f.published = timeFrom(v, "published");
    f.app = assetFrom(v, "asset");
    f.prerelease = boolAt(v, "prerelease");
    f.stamp = stringAt(v, "stamp");
    f.commit = stringAt(v, "commit");
    f.version = Version::parse(stringAt(v, f.isNightly() ? "base_version" : "version"));
    return f;
}

json resultJson(const CheckResult& r)
{
    return json{{"status", statusName(r.status)},
                {"checked_at", timeJson(r.checkedAt)},
                {"retry_after", timeJson(r.retryAfter)},
                {"http_status", r.httpStatus},
                {"error", r.error},
                {"release_count", r.releaseCount},
                {"stable", foundJson(r.stable)},
                {"prerelease", foundJson(r.pre)},
                {"nightly", foundJson(r.nightly)}};
}

CheckResult resultFrom(const json& o)
{
    CheckResult r;
    if (!o.is_object()) return r;
    const std::string s = stringAt(o, "status");
    for (Status st : {Status::NotChecked, Status::Ok, Status::NotFound, Status::RateLimited,
                      Status::NetworkError, Status::HttpError, Status::Malformed})
        if (statusName(st) == s) r.status = st;
    r.checkedAt = timeFrom(o, "checked_at");
    r.retryAfter = timeFrom(o, "retry_after");
    r.httpStatus = static_cast<int>(intAt(o, "http_status"));
    r.error = stringAt(o, "error");
    r.releaseCount = static_cast<int>(intAt(o, "release_count"));
    r.stable = foundFrom(o, "stable");
    r.pre = foundFrom(o, "prerelease");
    r.nightly = foundFrom(o, "nightly");
    return r;
}

bool sameCommit(const std::string& a, const std::string& b)
{
    if (a.size() < 7 || b.size() < 7) return false;
    const std::size_t n = std::min(a.size(), b.size());
    return lower(a.substr(0, n)) == lower(b.substr(0, n));
}

/// The date a nightly's stamp names, else the day it was published.
std::string nightlyDate(const Found& f)
{
    if (const auto s = Stamp::parse(f.stamp)) return s->date();
    return f.published ? isoTime(f.published).substr(0, 10) : std::string("?");
}

}  // namespace

std::string Found::label() const
{
    if (isNightly())
        return commit.empty() ? "Nightly " + stamp : "Nightly " + stamp + " (" + shortCommit(commit) + ")";
    return version ? version->toString() : tag;
}

std::string CheckResult::toJson() const
{
    return resultJson(*this).dump();
}

CheckResult CheckResult::fromJson(const std::string& text)
{
    const json o = json::parse(text, nullptr, false);
    return o.is_discarded() ? CheckResult{} : resultFrom(o);
}

// ---- The answer ----------------------------------------------------

CheckResult interpret(const HttpAnswer& answer, const Platform& platform, Time nowUtc, FeedFormat format)
{
    CheckResult r;
    r.checkedAt = nowUtc;
    r.httpStatus = answer.status;
    if (answer.status == 0) {
        r.status = Status::NetworkError;
        r.error = answer.networkError.empty() ? std::string("no answer") : answer.networkError;
        return r;
    }
    if (answer.status == 404) {
        r.status = Status::NotFound;
        return r;
    }
    // Over a rate limit: 429, or GitHub's 403 with X-RateLimit-Remaining 0;
    // Retry-After (seconds) or X-RateLimit-Reset (epoch seconds) say when.
    const auto header = [&answer](const char* name) {
        const auto it = answer.headers.find(name);
        return it == answer.headers.end() ? std::string() : it->second;
    };
    const std::string retry = header("retry-after");
    const bool limited = header("x-ratelimit-remaining") == "0" || !retry.empty();
    if (answer.status == 429 || (answer.status == 403 && limited)) {
        r.status = Status::RateLimited;
        const long long retrySecs = std::atoll(retry.c_str());
        const long long reset = std::atoll(header("x-ratelimit-reset").c_str());
        if (retrySecs > 0)
            r.retryAfter = nowUtc + retrySecs;
        else if (reset > 0)
            r.retryAfter = reset;
        else
            r.retryAfter = nowUtc + MinAutoIntervalSecs;   // it didn't say: an hour
        return r;
    }
    if (answer.status != 200) {
        r.status = Status::HttpError;
        return r;
    }
    const auto list = parseReleases(answer.body, format);
    if (!list) {
        r.status = Status::Malformed;
        return r;
    }
    r.status = Status::Ok;
    static const std::regex nightlyName(R"(Nightly ([0-9]{4}\.[0-9]{2}\.[0-9]{2}(?:\.[0-9]+)?))");
    static const std::regex hash(R"(^[0-9a-fA-F]{7,40}$)");
    static const std::regex builtFrom(R"(built from \[`([0-9a-fA-F]{7,40})`\])");
    static const std::regex baseVersion(R"(version ([0-9]+\.[0-9]+\.[0-9]+))");
    for (const Release& rel : *list) {
        if (rel.draft) continue;   // not public
        ++r.releaseCount;
        Found f;
        f.tag = rel.tag;
        f.name = rel.name;
        f.pageUrl = rel.pageUrl;
        f.published = rel.published;
        f.app = appAsset(rel.assets, platform);
        if (rel.tag == "nightly") {
            std::smatch m;
            if (std::regex_search(rel.name, m, nightlyName)) f.stamp = m[1];
            if (std::regex_match(rel.commitish, hash))
                f.commit = lower(rel.commitish);
            else if (std::regex_search(rel.body, m, builtFrom))
                f.commit = lower(m[1]);
            if (std::regex_search(rel.body, m, baseVersion)) f.version = Version::parse(m[1]);
            if (!r.nightly || f.published > r.nightly->published) r.nightly = f;
            continue;
        }
        if (rel.tag.empty() || rel.tag[0] != 'v') continue;   // znightly-*, "updates", anything else
        f.version = Version::parse(rel.tag);
        if (!f.version) continue;
        // 0.x releases carry the pre-release flag as previews (release.yml):
        // only a suffix, or the flag from 1.0 on, makes one a pre-release.
        f.prerelease = !f.version->pre.empty() || (rel.prerelease && f.version->major >= 1);
        std::optional<Found>& slot = f.prerelease ? r.pre : r.stable;
        if (!slot || compare(*f.version, *slot->version) > 0) slot = f;
    }
    return r;
}

// ---- Against this build --------------------------------------------

Build Build::current()
{
    Build b;
    const std::string full = hobbycad::version();
    // "0.0.1.2026.10.07" -> "0.0.1"
    const std::vector<std::string> parts = split(full, '.');
    b.version = parts.size() >= 3 ? parts[0] + "." + parts[1] + "." + parts[2] : full;
    b.nightly = hobbycad::nightlyStamp();
    b.display = hobbycad::displayVersion();
    b.commit = hobbycad::gitCommit();
    b.commitDate = parseIsoTime(hobbycad::gitCommitDate());
    b.modified = hobbycad::gitModified();
    return b;
}

namespace {

/// Whether f is newer than this build: true or false, or nullopt when it
/// can't be told (a nightly, and this build's commit and date unknown).
std::optional<bool> newer(const Found& f, const Build& build)
{
    const auto current = Version::parse(build.version);
    if (!f.isNightly()) {
        if (!f.version || !current) return std::nullopt;
        // A nightly of B sorts above B (cmake/HobbyCADVersion.cmake): the
        // release B is not newer, B's successor is; the same comparison as
        // for a release build.
        return compare(*f.version, *current) > 0;
    }
    if (!build.commit.empty() && !f.commit.empty() && sameCommit(build.commit, f.commit)) return false;
    const auto theirs = Stamp::parse(f.stamp), ours = Stamp::parse(build.nightly);
    if (theirs && ours) return compare(*theirs, *ours) > 0;
    if (f.version && current && compare(*f.version, *current) < 0)
        return false;   // a nightly of an older version than this release
    if (build.commitDate && f.published) return f.published > build.commitDate;
    // No date to go by: the versions settle it. A nightly of B sorts above
    // B, so one of a later base is newer, and one of this release's own
    // base was built after this release.
    if (f.version && current) return compare(*f.version, *current) > 0 || build.nightly.empty();
    return std::nullopt;
}

/// The channel's candidates, newest first: v* by version, the nightly
/// against them by date.
bool newerThan(const Found& a, const Found& b)
{
    if (!a.isNightly() && !b.isNightly() && a.version && b.version) return compare(*a.version, *b.version) > 0;
    return a.published > b.published;
}

}  // namespace

Verdict evaluate(const CheckResult& result, const Build& build, Channel channel)
{
    Verdict v;
    switch (result.status) {
    case Status::NotChecked: v.message = {msg::NotChecked, {}}; return v;
    case Status::NotFound: v.message = {msg::NotFound, {}}; return v;
    case Status::RateLimited:
        v.message = {msg::RateLimited, {result.retryAfter ? localClock(result.retryAfter) : std::string("?")}};
        return v;
    case Status::NetworkError: v.message = {msg::NetworkError, {result.error}}; return v;
    case Status::HttpError: v.message = {msg::HttpError, {std::to_string(result.httpStatus)}}; return v;
    case Status::Malformed: v.message = {msg::Malformed, {}}; return v;
    case Status::Ok: break;
    }
    std::vector<Found> candidates;
    if (result.stable) candidates.push_back(*result.stable);
    if (result.pre && channel != Channel::Releases) candidates.push_back(*result.pre);
    if (result.nightly && channel == Channel::Nightly) candidates.push_back(*result.nightly);
    std::stable_sort(candidates.begin(), candidates.end(), newerThan);
    if (candidates.empty()) {
        v.message = {result.releaseCount == 0 ? msg::NoReleases : msg::NothingOnChannel, {}};
        return v;
    }
    v.latest = candidates.front();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const std::optional<bool> n = newer(candidates[i], build);
        if (n.value_or(false)) {
            v.update = candidates[i];
            break;
        }
        if (!n && i == 0) v.unknown = true;
    }
    v.updateAvailable = v.update.has_value();
    if (v.update) {
        const Found& u = *v.update;
        if (u.isNightly())
            v.message = u.commit.empty() ? Message{msg::NightlyNewer, {nightlyDate(u)}}
                                         : Message{msg::NightlyCommitNewer, {nightlyDate(u), shortCommit(u.commit)}};
        else
            v.message = {u.prerelease ? msg::PreReleaseAvailable : msg::ReleaseAvailable, {u.label(), build.display}};
    } else if (v.unknown) {
        v.message = {msg::NightlyUnknown, {nightlyDate(*v.latest)}};
    } else {
        v.message = {msg::UpToDate, {v.latest->label()}};
    }
    return v;
}

// ---- When ----------------------------------------------------------

bool autoCheckDue(AutoCheck mode, bool atStart, Time lastAttempt, Time lastAnswer, Time retryAfter, Time now)
{
    if (mode == AutoCheck::Off) return false;
    if (retryAfter && now < retryAfter) return false;
    // A last attempt in the future (the clock was set back) doesn't block
    // checks for good.
    if (lastAttempt && now >= lastAttempt && now - lastAttempt < MinAutoIntervalSecs) return false;
    if (mode == AutoCheck::AtStart) return atStart;
    return !lastAnswer || now < lastAnswer || now - lastAnswer >= DailySecs;
}

bool manualCheckAllowed(Time lastAttempt, Time retryAfter, Time now)
{
    if (retryAfter && now < retryAfter) return false;
    if (!lastAttempt) return true;
    return now < lastAttempt || now - lastAttempt >= MinManualIntervalSecs;
}

// ---- Asking --------------------------------------------------------

Request makeRequest(const Feed& feed, const Build& build)
{
    Request r;
    r.url = feed.url;
    // The program and its version only (GitHub refuses requests without a
    // User-Agent).
    r.headers.emplace_back("User-Agent", "HobbyCAD/" + build.version);
    if (feed.format == FeedFormat::GitHub && contains(feed.url, "://api.github.com/")) {
        r.headers.emplace_back("Accept", "application/vnd.github+json");
        r.headers.emplace_back("X-GitHub-Api-Version", "2022-11-28");
    } else {
        r.headers.emplace_back("Accept", "application/json");
    }
    return r;
}

#ifdef HOBBYCAD_HAS_CURL

namespace {

constexpr std::size_t MaxFeedBytes = 8 * 1024 * 1024;

std::size_t onBody(char* data, std::size_t size, std::size_t count, void* user)
{
    auto* body = static_cast<std::string*>(user);
    const std::size_t n = size * count;
    if (body->size() + n > MaxFeedBytes) return 0;   // aborts the transfer
    body->append(data, n);
    return n;
}

std::size_t onHeader(char* data, std::size_t size, std::size_t count, void* user)
{
    auto* headers = static_cast<std::map<std::string, std::string>*>(user);
    const std::size_t n = size * count;
    std::string line(data, n);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    if (startsWith(line, "HTTP/")) {
        headers->clear();   // a new response (after a redirect): only the last one's headers count
    } else if (const std::size_t colon = line.find(':'); colon != std::string::npos) {
        std::string value = line.substr(colon + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(0, 1);
        (*headers)[lower(line.substr(0, colon))] = value;
    }
    return n;
}

#if !defined(_WIN32) && !defined(__APPLE__)
/// libcurl built against OpenSSL looks for the CA bundle where its build
/// system kept it. A copy carried to another distribution (the AppImage)
/// may find nothing there, so name the bundle this system has.
const char* systemCaBundle()
{
    static const char* const candidates[] = {
        "/etc/ssl/certs/ca-certificates.crt",                  // Debian, Ubuntu, Arch, Gentoo
        "/etc/pki/tls/certs/ca-bundle.crt",                    // Fedora, RHEL, AlmaLinux
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",   // Fedora, RHEL
        "/etc/ssl/ca-bundle.pem",                              // openSUSE
        "/etc/ssl/cert.pem",                                   // Alpine, the BSDs
    };
    for (const char* path : candidates) {
        std::error_code ec;
        if (fs::exists(path, ec)) return path;
    }
    return nullptr;
}
#endif

}  // namespace

bool fetchAvailable()
{
    return true;
}

std::string fetchLibrary()
{
    const curl_version_info_data* info = curl_version_info(CURLVERSION_NOW);
    if (!info || !info->version) return "libcurl";
    std::string out = info->version;
    if (info->ssl_version && *info->ssl_version) out += std::string(" (") + info->ssl_version + ")";
    return out;
}

HttpAnswer fetch(const Request& request)
{
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });

    HttpAnswer answer;
    CURL* curl = curl_easy_init();
    if (!curl) {
        answer.networkError = "libcurl could not start";
        return answer;
    }
    char error[CURL_ERROR_SIZE] = {0};
    curl_slist* headers = nullptr;
    for (const auto& h : request.headers) headers = curl_slist_append(headers, (h.first + ": " + h.second).c_str());

    curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(request.timeoutMs));
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(std::min(request.timeoutMs, 10000)));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);   // safe off the main thread
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, onBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &answer.body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, onHeader);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &answer.headers);
    // The feed and nothing else: http(s), and file for a local copy. A
    // redirect may only lead to https.
#if LIBCURL_VERSION_NUM >= 0x075500   // 7.85.0
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https,file");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS | CURLPROTO_FILE);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
    if (const char* bundle = systemCaBundle()) curl_easy_setopt(curl, CURLOPT_CAINFO, bundle);
#endif

    const CURLcode rc = curl_easy_perform(curl);
    if (rc == CURLE_OK) {
        long code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        // A file has no status: it was read, so it answered.
        answer.status = code == 0 ? 200 : static_cast<int>(code);
    } else if (rc == CURLE_FILE_COULDNT_READ_FILE) {
        answer.status = 404;
    } else {
        answer.status = 0;
        answer.body.clear();
        answer.networkError = error[0] ? std::string(error) : std::string(curl_easy_strerror(rc));
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return answer;
}

#else  // !HOBBYCAD_HAS_CURL

bool fetchAvailable()
{
    return false;
}

std::string fetchLibrary()
{
    return {};
}

HttpAnswer fetch(const Request&)
{
    HttpAnswer answer;
    answer.networkError = Message{msg::NoCurl, {}}.english();
    return answer;
}

#endif  // HOBBYCAD_HAS_CURL

// ---- Between runs --------------------------------------------------

Channel State::defaultChannel(const Build& build)
{
    return build.nightly.empty() ? Channel::Releases : Channel::Nightly;
}

std::string State::cacheToJson() const
{
    return json{{"last_attempt", timeJson(lastAttempt)},
                {"last_answer", timeJson(lastAnswer)},
                {"notified", notified},
                {"result", resultJson(result)}}
        .dump();
}

void State::cacheFromJson(const std::string& text)
{
    const json o = json::parse(text, nullptr, false);
    if (o.is_discarded() || !o.is_object()) return;
    lastAttempt = timeFrom(o, "last_attempt");
    lastAnswer = timeFrom(o, "last_answer");
    notified = stringAt(o, "notified");
    const auto r = o.find("result");
    result = r != o.end() ? resultFrom(*r) : CheckResult{};
}

bool beginCheck(State& state, bool manual, Time nowUtc)
{
    if (manual && !manualCheckAllowed(state.lastAttempt, state.result.retryAfter, nowUtc)) {
        state.note = state.result.retryAfter && nowUtc < state.result.retryAfter
                         ? Message{msg::NotAskedRateLimit, {}}
                         : Message{msg::NotAskedTooSoon, {std::to_string(MinManualIntervalSecs)}};
        return false;
    }
    state.note = {};
    state.lastAttempt = nowUtc;
    return true;
}

std::optional<Found> finishCheck(State& state, const HttpAnswer& answer, const Feed& feed, const Build& build,
                                 const Platform& platform, Time nowUtc)
{
    const CheckResult r = interpret(answer, platform, nowUtc, feed.format);
    // An answer that isn't news keeps the releases already known.
    if (r.status == Status::Ok || r.status == Status::NotFound || state.result.status != Status::Ok) {
        state.result = r;
    } else {
        state.result.status = r.status;
        state.result.checkedAt = r.checkedAt;
        state.result.retryAfter = r.retryAfter;
        state.result.httpStatus = r.httpStatus;
        state.result.error = r.error;
    }
    if (r.status != Status::NetworkError) state.lastAnswer = r.checkedAt;
    const Verdict v = evaluate(state.result, build, state.channel);
    if (!v.update) return std::nullopt;
    const std::string key = v.update->tag + " "
                            + (v.update->isNightly() ? v.update->commit + v.update->stamp
                                                     : v.update->version->toString());
    if (key == state.notified) return std::nullopt;
    state.notified = key;
    return v.update;
}

std::optional<Found> checkNow(State& state, bool manual, const Feed& feed, const Build& build,
                              const Platform& platform, const Fetcher& fetcher)
{
    if (!feed.enabled()) {
        state.note = {msg::NoFeed, {}};
        return std::nullopt;
    }
    if (!beginCheck(state, manual, now())) return std::nullopt;
    const HttpAnswer answer = fetcher ? fetcher(makeRequest(feed, build)) : fetch(makeRequest(feed, build));
    return finishCheck(state, answer, feed, build, platform, now());
}

std::optional<Message> unavailable(const Feed& feed)
{
    if (!fetchAvailable()) return Message{msg::NoCurl, {}};
    if (!feed.enabled()) return Message{msg::NoFeed, {}};
    return std::nullopt;
}

std::string pageFor(const Verdict& verdict, const Feed& feed)
{
    if (verdict.update && !verdict.update->pageUrl.empty()) return verdict.update->pageUrl;
    if (verdict.latest && !verdict.latest->pageUrl.empty()) return verdict.latest->pageUrl;
    return feed.pageUrl;
}

std::string reportJson(const State& state, const Feed& feed, const Build& build, const Platform& platform)
{
    const Verdict v = evaluate(state.result, build, state.channel);
    const auto orNull = [](const std::string& s) { return s.empty() ? json(nullptr) : json(s); };
    json o{{"channel", channelName(state.channel)},
           {"automatic_check", autoCheckName(state.autoCheck)},
           {"available", fetchAvailable() && feed.enabled()},
           {"current",
            {{"version", build.version},
             {"display", build.display},
             {"nightly", orNull(build.nightly)},
             {"commit", orNull(build.commit)},
             {"commit_date", timeJson(build.commitDate)},
             {"modified", build.modified},
             {"install", installKindName(platform.kind)}}},
           {"status", statusName(state.result.status)},
           {"checked_at", timeJson(state.result.checkedAt)},
           {"message", v.message.english()},
           {"update_available", v.updateAvailable},
           {"comparison_unknown", v.unknown},
           {"update", foundJson(v.update)},
           {"latest", foundJson(v.latest)},
           {"page_url", pageFor(v, feed)},
           {"feed_url", feed.url}};
    if (state.result.retryAfter) o["retry_after"] = isoTime(state.result.retryAfter);
    if (!state.note.empty()) o["note"] = state.note.english();
    return o.dump(2);
}

}  // namespace updates
}  // namespace hobbycad
