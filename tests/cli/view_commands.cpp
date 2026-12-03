// =====================================================================
//  tests/cli/view_commands.cpp — viewport, cameras, and the short forms
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  The command layer parses the words (hobbycad/view/camera.h) and hands
//  them to the front end's ViewHost. Headless there is none, and every view
//  command must say so rather than claim the view moved. With a stand-in
//  host, each command must arrive parsed exactly, and the host's own
//  answer, not the engine's, must be what comes back.
#include <hobbycad/strutil.h>
#include <hobbycad/view/camera.h>
#include "cliengine.h"
#include "clihistory.h"
#include "headlesshost.h"
#include <cmath>
#include <cstdio>

using namespace hobbycad;
static int failures = 0;
static void check(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++failures;
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

namespace {

struct RecordingHost : view::ViewHost {
    view::CameraCommand last;
    int calls = 0;
    bool softwareAsked = false, softwareValue = false, retried = false, status = false;
    view::ViewResult viewportStatus() override { status = true; return {true, "the status", view::Block::None}; }
    view::ViewResult setSoftwareRendering(bool on) override
    {
        softwareAsked = true;
        softwareValue = on;
        return {true, on ? "allowed" : "forbidden", view::Block::None};
    }
    view::ViewResult retryViewport() override
    {
        retried = true;
        return {false, "no viewport here", view::Block::NoViewport};
    }
    view::ViewResult applyCamera(const view::CameraCommand& c) override
    {
        last = c;
        ++calls;
        return {true, "moved", view::Block::None};
    }
};

struct Fixture {
    CliHistory history;
    HeadlessDocumentHost doc;
    CliEngine engine{history};
    Fixture() { engine.setDocumentHost(&doc); engine.setUndoHost(&doc); }
    CliResult run(const char* line) { return engine.execute(line); }
};

view::ParseError parse(const std::vector<std::string>& words, view::CameraCommand& out,
                       std::string& token)
{
    view::CoordParser coord = [](const std::string& t, double& x, double& y, double& z, bool& hasZ) {
        const auto parts = split(t, ',');
        if (parts.size() < 2 || parts.size() > 3)
            return false;
        bool a = false, b = false, c = true;
        x = toDouble(parts[0], &a);
        y = toDouble(parts[1], &b);
        z = parts.size() == 3 ? toDouble(parts[2], &c) : 0.0;
        hasZ = parts.size() == 3;
        return a && b && c;
    };
    return view::parseCamera(words, view::Target::Current, coord, out, token);
}

}  // namespace

int main()
{
    std::printf("view commands\n");

    // ---- the parser ---------------------------------------------------
    {
        view::CameraCommand c;
        std::string t;
        check(parse({}, c, t) == view::ParseError::None && c.op == view::CameraOp::Show,
              "no words is Show");
        check(parse({"zoom", "250"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::Zoom && near(c.value, 250.0),
              "zoom 250");
        check(parse({"zoom", "home"}, c, t) == view::ParseError::None && c.op == view::CameraOp::Fit
                  && parse({"zoom", "fit"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::Fit,
              "zoom home and zoom fit both frame everything");
        check(parse({"zoom", "0"}, c, t) == view::ParseError::NotPositive
                  && parse({"zoom", "-5"}, c, t) == view::ParseError::NotPositive,
              "a zoom must be above zero");
        check(parse({"zoom", "lots"}, c, t) == view::ParseError::BadNumber && t == "lots",
              "a zoom that is not a number names the word");
        check(parse({"pan", "10,20"}, c, t) == view::ParseError::None && c.op == view::CameraOp::Pan
                  && near(c.x, 10) && near(c.y, 20) && !c.hasZ,
              "pan x,y");
        check(parse({"pan", "1,2,3"}, c, t) == view::ParseError::None && c.hasZ && near(c.z, 3),
              "pan x,y,z");
        check(parse({"pan", "home"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::PanHome,
              "pan home");
        check(parse({"pan", "nowhere"}, c, t) == view::ParseError::BadCoordinate,
              "pan to something that is not a point");
        check(parse({"rotate", "on", "z", "45"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::Rotate && c.axis == 'z' && near(c.value, 45),
              "rotate on z 45 (the old spelling)");
        check(parse({"rotate", "X", "-90"}, c, t) == view::ParseError::None && c.axis == 'x'
                  && near(c.value, -90),
              "rotate x -90");
        check(parse({"rotate", "30"}, c, t) == view::ParseError::None && c.axis == 0
                  && near(c.value, 30),
              "rotate 30 is an in-plane turn (axis 0)");
        check(parse({"rotate", "on", "w", "3"}, c, t) == view::ParseError::BadAxis && t == "w",
              "rotate on w is a bad axis");
        check(parse({"rotate", "home"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::Home,
              "rotate home is Home");
        check(parse({"view", "front"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::Standard && c.standard == view::StandardView::Front,
              "view front");
        check(parse({"view", "sideways"}, c, t) == view::ParseError::BadView,
              "view sideways is no standard view");
        check(parse({"flip", "on"}, c, t) == view::ParseError::None && c.op == view::CameraOp::Flip
                  && c.on,
              "flip on");
        check(parse({"flip", "maybe"}, c, t) == view::ParseError::BadOnOff,
              "flip maybe is neither on nor off");
        check(parse({"lookat"}, c, t) == view::ParseError::None
                  && c.op == view::CameraOp::LookAt,
              "lookat");
        check(parse({"home", "now"}, c, t) == view::ParseError::TooMany && t == "now",
              "words past the end are refused");
        check(parse({"dance"}, c, t) == view::ParseError::UnknownOp && t == "dance",
              "an unknown operation names itself");
        for (auto v : {view::StandardView::Top, view::StandardView::Bottom, view::StandardView::Front,
                       view::StandardView::Back, view::StandardView::Left, view::StandardView::Right,
                       view::StandardView::Iso}) {
            view::StandardView back;
            if (!view::parseStandardView(view::standardViewName(v), back) || back != v)
                check(false, "every standard view name parses back to itself");
        }
    }

    // ---- headless: no views, so no view commands -------------------------
    {
        Fixture f;
        for (const char* line : {"viewport", "viewport retry", "viewport software on",
                                 "viewport camera zoom 50", "sketch camera home", "camera",
                                 "zoom 50", "panto 0,0,0", "rotate on z 45", "camera zoom lots"}) {
            const CliResult r = f.run(line);
            if (!(r.exitCode != 0 && r.output.empty() && contains(r.error, "front end with views")
                  && r.viewBlock == view::Block::NoViews)) {
                std::printf("    (%s) -> output '%s' error '%s'\n", line, r.output.c_str(),
                            r.error.c_str());
                check(false, "headless, a view command names what it needs");
            }
        }
        check(true, "headless view commands say they need a front end with views");
        const auto names = f.engine.commandNames();
        bool anyView = false;
        for (const auto& n : names)
            anyView = anyView || n == "viewport" || n == "camera" || n == "zoom" || n == "sketch";
        check(!anyView, "headless, no view command is offered for completion");
        check(!contains(f.run("help").output, "viewport camera"),
              "headless, the full help does not list the view commands");
        check(!contains(f.run("viewpor").error, "viewport"),
              "headless, a near miss does not suggest a view command");
        check(contains(f.run("help viewport").output, "not in this command line"),
              "headless, help viewport says where it works");
    }

    // ---- with a host --------------------------------------------------
    {
        Fixture f;
        RecordingHost host;
        f.engine.setViewHost(&host);

        CliResult r = f.run("viewport camera view top");
        check(r.exitCode == 0 && r.output == "moved" && host.last.target == view::Target::Viewport
                  && host.last.op == view::CameraOp::Standard
                  && host.last.standard == view::StandardView::Top,
              "viewport camera view top: the host's answer, the 3D target");
        f.run("sketch camera zoom 300");
        check(host.last.target == view::Target::Sketch && host.last.op == view::CameraOp::Zoom
                  && near(host.last.value, 300),
              "sketch camera zoom 300 targets the sketch view");
        f.run("camera pan 5,6");
        check(host.last.target == view::Target::Current && host.last.op == view::CameraOp::Pan
                  && near(host.last.x, 5) && near(host.last.y, 6),
              "camera alone targets the view that is showing");
        f.run("zoom 50");
        check(host.last.target == view::Target::Current && host.last.op == view::CameraOp::Zoom
                  && near(host.last.value, 50),
              "zoom 50 is short for camera zoom 50");
        f.run("panto 1,2,3");
        check(host.last.op == view::CameraOp::Pan && host.last.hasZ && near(host.last.z, 3),
              "panto x,y,z is short for camera pan");
        f.run("rotate on y 15");
        check(host.last.op == view::CameraOp::Rotate && host.last.axis == 'y'
                  && near(host.last.value, 15),
              "rotate on y 15 is short for camera rotate");
        f.run("zoom home");
        check(host.last.op == view::CameraOp::Fit, "zoom home still frames everything");
        f.run("rotate home");
        check(host.last.op == view::CameraOp::Home, "rotate home is still the starting view");

        f.run("coords corner 7,8,9");
        f.run("viewport camera pan corner");
        check(host.last.op == view::CameraOp::Pan && near(host.last.x, 7) && near(host.last.z, 9),
              "a named point works as a pan target");

        check(f.run("viewport").output == "the status" && host.status, "viewport asks for status");
        f.run("viewport software off");
        check(host.softwareAsked && !host.softwareValue, "viewport software off reaches the host");
        r = f.run("viewport retry");
        check(host.retried && r.exitCode != 0 && r.error == "no viewport here"
                  && r.viewBlock == view::Block::NoViewport,
              "a refusal from the host is a failure, with its reason");
        const int before = host.calls;
        const CliResult bad = f.run("camera zoom lots");
        check(host.calls == before && bad.exitCode != 0 && contains(bad.error, "not a number"),
              "a command that does not parse never reaches the host, and says why");
        check(contains(f.run("viewport software maybe").error, "Usage: viewport software on|off"),
              "viewport software needs on or off");
        check(contains(f.run("viewport sideways").error, "Usage: viewport"),
              "an unknown viewport word shows the usage");
        check(contains(f.run("sketch").error, "sketch camera"),
              "sketch alone points at sketch camera");
        const auto names = f.engine.commandNames();
        bool hasViewport = false;
        for (const auto& n : names)
            hasViewport = hasViewport || n == "viewport";
        check(hasViewport, "with views, the view commands are offered for completion");
        check(contains(f.run("help").output, "viewport camera <op>"),
              "with views, the full help lists the view commands");
    }

    // ---- help ---------------------------------------------------------
    {
        Fixture f;
        check(contains(f.run("help camera").output, "view top|bottom|front|back|left|right|iso"),
              "help camera lists the operations");
        check(contains(f.run("help viewport").output, "viewport software on|off"),
              "help viewport lists its words");
    }

    std::printf("%s\n", failures ? "FAILURES" : "ALL PASS");
    return failures ? 1 : 0;
}
