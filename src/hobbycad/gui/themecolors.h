// =====================================================================
//  src/hobbycad/gui/themecolors.h — colors a theme gives that QSS can't
// =====================================================================
//
//  A stylesheet has no property for the color of a link in rich text
//  (a QLabel's <a href>): Qt takes it from the palette's Link role. So a
//  theme names it on this class instead, which no window ever shows:
//
//      hobbycad--ThemeColors {
//          qproperty-link: #0b5cad;
//          qproperty-linkVisited: #6a3fa0;
//      }
//
//  and applyThemeColors(), called after every stylesheet change, copies
//  what the theme said into the application palette. A theme that names
//  neither gets the default theme's colors on a light background and
//  their RGB inverse on a dark one, as the built-in dark theme does.
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_THEMECOLORS_H
#define HOBBYCAD_THEMECOLORS_H

#include <QColor>
#include <QWidget>

namespace hobbycad {

class ThemeColors : public QWidget {
    Q_OBJECT
    Q_PROPERTY(QColor link READ link WRITE setLink)
    Q_PROPERTY(QColor linkVisited READ linkVisited WRITE setLinkVisited)

public:
    using QWidget::QWidget;
    QColor link() const { return m_link; }
    void setLink(const QColor& c) { m_link = c; }
    QColor linkVisited() const { return m_linkVisited; }
    void setLinkVisited(const QColor& c) { m_linkVisited = c; }

private:
    QColor m_link;
    QColor m_linkVisited;
};

/// The current stylesheet's link colors into the application palette.
void applyThemeColors();

}  // namespace hobbycad

#endif  // HOBBYCAD_THEMECOLORS_H
