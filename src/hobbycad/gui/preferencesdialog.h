// =====================================================================
//  src/hobbycad/gui/preferencesdialog.h — Application preferences
// =====================================================================
//
//  A multi-page preferences dialog using a QListWidget for page
//  navigation and a QStackedWidget for page content.  Pages are
//  added as categories; each category owns its own layout.
//
//  Currently implemented pages:
//    - Navigation   (mouse bindings, rotation defaults, animation)
//    - Bindings     (keyboard shortcuts and mouse bindings)
//    - General      (grid, startup behavior; placeholder)
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_PREFERENCESDIALOG_H
#define HOBBYCAD_PREFERENCESDIALOG_H

#include <QDialog>

class QListWidget;
class QStackedWidget;
class QComboBox;
class QSpinBox;
class QDoubleSpinBox;
class QCheckBox;
class QPushButton;
class QLabel;

namespace hobbycad {

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    /// `updates` is the window's update checker, for the Updates page's
    /// Check Now; without one the page only shows the preferences.
    explicit PreferencesDialog(QWidget* parent = nullptr, class UpdateService* updates = nullptr);

signals:
    /// Emitted when bindings are changed (forwarded from BindingsDialog).
    void bindingsChanged();

private slots:
    void apply();
    void accept() override;
    void openBindingsDialog();
    /// Open the one place the menus and toolbars are rearranged.
    void openCustomizeDialog();
    /// Give HobbyCAD's own menus, toolbars and keys back, after asking.
    void restoreArrangement();

private:
    void createPages();
    QWidget* createNavigationPage();
    QWidget* createBindingsPage();
    QWidget* createGeneralPage();
    QWidget* createUpdatesPage();
    /// The Updates page's result, judged for the channel picked there.
    void refreshUpdates();

    void loadSettings();
    void saveSettings();

    // Page navigation
    QListWidget*    m_pageList   = nullptr;
    QStackedWidget* m_pageStack  = nullptr;

    // Navigation page controls
    QComboBox*      m_mousePreset      = nullptr;
    QComboBox*      m_defaultAxis      = nullptr;
    QSpinBox*       m_spinInterval     = nullptr;
    QSpinBox*       m_snapStepDeg      = nullptr;
    QSpinBox*       m_snapInterval     = nullptr;
    QSpinBox*       m_pgUpStepDeg      = nullptr;

    // General page controls
    QCheckBox*      m_showGridOnStart  = nullptr;
    QCheckBox*      m_restoreSession   = nullptr;
    QSpinBox*       m_cliScrollback    = nullptr;  ///< Terminal scrollback, in lines
    QCheckBox*      m_zUpOrientation   = nullptr;
    QCheckBox*      m_orbitSelected    = nullptr;
    QCheckBox*      m_showCursorHints  = nullptr;  ///< Cursor-trailing tool hints
    QCheckBox*      m_allowSoftwareGL  = nullptr;  ///< Software OpenGL viewport
    QCheckBox*      m_allowCommandAccess = nullptr;  ///< Other programs' commands

    // Updates page
    class UpdateService* m_updates     = nullptr;
    QComboBox*      m_updateChannel    = nullptr;
    QComboBox*      m_updateAuto       = nullptr;
    QLabel*         m_updateResult     = nullptr;
    QLabel*         m_updateInstall    = nullptr;
    QLabel*         m_updateLink       = nullptr;
    QLabel*         m_updateBuild      = nullptr;
    QPushButton*    m_updateCheckNow   = nullptr;
};

}  // namespace hobbycad

#endif  // HOBBYCAD_PREFERENCESDIALOG_H
