// =====================================================================
//  src/libhobbycad/hobbycad/view/camera.h — camera and viewport commands
// =====================================================================
//
//  What "viewport", "viewport camera ...", "sketch camera ..." and the
//  short forms (zoom, panto, rotate) ask a front end to do, as data, and
//  the interface a front end implements to do it.
//
//  Two views, two cameras: the 3D viewport's (orbit, pan, zoom, standard
//  views, look at a sketch plane) and the 2D sketch view's (pan, zoom, turn
//  in its plane, flip). A command names one, or Target::Current for the
//  view that is showing; the front end decides which that is.
//
//  The command layer parses the words into a CameraCommand and hands it to
//  the front end's ViewHost, which carries it out and says what really
//  happened. A front end with no views (the headless command line) has no
//  ViewHost, and the command says so instead of reporting a zoom that went
//  nowhere. A web front end implements the same interface.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_VIEW_CAMERA_H
#define HOBBYCAD_VIEW_CAMERA_H

#include "../core.h"

#include <functional>
#include <string>
#include <vector>

namespace hobbycad {
namespace view {

/// Which camera a command moves.
enum class Target {
    Current,    ///< whichever view is showing (zoom, panto, rotate; "camera ...")
    Viewport,   ///< the 3D viewport ("viewport camera ...")
    Sketch,     ///< the 2D sketch view ("sketch camera ...")
};

enum class CameraOp {
    Show,       ///< report the camera's state (no arguments)
    Zoom,       ///< zoom <percent>
    Fit,        ///< zoom fit | zoom home: frame everything
    Pan,        ///< pan <x>,<y>[,<z>]: center the view on a point
    PanHome,    ///< pan home: center on the origin
    Rotate,     ///< 3D: rotate <axis> <degrees>; 2D: rotate <degrees> in plane
    Home,       ///< home: the starting view
    Standard,   ///< view top|bottom|front|back|left|right|iso (3D)
    LookAt,     ///< lookat: square onto the open sketch's plane (3D)
    Flip,       ///< flip on|off: view the sketch from behind (2D)
};

enum class StandardView { Top, Bottom, Front, Back, Left, Right, Iso };

struct CameraCommand {
    Target   target = Target::Current;
    CameraOp op = CameraOp::Show;
    double   value = 0.0;          ///< Zoom: percent; Rotate: degrees
    double   x = 0.0, y = 0.0, z = 0.0;   ///< Pan
    bool     hasZ = false;         ///< Pan: three coordinates were given
    char     axis = 0;             ///< Rotate: 'x', 'y' or 'z'; 0 = in plane
    StandardView standard = StandardView::Iso;
    bool     on = false;           ///< Flip
};

/// Why a camera command could not be parsed. The command layer turns these
/// into words in the person's language; the library stays wordless.
enum class ParseError {
    None,
    UnknownOp,        ///< `token` is no camera operation
    MissingValue,     ///< the operation needs an argument
    BadNumber,        ///< `token` is not a number
    NotPositive,      ///< a zoom must be above zero
    BadCoordinate,    ///< `token` is not a point
    BadAxis,          ///< `token` is not x, y or z
    BadView,          ///< `token` is no standard view
    BadOnOff,         ///< `token` is neither on nor off
    TooMany,          ///< arguments past the end
};

/// Parse a point; true and the coordinates when it is one. The command
/// layer supplies it, because points may be named or use parameters.
using CoordParser =
    std::function<bool(const std::string& text, double& x, double& y, double& z, bool& hasZ)>;

/// Parse the words after "camera" (or the arguments of a short form already
/// turned into those words) for `target`. Empty `args` is Show.
HOBBYCAD_EXPORT ParseError parseCamera(const std::vector<std::string>& args, Target target,
                                       const CoordParser& coord, CameraCommand& out,
                                       std::string& token);

HOBBYCAD_EXPORT const char* standardViewName(StandardView v);
HOBBYCAD_EXPORT bool parseStandardView(const std::string& word, StandardView& out);

/// What "viewport ..." asks besides its camera.
enum class ViewportOp {
    Status,        ///< viewport | viewport status
    SoftwareOn,    ///< viewport software on
    SoftwareOff,   ///< viewport software off
    Retry,         ///< viewport retry
};

/// Why a view command did not do what it asked, for a program to act on
/// (command access hints) without reading the words.
enum class Block {
    None,
    NoViews,          ///< no front end with views (headless command line)
    NoViewport,       ///< there is no 3D viewport right now
    NoSketchView,     ///< no sketch is open in the window
    SketchShownIn3D,  ///< the sketch is shown in 3D, not in its 2D view
    WrongView,        ///< the operation does not apply to that view
    Declined,         ///< the person said no
    NeedsRestart,     ///< it applies when HobbyCAD starts again
};

struct ViewResult {
    bool        ok = true;
    std::string message;   ///< in the person's language
    Block       block = Block::None;
};

/// Implemented by a front end that has views.
class ViewHost {
public:
    virtual ~ViewHost() = default;
    virtual ViewResult viewportStatus() = 0;
    virtual ViewResult setSoftwareRendering(bool allowed) = 0;
    virtual ViewResult retryViewport() = 0;
    virtual ViewResult applyCamera(const CameraCommand& command) = 0;
};

}  // namespace view
}  // namespace hobbycad

#endif  // HOBBYCAD_VIEW_CAMERA_H
