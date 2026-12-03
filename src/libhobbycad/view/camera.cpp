// =====================================================================
//  src/libhobbycad/view/camera.cpp — camera and viewport commands
// =====================================================================
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include <hobbycad/view/camera.h>

#include <hobbycad/strutil.h>

namespace hobbycad {
namespace view {

namespace {

struct ViewName {
    StandardView view;
    const char*  name;
};

constexpr ViewName kViews[] = {
    {StandardView::Top, "top"},     {StandardView::Bottom, "bottom"},
    {StandardView::Front, "front"}, {StandardView::Back, "back"},
    {StandardView::Left, "left"},   {StandardView::Right, "right"},
    {StandardView::Iso, "iso"},
};

/// `want` arguments after the operation, exactly.
ParseError expectCount(const std::vector<std::string>& args, std::size_t want,
                       std::string& token)
{
    if (args.size() < want + 1)
        return ParseError::MissingValue;
    if (args.size() > want + 1) {
        token = args[want + 1];
        return ParseError::TooMany;
    }
    return ParseError::None;
}

ParseError number(const std::string& text, double& out, std::string& token)
{
    bool ok = false;
    out = toDouble(text, &ok);
    if (!ok) {
        token = text;
        return ParseError::BadNumber;
    }
    return ParseError::None;
}

}  // namespace

const char* standardViewName(StandardView v)
{
    for (const auto& n : kViews)
        if (n.view == v)
            return n.name;
    return "iso";
}

bool parseStandardView(const std::string& word, StandardView& out)
{
    const std::string w = toLower(word);
    for (const auto& n : kViews) {
        if (w == n.name) {
            out = n.view;
            return true;
        }
    }
    return false;
}

ParseError parseCamera(const std::vector<std::string>& args, Target target,
                       const CoordParser& coord, CameraCommand& out, std::string& token)
{
    out = CameraCommand{};
    out.target = target;
    token.clear();
    if (args.empty()) {
        out.op = CameraOp::Show;
        return ParseError::None;
    }

    const std::string op = toLower(args[0]);
    ParseError e = ParseError::None;

    if (op == "show" || op == "status") {
        out.op = CameraOp::Show;
        return expectCount(args, 0, token);
    }
    if (op == "home") {
        out.op = CameraOp::Home;
        return expectCount(args, 0, token);
    }
    if (op == "fit") {
        out.op = CameraOp::Fit;
        return expectCount(args, 0, token);
    }
    if (op == "lookat") {
        out.op = CameraOp::LookAt;
        return expectCount(args, 0, token);
    }
    if (op == "zoom") {
        if ((e = expectCount(args, 1, token)) != ParseError::None)
            return e;
        const std::string a = toLower(args[1]);
        if (a == "fit" || a == "home") {
            out.op = CameraOp::Fit;
            return ParseError::None;
        }
        out.op = CameraOp::Zoom;
        if ((e = number(args[1], out.value, token)) != ParseError::None)
            return e;
        if (!(out.value > 0.0)) {
            token = args[1];
            return ParseError::NotPositive;
        }
        return ParseError::None;
    }
    if (op == "pan") {
        if ((e = expectCount(args, 1, token)) != ParseError::None)
            return e;
        if (toLower(args[1]) == "home") {
            out.op = CameraOp::PanHome;
            return ParseError::None;
        }
        out.op = CameraOp::Pan;
        if (!coord || !coord(args[1], out.x, out.y, out.z, out.hasZ)) {
            token = args[1];
            return ParseError::BadCoordinate;
        }
        return ParseError::None;
    }
    if (op == "rotate") {
        // rotate home | rotate [on] <axis> <degrees> | rotate <degrees>
        if (args.size() < 2)
            return ParseError::MissingValue;
        std::size_t i = 1;
        if (toLower(args[i]) == "home" && args.size() == 2) {
            out.op = CameraOp::Home;
            return ParseError::None;
        }
        out.op = CameraOp::Rotate;
        if (toLower(args[i]) == "on")
            ++i;
        if (i >= args.size())
            return ParseError::MissingValue;
        const std::string a = toLower(args[i]);
        if (a == "x" || a == "y" || a == "z") {
            out.axis = a[0];
            ++i;
        } else if (i == 2) {
            token = args[i];   // "on" was given, so an axis must follow
            return ParseError::BadAxis;
        }
        if (i >= args.size())
            return ParseError::MissingValue;
        if ((e = number(args[i], out.value, token)) != ParseError::None)
            return e;
        if (i + 1 < args.size()) {
            token = args[i + 1];
            return ParseError::TooMany;
        }
        return ParseError::None;
    }
    if (op == "view") {
        if ((e = expectCount(args, 1, token)) != ParseError::None)
            return e;
        out.op = CameraOp::Standard;
        if (!parseStandardView(args[1], out.standard)) {
            token = args[1];
            return ParseError::BadView;
        }
        return ParseError::None;
    }
    if (op == "flip") {
        if ((e = expectCount(args, 1, token)) != ParseError::None)
            return e;
        out.op = CameraOp::Flip;
        const std::string a = toLower(args[1]);
        if (a == "on")
            out.on = true;
        else if (a == "off")
            out.on = false;
        else {
            token = args[1];
            return ParseError::BadOnOff;
        }
        return ParseError::None;
    }

    token = args[0];
    return ParseError::UnknownOp;
}

}  // namespace view
}  // namespace hobbycad
