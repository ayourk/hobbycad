// =====================================================================
//  src/hobbycad/gui/sketchpropertieswidget.cpp — Sketch properties widget
// =====================================================================
//
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#include "sketchpropertieswidget.h"
#include "propertyrow.h"
#include <hobbycad/sketch/operations.h>
#include <hobbycad/sketch/undo.h>
#include <hobbycad/units.h>
#include <hobbycad/geometry/utils.h>
#include <hobbycad/project.h>
#include <QCoreApplication>
#include <QLineF>
#include <QTimer>
#include <QShortcut>
#include <QDockWidget>
#include <QComboBox>
#include "backgroundimagedialog.h"
#include "sketchcanvas.h"

#include <cmath>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QGroupBox>
#include <QStackedWidget>
#include <QScrollArea>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>

namespace hobbycad {

SketchPropertiesWidget::SketchPropertiesWidget(QWidget* parent)
    : QWidget(parent)
{
    // The themes style this panel's sections by this name (#SketchProperties
    // QGroupBox): the title inside the frame as a header row.
    setObjectName(QStringLiteral("SketchProperties"));
    setupUi();
}

// Make a QGroupBox collapsible: its title checkbox toggles the body. Qt only
// DISABLES children on uncheck, so we also hide them to reclaim the space.
// (The Transform section manages its own checkable state; it is not wrapped.)
static void makeGroupCollapsible(QGroupBox* box, bool defaultExpanded = true)
{
    if (!box) return;
    // Capture the plain title BEFORE decorating it: it is both the persistence
    // key and the base for the disclosure triangle. [properties backlog #2]
    const QString base = box->objectName().isEmpty() ? box->title()
                                                     : box->objectName();
    const QString key = QStringLiteral("SketchProperties/collapse/") + base;
    box->setCheckable(true);
    // Fusion-style arrow-disclosure header: hide the checkbox indicator and show
    // a triangle in the title instead; the whole title row stays clickable.
    box->setStyleSheet(box->styleSheet() +
        QStringLiteral("QGroupBox::indicator { width: 0px; height: 0px; }"));
    auto setArrow = [box, base](bool on) {
        box->setTitle((on ? QStringLiteral("▾  ")   // down triangle = expanded
                          : QStringLiteral("▸  "))   // right triangle = collapsed
                      + base);
    };
    // Collapsed, the body's layout margins go too, so the section shrinks to
    // its header row instead of leaving an empty strip under it.
    const QMargins bodyMargins = box->layout() ? box->layout()->contentsMargins() : QMargins();
    auto applyExpanded = [box, setArrow, bodyMargins](bool on) {
        const auto kids = box->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
        for (QWidget* w : kids) w->setVisible(on);
        if (box->layout())
            box->layout()->setContentsMargins(on ? bodyMargins : QMargins());
        setArrow(on);
    };
    QSettings settings;
    const bool expanded = settings.value(key, defaultExpanded).toBool();
    box->setChecked(expanded);
    // Apply the restored state immediately (toggled only fires on change).
    applyExpanded(expanded);
    QObject::connect(box, &QGroupBox::toggled, box, [applyExpanded, key](bool on) {
        applyExpanded(on);
        QSettings().setValue(key, on);
    });
}

void SketchPropertiesWidget::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(4, 4, 4, 4);
    mainLayout->setSpacing(8);

    // No internal scroll area: the host Properties panel provides a single
    // vertical scroll for the whole surface (tree + these sections). A nested
    // scroll area here would scroll only this widget, not the panel.
    setupBackgroundSection();
    mainLayout->addWidget(m_backgroundGroup);

    setupEntitySection();
    mainLayout->addWidget(m_entityGroup);

    setupBezierAnchorSection();
    mainLayout->addWidget(m_bezierAnchorGroup);
    mainLayout->addWidget(m_bezierLegGroup);

    setupEllipseSection();
    mainLayout->addWidget(m_ellipseGroup);

    setupPatternSection();
    mainLayout->addWidget(m_patternGroup);

    setupConicSection();
    mainLayout->addWidget(m_conicGroup);

    setupTransformSection();
    mainLayout->addWidget(m_transformGroup);

    makeGroupCollapsible(m_backgroundGroup);
    makeGroupCollapsible(m_entityGroup, /*defaultExpanded=*/false);
    makeGroupCollapsible(m_bezierAnchorGroup);
    makeGroupCollapsible(m_bezierLegGroup);
    makeGroupCollapsible(m_ellipseGroup);
    makeGroupCollapsible(m_conicGroup);
    makeGroupCollapsible(m_patternGroup);
}

void SketchPropertiesWidget::setupBackgroundSection()
{
    m_backgroundGroup = new QGroupBox(tr("Background Image"));
    auto* layout = new QVBoxLayout(m_backgroundGroup);

    // File path display
    m_bgFilePathLabel = new QLabel(tr("File:"));
    layout->addWidget(m_bgFilePathLabel);

    auto* filePathLayout = new QHBoxLayout;
    m_bgFilePathEdit = new QLineEdit;
    m_bgFilePathEdit->setReadOnly(true);
    m_bgFilePathEdit->setPlaceholderText(tr("No image selected"));
    filePathLayout->addWidget(m_bgFilePathEdit, 1);

    m_bgBrowseButton = new QPushButton(tr("..."));
    m_bgBrowseButton->setFixedWidth(30);
    m_bgBrowseButton->setToolTip(tr("Browse for a different image file"));
    connect(m_bgBrowseButton, &QPushButton::clicked, this, &SketchPropertiesWidget::onBrowseForImage);
    filePathLayout->addWidget(m_bgBrowseButton);
    layout->addLayout(filePathLayout);

    // Action buttons. Stacked rather than paired: two translated labels
    // side by side set a minimum width the dock cannot honor, which is
    // what forced the horizontal scrollbar.

    m_bgEditPositionButton = new QPushButton(tr("Edit Position"));
    m_bgEditPositionButton->setCheckable(true);
    m_bgEditPositionButton->setToolTip(tr("Enable interactive repositioning and resizing of the background image"));
    connect(m_bgEditPositionButton, &QPushButton::toggled, this, &SketchPropertiesWidget::onEditPositionToggled);
    layout->addWidget(m_bgEditPositionButton);

    m_bgRemoveButton = new QPushButton(tr("Remove"));
    m_bgRemoveButton->setToolTip(tr("Remove the background image"));
    connect(m_bgRemoveButton, &QPushButton::clicked, this, &SketchPropertiesWidget::removeBackgroundImageRequested);
    layout->addWidget(m_bgRemoveButton);


    m_bgCalibrateButton = new QPushButton(tr("Calibrate Scale"));
    m_bgCalibrateButton->setToolTip(tr("Set the scale by picking two points with a known distance"));
    connect(m_bgCalibrateButton, &QPushButton::clicked, this, &SketchPropertiesWidget::calibrateBackgroundRequested);
    layout->addWidget(m_bgCalibrateButton);

    m_bgExportButton = new QPushButton(tr("Export to Project"));
    m_bgExportButton->setToolTip(tr("Save the image file to the project directory"));
    connect(m_bgExportButton, &QPushButton::clicked, this, &SketchPropertiesWidget::onExportToProject);
    layout->addWidget(m_bgExportButton);

    // Opacity
    auto* opacityLayout = new QHBoxLayout;
    opacityLayout->addWidget(new QLabel(tr("Opacity:")));

    m_bgOpacitySlider = new QSlider(Qt::Horizontal);
    m_bgOpacitySlider->setRange(0, 100);
    m_bgOpacitySlider->setValue(50);
    opacityLayout->addWidget(m_bgOpacitySlider, 1);

    m_bgOpacitySpinBox = new QSpinBox;
    m_bgOpacitySpinBox->setRange(0, 100);
    m_bgOpacitySpinBox->setValue(50);
    m_bgOpacitySpinBox->setSuffix(tr("%"));
    m_bgOpacitySpinBox->setFixedWidth(60);
    opacityLayout->addWidget(m_bgOpacitySpinBox);

    connect(m_bgOpacitySlider, &QSlider::valueChanged, this, [this](int value) {
        m_bgOpacitySpinBox->blockSignals(true);
        m_bgOpacitySpinBox->setValue(value);
        m_bgOpacitySpinBox->blockSignals(false);
        onOpacityChanged(value);
    });
    connect(m_bgOpacitySpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        m_bgOpacitySlider->blockSignals(true);
        m_bgOpacitySlider->setValue(value);
        m_bgOpacitySlider->blockSignals(false);
        onOpacityChanged(value);
    });

    layout->addLayout(opacityLayout);

    // Position and size
    auto* positionForm = new QFormLayout;
    positionForm->setSpacing(4);
    // Let a row put its label above the field when the dock is narrow,
    // rather than forcing the panel wider than the dock and producing a
    // horizontal scrollbar. Matters more now that labels are translated.
    positionForm->setRowWrapPolicy(QFormLayout::WrapLongRows);

    m_bgPositionX = new QDoubleSpinBox;
    m_bgPositionX->setMinimumWidth(72);
    m_bgPositionX->setRange(-10000, 10000);
    m_bgPositionX->setDecimals(2);
    m_bgPositionX->setSuffix(tr(" mm"));
    connect(m_bgPositionX, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onPositionXChanged);
    positionForm->addRow(tr("Position X:"), m_bgPositionX);

    m_bgPositionY = new QDoubleSpinBox;
    m_bgPositionY->setMinimumWidth(72);
    m_bgPositionY->setRange(-10000, 10000);
    m_bgPositionY->setDecimals(2);
    m_bgPositionY->setSuffix(tr(" mm"));
    connect(m_bgPositionY, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onPositionYChanged);
    positionForm->addRow(tr("Position Y:"), m_bgPositionY);

    m_bgWidth = new QDoubleSpinBox;
    m_bgWidth->setMinimumWidth(72);
    m_bgWidth->setRange(0.1, 10000);
    m_bgWidth->setDecimals(2);
    m_bgWidth->setSuffix(tr(" mm"));
    connect(m_bgWidth, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onWidthChanged);
    positionForm->addRow(tr("Size W:"), m_bgWidth);

    m_bgHeight = new QDoubleSpinBox;
    m_bgHeight->setMinimumWidth(72);
    m_bgHeight->setRange(0.1, 10000);
    m_bgHeight->setDecimals(2);
    m_bgHeight->setSuffix(tr(" mm"));
    connect(m_bgHeight, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onHeightChanged);
    positionForm->addRow(tr("Size H:"), m_bgHeight);

    m_bgRotation = new QDoubleSpinBox;
    m_bgRotation->setMinimumWidth(72);
    m_bgRotation->setRange(-360, 360);
    m_bgRotation->setDecimals(1);
    m_bgRotation->setSuffix(tr("\u00B0"));
    m_bgRotation->setToolTip(tr("Rotation angle (will be normalized to 0-360°)"));
    connect(m_bgRotation, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onRotationChanged);
    positionForm->addRow(tr("Rotation:"), m_bgRotation);

    // The picture's scale, in the units a drawing is measured in: millimeters
    // of sketch per image pixel. Typing it sets the size from the pixel
    // dimensions (a 300 DPI scan is 25.4/300 = 0.0847 mm/px); Calibrate
    // Scale measures it from two points of known separation.
    m_bgScaleFactor = new QDoubleSpinBox;
    m_bgScaleFactor->setMinimumWidth(72);
    m_bgScaleFactor->setRange(0.0001, 1000.0);
    m_bgScaleFactor->setDecimals(4);
    m_bgScaleFactor->setSingleStep(0.01);
    m_bgScaleFactor->setValue(1.0);
    m_bgScaleFactor->setSuffix(tr(" mm/px"));
    m_bgScaleFactor->setToolTip(tr("Millimeters of sketch per image pixel: the picture's scale.\n"
                                   "Type it when you know it (a 300 DPI scan is 25.4/300 = 0.0847),\n"
                                   "or use Calibrate Scale to measure it from two known points."));
    connect(m_bgScaleFactor, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onScaleChanged);
    positionForm->addRow(tr("Scale:"), m_bgScaleFactor);

    m_bgScaleInfo = new QLabel;
    m_bgScaleInfo->setWordWrap(true);
    m_bgScaleInfo->setToolTip(tr("The image's pixel size and its scale. Two scales appear when the\n"
                                 "aspect lock is off and the picture has been stretched."));
    positionForm->addRow(QString(), m_bgScaleInfo);

    layout->addLayout(positionForm);

    // Lock aspect ratio
    m_bgLockAspect = new QCheckBox(tr("Lock aspect ratio"));
    m_bgLockAspect->setChecked(true);
    m_bgLockAspect->setToolTip(tr("Keep the picture's own proportions (one scale for both axes).\n"
                                  "Off, width and height move independently and the scale splits into X and Y."));
    connect(m_bgLockAspect, &QCheckBox::toggled, this, &SketchPropertiesWidget::onLockAspectChanged);
    layout->addWidget(m_bgLockAspect);

    // Image adjustments
    auto* adjustForm = new QFormLayout;
    adjustForm->setSpacing(4);
    adjustForm->setRowWrapPolicy(QFormLayout::WrapLongRows);

    m_bgGrayscale = new QCheckBox(tr("Grayscale"));
    m_bgGrayscale->setToolTip(tr("Convert image to grayscale for easier tracing"));
    connect(m_bgGrayscale, &QCheckBox::toggled, this, &SketchPropertiesWidget::onGrayscaleChanged);
    adjustForm->addRow(QString(), m_bgGrayscale);

    m_bgContrast = new QDoubleSpinBox;
    m_bgContrast->setMinimumWidth(72);
    m_bgContrast->setRange(0.1, 3.0);
    m_bgContrast->setDecimals(2);
    m_bgContrast->setSingleStep(0.1);
    m_bgContrast->setValue(1.0);
    connect(m_bgContrast, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onContrastChanged);
    adjustForm->addRow(tr("Contrast:"), m_bgContrast);

    m_bgBrightness = new QDoubleSpinBox;
    m_bgBrightness->setMinimumWidth(72);
    m_bgBrightness->setRange(-1.0, 1.0);
    m_bgBrightness->setDecimals(2);
    m_bgBrightness->setSingleStep(0.05);
    m_bgBrightness->setValue(0.0);
    connect(m_bgBrightness, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onBrightnessChanged);
    adjustForm->addRow(tr("Brightness:"), m_bgBrightness);

    layout->addLayout(adjustForm);

    // Flip/Rotate controls
    auto* flipRotateLayout = new QHBoxLayout;

    m_bgFlipHButton = new QPushButton(tr("↔"));
    m_bgFlipHButton->setFixedWidth(28);
    m_bgFlipHButton->setToolTip(tr("Flip horizontally (mirror)"));
    connect(m_bgFlipHButton, &QPushButton::clicked, this, &SketchPropertiesWidget::onFlipHorizontal);
    flipRotateLayout->addWidget(m_bgFlipHButton);

    m_bgFlipVButton = new QPushButton(tr("↕"));
    m_bgFlipVButton->setFixedWidth(28);
    m_bgFlipVButton->setToolTip(tr("Flip vertically"));
    connect(m_bgFlipVButton, &QPushButton::clicked, this, &SketchPropertiesWidget::onFlipVertical);
    flipRotateLayout->addWidget(m_bgFlipVButton);

    flipRotateLayout->addSpacing(8);

    m_bgRotateCCWButton = new QPushButton(tr("↺"));
    m_bgRotateCCWButton->setFixedWidth(28);
    m_bgRotateCCWButton->setToolTip(tr("Rotate 90° counter-clockwise"));
    connect(m_bgRotateCCWButton, &QPushButton::clicked, this, &SketchPropertiesWidget::onRotate90CCW);
    flipRotateLayout->addWidget(m_bgRotateCCWButton);

    m_bgRotateCWButton = new QPushButton(tr("↻"));
    m_bgRotateCWButton->setFixedWidth(28);
    m_bgRotateCWButton->setToolTip(tr("Rotate 90° clockwise"));
    connect(m_bgRotateCWButton, &QPushButton::clicked, this, &SketchPropertiesWidget::onRotate90CW);
    flipRotateLayout->addWidget(m_bgRotateCWButton);

    m_bgRotate180Button = new QPushButton(tr("180°"));
    // Sized to its own (translated) text plus room for the button's padding
    // and border; a fixed 36px clipped it to ".80".
    m_bgRotate180Button->setFixedWidth(
        m_bgRotate180Button->fontMetrics().horizontalAdvance(m_bgRotate180Button->text()) + 20);
    m_bgRotate180Button->setToolTip(tr("Rotate 180°"));
    connect(m_bgRotate180Button, &QPushButton::clicked, this, &SketchPropertiesWidget::onRotate180);
    flipRotateLayout->addWidget(m_bgRotate180Button);

    flipRotateLayout->addStretch();

    layout->addLayout(flipRotateLayout);
}

void SketchPropertiesWidget::setupEntitySection()
{
    m_entityGroup = new QGroupBox(tr("Selected Entity"));
    auto* layout = new QVBoxLayout(m_entityGroup);

    m_entityStack = new QStackedWidget;

    // Page 0: No selection
    auto* noSelectionLabel = new QLabel(tr("No entity selected"));
    noSelectionLabel->setAlignment(Qt::AlignCenter);
    noSelectionLabel->setStyleSheet("QLabel { color: #666; font-style: italic; }");
    m_entityStack->addWidget(noSelectionLabel);

    // Page 1: Entity properties
    auto* entityPage = new QWidget;
    m_entityForm = new QFormLayout(entityPage);
    auto* entityLayout = m_entityForm;
    entityLayout->setContentsMargins(0, 0, 0, 0);

    m_entityTypeLabel = new QLabel;
    entityLayout->addRow(tr("Type:"), m_entityTypeLabel);

    m_entityIdLabel = new QLabel;
    entityLayout->addRow(tr("ID:"), m_entityIdLabel);

    m_entityConstructionLabel = new QLabel;
    entityLayout->addRow(tr("Construction:"), m_entityConstructionLabel);

    // Coordinate rows (labels set per plane in updateForSelection). Editable
    // spin boxes; edits write back through SketchCanvas::applyPointEdit.
    auto makeCoordSpin = [this]() {
        auto* sp = new QDoubleSpinBox;
        sp->setRange(-100000.0, 100000.0);
        sp->setDecimals(3);
        sp->setSingleStep(1.0);
        sp->setKeyboardTracking(false);   // commit on Enter/focus-out, not per keystroke
        connect(sp, qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, &SketchPropertiesWidget::onCoordChanged);
        return sp;
    };
    // Point selector: multi-point entities (line, arc, slot, polygon...) expose
    // each point here so any vertex can be edited, not just the first.
    m_coordPointLabel = new QLabel(tr("Point:"));
    m_coordPointCombo = new QComboBox;
    connect(m_coordPointCombo, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &SketchPropertiesWidget::onCoordPointChanged);
    entityLayout->addRow(m_coordPointLabel, m_coordPointCombo);

    m_coordULabel = new QLabel; m_coordUSpin = makeCoordSpin();
    entityLayout->addRow(m_coordULabel, m_coordUSpin);
    m_coordVLabel = new QLabel; m_coordVSpin = makeCoordSpin();
    entityLayout->addRow(m_coordVLabel, m_coordVSpin);
    m_coordWLabel = new QLabel; m_coordWSpin = makeCoordSpin();
    entityLayout->addRow(m_coordWLabel, m_coordWSpin);

    // Projection source row (shown only for projected/reference geometry).
    m_projectionRowLabel = new QLabel(tr("Projection:"));
    m_projectionValue = new QLabel;
    m_projectionValue->setWordWrap(true);
    entityLayout->addRow(m_projectionRowLabel, m_projectionValue);

    m_entityStack->addWidget(entityPage);

    // Page 2: Constraint properties
    auto* constraintPage = new QWidget;
    auto* constraintLayout = new QFormLayout(constraintPage);
    constraintLayout->setContentsMargins(0, 0, 0, 0);

    m_constraintTypeLabel = new QLabel;
    constraintLayout->addRow(tr("Type:"), m_constraintTypeLabel);

    m_constraintValueLabel = new QLabel;
    constraintLayout->addRow(tr("Value:"), m_constraintValueLabel);

    m_constraintDrivingLabel = new QLabel;
    constraintLayout->addRow(tr("Constrained:"), m_constraintDrivingLabel);

    m_constraintLabelAngleSpin = new QDoubleSpinBox;
    m_constraintLabelAngleSpin->setRange(-180.0, 360.0);
    m_constraintLabelAngleSpin->setDecimals(1);
    m_constraintLabelAngleSpin->setSuffix(QStringLiteral("\u00B0"));
    m_constraintLabelAngleSpin->setWrapping(true);
    m_constraintLabelAngleRow = new QLabel(tr("Label Angle:"));
    constraintLayout->addRow(m_constraintLabelAngleRow, m_constraintLabelAngleSpin);

    connect(m_constraintLabelAngleSpin, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onLabelAngleChanged);

    m_entityStack->addWidget(constraintPage);

    layout->addWidget(m_entityStack);
}

void SketchPropertiesWidget::setSketchCanvas(SketchCanvas* canvas)
{
    if (m_canvas) {
        disconnect(m_canvas, nullptr, this, nullptr);
    }

    m_canvas = canvas;

    if (m_canvas) {
        connect(m_canvas, &SketchCanvas::selectionChanged,
                this, &SketchPropertiesWidget::updateForSelection);
        connect(m_canvas, &SketchCanvas::constraintModified,
                this, &SketchPropertiesWidget::updateForSelection);
        connect(m_canvas, &SketchCanvas::entityModified,
                this, &SketchPropertiesWidget::onCanvasEntityModified);
        connect(m_canvas, &SketchCanvas::transformSectionRequested,
                this, &SketchPropertiesWidget::onTransformSectionRequested);
        connect(m_canvas, &SketchCanvas::transformPivotChanged,
                this, &SketchPropertiesWidget::onCanvasPivotChanged);
        connect(m_canvas, &SketchCanvas::transformPickCompleted,
                this, &SketchPropertiesWidget::onCanvasPickCompleted);
        connect(m_canvas, &SketchCanvas::freeMoveChanged,
                this, &SketchPropertiesWidget::onCanvasFreeMoveChanged);
        connect(m_canvas, &SketchCanvas::transformApplyRequested,
                this, &SketchPropertiesWidget::applyTransform);
        connect(m_canvas, &SketchCanvas::transformCanceled,
                this, &SketchPropertiesWidget::onCanvasTransformCanceled);
    }
}

void SketchPropertiesWidget::setBackgroundImage(const sketch::BackgroundImage& bg)
{
    m_background = bg;
    updateBackgroundUi();
}

void SketchPropertiesWidget::updateBackgroundUi()
{
    m_updatingUi = true;

    bool hasImage = m_background.enabled;

    // Update file path display
    if (hasImage && !m_background.filePath.empty()) {
        m_bgFilePathEdit->setText(QString::fromStdString(m_background.filePath));
        m_bgFilePathEdit->setToolTip(QString::fromStdString(m_background.filePath));

        // Show storage type in label
        if (m_background.storage == sketch::BackgroundStorage::Embedded) {
            m_bgFilePathLabel->setText(tr("File (embedded):"));
        } else {
            m_bgFilePathLabel->setText(tr("File:"));
        }
    } else if (hasImage) {
        m_bgFilePathEdit->setText(tr("(embedded image)"));
        m_bgFilePathLabel->setText(tr("File (embedded):"));
    } else {
        m_bgFilePathEdit->clear();
        m_bgFilePathLabel->setText(tr("File:"));
    }

    // Enable/disable controls based on whether we have an image
    m_bgBrowseButton->setEnabled(true);  // Always allow browsing
    m_bgRemoveButton->setEnabled(hasImage);
    m_bgEditPositionButton->setEnabled(hasImage);
    m_bgCalibrateButton->setEnabled(hasImage);
    m_bgExportButton->setEnabled(hasImage && !m_projectDir.isEmpty());
    m_bgOpacitySlider->setEnabled(hasImage);
    m_bgOpacitySpinBox->setEnabled(hasImage);
    m_bgPositionX->setEnabled(hasImage);
    m_bgPositionY->setEnabled(hasImage);
    m_bgWidth->setEnabled(hasImage);
    m_bgHeight->setEnabled(hasImage);
    m_bgRotation->setEnabled(hasImage);
    m_bgScaleFactor->setEnabled(hasImage && m_background.originalPixelWidth > 0);
    m_bgLockAspect->setEnabled(hasImage);
    m_bgGrayscale->setEnabled(hasImage);
    m_bgContrast->setEnabled(hasImage);
    m_bgBrightness->setEnabled(hasImage);
    m_bgFlipHButton->setEnabled(hasImage);
    m_bgFlipVButton->setEnabled(hasImage);
    m_bgRotateCWButton->setEnabled(hasImage);
    m_bgRotateCCWButton->setEnabled(hasImage);
    m_bgRotate180Button->setEnabled(hasImage);

    if (hasImage) {
        m_bgOpacitySlider->setValue(m_background.opacityPercent());
        m_bgOpacitySpinBox->setValue(m_background.opacityPercent());
        m_bgPositionX->setValue(m_background.position.x);
        m_bgPositionY->setValue(m_background.position.y);
        m_bgWidth->setValue(m_background.width);
        m_bgHeight->setValue(m_background.height);
        m_bgRotation->setValue(m_background.rotation);
        refreshScaleReadout();
        m_bgLockAspect->setChecked(m_background.lockAspectRatio);
        m_bgGrayscale->setChecked(m_background.grayscale);
        m_bgContrast->setValue(m_background.contrast);
        m_bgBrightness->setValue(m_background.brightness);
    }

    m_updatingUi = false;
}

void SketchPropertiesWidget::updateForSelection()
{
    if (!m_canvas) return;
    m_coordEntityId = -1;   // cleared unless an entity with points is shown

    // The Background Image section is only relevant when nothing else is
    // selected (the sketch background itself). Hide it once any entity,
    // constraint, or point is picked.
    if (m_backgroundGroup) {
        const bool nothingSelected =
            m_canvas->selectedEntities().isEmpty()
            && m_canvas->selectedConstraintId() < 0
            && m_canvas->selectedPoints().isEmpty();
        m_backgroundGroup->setVisible(nothingSelected);
    }

    // The Pattern section, shown when the selection IS a pattern group.
    // Decided here, before the early returns below, so it is right whatever
    // else the selection turns out to be.
    m_patGroupId = -1;
    if (m_canvas) {
        const int gid = m_canvas->selectedWholeGroupId();
        if (gid >= 0) {
            if (const SketchGroup* g = m_canvas->groupById(gid))
                if (g->kind == sketch::GroupKind::Pattern && g->hasPattern) m_patGroupId = gid;
        }
    }
    if (m_patternGroup) {
        m_patternGroup->setVisible(m_patGroupId >= 0);
        if (m_patGroupId >= 0) {
            const SketchGroup* g = m_canvas->groupById(m_patGroupId);
            m_patRestoreAll->setEnabled(!g->patternSuppressed.empty());
            const bool rect = g->patternKind == sketch::PatternKind::Rectangular;
            m_patRectPage->setVisible(rect);
            m_patKindPage->setVisible(!rect);
            if (!rect) {
                rebuildPatternKindRows(*g);
                fillPatternKindRows(*g);
            }
        }
        const SketchGroup* g = (m_patGroupId >= 0) ? m_canvas->groupById(m_patGroupId) : nullptr;
        if (g && g->patternKind == sketch::PatternKind::Rectangular) {
            const sketch::RectPatternDef& d = g->pattern;
            const bool wasUpdating = m_updatingUi;
            m_updatingUi = true;      // setValue must not read as an edit
            m_patCountX->setValue(d.countX);
            m_patCountY->setValue(d.countY);
            m_patSpacingX->setValue(d.distanceX);
            m_patSpacingY->setValue(d.distanceY);
            m_patAngle->setValue(d.angle);
            m_patInstanceAngle->setValue(d.instanceAngle);
            m_patDirX->setCurrentIndex(static_cast<int>(d.directionX));
            m_patDirY->setCurrentIndex(static_cast<int>(d.directionY));
            m_patTypeX->setCurrentIndex(static_cast<int>(d.distanceTypeX));
            m_patTypeY->setCurrentIndex(static_cast<int>(d.distanceTypeY));
            m_patMarginX->setValue(d.marginX);
            m_patMarginY->setValue(d.marginY);
            m_patRectForm->setRowVisible(m_patMarginX,
                                         d.distanceTypeX == sketch::PatternDistance::SpanWithMargin);
            m_patRectForm->setRowVisible(m_patMarginY,
                                         d.distanceTypeY == sketch::PatternDistance::SpanWithMargin);
            // A count reads "per side" when its axis is symmetric, so say
            // which it is rather than leaving the number to be guessed at.
            m_patCountX->setSuffix(d.directionX == sketch::PatternDirection::Symmetric
                                       ? tr(" per side") : QString());
            m_patCountY->setSuffix(d.directionY == sketch::PatternDirection::Symmetric
                                       ? tr(" per side") : QString());
            m_updatingUi = wasUpdating;
        }
    }

    // Ellipse editor: shown when exactly one ellipse is picked. Unlike the
    // Bezier sections below, this does NOT take over the entity page: Type,
    // ID and the Center / Major axis / Minor axis selector stay useful, so
    // both surfaces show at once.
    {
        const auto sel = m_canvas->selectedEntities();
        const SketchEntity* ell =
            (sel.size() == 1 && sel.first()
             && sel.first()->type == SketchEntityType::Ellipse)
                ? sel.first() : nullptr;
        if (m_ellipseGroup) m_ellipseGroup->setVisible(ell != nullptr);
        m_ellEntityId = ell ? ell->id : -1;
        if (ell) {
            const bool isArc = !sketch::isFullEllipse(*ell);
            m_updatingUi = true;
            m_ellMajor->setValue(ell->majorRadius);
            m_ellMinor->setValue(ell->minorRadius);
            m_ellRotation->setValue(ell->ellipseRotation);
            m_ellArcCheck->setChecked(isArc);
            m_ellStart->setValue(ell->ellipseStart);
            m_ellSweep->setValue(ell->ellipseSweep);
            m_ellShowAxes->setChecked(m_canvas->ellipseAxesShown(ell->id));
            m_updatingUi = false;
            // A projection is driven by its source, so it is read-only here
            // exactly as the coordinate spins are.
            // An axis carrying a dimension is driven by that dimension, so
            // typing here would fight the solver; the spin is dimmed instead,
            // exactly as the coordinate spins refuse projected geometry. A
            // Distance whose target is this ellipse's point 1 owns the major
            // axis, point 2 the minor.
            bool majorDimmed = false, minorDimmed = false;
            for (const auto& c : m_canvas->constraints()) {
                majorDimmed = majorDimmed || sketch::dimensionDrivesPoint(c, ell->id, 1);
                minorDimmed = minorDimmed || sketch::dimensionDrivesPoint(c, ell->id, 2);
            }
            const bool editable = ell->projectionSourceId < 0;
            m_ellMajor->setEnabled(editable && !majorDimmed);
            m_ellMinor->setEnabled(editable && !minorDimmed);
            m_ellMajor->setToolTip(majorDimmed
                ? tr("Driven by a dimension; edit the dimension instead.") : QString());
            m_ellMinor->setToolTip(minorDimmed
                ? tr("Driven by a dimension; edit the dimension instead.") : QString());
            m_ellRotation->setEnabled(editable);
            m_ellArcCheck->setEnabled(editable);
            m_ellStart->setEnabled(editable && isArc);
            m_ellSweep->setEnabled(editable && isArc);
        }
    }

    // Conic editor: shown when exactly one conic is picked, a Spline authored
    // by rho (conicRho > 0). Like the ellipse section it leaves the entity
    // page in place. Rho is the curve's one stored property (the Fusion
    // route, Aaron 2026-09-16); the two inner control points are derived
    // from it and the apex, so they are shown but not edited here.
    {
        const auto sel = m_canvas->selectedEntities();
        const SketchEntity* con =
            (sel.size() == 1 && sel.first()
             && sel.first()->type == SketchEntityType::Spline
             && sel.first()->conicRho > 0.0)
                ? sel.first() : nullptr;
        if (m_conicGroup) m_conicGroup->setVisible(con != nullptr);
        m_conicId = con ? con->id : -1;
        if (con) {
            m_updatingUi = true;
            m_conicRho->setValue(con->conicRho);
            m_updatingUi = false;
            refreshConicReadout(*con);
            // A projection is driven by its source, read-only here as the
            // coordinate spins are.
            m_conicRho->setEnabled(con->projectionSourceId < 0);
        }
    }

    // Bezier anchor editor: shown when exactly one splineBezier anchor is picked.
    {
        int baS = -1, baA = -1;
        const bool anchorSel = m_canvas->selectedBezierAnchor(baS, baA);
        if (m_bezierAnchorGroup) m_bezierAnchorGroup->setVisible(anchorSel);
        if (anchorSel) {
            double ang = 0, inL = 0, outL = 0, wt = 1; bool rat = false;
            if (m_canvas->bezierAnchorProps(baS, baA, ang, inL, outL, wt, rat)) {
                m_baSplineId = baS; m_baAnchorIdx = baA;
                m_updatingUi = true;
                m_baAngle->setValue(ang);
                m_baInLen->setValue(inL);   m_baInLen->setEnabled(inL > 0.0);
                m_baOutLen->setValue(outL); m_baOutLen->setEnabled(outL > 0.0);
                m_baWeight->setValue(wt);
                m_updatingUi = false;
                m_entityStack->setCurrentIndex(0);   // no whole-entity page here
                return;
            }
        }
    }

    // Bezier leg readout: two consecutive control points selected (a leg).
    {
        int lS = -1, lI0 = -1, lI1 = -1;
        const bool legSel = m_canvas->selectedBezierLeg(lS, lI0, lI1);
        if (m_bezierLegGroup) m_bezierLegGroup->setVisible(legSel);
        if (legSel) {
            const SketchEntity* e = m_canvas->entityById(lS);
            if (e && lI1 < static_cast<int>(e->points.size())) {
                m_blSplineId = lS; m_blI0 = lI0; m_blI1 = lI1;
                const double len = QLineF(QPointF(e->points[lI0]),
                                          QPointF(e->points[lI1])).length();
                m_updatingUi = true;
                m_blLength->setValue(len);
                m_updatingUi = false;
                m_entityStack->setCurrentIndex(0);
                return;
            }
        }
    }

    // Check if a constraint is selected
    int constraintId = m_canvas->selectedConstraintId();
    if (constraintId >= 0) {
        const SketchConstraint* c = m_canvas->constraintById(constraintId);
        if (c) {
            // Show constraint type. The name comes from the library by type;
            // a hand list indexed by the enum's value drifted out of step with
            // it and showed "Fixed Angle" for Horizontal.
            m_constraintTypeLabel->setText(QCoreApplication::translate(
                sketch::constraintDisplayContext(), sketch::constraintDisplayName(c->type)));

            m_constraintValueLabel->setText(QString::number(c->value, 'f', 4));
            m_constraintDrivingLabel->setText(c->isDriving ? tr("Yes") : tr("No"));

            // Show label angle for circle radius/diameter constraints
            bool showLabelAngle = false;
            if ((c->type == ConstraintType::Radius || c->type == ConstraintType::Diameter)
                && !c->entityIds.empty()) {
                const SketchEntity* ent = m_canvas->entityById(c->entityIds[0]);
                if (ent && ent->type == SketchEntityType::Circle) {
                    showLabelAngle = true;
                    m_updatingUi = true;
                    double angleDeg = std::isnan(c->labelAngle)
                        ? 0.0 : radiansToDegrees(c->labelAngle);
                    m_constraintLabelAngleSpin->setValue(angleDeg);
                    m_updatingUi = false;
                }
            }
            m_constraintLabelAngleRow->setVisible(showLabelAngle);
            m_constraintLabelAngleSpin->setVisible(showLabelAngle);

            m_entityStack->setCurrentIndex(2);  // Constraint page
            return;
        }
    }

    // Check for entity selection
    auto selected = m_canvas->selectedEntities();
    if (selected.isEmpty()) {
        m_entityStack->setCurrentIndex(0);  // No selection page
    } else {
        const SketchEntity* ent = selected.first();
        // A conic authored by rho reads as what it is, not as "Spline":
        // the kind follows the rho (elliptical, parabolic, hyperbolic).
        const bool isConic = ent->type == SketchEntityType::Spline && ent->conicRho > 0.0;
        m_entityTypeLabel->setText(isConic
            ? tr("Conic arc, %1").arg(conicKindText(ent->conicRho))
            : entityTypeText(ent->type));   // one table, in the library

        m_entityIdLabel->setText(QString::number(ent->id));
        m_entityConstructionLabel->setText(ent->isConstruction ? tr("Yes") : tr("No"));

        // Coordinates of the primary point, labeled by the plane's axes; the
        // off-plane (normal) row shows only in 3D mode. See planeAxisLabels.
        const hobbycad::PlaneAxisLabels ax =
            hobbycad::planeAxisLabels(m_canvas->sketchPlane());
        const bool hasPt = !ent->points.empty();
        const bool is3D = m_canvas->sketchMode();
        const bool projected = ent->projectionSourceId >= 0;
        if (hasPt) {
            m_coordULabel->setText(QStringLiteral("%1:").arg(ax.u));
            m_coordVLabel->setText(QStringLiteral("%1:").arg(ax.v));
            m_coordWLabel->setText(QStringLiteral("%1:").arg(ax.normal));
            // A projection is driven by its source; do not let the panel edit it.
            m_coordEntityId = projected ? -1 : ent->id;
            // The point selector names each point for what it is (Start,
            // Major axis, ...), from the library. A conic's inner control
            // points are set by rho and the apex, so loadCoordSpinsFromPoint
            // dims their spins.
            const std::vector<sketch::FieldLabel> names = sketch::pointLabels(*ent);
            m_updatingUi = true;
            m_coordPointCombo->clear();
            for (const sketch::FieldLabel& name : names)
                m_coordPointCombo->addItem(propertyLabelText(name));
            m_coordPointCombo->setCurrentIndex(0);
            m_updatingUi = false;
            m_coordPointIndex = 0;
            loadCoordSpinsFromPoint(0);
        }
        m_entityForm->setRowVisible(m_coordPointCombo, hasPt && ent->points.size() > 1);
        m_entityForm->setRowVisible(m_coordUSpin, hasPt);
        m_entityForm->setRowVisible(m_coordVSpin, hasPt);
        m_entityForm->setRowVisible(m_coordWSpin, hasPt && is3D);
        m_coordUSpin->setEnabled(!projected);
        m_coordVSpin->setEnabled(!projected);
        m_coordWSpin->setEnabled(!projected);

        // Projection source: resolve a friendly label from the host's source
        // list; fall back to raw ids. Row hidden for ordinary geometry.
        if (projected) {
            QString src;
            for (const auto& psrc : m_canvas->availableProjectionSources())
                if (psrc.sketchId == ent->projectionSourceSketchId
                    && psrc.entityId == ent->projectionSourceId) { src = psrc.label; break; }
            if (src.isEmpty())
                src = tr("sketch %1, entity %2")
                          .arg(ent->projectionSourceSketchId).arg(ent->projectionSourceId);
            m_projectionValue->setText(
                tr("%1\n(reference: edit it in the source sketch)").arg(src));
        }
        m_entityForm->setRowVisible(m_projectionValue, projected);

        m_entityStack->setCurrentIndex(1);  // Entity page
    }

    // Transform section: present whenever something is selected.
    if (m_transformGroup) {
        m_transformGroup->setVisible(!selected.isEmpty());
        resetTransformForm();
    }
}

void SketchPropertiesWidget::onCoordChanged()
{
    if (m_updatingUi || !m_canvas) return;
    if (m_coordEntityId < 0 || m_coordPointIndex < 0) return;
    // The off-plane spin holds the current z when hidden (2D), so editing u/v
    // preserves the point's off-plane component.
    m_canvas->applyPointEdit(m_coordEntityId, m_coordPointIndex,
        hobbycad::Point3(m_coordUSpin->value(),
                         m_coordVSpin->value(),
                         m_coordWSpin->value()));
}

void SketchPropertiesWidget::loadCoordSpinsFromPoint(int index)
{
    if (!m_canvas) return;
    const auto selected = m_canvas->selectedEntities();
    if (selected.isEmpty()) return;
    const SketchEntity* ent = selected.first();
    if (!ent || index < 0 || index >= static_cast<int>(ent->points.size())) return;
    const auto& p = ent->points[index];
    m_updatingUi = true;
    m_coordUSpin->setValue(p.x);
    m_coordVSpin->setValue(p.y);
    m_coordWSpin->setValue(p.z);
    m_updatingUi = false;
    // A conic's two inner control points are derived from its rho and apex;
    // typing them would be undone by the next solve's re-authoring. Rho is
    // edited in the Conic section instead; the ends stay editable.
    const bool derived = ent->type == SketchEntityType::Spline && ent->conicRho > 0.0
                      && (index == 1 || index == 2);
    const bool editable = ent->projectionSourceId < 0 && !derived;
    m_coordUSpin->setEnabled(editable);
    m_coordVSpin->setEnabled(editable);
    m_coordWSpin->setEnabled(editable);
    const QString tip = derived
        ? tr("Set by rho and the apex. Edit rho in the Conic section; a handle "
             "edit in the Bezier anchor section makes this a plain Bezier.")
        : QString();
    m_coordUSpin->setToolTip(tip);
    m_coordVSpin->setToolTip(tip);
}

void SketchPropertiesWidget::onCoordPointChanged(int index)
{
    if (m_updatingUi || index < 0) return;
    m_coordPointIndex = index;   // subsequent coord edits target this point
    loadCoordSpinsFromPoint(index);
}

void SketchPropertiesWidget::onLabelAngleChanged(double degrees)
{
    if (m_updatingUi || !m_canvas) return;

    int constraintId = m_canvas->selectedConstraintId();
    if (constraintId < 0) return;

    SketchConstraint* c = m_canvas->constraintById(constraintId);
    if (!c) return;

    if ((c->type != ConstraintType::Radius && c->type != ConstraintType::Diameter)
        || c->entityIds.empty()) return;

    const SketchEntity* ent = m_canvas->entityById(c->entityIds[0]);
    if (!ent || ent->type != SketchEntityType::Circle || ent->points.empty()) return;

    double angleRad = degreesToRadians(degrees);
    c->labelAngle = angleRad;

    // Reposition the label at the new angle, keeping the current distance from center
    QPointF center = ent->points[0];
    QPointF oldLabel = c->labelPosition;
    QPointF offset = oldLabel - center;
    double labelDist = geometry::length(offset);
    if (labelDist < geometry::kDegenerateLen) labelDist = ent->radius / 2.0;
    c->labelPosition = geometry::polarPoint(center, labelDist, angleRad);

    m_canvas->update();
}

void SketchPropertiesWidget::onOpacityChanged(int percent)
{
    if (m_updatingUi) return;
    m_background.setOpacityPercent(percent);
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onPositionXChanged(double x)
{
    if (m_updatingUi) return;
    m_background.position.x = x;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onPositionYChanged(double y)
{
    if (m_updatingUi) return;
    m_background.position.y = y;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onWidthChanged(double w)
{
    if (m_updatingUi) return;

    if (m_background.lockAspectRatio) {
        // The lock holds the picture's OWN proportions (its pixel size), so
        // it cannot freeze a stretched shape from an unlocked moment.
        m_background.height = m_background.heightForWidthLocked(w);
        m_updatingUi = true;
        m_bgHeight->setValue(m_background.height);
        m_updatingUi = false;
    }
    m_background.width = w;
    refreshScaleReadout();
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onHeightChanged(double h)
{
    if (m_updatingUi) return;

    if (m_background.lockAspectRatio) {
        m_background.width = m_background.widthForHeightLocked(h);
        m_updatingUi = true;
        m_bgWidth->setValue(m_background.width);
        m_updatingUi = false;
    }
    m_background.height = h;
    refreshScaleReadout();
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onRotationChanged(double deg)
{
    if (m_updatingUi) return;

    // Use setRotation which normalizes to 0-360 range
    m_background.setRotation(deg);

    // Update spinbox to show normalized value
    m_updatingUi = true;
    m_bgRotation->setValue(m_background.rotation);
    m_updatingUi = false;

    emitBackgroundChanged();
}

void SketchPropertiesWidget::onScaleChanged(double mmPerPixel)
{
    if (m_updatingUi) return;

    // One scale for both axes: the size follows from the pixel dimensions.
    m_background.setMmPerPixel(mmPerPixel);

    m_updatingUi = true;
    m_bgWidth->setValue(m_background.width);
    m_bgHeight->setValue(m_background.height);
    m_updatingUi = false;
    refreshScaleReadout();

    emitBackgroundChanged();
}

// The Scale field and the line under it: the picture's scale spelled out so
// the person knows what a millimeter on the picture is. Two scales appear
// when the lock is off and the picture has been stretched.
void SketchPropertiesWidget::refreshScaleReadout()
{
    const bool wasUpdating = m_updatingUi;
    m_updatingUi = true;
    const int pw = m_background.originalPixelWidth, ph = m_background.originalPixelHeight;
    const double sx = m_background.mmPerPixelX(), sy = m_background.mmPerPixelY();
    if (pw <= 0 || ph <= 0) {
        m_bgScaleInfo->setText(tr("Pixel size unknown until the image loads."));
    } else if (m_background.hasUniformScale(1e-6)) {
        m_bgScaleFactor->setValue(sx);
        m_bgScaleInfo->setText(tr("%1 x %2 px; 1 mm = %3 px%4")
            .arg(pw).arg(ph).arg(sx > 0 ? 1.0 / sx : 0.0, 0, 'f', 2)
            .arg(m_background.calibrated ? tr(" (calibrated)") : QString()));
    } else {
        m_bgScaleFactor->setValue(sx);
        m_bgScaleInfo->setText(tr("%1 x %2 px; stretched: X %3 mm/px, Y %4 mm/px")
            .arg(pw).arg(ph).arg(sx, 0, 'f', 4).arg(sy, 0, 'f', 4));
    }
    m_updatingUi = wasUpdating;
}

void SketchPropertiesWidget::onLockAspectChanged(bool locked)
{
    if (m_updatingUi) return;
    m_background.lockAspectRatio = locked;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onGrayscaleChanged(bool grayscale)
{
    if (m_updatingUi) return;
    m_background.grayscale = grayscale;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onContrastChanged(double contrast)
{
    if (m_updatingUi) return;
    m_background.contrast = contrast;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onBrightnessChanged(double brightness)
{
    if (m_updatingUi) return;
    m_background.brightness = brightness;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onFlipHorizontal()
{
    m_background.flipHorizontal = !m_background.flipHorizontal;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onFlipVertical()
{
    m_background.flipVertical = !m_background.flipVertical;
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onRotate90CW()
{
    m_background.setRotation(m_background.rotation + 90.0);

    // Update the rotation spinbox
    m_updatingUi = true;
    m_bgRotation->setValue(m_background.rotation);
    m_updatingUi = false;

    emitBackgroundChanged();
}

void SketchPropertiesWidget::onRotate90CCW()
{
    m_background.setRotation(m_background.rotation - 90.0);

    // Update the rotation spinbox
    m_updatingUi = true;
    m_bgRotation->setValue(m_background.rotation);
    m_updatingUi = false;

    emitBackgroundChanged();
}

void SketchPropertiesWidget::onRotate180()
{
    m_background.setRotation(m_background.rotation + 180.0);

    // Update the rotation spinbox
    m_updatingUi = true;
    m_bgRotation->setValue(m_background.rotation);
    m_updatingUi = false;

    emitBackgroundChanged();
}

void SketchPropertiesWidget::emitBackgroundChanged()
{
    emit backgroundImageChanged(m_background);
}

void SketchPropertiesWidget::onBrowseForImage()
{
    // Placement is the user's, not the file's: they positioned, rotated and
    // adjusted the old image deliberately, and swapping the underlying file
    // is not a request to undo that. Opacity is deliberately NOT in this
    // list: the dialog offers an opacity control seeded from the current
    // value, so whatever comes back from it is an explicit choice.
    const Point2D oldPosition   = m_background.position;
    const double  oldRotation   = m_background.rotation;
    const bool    oldLockAspect = m_background.lockAspectRatio;
    const bool    oldGrayscale  = m_background.grayscale;
    const double  oldContrast   = m_background.contrast;
    const double  oldBrightness = m_background.brightness;
    const bool    hadImage      = m_background.enabled;

    BackgroundImageDialog dlg(this);
    dlg.setProjectDir(m_projectDir);
    if (hadImage) {
        dlg.setBackgroundImage(m_background);
    }
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    sketch::BackgroundImage picked = dlg.backgroundImage();
    if (!picked.enabled) {
        // accept() refuses to close without an image, so this guards a
        // future change rather than a path a user can reach today.
        QMessageBox::warning(this, tr("Load Failed"),
            tr("Failed to load the image file."));
        return;
    }

    if (hadImage) {
        picked.position        = oldPosition;
        picked.rotation        = oldRotation;
        picked.lockAspectRatio = oldLockAspect;
        picked.grayscale       = oldGrayscale;
        picked.contrast        = oldContrast;
        picked.brightness      = oldBrightness;
    }

    m_background = picked;
    updateBackgroundUi();
    emitBackgroundChanged();
}

void SketchPropertiesWidget::onEditPositionToggled(bool checked)
{
    emit backgroundEditModeRequested(checked);
}

void SketchPropertiesWidget::setBackgroundEditMode(bool enabled)
{
    // Update button state without triggering signal
    m_bgEditPositionButton->blockSignals(true);
    m_bgEditPositionButton->setChecked(enabled);
    m_bgEditPositionButton->blockSignals(false);
}

void SketchPropertiesWidget::onExportToProject()
{
    if (!m_background.enabled || m_projectDir.isEmpty()) {
        return;
    }

    // Get sketch name for filename generation
    QString sketchName = QStringLiteral("sketch");
    if (m_canvas) {
        // Could get sketch name from canvas or parent if available
    }

    sketch::BackgroundImage exported = sketch::exportBackgroundToProject(
        m_background, m_projectDir.toStdString(), sketchName.toStdString());

    if (exported.storage == sketch::BackgroundStorage::FilePath &&
        !exported.filePath.empty()) {
        m_background = exported;
        updateBackgroundUi();
        emitBackgroundChanged();

        QMessageBox::information(this, tr("Export Complete"),
            tr("Background image exported to:\n%1").arg(QString::fromStdString(exported.filePath)));
    } else {
        QMessageBox::warning(this, tr("Export Failed"),
            tr("Failed to export the background image to the project directory."));
    }
}


// ===========================================================================
//  Transform section: Fusion's Move/Copy, modeless, in the panel
// ===========================================================================

QString SketchPropertiesWidget::pointText(const QPointF& p)
{
    return QStringLiteral("(%1, %2)").arg(p.x(), 0, 'f', 3).arg(p.y(), 0, 'f', 3);
}

void SketchPropertiesWidget::setupBezierAnchorSection()
{
    m_bezierAnchorGroup = new QGroupBox(tr("Bezier Anchor"));
    auto* form = new QFormLayout(m_bezierAnchorGroup);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    m_baAngle = new QDoubleSpinBox;
    m_baAngle->setRange(0.0, 360.0); m_baAngle->setDecimals(2);
    m_baAngle->setWrapping(true); m_baAngle->setSuffix(QStringLiteral(" \xC2\xB0"));
    connect(m_baAngle, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onBezierAngleChanged);
    form->addRow(tr("Tangent angle:"), m_baAngle);

    m_baInLen = new QDoubleSpinBox;
    m_baInLen->setRange(0.0, 1.0e6); m_baInLen->setDecimals(3);
    connect(m_baInLen, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onBezierInLenChanged);
    form->addRow(tr("In handle length:"), m_baInLen);

    m_baOutLen = new QDoubleSpinBox;
    m_baOutLen->setRange(0.0, 1.0e6); m_baOutLen->setDecimals(3);
    connect(m_baOutLen, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onBezierOutLenChanged);
    form->addRow(tr("Out handle length:"), m_baOutLen);

    m_baWeight = new QDoubleSpinBox;
    m_baWeight->setRange(0.01, 1.0e4); m_baWeight->setDecimals(3); m_baWeight->setValue(1.0);
    connect(m_baWeight, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onBezierWeightChanged);
    form->addRow(tr("Weight (rational):"), m_baWeight);

    m_bezierAnchorGroup->setVisible(false);

    m_bezierLegGroup = new QGroupBox(tr("Bezier Leg"));
    auto* legForm = new QFormLayout(m_bezierLegGroup);
    m_blLength = new QDoubleSpinBox;
    m_blLength->setRange(0.0, 1.0e6); m_blLength->setDecimals(3);
    connect(m_blLength, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onBezierLegLengthChanged);
    legForm->addRow(tr("Leg length:"), m_blLength);
    m_bezierLegGroup->setVisible(false);
}

// =====================================================================
//  Pattern editor
// =====================================================================
//
//  Shown when the selection IS a Pattern group. Typed controls rather than
//  the tree's text cells: a count is a whole number, a spacing may be
//  negative on purpose, and direction and distance type are a fixed set
//  rather than something to spell.

void SketchPropertiesWidget::setupPatternSection()
{
    m_patternGroup = new QGroupBox(tr("Pattern"));
    // One direct child holding both pages: collapsing the section hides its
    // direct children, and the pages' own visibility says which kind shows.
    auto* outer = new QVBoxLayout(m_patternGroup);
    auto* body = new QWidget;
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(body);
    m_patRectPage = new QWidget;
    auto* form = new QFormLayout(m_patRectPage);
    m_patRectForm = form;
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    bodyLayout->addWidget(m_patRectPage);
    m_patKindPage = new QWidget;
    m_patKindForm = new QFormLayout(m_patKindPage);
    m_patKindForm->setContentsMargins(0, 0, 0, 0);
    m_patKindForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    bodyLayout->addWidget(m_patKindPage);
    m_patKindPage->setVisible(false);

    // The whole-pattern actions, for every kind. Restore is enabled only
    // while something is suppressed; Explode asks first (the canvas does).
    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    m_patRestoreAll = new QPushButton(tr("Restore All Instances"));
    m_patRestoreAll->setObjectName(QStringLiteral("patternRestoreAll"));
    m_patExplode = new QPushButton(tr("Explode Pattern..."));
    m_patExplode->setObjectName(QStringLiteral("patternExplode"));
    connect(m_patRestoreAll, &QPushButton::clicked, this, [this]() {
        if (m_canvas && m_patGroupId >= 0) m_canvas->restoreAllPatternInstances(m_patGroupId);
    });
    connect(m_patExplode, &QPushButton::clicked, this, [this]() {
        if (m_canvas && m_patGroupId >= 0) m_canvas->requestExplodePattern(m_patGroupId);
    });
    actions->addWidget(m_patRestoreAll);
    actions->addWidget(m_patExplode);
    bodyLayout->addLayout(actions);

    auto countSpin = [this]() {
        auto* sp = new QSpinBox;
        sp->setRange(1, 1000);
        sp->setKeyboardTracking(false);
        connect(sp, QOverload<int>::of(&QSpinBox::valueChanged),
                this, &SketchPropertiesWidget::onPatternNumberChanged);
        return sp;
    };
    // A spacing is deliberately allowed to be zero or negative: overlapping
    // instances are a person's choice, advisory rather than forbidden.
    auto spacingSpin = [this]() {
        auto* sp = new QDoubleSpinBox;
        sp->setRange(-1.0e6, 1.0e6);
        sp->setDecimals(3);
        sp->setKeyboardTracking(false);
        connect(sp, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this, &SketchPropertiesWidget::onPatternNumberChanged);
        return sp;
    };
    auto angleSpin = [this]() {
        auto* sp = new QDoubleSpinBox;
        sp->setRange(-360.0, 360.0);
        sp->setDecimals(2);
        sp->setSuffix(QStringLiteral(" \xC2\xB0"));
        sp->setKeyboardTracking(false);
        connect(sp, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this, &SketchPropertiesWidget::onPatternNumberChanged);
        return sp;
    };
    // The entries are the library's, the same the properties tree lists, so
    // the two surfaces cannot name a direction differently.
    auto choiceCombo = [this](const char* key) {
        auto* cb = new QComboBox;
        for (const sketch::FieldLabel& choice : sketch::choiceLabels(key))
            cb->addItem(propertyLabelText(choice));
        connect(cb, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &SketchPropertiesWidget::onPatternOptionChanged);
        return cb;
    };

    m_patCountX = countSpin();
    form->addRow(tr("Count across:"), m_patCountX);
    m_patSpacingX = spacingSpin();
    form->addRow(tr("Spacing across:"), m_patSpacingX);
    m_patTypeX = choiceCombo("distanceTypeX");
    form->addRow(tr("Across measures:"), m_patTypeX);
    m_patMarginX = spacingSpin();
    form->addRow(tr("Margin across:"), m_patMarginX);
    m_patDirX = choiceCombo("directionX");
    form->addRow(tr("Across runs:"), m_patDirX);

    m_patCountY = countSpin();
    form->addRow(tr("Count up:"), m_patCountY);
    m_patSpacingY = spacingSpin();
    form->addRow(tr("Spacing up:"), m_patSpacingY);
    m_patTypeY = choiceCombo("distanceTypeY");
    form->addRow(tr("Up measures:"), m_patTypeY);
    m_patMarginY = spacingSpin();
    form->addRow(tr("Margin up:"), m_patMarginY);
    m_patDirY = choiceCombo("directionY");
    form->addRow(tr("Up runs:"), m_patDirY);

    m_patAngle = angleSpin();
    m_patAngle->setToolTip(tr("The direction the first axis runs. The second stays "
                              "perpendicular to it."));
    form->addRow(tr("Pattern angle:"), m_patAngle);

    m_patInstanceAngle = angleSpin();
    m_patInstanceAngle->setToolTip(tr("Turns every instance in place, about the group "
                                      "pivot carried to its position. Where instances "
                                      "SIT is unaffected."));
    form->addRow(tr("Instance angle:"), m_patInstanceAngle);

    m_patternGroup->setVisible(false);
}

// Rows for every kind but the rectangular one, from the library's field list
// for the kind: the same list the properties tree reads, so the two surfaces
// cannot offer different fields. Rebuilt only when the group or its list
// changes (Tangent adds the Deformation row, for one), and the old controls
// go through deleteLater, since the edit that changed the list came from one
// of them.
void SketchPropertiesWidget::rebuildPatternKindRows(const sketch::Group& group)
{
    const std::vector<sketch::PropertyField> fields = sketch::patternFieldsFor(group);
    std::vector<std::string> keys;
    for (const sketch::PropertyField& f : fields) keys.push_back(f.key);
    if (group.id == m_patKindGroupId && keys == m_patKindKeys) return;
    m_patKindGroupId = group.id;
    m_patKindKeys = keys;

    while (m_patKindForm->rowCount() > 0) {
        const QFormLayout::TakeRowResult row = m_patKindForm->takeRow(0);
        for (QLayoutItem* item : {row.labelItem, row.fieldItem}) {
            if (!item) continue;
            if (QWidget* w = item->widget()) { w->hide(); w->deleteLater(); }
            delete item;
        }
    }

    const int gid = group.id;
    const sketch::PatternKind kind = group.patternKind;
    for (const sketch::PropertyField& field : fields) {
        const std::string key = field.key;
        QWidget* control = nullptr;
        switch (field.kind) {
        case sketch::FieldKind::Count: {
            auto* sp = new QSpinBox;
            sp->setRange(1, 1000);
            sp->setKeyboardTracking(false);
            connect(sp, QOverload<int>::of(&QSpinBox::valueChanged), this,
                    [this, gid, key](int v) {
                        if (m_updatingUi || !m_canvas) return;
                        if (!m_canvas->applyPatternEdit(gid, key, v)) updateForSelection();
                    });
            control = sp;
            break;
        }
        case sketch::FieldKind::Length:
        case sketch::FieldKind::Angle: {
            const bool angle = field.kind == sketch::FieldKind::Angle;
            auto* sp = new QDoubleSpinBox;
            sp->setRange(angle ? -360.0 : -1.0e6, angle ? 360.0 : 1.0e6);
            sp->setDecimals(angle ? 2 : 3);
            if (angle) sp->setSuffix(QStringLiteral(" \xC2\xB0"));
            sp->setKeyboardTracking(false);
            connect(sp, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                    [this, gid, key](double v) {
                        if (m_updatingUi || !m_canvas) return;
                        if (!m_canvas->applyPatternEdit(gid, key, v)) updateForSelection();
                    });
            control = sp;
            break;
        }
        case sketch::FieldKind::Flag: {
            auto* cb = new QCheckBox;
            connect(cb, &QCheckBox::toggled, this, [this, gid, key](bool on) {
                if (m_updatingUi || !m_canvas) return;
                if (!m_canvas->applyPatternOption(gid, key, on ? 1 : 0)) updateForSelection();
            });
            control = cb;
            break;
        }
        case sketch::FieldKind::Choice: {
            auto* combo = new QComboBox;
            const std::vector<sketch::FieldLabel> choices = sketch::choiceLabels(key, kind);
            for (const sketch::FieldLabel& choice : choices)
                combo->addItem(propertyLabelText(choice));
            const int available = static_cast<int>(choices.size());
            connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                    [this, gid, key, available](int index) {
                        if (m_updatingUi || !m_canvas) return;
                        // The extra "not available" entry is shown, never applied.
                        if (index < 0 || index >= available
                            || !m_canvas->applyPatternOption(gid, key, index))
                            updateForSelection();
                    });
            control = combo;
            break;
        }
        default:
            break;
        }
        if (control) m_patKindForm->addRow(propertyLabelText(field.label), control);
    }
}

void SketchPropertiesWidget::fillPatternKindRows(const sketch::Group& group)
{
    const std::vector<sketch::PropertyField> fields = sketch::patternFieldsFor(group);
    const bool wasUpdating = m_updatingUi;
    m_updatingUi = true;      // setValue must not read as an edit
    int row = 0;
    for (const sketch::PropertyField& field : fields) {
        // The same test rebuildPatternKindRows() makes: a kind with no
        // control was given no row, so it takes no row here.
        if (field.kind != sketch::FieldKind::Count && field.kind != sketch::FieldKind::Length
            && field.kind != sketch::FieldKind::Angle && field.kind != sketch::FieldKind::Flag
            && field.kind != sketch::FieldKind::Choice)
            continue;
        if (row >= m_patKindForm->rowCount()) break;
        QLayoutItem* item = m_patKindForm->itemAt(row, QFormLayout::FieldRole);
        QWidget* w = item ? item->widget() : nullptr;
        const double value = sketch::patternFieldNumberFor(group, field);
        if (auto* sp = qobject_cast<QSpinBox*>(w)) {
            sp->setValue(static_cast<int>(value));
        } else if (auto* dsp = qobject_cast<QDoubleSpinBox*>(w)) {
            dsp->setValue(value);
        } else if (auto* cb = qobject_cast<QCheckBox*>(w)) {
            cb->setChecked(value != 0.0);
        } else if (auto* combo = qobject_cast<QComboBox*>(w)) {
            const int available = static_cast<int>(
                sketch::choiceLabels(field.key, group.patternKind).size());
            while (combo->count() > available) combo->removeItem(combo->count() - 1);
            int current = static_cast<int>(value);
            if (current < 0) {
                // A method the file names but nobody registered: shown, kept,
                // and not offered.
                combo->addItem(tr("%1 (not available)")
                                   .arg(QString::fromStdString(
                                       sketch::patternDeformationKey(group))));
                current = combo->count() - 1;
            }
            combo->setCurrentIndex(current);
        }
        ++row;
    }
    m_updatingUi = wasUpdating;
}

void SketchPropertiesWidget::onPatternNumberChanged()
{
    if (m_updatingUi || !m_canvas || m_patGroupId < 0) return;
    auto* sender = qobject_cast<QWidget*>(QObject::sender());
    std::string property;
    double value = 0.0;
    if (sender == m_patCountX)      { property = "countX"; value = m_patCountX->value(); }
    else if (sender == m_patCountY) { property = "countY"; value = m_patCountY->value(); }
    else if (sender == m_patSpacingX) { property = "distanceX"; value = m_patSpacingX->value(); }
    else if (sender == m_patSpacingY) { property = "distanceY"; value = m_patSpacingY->value(); }
    else if (sender == m_patMarginX) { property = "marginX"; value = m_patMarginX->value(); }
    else if (sender == m_patMarginY) { property = "marginY"; value = m_patMarginY->value(); }
    else if (sender == m_patAngle)  { property = "angle"; value = m_patAngle->value(); }
    else if (sender == m_patInstanceAngle) {
        property = "instanceAngle"; value = m_patInstanceAngle->value();
    } else {
        return;
    }
    // A refusal (an extent axis left with one instance) leaves the pattern
    // as it was; put the control back rather than let it disagree.
    if (!m_canvas->applyPatternEdit(m_patGroupId, property, value)) updateForSelection();
}

void SketchPropertiesWidget::onPatternOptionChanged()
{
    if (m_updatingUi || !m_canvas || m_patGroupId < 0) return;
    auto* sender = qobject_cast<QWidget*>(QObject::sender());
    std::string option;
    int value = 0;
    if (sender == m_patDirX)       { option = "directionX"; value = m_patDirX->currentIndex(); }
    else if (sender == m_patDirY)  { option = "directionY"; value = m_patDirY->currentIndex(); }
    else if (sender == m_patTypeX) { option = "distanceTypeX"; value = m_patTypeX->currentIndex(); }
    else if (sender == m_patTypeY) { option = "distanceTypeY"; value = m_patTypeY->currentIndex(); }
    else return;
    if (!m_canvas->applyPatternOption(m_patGroupId, option, value)) updateForSelection();
}

void SketchPropertiesWidget::setupEllipseSection()
{
    m_ellipseGroup = new QGroupBox(tr("Ellipse"));
    auto* form = new QFormLayout(m_ellipseGroup);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    m_ellMajor = new QDoubleSpinBox;
    m_ellMajor->setRange(0.001, 1.0e6); m_ellMajor->setDecimals(3);
    m_ellMajor->setKeyboardTracking(false);
    connect(m_ellMajor, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onEllipseMajorChanged);
    form->addRow(tr("Major radius:"), m_ellMajor);

    m_ellMinor = new QDoubleSpinBox;
    m_ellMinor->setRange(0.001, 1.0e6); m_ellMinor->setDecimals(3);
    m_ellMinor->setKeyboardTracking(false);
    connect(m_ellMinor, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onEllipseMinorChanged);
    form->addRow(tr("Minor radius:"), m_ellMinor);

    m_ellRotation = new QDoubleSpinBox;
    m_ellRotation->setRange(0.0, 360.0); m_ellRotation->setDecimals(2);
    m_ellRotation->setWrapping(true);
    m_ellRotation->setSuffix(QStringLiteral(" \xC2\xB0"));
    m_ellRotation->setKeyboardTracking(false);
    connect(m_ellRotation, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onEllipseRotationChanged);
    form->addRow(tr("Rotation:"), m_ellRotation);

    // An elliptical arc is the same entity with a sweep under a full turn,
    // so it is a checkbox here rather than a different kind of object.
    m_ellArcCheck = new QCheckBox(tr("Elliptical arc"));
    connect(m_ellArcCheck, &QCheckBox::toggled,
            this, &SketchPropertiesWidget::onEllipseArcToggled);
    form->addRow(QString(), m_ellArcCheck);

    m_ellStart = new QDoubleSpinBox;
    m_ellStart->setRange(-360.0, 360.0); m_ellStart->setDecimals(2);
    m_ellStart->setSuffix(QStringLiteral(" \xC2\xB0"));
    m_ellStart->setKeyboardTracking(false);
    connect(m_ellStart, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onEllipseStartChanged);
    form->addRow(tr("Arc start:"), m_ellStart);

    m_ellSweep = new QDoubleSpinBox;
    m_ellSweep->setRange(-360.0, 360.0); m_ellSweep->setDecimals(2);
    m_ellSweep->setSuffix(QStringLiteral(" \xC2\xB0"));
    m_ellSweep->setKeyboardTracking(false);
    connect(m_ellSweep, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onEllipseSweepChanged);
    form->addRow(tr("Arc sweep:"), m_ellSweep);

    // FreeCAD's "Toggle Internal Geometry": draw the axis points and lines
    // so they can be grabbed and dimensioned. The default is the Sketch
    // Options "Ellipse axes" toggle (off); this overrides it for one ellipse.
    m_ellShowAxes = new QCheckBox(tr("Show axes"));
    m_ellShowAxes->setToolTip(tr("Draw this ellipse's major and minor axis points and "
                                 "lines so they can be dragged and dimensioned. "
                                 "Overrides the Sketch Options default for this ellipse."));
    connect(m_ellShowAxes, &QCheckBox::toggled,
            this, &SketchPropertiesWidget::onEllipseShowAxesToggled);
    form->addRow(QString(), m_ellShowAxes);

    m_ellipseGroup->setVisible(false);
}

void SketchPropertiesWidget::onEllipseMajorChanged(double v)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    m_canvas->applyEllipseAxisEdit(m_ellEntityId,
                                   SketchCanvas::EllipseField::Major, v);
}
void SketchPropertiesWidget::onEllipseMinorChanged(double v)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    m_canvas->applyEllipseAxisEdit(m_ellEntityId,
                                   SketchCanvas::EllipseField::Minor, v);
}
void SketchPropertiesWidget::onEllipseRotationChanged(double deg)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    m_canvas->applyEllipseAxisEdit(m_ellEntityId,
                                   SketchCanvas::EllipseField::Rotation, deg);
}
void SketchPropertiesWidget::onEllipseArcToggled(bool on)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    // Off restores a whole ellipse. On starts from whatever partial sweep
    // the entity already had, or a quarter turn if it had none.
    double sweep = 360.0;
    if (on) {
        const double cur = m_ellSweep->value();
        const bool partial = geometry::isPositiveAngleDeg(std::fabs(cur))
                          && std::fabs(cur) < 360.0 - geometry::kAngleEpsDeg;
        sweep = partial ? cur : 90.0;
    }
    m_canvas->applyEllipseAxisEdit(m_ellEntityId,
                                   SketchCanvas::EllipseField::ArcSweep, sweep);
}
void SketchPropertiesWidget::onEllipseStartChanged(double deg)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    m_canvas->applyEllipseAxisEdit(m_ellEntityId,
                                   SketchCanvas::EllipseField::ArcStart, deg);
}
void SketchPropertiesWidget::onEllipseSweepChanged(double deg)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    m_canvas->applyEllipseAxisEdit(m_ellEntityId,
                                   SketchCanvas::EllipseField::ArcSweep, deg);
}
void SketchPropertiesWidget::onEllipseShowAxesToggled(bool on)
{
    if (m_updatingUi || !m_canvas || m_ellEntityId < 0) return;
    m_canvas->setEllipseAxesShown(m_ellEntityId, on);   // display only, no undo entry
}

void SketchPropertiesWidget::setupConicSection()
{
    m_conicGroup = new QGroupBox(tr("Conic"));
    auto* form = new QFormLayout(m_conicGroup);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    // Rho is the conic's one stored property (Fusion's rhoValue): where the
    // shoulder sits between the chord's midpoint (0) and the apex (1). The
    // range is the tool's own; the open ends are not curves.
    m_conicRho = new QDoubleSpinBox;
    m_conicRho->setRange(0.02, 0.98); m_conicRho->setDecimals(3);
    m_conicRho->setSingleStep(0.01);
    m_conicRho->setKeyboardTracking(false);
    m_conicRho->setToolTip(tr("0.5 is a parabola; less is an elliptical arc, more a "
                              "hyperbola. The ends, their tangents and the apex stay."));
    connect(m_conicRho, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &SketchPropertiesWidget::onConicRhoChanged);
    form->addRow(tr("Rho:"), m_conicRho);

    m_conicKind = new QLabel;
    form->addRow(tr("Kind:"), m_conicKind);

    // The apex is where the two end tangents meet. It is not a stored point
    // (the inner control points are), so it is a readout: it moves when an
    // end or a handle is dragged on the canvas.
    m_conicApex = new QLabel;
    m_conicApex->setToolTip(tr("Where the end tangents meet. Not a stored point: drag an "
                               "end or a handle on the canvas to move it."));
    form->addRow(tr("Apex:"), m_conicApex);

    m_conicGroup->setVisible(false);
}

QString SketchPropertiesWidget::conicKindText(double rho) const
{
    // The library names the kind in English (the CLI's word); the panel
    // translates it. Literal tr() calls so lupdate sees the three words.
    const std::string kind = sketch::conicKindName(rho);
    if (kind == "parabolic")  return tr("parabolic");
    if (kind == "hyperbolic") return tr("hyperbolic");
    return tr("elliptical");
}

void SketchPropertiesWidget::refreshConicReadout(const SketchEntity& conic)
{
    m_conicKind->setText(conicKindText(conic.conicRho));
    hobbycad::Point2D apex;
    m_conicApex->setText(sketch::conicApex(conic, apex)
        ? pointText(QPointF(apex.x, apex.y)) : tr("(none: the end tangents are parallel)"));
}

void SketchPropertiesWidget::onConicRhoChanged(double rho)
{
    if (m_updatingUi || !m_canvas || m_conicId < 0) return;
    if (!m_canvas->applyConicRho(m_conicId, rho)) return;
    if (const SketchEntity* e = m_canvas->entityById(m_conicId)) {
        refreshConicReadout(*e);
        // The derived handles moved; the coordinate readout follows.
        if (m_coordPointIndex >= 0) loadCoordSpinsFromPoint(m_coordPointIndex);
    }
}

void SketchPropertiesWidget::onBezierAngleChanged(double deg)
{
    if (m_updatingUi || !m_canvas || m_baSplineId < 0) return;
    m_canvas->setBezierAnchorAngle(m_baSplineId, m_baAnchorIdx, deg);
}
void SketchPropertiesWidget::onBezierInLenChanged(double len)
{
    if (m_updatingUi || !m_canvas || m_baSplineId < 0) return;
    m_canvas->setBezierAnchorHandleLen(m_baSplineId, m_baAnchorIdx, /*out=*/false, len);
}
void SketchPropertiesWidget::onBezierOutLenChanged(double len)
{
    if (m_updatingUi || !m_canvas || m_baSplineId < 0) return;
    m_canvas->setBezierAnchorHandleLen(m_baSplineId, m_baAnchorIdx, /*out=*/true, len);
}
void SketchPropertiesWidget::onBezierWeightChanged(double w)
{
    if (m_updatingUi || !m_canvas || m_baSplineId < 0) return;
    m_canvas->setBezierAnchorWeight(m_baSplineId, m_baAnchorIdx, w);
}

void SketchPropertiesWidget::onBezierLegLengthChanged(double len)
{
    if (m_updatingUi || !m_canvas || m_blSplineId < 0) return;
    m_canvas->setBezierLegLength(m_blSplineId, m_blI0, m_blI1, len);
}

void SketchPropertiesWidget::setupTransformSection()
{
    m_transformGroup = new QGroupBox(tr("Transform"));
    m_transformGroup->setCheckable(true);     // the checkbox is the collapse
    m_transformGroup->setChecked(false);
    auto* outer = new QVBoxLayout(m_transformGroup);
    m_transformMargins = outer->contentsMargins();
    outer->setContentsMargins(QMargins());   // starts collapsed: header row only
    m_transformBody = new QWidget;
    m_transformBody->setVisible(false);
    outer->addWidget(m_transformBody);
    auto* form = new QFormLayout(m_transformBody);
    form->setContentsMargins(0, 0, 0, 0);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    auto spin = [this](double lo, double hi, int dp, double val, const QString& suffix) {
        auto* sb = new QDoubleSpinBox; sb->setRange(lo, hi); sb->setDecimals(dp); sb->setValue(val);
        if (!suffix.isEmpty()) sb->setSuffix(suffix);
        sb->setKeyboardTracking(false);
        connect(sb, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &SketchPropertiesWidget::onTransformFieldChanged);
        return sb;
    };
    auto row = [&](QList<QWidget*>& bucket, const QString& label, QWidget* w) {
        auto* l = new QLabel(label);
        form->addRow(l, w);
        bucket << l << w;
    };
    auto pair = [&](QWidget* a, QWidget* b) {
        auto* box = new QWidget; auto* hl = new QHBoxLayout(box); hl->setContentsMargins(0, 0, 0, 0);
        hl->addWidget(a); hl->addWidget(b, 1); return box;
    };
    auto muted = [](QLabel* l) { l->setStyleSheet("QLabel { color: #666; font-style: italic; }"); l->setText(QObject::tr("Not set")); return l; };

    m_moveType = new QComboBox;
    m_moveType->addItems({tr("Translate"), tr("Rotate"), tr("Scale"), tr("Mirror"),
                          tr("Point to point"), tr("Point to position"), tr("Free move")});
    form->addRow(tr("Move type:"), m_moveType);
    connect(m_moveType, qOverload<int>(&QComboBox::currentIndexChanged), this, &SketchPropertiesWidget::onMoveTypeChanged);

    // Translate
    m_txDx = spin(-10000, 10000, 3, 0, QStringLiteral(" mm")); m_txDy = spin(-10000, 10000, 3, 0, QStringLiteral(" mm"));
    row(m_rowsTranslate, tr("X distance:"), m_txDx); row(m_rowsTranslate, tr("Y distance:"), m_txDy);
    // Rotate
    m_rotAngle = spin(-360, 360, 2, 0, QStringLiteral("°"));
    row(m_rowsRotate, tr("Angle:"), m_rotAngle);
    // Scale
    m_scaleFactor = spin(0.001, 1000, 4, 1.0, QString());
    row(m_rowsScale, tr("Factor:"), m_scaleFactor);
    // Mirror
    m_mirrorAxis = new QComboBox;
    m_mirrorAxis->addItems({tr("Horizontal axis through pivot"), tr("Vertical axis through pivot"), tr("Picked line")});
    connect(m_mirrorAxis, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updateTransformRows(); onTransformFieldChanged(); });
    row(m_rowsMirror, tr("Axis:"), m_mirrorAxis);
    m_pickMirrorA = new QPushButton(tr("Pick line point A")); m_pickMirrorA->setCheckable(true);
    m_pickMirrorB = new QPushButton(tr("Pick line point B")); m_pickMirrorB->setCheckable(true);
    m_mirrorALabel = muted(new QLabel); m_mirrorBLabel = muted(new QLabel);
    row(m_rowsMirrorLine, tr("Line A:"), pair(m_pickMirrorA, m_mirrorALabel));
    row(m_rowsMirrorLine, tr("Line B:"), pair(m_pickMirrorB, m_mirrorBLabel));
    connect(m_pickMirrorA, &QPushButton::clicked, this, [this] { onPickButtonClicked(int(SketchCanvas::TransformPick::MirrorA)); });
    connect(m_pickMirrorB, &QPushButton::clicked, this, [this] { onPickButtonClicked(int(SketchCanvas::TransformPick::MirrorB)); });
    // Point to point
    m_pickFrom = new QPushButton(tr("Pick from point")); m_pickFrom->setCheckable(true);
    m_pickTo = new QPushButton(tr("Pick to point")); m_pickTo->setCheckable(true);
    m_fromLabel = muted(new QLabel); m_toLabel = muted(new QLabel); m_deltaLabel = new QLabel(QStringLiteral("—"));
    row(m_rowsP2P, tr("From:"), pair(m_pickFrom, m_fromLabel));
    row(m_rowsP2P, tr("To:"), pair(m_pickTo, m_toLabel));
    row(m_rowsP2P, tr("Δ (x, y):"), m_deltaLabel);
    connect(m_pickFrom, &QPushButton::clicked, this, [this] { onPickButtonClicked(int(SketchCanvas::TransformPick::FromPoint)); });
    connect(m_pickTo, &QPushButton::clicked, this, [this] { onPickButtonClicked(int(SketchCanvas::TransformPick::ToPoint)); });
    // Point to position
    m_pickPoint = new QPushButton(tr("Pick point on selection")); m_pickPoint->setCheckable(true);
    m_pickedLabel = muted(new QLabel);
    m_targetX = spin(-100000, 100000, 3, 0, QStringLiteral(" mm")); m_targetY = spin(-100000, 100000, 3, 0, QStringLiteral(" mm"));
    row(m_rowsP2Pos, tr("Point:"), pair(m_pickPoint, m_pickedLabel));
    // Target: absolute by default, or an offset from a picked reference point
    // (the Absolute/Relative switch of Draft and QCAD, with the reference chosen on canvas).
    m_targetMode = new QComboBox;
    m_targetMode->addItems({tr("Absolute"), tr("Relative to reference")});
    connect(m_targetMode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { updateTransformRows(); onTransformFieldChanged(); });
    row(m_rowsP2Pos, tr("Target is:"), m_targetMode);
    m_pickRef = new QPushButton(tr("Pick reference")); m_pickRef->setCheckable(true);
    m_refLabel = muted(new QLabel);
    row(m_rowsP2PosRef, tr("Reference:"), pair(m_pickRef, m_refLabel));
    connect(m_pickRef, &QPushButton::clicked, this, [this] { onPickButtonClicked(int(SketchCanvas::TransformPick::ReferencePoint)); });
    m_targetXLabel = new QLabel(tr("Target X:")); m_targetYLabel = new QLabel(tr("Target Y:"));
    form->addRow(m_targetXLabel, m_targetX); form->addRow(m_targetYLabel, m_targetY);
    m_rowsP2Pos << m_targetXLabel << m_targetX << m_targetYLabel << m_targetY;
    connect(m_pickPoint, &QPushButton::clicked, this, [this] { onPickButtonClicked(int(SketchCanvas::TransformPick::PointOnSelection)); });
    // Free move
    m_fmDx = spin(-10000, 10000, 3, 0, QStringLiteral(" mm")); m_fmDy = spin(-10000, 10000, 3, 0, QStringLiteral(" mm"));
    m_fmAngle = spin(-360, 360, 2, 0, QStringLiteral("°"));
    m_fmHint = new QLabel(tr("Drag the selection to move it; drag the ring to turn it about the star. Ctrl = axis lock / 15° steps."));
    m_fmHint->setWordWrap(true); m_fmHint->setStyleSheet("QLabel { color: #666; }");
    row(m_rowsFreeMove, tr("dx:"), m_fmDx); row(m_rowsFreeMove, tr("dy:"), m_fmDy); row(m_rowsFreeMove, tr("Angle:"), m_fmAngle);
    form->addRow(m_fmHint); m_rowsFreeMove << m_fmHint;
    for (auto* sb : {m_fmDx, m_fmDy, m_fmAngle}) {
        disconnect(sb, nullptr, this, nullptr);
        connect(sb, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) {
            if (m_updatingUi || !m_canvas) return;
            m_canvas->setFreeMove(QPointF(m_fmDx->value(), m_fmDy->value()), m_fmAngle->value());
            onTransformFieldChanged();
        });
    }
    // Pivot
    m_pivotX = spin(-100000, 100000, 3, 0, QStringLiteral(" mm")); m_pivotY = spin(-100000, 100000, 3, 0, QStringLiteral(" mm"));
    for (auto* sb : {m_pivotX, m_pivotY}) { disconnect(sb, nullptr, this, nullptr); connect(sb, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &SketchPropertiesWidget::onPivotFieldChanged); }
    m_setPivotBtn = new QPushButton(tr("Set pivot")); m_setPivotBtn->setCheckable(true);
    m_centerPivotBtn = new QPushButton(tr("Center"));
    m_pivotSourceLabel = new QLabel; m_pivotSourceLabel->setStyleSheet("QLabel { color: #666; font-style: italic; }");
    row(m_rowsPivot, tr("Pivot X:"), m_pivotX); row(m_rowsPivot, tr("Pivot Y:"), m_pivotY);
    row(m_rowsPivot, QString(), pair(m_setPivotBtn, m_centerPivotBtn));
    row(m_rowsPivot, tr("Pivot is:"), m_pivotSourceLabel);
    connect(m_setPivotBtn, &QPushButton::clicked, this, &SketchPropertiesWidget::onSetPivotClicked);
    connect(m_centerPivotBtn, &QPushButton::clicked, this, &SketchPropertiesWidget::onCenterPivotClicked);
    // Copy / Apply / status
    m_createCopy = new QCheckBox(tr("Create copy"));
    connect(m_createCopy, &QCheckBox::toggled, this, &SketchPropertiesWidget::onTransformFieldChanged);
    m_applyBtn = new QPushButton(tr("Apply"));
    m_applyBtn->setDefault(true);
    connect(m_applyBtn, &QPushButton::clicked, this, &SketchPropertiesWidget::applyTransform);
    form->addRow(m_createCopy, m_applyBtn);
    m_transformStatus = new QLabel; m_transformStatus->setWordWrap(true);
    m_transformStatus->setMinimumHeight(2 * m_transformStatus->fontMetrics().height() + 4);   // no row jumping
    form->addRow(m_transformStatus);

    // Enter anywhere in the section applies (spin boxes commit their edit first).
    for (auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* sc = new QShortcut(QKeySequence(key), m_transformGroup);
        sc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(sc, &QShortcut::activated, this, &SketchPropertiesWidget::applyTransform);
    }

    connect(m_transformGroup, &QGroupBox::toggled, this, &SketchPropertiesWidget::onTransformToggled);
    m_transformGroup->setVisible(false);
    updateTransformRows();
}

void SketchPropertiesWidget::updateTransformRows()
{
    using Row = sketch::TransformFormRow;
    const sketch::TransformForm form = transformForm();
    const bool wholeGroup = m_canvas && m_canvas->selectedWholeGroupId() >= 0;
    const auto show = [&form, wholeGroup](const QList<QWidget*>& ws, Row row) {
        const bool on = form.shows(row, wholeGroup);
        for (auto* w : ws) w->setVisible(on);
    };
    show(m_rowsTranslate, Row::Translate);
    show(m_rowsRotate, Row::Rotate);
    show(m_rowsScale, Row::Scale);
    show(m_rowsMirror, Row::Mirror);
    show(m_rowsMirrorLine, Row::MirrorLine);
    show(m_rowsP2P, Row::PointToPoint);
    show(m_rowsP2Pos, Row::PointToPosition);
    show(m_rowsP2PosRef, Row::Reference);
    m_targetXLabel->setText(form.relativeTarget ? tr("Offset X:") : tr("Target X:"));
    m_targetYLabel->setText(form.relativeTarget ? tr("Offset Y:") : tr("Target Y:"));
    show(m_rowsFreeMove, Row::FreeMove);
    show(m_rowsPivot, Row::Pivot);
    if (m_canvas) m_canvas->setTransformGlyph(m_transformGroup->isChecked() && m_transformGroup->isVisible(),
                                             form.turns());
}

sketch::TransformForm SketchPropertiesWidget::transformForm() const
{
    sketch::TransformForm f = m_form;
    // The combo boxes list the library's enumerators in order.
    f.type = static_cast<sketch::MoveType>(m_moveType->currentIndex());
    f.mirrorAxis = static_cast<sketch::MirrorAxis>(m_mirrorAxis->currentIndex());
    f.relativeTarget = m_targetMode->currentIndex() == 1;
    f.translate = {m_txDx->value(), m_txDy->value()};
    f.angle = m_rotAngle->value();
    f.factor = m_scaleFactor->value();
    f.target = {m_targetX->value(), m_targetY->value()};
    f.freeMove = {m_fmDx->value(), m_fmDy->value()};
    f.freeMoveAngle = m_fmAngle->value();
    f.pivot = {m_pivotX->value(), m_pivotY->value()};
    f.copy = m_createCopy->isChecked();
    return f;
}

void SketchPropertiesWidget::resetTransformForm()
{
    if (!m_canvas) return;
    m_updatingUi = true;
    m_txDx->setValue(0); m_txDy->setValue(0); m_rotAngle->setValue(0); m_scaleFactor->setValue(1.0);
    m_fmDx->setValue(0); m_fmDy->setValue(0); m_fmAngle->setValue(0);
    for (auto* l : {m_fromLabel, m_toLabel, m_pickedLabel, m_mirrorALabel, m_mirrorBLabel, m_refLabel}) l->setText(tr("Not set"));
    m_targetMode->setCurrentIndex(0);
    m_deltaLabel->setText(QStringLiteral("—"));
    for (auto* b : {m_pickFrom, m_pickTo, m_pickPoint, m_pickMirrorA, m_pickMirrorB, m_pickRef, m_setPivotBtn}) b->setChecked(false);
    const QPointF pv = m_canvas->transformPivot();
    m_form.reset(pv);
    m_pivotX->setValue(pv.x()); m_pivotY->setValue(pv.y());
    const int gid = m_canvas->selectedWholeGroupId();
    m_pivotSourceLabel->setText(gid < 0 ? tr("transient (no group)")
                                : m_canvas->transformPivotStored() ? tr("stored on the group") : tr("geometric center"));
    m_transformStatus->clear();
    m_updatingUi = false;
    updateTransformRows();
    if (m_transformGroup->isChecked() && transformForm().type == sketch::MoveType::FreeMove)
        m_canvas->beginTransformPick(SketchCanvas::TransformPick::FreeMove);
}

void SketchPropertiesWidget::onTransformToggled(bool on)
{
    m_transformBody->setVisible(on);
    // Collapsed, the margins go too, so only the header row remains.
    m_transformGroup->layout()->setContentsMargins(on ? m_transformMargins : QMargins());
    if (!on && m_canvas) { m_canvas->cancelTransformPick(); m_canvas->clearTransformPreview(); }
    updateTransformRows();
    if (on) resetTransformForm();
}

void SketchPropertiesWidget::onMoveTypeChanged(int)
{
    if (m_canvas) { m_canvas->cancelTransformPick(); m_canvas->clearTransformPreview(); }
    resetTransformForm();
}

bool SketchPropertiesWidget::currentTransformParams(sketch::GroupTransformParams& p, QString* whyNot) const
{
    const sketch::TransformFormNeed need = transformForm().params(p);
    if (need == sketch::TransformFormNeed::None) return true;
    if (whyNot) {
        *whyNot = QCoreApplication::translate("hobbycad::SketchPropertiesWidget",
                                              sketch::transformFormNeedText(need));
    }
    return false;
}

void SketchPropertiesWidget::showTransformStatus(const QString& text, bool isError)
{
    m_transformStatus->setStyleSheet(isError ? "QLabel { color: #b00020; }" : "QLabel { color: #666; }");
    m_transformStatus->setText(text);
}

void SketchPropertiesWidget::refreshTransformPreview()
{
    if (!m_canvas || m_updatingUi || !m_transformGroup->isChecked()) return;
    sketch::GroupTransformParams p; QString why;
    if (!currentTransformParams(p, &why)) { m_canvas->clearTransformPreview(); showTransformStatus(why, false); return; }
    const auto res = m_canvas->previewTransform(p, m_createCopy->isChecked());
    if (!res.applied) { showTransformStatus(tr("Not possible: %1.").arg(QString::fromStdString(res.refusal)), true); return; }
    QStringList notes; for (const auto& n : res.notes) notes << QString::fromStdString(n);
    showTransformStatus(notes.isEmpty() ? tr("Preview shown; Apply to commit.") : notes.join(QLatin1Char('\n')), false);
}

void SketchPropertiesWidget::onTransformFieldChanged() { refreshTransformPreview(); }

void SketchPropertiesWidget::onPivotFieldChanged()
{
    if (m_updatingUi || !m_canvas) return;
    m_canvas->setTransformPivot(QPointF(m_pivotX->value(), m_pivotY->value()));
    refreshTransformPreview();
}

void SketchPropertiesWidget::onSetPivotClicked(bool checked)
{
    if (!m_canvas) return;
    if (checked) m_canvas->beginTransformPick(SketchCanvas::TransformPick::Pivot);
    else m_canvas->cancelTransformPick();
}

void SketchPropertiesWidget::onCenterPivotClicked()
{
    if (!m_canvas) return;
    const int gid = m_canvas->selectedWholeGroupId();
    if (gid >= 0 && !m_canvas->hasTransformPreview())
        m_canvas->setGroupPivot(gid, std::nullopt);      // standalone edit: its own undo step
    else
        m_canvas->resetTransformPivotToCenter();          // part of the transform being composed
    refreshTransformPreview();
}

void SketchPropertiesWidget::onPickButtonClicked(int pick)
{
    if (!m_canvas) return;
    for (auto* b : {m_pickFrom, m_pickTo, m_pickPoint, m_pickMirrorA, m_pickMirrorB, m_pickRef, m_setPivotBtn}) b->setChecked(false);
    switch (static_cast<SketchCanvas::TransformPick>(pick)) {
    case SketchCanvas::TransformPick::FromPoint: m_pickFrom->setChecked(true); break;
    case SketchCanvas::TransformPick::ToPoint: m_pickTo->setChecked(true); break;
    case SketchCanvas::TransformPick::PointOnSelection: m_pickPoint->setChecked(true); break;
    case SketchCanvas::TransformPick::MirrorA: m_pickMirrorA->setChecked(true); break;
    case SketchCanvas::TransformPick::MirrorB: m_pickMirrorB->setChecked(true); break;
    case SketchCanvas::TransformPick::ReferencePoint: m_pickRef->setChecked(true); break;
    default: break;
    }
    m_canvas->beginTransformPick(static_cast<SketchCanvas::TransformPick>(pick));
}

void SketchPropertiesWidget::onCanvasPivotChanged(const QPointF& world, bool stored)
{
    m_updatingUi = true;
    m_pivotX->setValue(world.x()); m_pivotY->setValue(world.y());
    const int gid = m_canvas ? m_canvas->selectedWholeGroupId() : -1;
    m_pivotSourceLabel->setText(gid < 0 ? tr("transient (no group)") : stored ? tr("stored on the group") : tr("geometric center (stored at Apply if you move it)"));
    m_updatingUi = false;
    if (m_canvas && m_canvas->hasTransformPreview()) refreshTransformPreview();
}

void SketchPropertiesWidget::onCanvasPickCompleted(int pick, const QPointF& world)
{
    using P = SketchCanvas::TransformPick;
    using T = sketch::TransformPoint;
    struct PickRow { P pick; T point; QPushButton* button; QLabel* label; };
    const PickRow rows[] = {
        {P::FromPoint, T::From, m_pickFrom, m_fromLabel},
        {P::ToPoint, T::To, m_pickTo, m_toLabel},
        {P::PointOnSelection, T::OnSelection, m_pickPoint, m_pickedLabel},
        {P::MirrorA, T::MirrorA, m_pickMirrorA, m_mirrorALabel},
        {P::MirrorB, T::MirrorB, m_pickMirrorB, m_mirrorBLabel},
        {P::ReferencePoint, T::Reference, m_pickRef, m_refLabel},
    };
    const PickRow* done = nullptr;
    for (const PickRow& s : rows) {
        if (s.pick == static_cast<P>(pick)) done = &s;
    }
    if (!done) return;

    sketch::TransformForm form = transformForm();
    const std::optional<T> next = form.picked(done->point, world);
    m_form = form;
    done->button->setChecked(false);
    QString text = pointText(world);
    if (done->point == T::OnSelection) {
        bool onSel = false;
        for (const SketchEntity* e : m_canvas->selectedEntities())
            for (const auto& q : e->points) if (QLineF(QPointF(q.x, q.y), world).length() < geometry::kDegenerateLen) onSel = true;
        if (!onSel) text += tr(" (not on selection)");
    }
    done->label->setText(text);
    // Picking the point, or the reference, starts the target where the
    // point is now.
    m_updatingUi = true;
    m_targetX->setValue(form.target.x); m_targetY->setValue(form.target.y);
    m_updatingUi = false;
    if (next) {
        for (const PickRow& s : rows) {
            if (s.point != *next) continue;
            s.button->setChecked(true);
            m_canvas->beginTransformPick(s.pick);
        }
    }
    if (const auto step = form.step()) m_deltaLabel->setText(pointText(QPointF(*step)));
    refreshTransformPreview();
}

void SketchPropertiesWidget::onCanvasFreeMoveChanged(const QPointF& delta, double angleDeg)
{
    m_updatingUi = true;
    m_fmDx->setValue(delta.x()); m_fmDy->setValue(delta.y()); m_fmAngle->setValue(angleDeg);
    m_updatingUi = false;
    refreshTransformPreview();
}

void SketchPropertiesWidget::onCanvasTransformCanceled()
{
    for (auto* b : {m_pickFrom, m_pickTo, m_pickPoint, m_pickMirrorA, m_pickMirrorB, m_pickRef, m_setPivotBtn}) b->setChecked(false);
    m_updatingUi = true;
    m_fmDx->setValue(0); m_fmDy->setValue(0); m_fmAngle->setValue(0);
    m_updatingUi = false;
    showTransformStatus(tr("Canceled; selection kept."), false);
    if (m_canvas && m_transformGroup->isChecked()
        && transformForm().type == sketch::MoveType::FreeMove)
        m_canvas->beginTransformPick(SketchCanvas::TransformPick::FreeMove);
}

void SketchPropertiesWidget::onCanvasEntityModified(int)
{
    // Many modifications arrive per Apply; refresh the pivot rows once.
    if (m_entityModifiedQueued || !m_transformGroup || !m_transformGroup->isVisible()) return;
    m_entityModifiedQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_entityModifiedQueued = false;
        if (!m_canvas) return;
        m_updatingUi = true;
        const QPointF pv = m_canvas->transformPivot();
        m_pivotX->setValue(pv.x()); m_pivotY->setValue(pv.y());
        m_updatingUi = false;
    });
}

void SketchPropertiesWidget::onTransformSectionRequested(int transformType)
{
    if (auto* dock = qobject_cast<QDockWidget*>(parentWidget())) { dock->show(); dock->raise(); }
    m_transformGroup->setVisible(true);
    m_transformGroup->setChecked(true);
    m_updatingUi = true;
    const auto command = static_cast<sketch::TransformType>(transformType);
    const sketch::TransformForm opened = sketch::TransformForm::forCommand(command);
    m_moveType->setCurrentIndex(static_cast<int>(opened.type));
    // Only Move and Copy say whether a copy is made; the others keep the box.
    if (command == sketch::TransformType::Move || command == sketch::TransformType::Copy)
        m_createCopy->setChecked(opened.copy);
    m_updatingUi = false;
    resetTransformForm();
    QWidget* first = nullptr;
    switch (opened.type) {
    case sketch::MoveType::Translate: first = m_txDx; break;
    case sketch::MoveType::Rotate: first = m_rotAngle; break;
    case sketch::MoveType::Scale: first = m_scaleFactor; break;
    default: first = m_moveType; break;
    }
    if (first) { first->setFocus(); if (auto* sb = qobject_cast<QDoubleSpinBox*>(first)) sb->selectAll(); }
}

void SketchPropertiesWidget::applyTransform()
{
    if (!m_canvas || !m_transformGroup->isChecked() || !m_transformGroup->isVisible()) return;
    sketch::GroupTransformParams p; QString why;
    if (!currentTransformParams(p, &why)) { showTransformStatus(why, true); return; }
    const bool copy = m_createCopy->isChecked();
    const auto res = m_canvas->applyTransform(p, copy);
    if (!res.applied) { showTransformStatus(tr("Not applied: %1.").arg(QString::fromStdString(res.refusal)), true); return; }
    QStringList notes; for (const auto& n : res.notes) notes << QString::fromStdString(n);
    const sketch::MoveType type = transformForm().type;
    resetTransformForm();
    showTransformStatus(tr("Applied%1%2").arg(copy ? tr(" to a copy") : QString())
                            .arg(notes.isEmpty() ? QStringLiteral(".") : QStringLiteral(": ") + notes.join(QStringLiteral("; "))), false);
    if (type == sketch::MoveType::FreeMove)
        m_canvas->beginTransformPick(SketchCanvas::TransformPick::FreeMove);
}

}  // namespace hobbycad
