// =====================================================================
//  tests/cli/version.cpp — the version a program reads and a person reads
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  version(), displayVersion() and nightlyStamp() come from one build
//  stamp (cmake/HobbyCADVersion.cmake), so they must agree whichever kind
//  of build this is: a release shows the bare version everywhere; a
//  nightly's program-facing version is the base plus the stamp, and the
//  person-facing one leads with the date. The command line's own
//  "version" answer must be the person-facing one.
#include <hobbycad/core.h>
#include "cliengine.h"
#include "clihistory.h"
#include <algorithm>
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

int main()
{
    const std::string full = version();
    const std::string display = displayVersion();
    const std::string stamp = nightlyStamp();
    std::printf("version\n  (this build: version \"%s\", display \"%s\", stamp \"%s\")\n",
                full.c_str(), display.c_str(), stamp.c_str());

    if (stamp.empty()) {
        check(display == full, "a release shows the same version to people and programs");
        check(full.find_first_not_of("0123456789.") == std::string::npos
                  && std::count(full.begin(), full.end(), '.') == 2,
              "a release version is MAJOR.MINOR.PATCH");
    } else {
        const std::string head = "Nightly " + stamp + " (";
        const bool shaped = display.rfind(head, 0) == 0 && display.back() == ')';
        check(shaped, "a nightly's display is \"Nightly <stamp> (<base>)\"");
        const std::string base =
            shaped ? display.substr(head.size(), display.size() - head.size() - 1) : "";
        check(!base.empty() && full == base + "." + stamp,
              "a nightly's version is <base>.<stamp>, leading zeros kept");
    }

    CliHistory history;
    CliEngine engine(history);
    check(engine.execute("version").output == "HobbyCAD " + display,
          "the version command answers with the display form");

    std::printf("%s\n", failures ? "FAILURES" : "ALL PASS");
    return failures ? 1 : 0;
}
