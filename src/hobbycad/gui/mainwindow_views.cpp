// =====================================================================
//  src/hobbycad/gui/mainwindow_views.cpp — viewport and camera commands
// =====================================================================
//
//  MainWindow's side of hobbycad::view::ViewHost: what "viewport",
//  "viewport camera ...", "sketch camera ..." and the short forms (zoom,
//  panto, rotate) do in a window. The command layer parses the words; this
//  does the work and says truthfully what happened, so a command never
//  reports a zoom that went nowhere. Full Mode adds the 3D camera
//  (FullModeWindow::applyViewportCamera); everything else is shared, since
//  both modes have the sketch canvas.
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "mainwindow.h"

#include "clipanel.h"
#include "settingvalue.h"
#include "sketchcanvas.h"
#include "../cli/cliengine.h"
#include "../softwaregl.h"

#include <hobbycad/opengl_info.h>
#include <hobbycad/settings_schema.h>

#include <QMessageBox>
#include <QSettings>

namespace hobbycad {

namespace {

view::ViewResult done(const QString& message)
{
    return {true, message.toStdString(), view::Block::None};
}

view::ViewResult blocked(view::Block why, const QString& message)
{
    return {false, message.toStdString(), why};
}

QString number(double v)
{
    return QString::number(v, 'g', 6);
}

}  // namespace

// ---- viewport ---------------------------------------------------------

QString MainWindow::viewportOffReason() const
{
    // Reduced Mode's reasons; Full Mode has its own (FullModeWindow).
    if (reducedModeRequested())
        return tr("Reduced Mode was requested (HOBBYCAD_REDUCED_MODE=1).");
    if (!m_glInfo.errorMessage.empty())
        return tr("Reduced Mode: OpenGL could not start a 3D viewport (%1).")
            .arg(QString::fromStdString(m_glInfo.errorMessage));
    return tr("Reduced Mode: OpenGL could not start a 3D viewport.");
}

view::ViewResult MainWindow::viewportStatus()
{
    QStringList lines;
    lines << tr("Mode: %1").arg(std::string(modeName()) == "reduced" ? tr("Reduced")
                                                                     : tr("Full"));
    if (viewportAvailable()) {
        const QString renderer = m_glInfo.renderer.empty()
            ? tr("an unknown renderer") : QString::fromStdString(m_glInfo.renderer);
        lines << (runningOnSoftwareGL()
                      ? tr("3D viewport: on, rendered by %1 (software)").arg(renderer)
                      : tr("3D viewport: on, rendered by %1").arg(renderer));
    } else {
        lines << tr("3D viewport: off. %1").arg(viewportOffReason());
    }
    lines << (softwaregl::allowed() ? tr("Software rendering: allowed")
                                    : tr("Software rendering: not allowed"));
    CliPanel* panel = commandPanel();
    if (isSketchMode() && m_sketchCanvas)
        lines << (m_sketchCanvas->sketchMode() ? tr("Sketch: open in the window, shown in 3D")
                                               : tr("Sketch: open in the window, shown in 2D"));
    else if (panel && panel->engine() && panel->engine()->inSketchMode())
        lines << tr("Sketch: open at the command line (%1)")
                     .arg(QString::fromStdString(panel->engine()->currentSketchName()));
    else
        lines << tr("Sketch: none open");
    return done(lines.join(QLatin1Char('\n')));
}

view::ViewResult MainWindow::setSoftwareRendering(bool allowed)
{
    const bool before = softwaregl::allowed();
    // Another program asking to turn on a slow renderer is the person's
    // decision, made when it is asked, not the program's.
    CliPanel* panel = commandPanel();
    if (allowed && !before && panel && panel->isRunningRemote()) {
        const auto answer = QMessageBox::question(
            this, tr("Allow Software Rendering?"),
            tr("Another program asks to allow software OpenGL rendering. It is slow, "
               "but lets the 3D viewport run without a working GPU driver. Allow it?"));
        if (answer != QMessageBox::Yes)
            return blocked(view::Block::Declined,
                           tr("The person declined to allow software rendering."));
    }

    QSettings().setValue(QLatin1String(settings::keys::AllowSoftwareGL), allowed);
    if (allowed == softwaregl::allowed() && allowed != before)
        applySoftwareGLPreference(allowed);
    if (!allowed && softwaregl::allowed()) {
        // HOBBYCAD_GL_SOFTWARE=1 still allows it for this run.
        return blocked(view::Block::None,
                       tr("Software rendering stays allowed for this run: "
                          "HOBBYCAD_GL_SOFTWARE=1 is set."));
    }

    if (!allowed)
        return done(tr("Software rendering is not allowed now."));
    if (std::string(modeName()) == "reduced")
        return {true,
                tr("Software rendering is allowed. Reduced Mode has no 3D viewport; it "
                   "applies the next time HobbyCAD starts in Full Mode.").toStdString(),
                view::Block::NeedsRestart};
    if (viewportAvailable())
        return done(tr("Software rendering is allowed; the 3D viewport is running or "
                       "starting (\"viewport\" reports which)."));
    if (!softwaregl::switchesLive())
        return {true,
                tr("Software rendering is allowed; on Windows it takes effect when "
                   "HobbyCAD restarts.").toStdString(),
                view::Block::NeedsRestart};
    return done(tr("Software rendering is allowed."));
}

view::ViewResult MainWindow::retryViewport()
{
    return blocked(view::Block::NoViewport,
                   tr("Reduced Mode has no 3D viewport; start HobbyCAD again to try Full "
                      "Mode."));
}

// ---- cameras ----------------------------------------------------------

view::ViewResult MainWindow::applyCamera(const view::CameraCommand& command)
{
    view::Target target = command.target;
    if (target == view::Target::Current) {
        // The view that is showing: a sketch open in its 2D view, else 3D.
        target = (isSketchMode() && m_sketchCanvas && !m_sketchCanvas->sketchMode())
            ? view::Target::Sketch : view::Target::Viewport;
    }
    if (target == view::Target::Viewport)
        return applyViewportCamera(command);

    if (!isSketchMode() || !m_sketchCanvas)
        return blocked(view::Block::NoSketchView,
                       tr("No sketch is open in the window, so there is no sketch view. "
                          "Open one from the Sketch toolbar or the Project tree."));
    if (m_sketchCanvas->sketchMode())
        return blocked(view::Block::SketchShownIn3D,
                       tr("The sketch is shown in 3D. Switch it to 2D, or use "
                          "\"viewport camera\"."));
    return applySketchCamera(command);
}

view::ViewResult MainWindow::applyViewportCamera(const view::CameraCommand&)
{
    return blocked(view::Block::NoViewport, tr("There is no 3D viewport. %1")
                                                .arg(viewportOffReason()));
}

view::ViewResult MainWindow::applySketchCamera(const view::CameraCommand& c)
{
    SketchCanvas* canvas = m_sketchCanvas;
    const auto zoomPercent = [canvas]() {
        return canvas->zoomFactor() / SketchCanvas::kHomeZoom * 100.0;
    };
    switch (c.op) {
    case view::CameraOp::Show: {
        const QPointF center = canvas->viewCenter();
        return done(tr("Sketch view: zoom %1%, centered on (%2, %3), turned %4 degrees, %5")
                        .arg(number(zoomPercent()), number(center.x()), number(center.y()),
                             number(canvas->viewRotation()),
                             canvas->isFlipped() ? tr("seen from behind")
                                                 : tr("seen from the front")));
    }
    case view::CameraOp::Zoom:
        canvas->setZoomFactor(c.value / 100.0 * SketchCanvas::kHomeZoom);
        return done(tr("Sketch view zoomed to %1%.").arg(number(zoomPercent())));
    case view::CameraOp::Fit:
        canvas->zoomToFit();
        return done(tr("Sketch view fitted to the sketch (zoom %1%).")
                        .arg(number(zoomPercent())));
    case view::CameraOp::Pan:
        if (c.hasZ && c.z != 0.0)
            return blocked(view::Block::WrongView,
                           tr("A sketch view pans in its plane: give x,y."));
        canvas->setViewCenter(QPointF(c.x, c.y));
        return done(tr("Sketch view centered on (%1, %2).").arg(number(c.x), number(c.y)));
    case view::CameraOp::PanHome:
        canvas->setViewCenter(QPointF(0.0, 0.0));
        return done(tr("Sketch view centered on the origin."));
    case view::CameraOp::Rotate:
        if (c.axis != 0)
            return blocked(view::Block::WrongView,
                           tr("A sketch view turns in its plane: rotate <degrees>, with no "
                              "axis."));
        canvas->setViewRotation(canvas->viewRotation() + c.value);
        return done(tr("Sketch view turned to %1 degrees.").arg(number(canvas->viewRotation())));
    case view::CameraOp::Home:
        canvas->resetView();
        canvas->setViewRotation(0.0);
        return done(tr("Sketch view back to its starting view."));
    case view::CameraOp::Flip:
        canvas->setFlipView(c.on);
        return done(c.on ? tr("Sketch view now seen from behind the plane.")
                         : tr("Sketch view now seen from the front."));
    case view::CameraOp::Standard:
    case view::CameraOp::LookAt:
        return blocked(view::Block::WrongView,
                       tr("That is a 3D camera operation; use \"viewport camera\"."));
    }
    return blocked(view::Block::WrongView, tr("That camera operation does not apply here."));
}

}  // namespace hobbycad
