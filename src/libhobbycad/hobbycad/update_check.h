// =====================================================================
//  src/libhobbycad/hobbycad/update_check.h — Is there a newer HobbyCAD?
// =====================================================================
//
//  Reads the release feed (cmake/HobbyCADUpdates.cmake: by default a
//  releases.json CI keeps on the "updates" release, in GitHub's release-list
//  schema) and compares what it lists with this build: releases by
//  version, the nightly by its stamp, commit and date.
//  Check and notify only: nothing is downloaded or installed.
//
//  What the workflows publish (.github/workflows/release.yml, nightly.yml):
//    v0.0.1     a release. While the major version is 0 every release is
//               marked a pre-release on GitHub, so a v* tag without a
//               suffix counts as a release here, and only a suffix
//               (v0.1.0-rc1), or GitHub's flag from 1.0 on, makes one a
//               pre-release.
//    nightly    one pre-release, replaced for each new commit: titled
//               "HobbyCAD Nightly <stamp>", targeting the commit, its
//               notes starting "version <full>, built from [`<sha>`]".
//    znightly-* lightweight tags only (no release object): ignored.
//
//  Everything here is Qt-free and needs no network except fetch(), which
//  uses libcurl when the library was built with it (fetchAvailable()).
//  A front end owns the timing and the storage: it keeps a State, calls
//  beginCheck(), runs fetch() off its UI thread, then finishCheck().
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_UPDATE_CHECK_H
#define HOBBYCAD_UPDATE_CHECK_H

#include "core.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hobbycad {
namespace updates {

/// Seconds since 1970-01-01 UTC; 0 means unknown.
using Time = std::int64_t;

/// "2026-11-12T03:00:00Z", "2026-11-10T15:04:05-07:00", with or without
/// fractional seconds; 0 when it is not one.
HOBBYCAD_EXPORT Time parseIsoTime(const std::string& text);
/// "2026-11-12T03:00:00Z"; empty for 0.
HOBBYCAD_EXPORT std::string isoTime(Time t);
/// Now, UTC.
HOBBYCAD_EXPORT Time now();

// ---- Versions ------------------------------------------------------

/// A version as a v* tag spells it: MAJOR.MINOR.PATCH, optionally
/// -PRERELEASE, ordered as Semantic Versioning 2.0 orders them (a
/// pre-release before its release), except that digits inside an
/// identifier compare as numbers (rc10 after rc2).
struct HOBBYCAD_EXPORT Version {
    int major = 0, minor = 0, patch = 0;
    std::string pre;   ///< "" for a release
    /// "v0.2.0-rc1", "0.2.0" (build metadata after '+' ignored).
    static std::optional<Version> parse(const std::string& text);
    std::string toString() const;
};
HOBBYCAD_EXPORT int compare(const Version& a, const Version& b);   ///< < 0, 0, > 0

/// A nightly's stamp: YYYY.MM.DD, or YYYY.MM.DD.N for build N of that date
/// (cmake/HobbyCADVersion.cmake).
struct HOBBYCAD_EXPORT Stamp {
    int year = 0, month = 0, day = 0, build = 0;
    static std::optional<Stamp> parse(const std::string& text);
    std::string date() const;   ///< "2026-11-12"
};
HOBBYCAD_EXPORT int compare(const Stamp& a, const Stamp& b);

// ---- The feed ------------------------------------------------------

/// How a release feed is written. GitHub's REST release list; Gitea and
/// Forgejo serve the same fields. Another host is another value here and
/// one more parser in update_check.cpp.
enum class FeedFormat { GitHub };
HOBBYCAD_EXPORT std::optional<FeedFormat> parseFeedFormat(const std::string& name);

/// Where the check looks.
struct HOBBYCAD_EXPORT Feed {
    std::string url;       ///< the release list
    std::string pageUrl;   ///< the releases, for people
    FeedFormat format = FeedFormat::GitHub;
    /// cmake/HobbyCADUpdates.cmake's values for this build.
    static Feed defaultFeed();
    bool enabled() const { return !url.empty(); }
};

struct HOBBYCAD_EXPORT Asset {
    std::string name;
    std::string url;   ///< the download
    std::int64_t size = 0;
    bool empty() const { return name.empty(); }
};

/// One release as the feed lists it.
struct HOBBYCAD_EXPORT Release {
    std::string tag, name, body, pageUrl, commitish;
    bool draft = false, prerelease = false;
    Time published = 0;
    std::vector<Asset> assets;
};
/// The feed's release list; nullopt unless it reads as one.
HOBBYCAD_EXPORT std::optional<std::vector<Release>> parseReleases(const std::string& body,
                                                                  FeedFormat format);

// ---- Which file is for this computer --------------------------------

/// How this copy was installed, to pick its file from a release.
enum class InstallKind {
    Unknown,            ///< run from a build tree, or installed by hand
    AppImage, Flatpak, Deb, Rpm, Arch,
    MacDmg,
    WindowsInstaller,   ///< the Inno Setup installer
    WindowsMsi,
    WindowsZip,         ///< the portable zip
};
HOBBYCAD_EXPORT std::string installKindName(InstallKind kind);   ///< "appimage", "deb", ...

struct HOBBYCAD_EXPORT Platform {
    InstallKind kind = InstallKind::Unknown;
    std::string cpu;         ///< "x86_64" or "arm64"
    std::string osId;        ///< /etc/os-release ID: "ubuntu", "fedora"
    std::string osVersion;   ///< its VERSION_ID: "24.04", "40", "9.4"
    /// This process: an AppImage, a Flatpak, a package that owns
    /// /usr/bin/hobbycad, the macOS build, or one of the Windows installs.
    static Platform detect();
};
/// The release file for this platform; empty when there is none (an
/// Unknown kind, or no file of its kind in the release: a release has no
/// .deb, Ubuntu's come through the package manager).
HOBBYCAD_EXPORT Asset appAsset(const std::vector<Asset>& assets, const Platform& platform);
/// Whether this kind is updated by the system's package manager, so an
/// update without a file of its own is installed that way.
HOBBYCAD_EXPORT bool packageManaged(InstallKind kind);

// ---- Channels and results -------------------------------------------

/// Which releases count. Nightly includes everything.
enum class Channel { Releases = 0, PreReleases = 1, Nightly = 2 };
HOBBYCAD_EXPORT std::string channelName(Channel channel);   ///< "releases", "prereleases", "nightly"
HOBBYCAD_EXPORT std::optional<Channel> parseChannel(const std::string& name);

/// A release the check found, reduced to what is shown and compared.
struct HOBBYCAD_EXPORT Found {
    std::string tag, name, pageUrl;
    bool prerelease = false;          ///< a v* pre-release; the nightly is its own kind
    std::optional<Version> version;   ///< v*: the tag's; the nightly: its base version
    std::string stamp;                ///< the nightly's, from its title
    std::string commit;               ///< the nightly's
    Time published = 0;
    Asset app;                        ///< the file for this computer, when there is one
    bool isNightly() const { return tag == "nightly"; }
    /// "0.2.0", "0.2.0-rc1", "Nightly 2026.11.12 (abc1234)"
    std::string label() const;
};

enum class Status { NotChecked, Ok, NotFound, RateLimited, NetworkError, HttpError, Malformed };
HOBBYCAD_EXPORT std::string statusName(Status status);   ///< "not_checked", "ok", ...

/// What the feed answered, kept between runs.
struct HOBBYCAD_EXPORT CheckResult {
    Status status = Status::NotChecked;
    Time checkedAt = 0;
    Time retryAfter = 0;    ///< rate limited: when the feed takes requests again
    int httpStatus = 0;
    std::string error;      ///< the network error
    int releaseCount = 0;   ///< releases listed, drafts left out
    std::optional<Found> stable, pre, nightly;   ///< the newest of each kind
    std::string toJson() const;
    static CheckResult fromJson(const std::string& json);
};

/// The HTTP exchange: status 0 and networkError set when no answer came.
/// Header names in lower case.
struct HOBBYCAD_EXPORT HttpAnswer {
    int status = 0;
    std::string body;
    std::map<std::string, std::string> headers;
    std::string networkError;
};
HOBBYCAD_EXPORT CheckResult interpret(const HttpAnswer& answer, const Platform& platform, Time nowUtc,
                                      FeedFormat format = FeedFormat::GitHub);

/// This build.
struct HOBBYCAD_EXPORT Build {
    std::string version;   ///< the base, MAJOR.MINOR.PATCH
    std::string nightly;   ///< the stamp; "" for a release build
    std::string display;   ///< "0.0.1", "Nightly 2026.11.03.1 (0.0.1)"
    std::string commit;    ///< full hash; "" when unknown
    Time commitDate = 0;
    bool modified = false;
    /// version(), nightlyStamp(), displayVersion(), gitCommit() and its date.
    static Build current();
};

/// A message for people: a source string marked for translation under the
/// context "hobbycad::Updates" and its %1, %2 values.
struct HOBBYCAD_EXPORT Message {
    const char* source = "";
    std::vector<std::string> args;
    bool empty() const { return !source || !*source; }
    std::string english() const;
    /// Translated through hobbycad::translate() (English without a
    /// translator installed).
    std::string text() const;
};

/// The result against this build and channel.
struct HOBBYCAD_EXPORT Verdict {
    bool updateAvailable = false;
    bool unknown = false;           ///< the newest is a nightly this build can't be compared with
    std::optional<Found> latest;    ///< the newest on the channel
    std::optional<Found> update;    ///< the one to offer
    Message message;
};
HOBBYCAD_EXPORT Verdict evaluate(const CheckResult& result, const Build& build, Channel channel);

// ---- When -----------------------------------------------------------

/// When to check without being asked. Never twice within an hour, never
/// before the feed's rate limit resets; after a failed attempt, Daily
/// tries again an hour later.
enum class AutoCheck { Off = 0, AtStart = 1, Daily = 2 };
HOBBYCAD_EXPORT std::string autoCheckName(AutoCheck mode);   ///< "off", "at_start", "daily"
HOBBYCAD_EXPORT std::optional<AutoCheck> parseAutoCheck(const std::string& name);
constexpr Time MinAutoIntervalSecs = 3600;
constexpr Time DailySecs = 24 * 3600;
/// A check someone asked for: not within this long of the last one.
constexpr Time MinManualIntervalSecs = 30;
/// lastAttempt: the last request; lastAnswer: the last one the feed
/// answered (any status but a network error).
HOBBYCAD_EXPORT bool autoCheckDue(AutoCheck mode, bool atStart, Time lastAttempt, Time lastAnswer,
                                  Time retryAfter, Time now);
HOBBYCAD_EXPORT bool manualCheckAllowed(Time lastAttempt, Time retryAfter, Time now);

// ---- Asking ---------------------------------------------------------

struct HOBBYCAD_EXPORT Request {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    int timeoutMs = 20000;
};
/// The request for this feed: the program and its version as the user
/// agent, nothing else about the computer.
HOBBYCAD_EXPORT Request makeRequest(const Feed& feed, const Build& build);

/// Whether this library can fetch (it was built with libcurl).
HOBBYCAD_EXPORT bool fetchAvailable();
/// The libcurl loaded at run time and its TLS, "8.5.0 (OpenSSL/3.0.13)";
/// empty without one. What decides whether https works, for About.
HOBBYCAD_EXPORT std::string fetchLibrary();
/// Ask, and wait for the answer (at most the request's timeout). Safe to
/// call from any thread. http(s) and file URLs; a file answers 200.
HOBBYCAD_EXPORT HttpAnswer fetch(const Request& request);
using Fetcher = std::function<HttpAnswer(const Request&)>;

// ---- Between runs ---------------------------------------------------

/// The checker's memory. channel and autoCheck are preferences; the rest
/// is the cache a front end stores between runs (cacheToJson).
struct HOBBYCAD_EXPORT State {
    Channel channel = Channel::Releases;
    AutoCheck autoCheck = AutoCheck::Off;
    Time lastAttempt = 0;
    Time lastAnswer = 0;
    std::string notified;   ///< the update last announced
    CheckResult result;
    Message note;           ///< why the last check didn't ask (not stored)

    /// A nightly build follows the nightlies, any other build the releases.
    static Channel defaultChannel(const Build& build);
    std::string cacheToJson() const;
    void cacheFromJson(const std::string& json);
};

/// Start a check. A manual one within MinManualIntervalSecs of the last,
/// or any before the rate limit resets, is refused: false, with state.note
/// saying why. Otherwise the attempt is recorded and the caller fetches.
HOBBYCAD_EXPORT bool beginCheck(State& state, bool manual, Time now);
/// Take the answer in. An answer that isn't news (offline, rate limited,
/// an error) keeps the releases already known. Returns the update when it
/// is one not announced before (once per version; the nightly per commit).
HOBBYCAD_EXPORT std::optional<Found> finishCheck(State& state, const HttpAnswer& answer,
                                                 const Feed& feed, const Build& build,
                                                 const Platform& platform, Time now);
/// Both, with the fetch in between, for a caller that may block (the
/// command line). Returns what finishCheck() returns.
HOBBYCAD_EXPORT std::optional<Found> checkNow(State& state, bool manual, const Feed& feed,
                                              const Build& build, const Platform& platform,
                                              const Fetcher& fetcher = fetch);

/// Why this build can't check, or nullopt when it can: built without
/// libcurl, or no release feed configured.
HOBBYCAD_EXPORT std::optional<Message> unavailable(const Feed& feed);

/// What a front end lends the command line: its checker's state and a way
/// to run and store a check, so `update` at the GUI's prompt and the GUI's
/// own Check for Updates share one memory. Without one the command line
/// keeps its own for the session.
class HOBBYCAD_EXPORT UpdateHost {
public:
    virtual ~UpdateHost() = default;
    virtual State& updateState() = 0;
    /// A check someone asked for, waited for (the front end may keep its
    /// window painting meanwhile). Returns what finishCheck() returns.
    virtual std::optional<Found> runUpdateCheck() = 0;
    /// The channel or the automatic check changed: store them.
    virtual void updatePreferencesChanged() = 0;
};

/// The page to open: the update's, else the newest release's, else the
/// feed's page.
HOBBYCAD_EXPORT std::string pageFor(const Verdict& verdict, const Feed& feed);

/// The state, the verdict and this build as JSON, in English, for programs
/// (the `update` command's machine-readable form).
HOBBYCAD_EXPORT std::string reportJson(const State& state, const Feed& feed, const Build& build,
                                       const Platform& platform);

}  // namespace updates
}  // namespace hobbycad

#endif  // HOBBYCAD_UPDATE_CHECK_H
