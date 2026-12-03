// =====================================================================
//  tests/cli/update.cpp — `update`, the command line's update check
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  Without a front end the command line keeps its own memory for the
//  session; with one (the GUI's UpdateService) it uses the front end's,
//  so `update` and Help > Check for Updates agree. Nothing here reaches
//  the network: the host is a fake, and `update check` without one is
//  not run.
#include "cliengine.h"
#include "clihistory.h"
#include <hobbycad/update_check.h>
#include <cstdio>
#include <string>

using namespace hobbycad;
static int failures = 0;
static void check(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++failures;
}
static bool has(const std::string& text, const char* part)
{
    return text.find(part) != std::string::npos;
}

namespace {

/// A front end's checker, without a network: a check "finds" 9.9.9.
struct FakeHost : updates::UpdateHost {
    updates::State state;
    int checks = 0;
    int stored = 0;
    updates::State& updateState() override { return state; }
    std::optional<updates::Found> runUpdateCheck() override
    {
        ++checks;
        updates::HttpAnswer a;
        a.status = 200;
        a.body = R"([{"tag_name":"v9.9.9","name":"HobbyCAD 9.9.9","html_url":"https://example.org/v9.9.9",)"
                 R"("draft":false,"prerelease":false,"published_at":"2026-11-12T00:00:00Z","assets":[]}])";
        updates::Feed feed{"https://example.org/releases.json", "https://example.org/releases",
                           updates::FeedFormat::GitHub};
        updates::beginCheck(state, true, updates::now());
        return updates::finishCheck(state, a, feed, updates::Build::current(), updates::Platform{},
                                    updates::now());
    }
    void updatePreferencesChanged() override { ++stored; }
};

}  // namespace

int main()
{
    std::printf("update without a front end\n");
    {
        CliHistory history;
        CliEngine engine(history);
        const CliResult status = engine.execute("update");
        check(status.exitCode == 0, "`update` alone reports what is known");
        check(has(status.output, "This build: HobbyCAD"), "naming this build");
        check(has(status.output, "Not checked yet.") || has(status.output, "no update check"),
              "without having asked anything");
        check(has(status.output, "Release page: "), "and where the releases are");

        check(engine.execute("update channel nightly").output == "Update channel: nightly.", "the channel can be set");
        check(has(engine.execute("update").output, "Channel: nightly;"), "and is remembered for the session");
        check(engine.execute("update auto daily").output == "Automatic update check: daily.",
              "so can the automatic check");
        check(engine.execute("update auto at-start").output == "Automatic update check: at_start.",
              "with either spelling of at_start");
        check(engine.execute("update channel weekly").exitCode != 0, "an unknown channel is refused");
        check(engine.execute("update bogus").exitCode != 0, "and an unknown word");

        const CliResult json = engine.execute("update json");
        check(json.exitCode == 0 && has(json.output, "\"channel\": \"nightly\"")
                  && has(json.output, "\"feed_url\""),
              "`update json` is the machine-readable form");
    }

    std::printf("update with a front end's checker\n");
    {
        CliHistory history;
        CliEngine engine(history);
        FakeHost host;
        engine.setUpdateHost(&host);
        engine.execute("update channel prereleases");
        check(host.state.channel == updates::Channel::PreReleases && host.stored == 1,
              "a channel set here is the front end's, and it is told to store it");
        if (updates::unavailable(updates::Feed::defaultFeed())) {
            check(engine.execute("update check").exitCode != 0, "a build that can't check says so");
        } else {
            const CliResult checked = engine.execute("update check");
            check(host.checks == 1, "`update check` runs the front end's check");
            check(has(checked.output, "HobbyCAD 9.9.9 is available"), "and reports what it found");
        }
    }

    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
