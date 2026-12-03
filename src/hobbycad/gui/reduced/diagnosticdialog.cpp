// =====================================================================
//  src/hobbycad/gui/reduced/diagnosticdialog.cpp — why Reduced Mode, and what to do
// =====================================================================

#include "diagnosticdialog.h"

#include <QCheckBox>
#include <QClipboard>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>

namespace hobbycad {

DiagnosticDialog::DiagnosticDialog(const OpenGLInfo& glInfo,
                                   QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("DiagnosticDialog"));
    setWindowTitle(tr("Reduced Mode"));
    setMinimumWidth(520);

    auto* layout = new QVBoxLayout(this);

    // Why: Reduced Mode is either asked for or the outcome of OpenCASCADE,
    // which draws the viewport, failing to create an OpenGL context here.
    // No OpenGL version is checked any more (opengl_info.h, canRunViewport),
    // so none is named.
    const bool requested = reducedModeRequested();
    QString headline;
    if (requested) {
        headline = tr("<b>Reduced Mode was requested (HOBBYCAD_REDUCED_MODE=1).</b>");
    } else if (!glInfo.errorMessage.empty()) {
        headline = tr("<b>The 3D viewport could not start on this system.</b><br>%1")
                       .arg(QString::fromStdString(glInfo.errorMessage).toHtmlEscaped());
    } else {
        headline = tr("<b>The 3D viewport could not start on this system.</b>");
    }
    auto* explainLabel = new QLabel(
        headline + QStringLiteral("<br><br>")
        + tr("HobbyCAD is running in Reduced Mode. Sketching, the model, file "
             "operations and the command line work normally; only the 3D "
             "viewport is off."));
    explainLabel->setWordWrap(true);
    layout->addWidget(explainLabel);

    // GPU info (read-only, copyable)
    auto* infoLabel = new QLabel(tr("<b>Detected Graphics Information:</b>"));
    layout->addWidget(infoLabel);

    auto* infoText = new QPlainTextEdit();
    infoText->setReadOnly(true);
    infoText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    infoText->setPlainText(QString::fromStdString(glInfo.summary()));
    infoText->setMaximumHeight(130);
    infoText->setFocusPolicy(Qt::ClickFocus);  // don't grab tab focus
    layout->addWidget(infoText);

    // Copy to Clipboard button
    auto* copyBtn = new QPushButton(tr("Copy to Clipboard"));
    connect(copyBtn, &QPushButton::clicked, this, [=]() {
        QGuiApplication::clipboard()->setText(infoText->toPlainText());
        copyBtn->setText(tr("Copied!"));
    });
    layout->addWidget(copyBtn, 0, Qt::AlignLeft);

    // Driver guidance: only when the viewport failed. When Reduced Mode
    // was asked for, nothing is wrong with the driver.
    if (!requested) {
        auto* guidanceLabel = new QLabel(buildGuidanceText(glInfo));
        guidanceLabel->setWordWrap(true);
        layout->addWidget(guidanceLabel);

        auto* driverLabel = new QLabel(
            tr("<i>Tip: Check that your graphics driver is installed and up to date. "
               "On Linux, glxinfo -B shows which driver is in use.</i>"));
        driverLabel->setWordWrap(true);
        layout->addWidget(driverLabel);
    }

    layout->addSpacing(8);

    // Bottom row: checkbox + buttons
    auto* bottomLayout = new QHBoxLayout();

    m_dontShowCheck = new QCheckBox(tr("Don't show this again"));
    bottomLayout->addWidget(m_dontShowCheck);

    bottomLayout->addStretch();

    auto* continueBtn = new QPushButton(tr("Continue in Reduced Mode"));
    continueBtn->setDefault(true);
    connect(continueBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottomLayout->addWidget(continueBtn);

    auto* exitBtn = new QPushButton(tr("Exit"));
    connect(exitBtn, &QPushButton::clicked, this, [this]() {
        done(2);  // Distinct from accept (1) and reject (0)
    });
    bottomLayout->addWidget(exitBtn);

    layout->addLayout(bottomLayout);

    // Ensure the Continue button has focus so Enter/Space work
    // immediately when the dialog appears.
    continueBtn->setFocus();
}

bool DiagnosticDialog::dontShowAgain() const
{
    return m_dontShowCheck->isChecked();
}

void DiagnosticDialog::reject()
{
    done(2);  // ESC = Exit the application
}

QString DiagnosticDialog::buildGuidanceText(const OpenGLInfo& glInfo) const
{
    QString text = QStringLiteral("<b>") +
                   tr("Graphics Driver Guidance:") +
                   QStringLiteral("</b><br>");

    // About the driver, not the GPU's age: OpenCASCADE's own attempt is the
    // test, and a missing or fallback driver is the usual reason it fails.
    const QString vendorLower = QString::fromStdString(glInfo.vendor).toLower();
    if (vendorLower.contains(QLatin1String("nvidia"))) {
        text += tr("NVIDIA GPU detected. Install or update the NVIDIA driver; "
                   "the open-source nouveau driver may not provide what the "
                   "viewport needs.");
    } else if (vendorLower.contains(QLatin1String("amd")) ||
               vendorLower.contains(QLatin1String("ati"))) {
        text += tr("AMD GPU detected. Install or update its driver; on Linux, "
                   "make sure the Mesa radeonsi driver is in use rather than a "
                   "software fallback.");
    } else if (vendorLower.contains(QLatin1String("intel"))) {
        text += tr("Intel GPU detected. Install or update its driver; on Linux, "
                   "make sure the Mesa iris or i965 driver is in use rather than "
                   "a software fallback.");
    } else {
        text += tr("No GPU driver was identified. A remote session, a virtual "
                   "machine or a missing graphics driver is the usual cause.");
    }
    return text;
}

}  // namespace hobbycad

