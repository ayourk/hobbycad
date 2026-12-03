// =====================================================================
//  src/hobbycad/gui/themecolors.cpp — colors a theme gives that QSS can't
// =====================================================================
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "themecolors.h"

#include <QApplication>
#include <QPalette>

namespace hobbycad {

namespace {

/// The default theme's links, for a theme that names none.
const QColor kLink(0x0b, 0x5c, 0xad);
const QColor kLinkVisited(0x6a, 0x3f, 0xa0);

/// The RGB inverse, a photo negative: what a dark background uses.
QColor inverse(const QColor& c)
{
    return QColor(255 - c.red(), 255 - c.green(), 255 - c.blue());
}

}  // namespace

void applyThemeColors()
{
    // The stylesheet's qproperty-* rules reach a widget when it is
    // polished; this one is never shown.
    ThemeColors probe;
    probe.ensurePolished();
    const bool dark = probe.palette().color(probe.backgroundRole()).lightness() < 128;
    const QColor link = probe.link().isValid() ? probe.link() : (dark ? inverse(kLink) : kLink);
    const QColor visited = probe.linkVisited().isValid()
                               ? probe.linkVisited()
                               : (dark ? inverse(kLinkVisited) : kLinkVisited);
    QPalette pal = QApplication::palette();
    pal.setColor(QPalette::Link, link);
    pal.setColor(QPalette::LinkVisited, visited);
    QApplication::setPalette(pal);
}

}  // namespace hobbycad
