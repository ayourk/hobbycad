// =====================================================================
//  tests/browser/diagnosticdialog_smoke.cpp — what Reduced Mode's dialog says
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  The mode is chosen by OpenCASCADE's own attempt (or by
//  HOBBYCAD_REDUCED_MODE=1), never by an OpenGL version, so the dialog must
//  say which, show OpenCASCADE's error, and offer driver guidance only when
//  something actually failed.
#include <QApplication>
#include <QLabel>

#include <cstdio>
#include <cstdlib>

#include "reduced/diagnosticdialog.h"

using namespace hobbycad;
static int fails = 0;
static void ck(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++fails;
}

static QString allText(const QWidget& w)
{
    QString text;
    for (const QLabel* l : w.findChildren<QLabel*>())
        text += l->text() + QLatin1Char('\n');
    return text;
}

int main(int argc, char** argv)
{
    ::unsetenv("HOBBYCAD_REDUCED_MODE");
    QApplication app(argc, argv);

    OpenGLInfo failed;
    failed.vendor = "NVIDIA Corporation";
    failed.errorMessage = "OCCT could not initialize an OpenGL context on this display";
    {
        DiagnosticDialog dlg(failed);
        const QString t = allText(dlg);
        ck(t.contains(QStringLiteral("could not start")), "a failure says the viewport could not start");
        ck(t.contains(QStringLiteral("could not initialize an OpenGL context")),
           "and shows OpenCASCADE's own reason");
        ck(t.contains(QStringLiteral("Graphics Driver Guidance")) && t.contains(QStringLiteral("NVIDIA")),
           "and offers guidance for the detected driver");
        ck(!t.contains(QStringLiteral("3.3")), "and names no OpenGL version as the requirement");
        ck(dlg.windowTitle() == QStringLiteral("Reduced Mode"), "the title is just Reduced Mode");
    }

    ::setenv("HOBBYCAD_REDUCED_MODE", "1", 1);
    {
        DiagnosticDialog dlg(failed);
        const QString t = allText(dlg);
        ck(t.contains(QStringLiteral("was requested")) && t.contains(QStringLiteral("HOBBYCAD_REDUCED_MODE=1")),
           "a requested Reduced Mode says it was requested");
        ck(!t.contains(QStringLiteral("Guidance")) && !t.contains(QStringLiteral("Tip:")),
           "and blames no driver: there is nothing to fix");
    }
    ::unsetenv("HOBBYCAD_REDUCED_MODE");

    std::printf("%s\n", fails ? "FAILURES" : "ALL PASS");
    return fails ? 1 : 0;
}
