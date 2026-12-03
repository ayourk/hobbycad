// =====================================================================
//  tests/project/update_check.cpp — the update check, without a network
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  Versions and nightly stamps in order; a feed in GitHub's release-list
//  schema read as the workflows write it (releases by version, the
//  nightly by stamp and commit, 0.x releases flagged pre-release by
//  GitHub still counting as releases, drafts and the "updates" feed
//  release ignored); each install's own file picked from a release;
//  errors and rate limits as quiet results; the schedule; the state kept
//  between runs; an update announced once. The fetch itself runs against
//  a file:// feed, so libcurl is exercised with no network.
#include <hobbycad/update_check.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace hobbycad::updates;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
static void checkEq(const std::string& got, const std::string& want, const char* what) {
    const bool ok = got == want;
    if (!ok) std::printf("    got:  %s\n    want: %s\n", got.c_str(), want.c_str());
    check(ok, what);
}

static const Time Now = parseIsoTime("2026-11-13T12:00:00Z");

static std::string asset(const std::string& name) {
    return R"({"name":")" + name + R"(","browser_download_url":"https://example.org/dl/)" + name
           + R"(","size":1000})";
}
static std::string assets(const std::vector<std::string>& names) {
    std::string out = "[";
    for (std::size_t i = 0; i < names.size(); ++i) out += (i ? "," : "") + asset(names[i]);
    return out + "]";
}
static std::string release(const std::string& tag, const std::string& name, bool prerelease,
                           const std::string& published, const std::string& assetList,
                           const std::string& body = "", const std::string& commitish = "main",
                           bool draft = false) {
    return R"({"tag_name":")" + tag + R"(","name":")" + name + R"(","body":")" + body
           + R"(","html_url":"https://github.com/ayourk/hobbycad/releases/tag/)" + tag
           + R"(","target_commitish":")" + commitish + R"(","draft":)" + (draft ? "true" : "false")
           + R"(,"prerelease":)" + (prerelease ? "true" : "false") + R"(,"published_at":")" + published
           + R"(","assets":)" + assetList + "}";
}

// What release.yml publishes for 0.0.2: every 0.x is flagged pre-release
// by GitHub. No .deb (Ubuntu's come from the PPA).
static const std::string ReleaseAssets = assets({
    "HobbyCAD-0.0.2-Setup.exe", "HobbyCAD-0.0.2-x64.msi", "HobbyCAD-0.0.2-arm64.msi",
    "HobbyCAD-0.0.2-windows-x64.zip", "HobbyCAD-0.0.2-windows-arm64.zip",
    "HobbyCAD-0.0.2-arm64.dmg", "HobbyCAD-0.0.2-x86_64.dmg", "HobbyCAD-0.0.2-universal.dmg",
    "HobbyCAD-x86_64.AppImage", "HobbyCAD-aarch64.AppImage",
    "HobbyCAD-x86_64.flatpak", "HobbyCAD-aarch64.flatpak",
    "hobbycad-0.0.2-1.el9.x86_64.rpm", "hobbycad-debuginfo-0.0.2-1.fc40.x86_64.rpm",
    "hobbycad-0.0.2-1.fc40.x86_64.rpm", "hobbycad-0.0.2-1.fc40.aarch64.rpm",
    "hobbycad-debug-0.0.2-1-x86_64.pkg.tar.zst", "hobbycad-0.0.2-1-x86_64.pkg.tar.zst",
    "SHA256SUMS.txt"});

static const std::string NightlySha = "abc1234def5678901234567890abcdef12345678";
static const std::string NightlyBody =
    "**HobbyCAD Nightly 2026.11.12**, version 0.0.2.2026.11.12, built from "
    "[`abc1234def56`](https://github.com/ayourk/hobbycad/commit/abc1234def5678901234567890abcdef12345678).";
static const std::string NightlyAssets = assets({
    "HobbyCAD-nightly-2026.11.12-Setup.exe", "HobbyCAD-nightly-2026.11.12-windows-x64.zip",
    "HobbyCAD-nightly-2026.11.12-universal.dmg", "HobbyCAD-nightly-2026.11.12-x86_64.AppImage",
    "HobbyCAD-nightly-2026.11.12-aarch64.AppImage",
    "ubuntu2404-amd64-libhobbycad-dev_0.0.2.2026.11.12-1_amd64.deb",
    "ubuntu2404-amd64-hobbycad_0.0.2.2026.11.12-1_amd64.deb",
    "ubuntu2204-amd64-hobbycad_0.0.2.2026.11.12-1_amd64.deb", "SHA256SUMS.txt"});

static std::string feedOf(const std::vector<std::string>& releases) {
    std::string out = "[";
    for (std::size_t i = 0; i < releases.size(); ++i) out += (i ? "," : "") + releases[i];
    return out + "]";
}
static const std::string StableRelease =
    release("v0.0.2", "HobbyCAD 0.0.2", true, "2026-11-01T10:00:00Z", ReleaseAssets);
static const std::string Nightly =
    release("nightly", "HobbyCAD Nightly 2026.11.12", true, "2026-11-12T09:30:00Z", NightlyAssets,
            NightlyBody, NightlySha);
static const std::string RcRelease =
    release("v0.1.0-rc1", "HobbyCAD 0.1.0-rc1", true, "2026-11-05T10:00:00Z", "[]");
static const std::string FeedRelease =
    release("updates", "Update feed", true, "2026-11-12T09:31:00Z", assets({"releases.json"}));
static const std::string DraftRelease =
    release("v0.2.0", "HobbyCAD 0.2.0", false, "2026-11-12T00:00:00Z", "[]", "", "main", true);
static const std::string FullFeed = feedOf({Nightly, FeedRelease, DraftRelease, RcRelease, StableRelease});

static HttpAnswer ok(const std::string& body) {
    HttpAnswer a;
    a.status = 200;
    a.body = body;
    return a;
}

static Build releaseBuild(const std::string& version) {
    Build b;
    b.version = version;
    b.display = version;
    return b;
}
static Build nightlyBuild(const std::string& stamp, const std::string& commit) {
    Build b;
    b.version = "0.0.2";
    b.nightly = stamp;
    b.display = "Nightly " + stamp + " (0.0.2)";
    b.commit = commit;
    return b;
}

static const Platform UbuntuDeb{InstallKind::Deb, "x86_64", "ubuntu", "24.04"};

int main(int argc, char** argv) {
    const std::string base = argc > 1 ? argv[1] : "/tmp/hobbycad_update_check";
    fs::remove_all(base);
    fs::create_directories(base);

    std::printf("versions and stamps\n");
    {
        const std::vector<std::string> order{"0.0.1", "v0.0.2", "0.1.0-alpha", "0.1.0-alpha.1", "0.1.0-beta",
                                             "0.1.0-rc1", "0.1.0-rc2", "0.1.0-rc10", "0.1.0", "0.10.0", "1.0.0"};
        bool inOrder = true;
        for (std::size_t i = 0; i + 1 < order.size(); ++i) {
            const auto a = Version::parse(order[i]), b = Version::parse(order[i + 1]);
            if (!a || !b || compare(*a, *b) >= 0 || compare(*b, *a) <= 0) {
                std::printf("    out of order: %s, %s\n", order[i].c_str(), order[i + 1].c_str());
                inOrder = false;
            }
        }
        check(inOrder, "versions order as Semantic Versioning, rc10 after rc2");
        check(compare(*Version::parse("v0.2.0"), *Version::parse("0.2.0+build.7")) == 0,
              "build metadata is ignored");
        checkEq(Version::parse("v0.2.0-rc1")->toString(), "0.2.0-rc1", "a version prints without its v");
        bool rejected = true;
        for (const char* bad : {"nightly", "znightly-2026.11.03", "v1.2", "v01.2.3", "1.2.3.4", "vv1.2.3", "", "updates"})
            if (Version::parse(bad)) rejected = false;
        check(rejected, "tags that are not versions are not read as one");
        check(compare(*Stamp::parse("2026.11.03"), *Stamp::parse("2026.11.03.1")) < 0
                  && compare(*Stamp::parse("2026.11.03.2"), *Stamp::parse("2026.11.03.10")) < 0
                  && compare(*Stamp::parse("2026.11.03.9"), *Stamp::parse("2026.11.04")) < 0,
              "nightly stamps order by date, then build number");
        check(!Stamp::parse("2026.13.01") && !Stamp::parse("2026.11.3") && !Stamp::parse("2026.11.03.0")
                  && !Stamp::parse("2026.02.30"),
              "an impossible stamp is refused");
        check(parseIsoTime("2026-11-10T15:04:05-07:00") == parseIsoTime("2026-11-10T22:04:05Z"),
              "a commit date with an offset is the same moment in UTC");
        checkEq(isoTime(parseIsoTime("2026-02-28T23:59:59.123Z")), "2026-02-28T23:59:59Z",
                "times round-trip, fractions dropped");
        check(parseIsoTime("2026-11-10") == 0 && parseIsoTime("unknown") == 0, "a date alone is not a time");
    }

    std::printf("reading the feed\n");
    {
        const CheckResult empty = interpret(ok("[]"), UbuntuDeb, Now);
        check(empty.status == Status::Ok && empty.releaseCount == 0, "an empty feed is a good answer");
        const Verdict v = evaluate(empty, releaseBuild("0.0.1"), Channel::Nightly);
        check(!v.updateAvailable && !v.latest, "with nothing to offer");
        checkEq(v.message.english(), "No releases published yet.", "and says so");

        const CheckResult r = interpret(ok(FullFeed), UbuntuDeb, Now);
        check(r.status == Status::Ok, "the full feed reads");
        check(r.releaseCount == 4, "the draft is left out of the count");
        check(r.stable && r.stable->tag == "v0.0.2" && !r.stable->prerelease,
              "a 0.x release flagged pre-release by GitHub is a release");
        check(r.pre && r.pre->tag == "v0.1.0-rc1" && r.pre->prerelease, "a suffix makes a pre-release");
        check(r.nightly && r.nightly->stamp == "2026.11.12" && r.nightly->commit == NightlySha,
              "the nightly's stamp from its title, its commit from its target");
        checkEq(r.nightly->version ? r.nightly->version->toString() : "", "0.0.2",
                "and its base version from its notes");
        checkEq(r.nightly->label(), "Nightly 2026.11.12 (abc1234)", "a nightly's label");
        checkEq(r.nightly->app.name, "ubuntu2404-amd64-hobbycad_0.0.2.2026.11.12-1_amd64.deb",
                "Ubuntu 24.04's .deb from the nightly, not 22.04's or the -dev package");

        // The commit from the notes when the target is a branch name.
        const std::string byBody = feedOf({release("nightly", "HobbyCAD Nightly 2026.11.12", true,
                                                   "2026-11-12T09:30:00Z", "[]", NightlyBody, "main")});
        checkEq(interpret(ok(byBody), UbuntuDeb, Now).nightly->commit, "abc1234def56",
                "a nightly targeting a branch takes its commit from the notes");

        // Malformed answers.
        bool allMalformed = true;
        for (const char* bad : {"{", "{\"message\":\"x\"}", "[1,2]", "<!doctype html><html>",
                                "[{\"name\":\"no tag\"}]"})
            if (interpret(ok(bad), UbuntuDeb, Now).status != Status::Malformed) allMalformed = false;
        check(allMalformed, "anything but a release list is malformed, an HTML page included");
    }

    std::printf("channels and verdicts\n");
    {
        const CheckResult r = interpret(ok(FullFeed), UbuntuDeb, Now);
        const Verdict older = evaluate(r, releaseBuild("0.0.1"), Channel::Releases);
        check(older.updateAvailable && older.update->tag == "v0.0.2", "0.0.2 is offered to 0.0.1");
        checkEq(older.message.english(), "HobbyCAD 0.0.2 is available (you have 0.0.1).", "in words");
        const Verdict same = evaluate(r, releaseBuild("0.0.2"), Channel::Releases);
        check(!same.updateAvailable, "0.0.2 is up to date on the release channel");
        checkEq(same.message.english(), "Up to date (the newest on this channel is 0.0.2).", "and says so");
        const Verdict pre = evaluate(r, releaseBuild("0.0.2"), Channel::PreReleases);
        check(pre.updateAvailable && pre.update->tag == "v0.1.0-rc1", "pre-releases are offered on their channel");
        checkEq(pre.message.english(), "HobbyCAD 0.1.0-rc1 (pre-release) is available (you have 0.0.2).",
                "named as one");
        check(!evaluate(r, releaseBuild("0.1.0"), Channel::PreReleases).updateAvailable,
              "0.1.0-rc1 is older than 0.1.0");

        // Nightlies, in a feed without the 0.1.0 candidate: a nightly built
        // after it would carry base version 0.1.0, and the candidate would
        // rightly be newer than any 0.0.2 build.
        const CheckResult rn =
            interpret(ok(feedOf({Nightly, FeedRelease, DraftRelease, StableRelease})), UbuntuDeb, Now);
        const Verdict olderNightly =
            evaluate(rn, nightlyBuild("2026.11.10", "1111111222222233333334444444555555566666"), Channel::Nightly);
        check(olderNightly.updateAvailable && olderNightly.update->isNightly(), "a newer nightly by its stamp");
        checkEq(olderNightly.message.english(), "Nightly from 2026-11-12 (abc1234) is newer than this build.",
                "with its date and commit");
        const Verdict sameCommit = evaluate(rn, nightlyBuild("2026.11.12", "abc1234def56"), Channel::Nightly);
        check(!sameCommit.updateAvailable && !sameCommit.unknown, "the same commit is up to date, short hash or not");
        check(!evaluate(rn, nightlyBuild("2026.11.10", "x"), Channel::Releases).updateAvailable,
              "a nightly build on the release channel is not offered 0.0.2: its nightly sorts above it");
        Build released = releaseBuild("0.0.2");
        check(evaluate(rn, released, Channel::Nightly).updateAvailable,
              "a release build with no commit date, on the nightly channel: the newer nightly by date");
        released.commitDate = parseIsoTime("2026-11-12T23:00:00Z");
        check(!evaluate(rn, released, Channel::Nightly).updateAvailable,
              "a release built after that nightly: up to date");
        check(evaluate(interpret(ok(feedOf({Nightly})), UbuntuDeb, Now), releaseBuild("0.0.2"), Channel::Nightly)
                  .updateAvailable,
              "no commit date: a nightly of this release's own version was built after it");
        // A nightly whose notes give no version, and a build with no commit
        // or date: nothing to compare by.
        const std::string bare = feedOf({release("nightly", "HobbyCAD Nightly 2026.11.12", true,
                                                 "2026-11-12T09:30:00Z", "[]", "", NightlySha)});
        const Verdict u = evaluate(interpret(ok(bare), UbuntuDeb, Now), releaseBuild("0.0.2"), Channel::Nightly);
        check(!u.updateAvailable && u.unknown, "nothing to compare by: not offered, and said so");
        check(u.message.english().find("can't be compared") != std::string::npos, "in words");
        check(!evaluate(r, releaseBuild("0.2.0"), Channel::Nightly).updateAvailable,
              "a newer release is not offered the older nightly");
    }

    std::printf("the file for this computer\n");
    {
        const auto list = parseReleases(feedOf({StableRelease}), FeedFormat::GitHub);
        check(list && list->size() == 1, "the release parses");
        const auto& a = list->front().assets;
        const auto pick = [&a](InstallKind kind, const char* cpu, const char* os = "", const char* ver = "") {
            return appAsset(a, Platform{kind, cpu, os, ver}).name;
        };
        checkEq(pick(InstallKind::AppImage, "x86_64"), "HobbyCAD-x86_64.AppImage", "AppImage x86_64");
        checkEq(pick(InstallKind::AppImage, "arm64"), "HobbyCAD-aarch64.AppImage", "AppImage arm64");
        checkEq(pick(InstallKind::Flatpak, "arm64"), "HobbyCAD-aarch64.flatpak", "Flatpak arm64");
        checkEq(pick(InstallKind::Rpm, "x86_64", "fedora", "40"), "hobbycad-0.0.2-1.fc40.x86_64.rpm",
                "Fedora's rpm, not AlmaLinux's or the debug one");
        checkEq(pick(InstallKind::Rpm, "x86_64", "almalinux", "9.4"), "hobbycad-0.0.2-1.el9.x86_64.rpm",
                "AlmaLinux 9's rpm");
        checkEq(pick(InstallKind::Rpm, "arm64", "fedora", "40"), "hobbycad-0.0.2-1.fc40.aarch64.rpm", "rpm arm64");
        checkEq(pick(InstallKind::Arch, "x86_64"), "hobbycad-0.0.2-1-x86_64.pkg.tar.zst",
                "Arch, not the debug package");
        checkEq(pick(InstallKind::MacDmg, "arm64"), "HobbyCAD-0.0.2-universal.dmg", "macOS takes the universal image");
        checkEq(pick(InstallKind::WindowsInstaller, "x86_64"), "HobbyCAD-0.0.2-Setup.exe",
                "the installer serves both Windows architectures");
        checkEq(pick(InstallKind::WindowsMsi, "arm64"), "HobbyCAD-0.0.2-arm64.msi", "MSI arm64");
        checkEq(pick(InstallKind::WindowsZip, "x86_64"), "HobbyCAD-0.0.2-windows-x64.zip", "zip x64");
        check(pick(InstallKind::Deb, "x86_64", "ubuntu", "24.04").empty(),
              "a release has no .deb: Ubuntu's come through the package manager");
        check(packageManaged(InstallKind::Deb) && !packageManaged(InstallKind::AppImage),
              "and the front end is told so");
        check(pick(InstallKind::Unknown, "x86_64").empty(), "a build-tree copy gets the page, not a guess");
        check(pick(InstallKind::AppImage, "riscv64").empty(), "an architecture with no file gets nothing");
    }

    std::printf("errors\n");
    {
        HttpAnswer limited;
        limited.status = 403;
        limited.headers = {{"x-ratelimit-remaining", "0"}, {"x-ratelimit-reset", std::to_string(Now + 1800)}};
        const CheckResult rl = interpret(limited, UbuntuDeb, Now);
        check(rl.status == Status::RateLimited && rl.retryAfter == Now + 1800, "GitHub's 403 rate limit, until its reset");
        check(evaluate(rl, releaseBuild("0.0.1"), Channel::Releases).message.english().rfind("The release feed's limit", 0) == 0,
              "in words");
        HttpAnswer tooMany;
        tooMany.status = 429;
        tooMany.headers = {{"retry-after", "60"}};
        const CheckResult tm = interpret(tooMany, UbuntuDeb, Now);
        check(tm.status == Status::RateLimited && tm.retryAfter == Now + 60, "any host's 429 with Retry-After");
        HttpAnswer forbidden;
        forbidden.status = 403;
        forbidden.headers = {{"x-ratelimit-remaining", "12"}};
        check(interpret(forbidden, UbuntuDeb, Now).status == Status::HttpError, "a 403 that isn't the limit is an error");
        HttpAnswer missing;
        missing.status = 404;
        check(interpret(missing, UbuntuDeb, Now).status == Status::NotFound, "404 is not found");
        HttpAnswer offline;
        offline.networkError = "Could not resolve host: github.com";
        const CheckResult off = interpret(offline, UbuntuDeb, Now);
        check(off.status == Status::NetworkError, "no answer is a network error");
        checkEq(evaluate(off, releaseBuild("0.0.1"), Channel::Releases).message.english(),
                "Couldn't reach the release feed: Could not resolve host: github.com", "in words");
    }

    std::printf("schedule\n");
    {
        const Time t0 = Now;
        check(!autoCheckDue(AutoCheck::Off, true, 0, 0, 0, t0), "off never checks");
        check(autoCheckDue(AutoCheck::AtStart, true, 0, 0, 0, t0) && !autoCheckDue(AutoCheck::AtStart, false, 0, 0, 0, t0),
              "at start only at start");
        check(!autoCheckDue(AutoCheck::AtStart, true, t0 - 3599, t0 - 3599, 0, t0)
                  && autoCheckDue(AutoCheck::AtStart, true, t0 - 3600, t0 - 3600, 0, t0),
              "never twice within an hour");
        check(autoCheckDue(AutoCheck::Daily, false, 0, 0, 0, t0)
                  && !autoCheckDue(AutoCheck::Daily, false, t0 - 7200, t0 - 7200, 0, t0)
                  && autoCheckDue(AutoCheck::Daily, false, t0 - DailySecs, t0 - DailySecs, 0, t0),
              "daily once a day");
        check(!autoCheckDue(AutoCheck::Daily, false, t0 - 600, t0 - 2 * DailySecs, 0, t0)
                  && autoCheckDue(AutoCheck::Daily, false, t0 - 3700, t0 - 2 * DailySecs, 0, t0),
              "after a failed attempt daily retries hourly");
        check(!autoCheckDue(AutoCheck::Daily, true, 0, 0, t0 + 60, t0) && !manualCheckAllowed(0, t0 + 60, t0),
              "nothing before a rate limit resets");
        check(autoCheckDue(AutoCheck::Daily, false, t0 + 3 * DailySecs, t0 + 3 * DailySecs, 0, t0),
              "a clock set back does not block checks for good");
        check(manualCheckAllowed(0, 0, t0) && !manualCheckAllowed(t0 - 29, 0, t0) && manualCheckAllowed(t0 - 30, 0, t0),
              "by hand, not twice within 30 s");
    }

    std::printf("state between runs\n");
    {
        State s;
        s.channel = Channel::Nightly;
        const Feed feed{"https://example.org/releases.json", "https://example.org/releases", FeedFormat::GitHub};
        const Build build = nightlyBuild("2026.11.10", "1111111222222233333334444444555555566666");
        check(beginCheck(s, true, Now), "a first check may ask");
        const auto found = finishCheck(s, ok(FullFeed), feed, build, UbuntuDeb, Now);
        check(found && found->isNightly(), "the newer nightly is announced");
        check(!beginCheck(s, true, Now + 10), "a second check within 30 s is refused");
        checkEq(s.note.english(), "Not asked again: the last check was less than 30 s ago.", "and says why");
        check(beginCheck(s, true, Now + 60), "a minute later it may ask");
        check(!finishCheck(s, ok(FullFeed), feed, build, UbuntuDeb, Now + 60), "the same nightly is not announced twice");

        HttpAnswer offline;
        offline.networkError = "down";
        finishCheck(s, offline, feed, build, UbuntuDeb, Now + 120);
        check(s.result.status == Status::NetworkError && s.result.nightly, "offline keeps the releases already known");

        State back;
        back.cacheFromJson(s.cacheToJson());
        checkEq(back.cacheToJson(), s.cacheToJson(), "the cache round-trips");
        check(back.notified == s.notified && back.result.nightly && back.result.nightly->commit == NightlySha,
              "with what was announced and the releases");
        check(State::defaultChannel(build) == Channel::Nightly
                  && State::defaultChannel(releaseBuild("0.0.2")) == Channel::Releases,
              "a nightly build follows the nightlies, a release build the releases");
    }

    std::printf("asking\n");
    {
        const Build build = releaseBuild("0.0.2");
        const Request api = makeRequest({"https://api.github.com/repos/ayourk/hobbycad/releases?per_page=50", "",
                                         FeedFormat::GitHub}, build);
        bool hasAgent = false, hasApi = false;
        for (const auto& h : api.headers) {
            if (h.first == "User-Agent" && h.second == "HobbyCAD/0.0.2") hasAgent = true;
            if (h.first == "X-GitHub-Api-Version") hasApi = true;
        }
        check(hasAgent && hasApi, "GitHub's API is asked with its headers and the program's name");
        const Request file = makeRequest(Feed::defaultFeed(), build);
        bool githubHeader = false;
        for (const auto& h : file.headers)
            if (h.first == "X-GitHub-Api-Version") githubHeader = true;
        check(!githubHeader, "a static feed file is asked without GitHub's API headers");
        check(Feed::defaultFeed().url.find("releases.json") != std::string::npos
                  && !Feed::defaultFeed().pageUrl.empty(),
              "the default feed is the one cmake/HobbyCADUpdates.cmake names");
        const Build here = Build::current();
        check(Version::parse(here.version).has_value(), "this build's version is MAJOR.MINOR.PATCH");
        check(here.commit.empty() || here.commit.size() == 40, "its commit, when known, is a full hash");

        if (fetchAvailable()) {
            // libcurl against a file: the real fetch, no network.
            const fs::path feedFile = fs::path(base) / "releases.json";
            std::ofstream(feedFile) << FullFeed;
            State s;
            const Feed local{"file://" + feedFile.string(), "", FeedFormat::GitHub};
            const auto found = checkNow(s, true, local, releaseBuild("0.0.1"), UbuntuDeb);
            check(s.result.status == Status::Ok && found && found->tag == "v0.0.2",
                  "libcurl reads a file feed and finds 0.0.2");
            State m;
            const Feed gone{"file://" + (fs::path(base) / "missing.json").string(), "", FeedFormat::GitHub};
            checkNow(m, true, gone, releaseBuild("0.0.1"), UbuntuDeb);
            check(m.result.status == Status::NotFound, "a missing feed file is not found");
            State none;
            checkNow(none, true, Feed{"", "", FeedFormat::GitHub}, releaseBuild("0.0.1"), UbuntuDeb);
            check(none.result.status == Status::NotChecked && !none.note.empty(),
                  "no feed configured: nothing asked, and said so");
        } else {
            std::printf("  (built without libcurl: the fetch is not tested)\n");
            const HttpAnswer a = fetch(makeRequest(Feed::defaultFeed(), build));
            check(a.status == 0 && !a.networkError.empty(), "without libcurl a fetch says why");
        }
    }

    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
