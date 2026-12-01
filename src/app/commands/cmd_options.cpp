// Aseprite
// Copyright (C) 2001-2016  David Capello
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License version 2 as
// published by the Free Software Foundation.

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "app/app.h"
#include "app/modules/i18n.h"
#include "app/commands/command.h"
#include "app/context.h"
#include "app/ini_file.h"
#include "app/launcher.h"
#include "app/pref/preferences.h"
#include "app/resource_finder.h"
#include "app/send_crash.h"
#include "app/ui/color_button.h"
#include "app/ui/main_window.h"
#include "app/ui/preview_editor.h"
#include "app/ui/preview_shader_stack.h"
#include "base/bind.h"
#include "base/convert_to.h"
#include "base/fs.h"
#include "base/path.h"
#include "doc/image.h"
#include "render/render.h"
#include "she/display.h"
#include "she/system.h"
#include "ui/ui.h"

#include "options.xml.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace app {

static const char* kSectionThemeId = "section_theme";
static const char* kCrtDefaultsSection = "PreviewCrtDefaults";

struct CrtDefaults {
  bool enabled = true;
  double strength = 1.0;
  bool blurEnabled = true;
  double blurRadius = 1.0;
  bool scanlineEnabled = true;
  double scanlineOpacity = 0.50;
  double scanlineRange = 5.83;
  double scanlineBrightnessCompensation = 0.0;
  bool bloomEnabled = true;
  double bloomStrength = 0.40;
  double bloomRadius = 2.6;
  double bloomThreshold = 27.0;
  bool rgbCellsEnabled = true;
  double rgbCellsFadeStartZoom = 24.0;
  double rgbCellsFadePerZoom = 5.0;
  double rgbCellsMinStrength = 0.10;
  double rgbCellsBrightnessCompensation = 0.0;
  double rgbCellsDotSize = 1.0;
  std::string layerOrder = "blur,scanlines,bloom,rgb_cells";
  int redrawPadding = 1;
};

static std::vector<std::string> crtLayerOrder(const std::string& value) {
  const char* defaults[] = { "blur", "scanlines", "bloom", "rgb_cells" };
  std::vector<std::string> result;
  std::string token;
  auto add = [&result](const std::string& name) {
    if ((name == "blur" || name == "scanlines" || name == "bloom" || name == "rgb_cells") &&
        std::find(result.begin(), result.end(), name) == result.end())
      result.push_back(name);
  };
  for (char ch : value) {
    if (ch == ',') {
      add(token);
      token.clear();
    }
    else if (!std::isspace(static_cast<unsigned char>(ch)))
      token += ch;
  }
  add(token);
  for (const char* name : defaults)
    add(name);
  return result;
}

static std::string joinCrtLayerOrderString(const std::vector<std::string>& order) {
  std::string result;
  for (const std::string& name : order) {
    if (!result.empty())
      result += ",";
    result += name;
  }
  return result;
}

using namespace ui;

class OptionsWindow : public app::gen::Options {

  class ThemeItem : public ListItem {
  public:
    ThemeItem(const std::string& path,
              const std::string& name)
      : ListItem(name.empty() ? "-- " + path + " --": name),
        m_path(path),
        m_name(name) {
    }

    const std::string& themePath() const { return m_path; }
    const std::string& themeName() const { return m_name; }

    void openFolder() const {
      app::launcher::open_folder(
        m_name.empty() ? m_path: base::join_path(m_path, m_name));
    }

    bool canSelect() const {
      return !m_name.empty();
    }

  private:
    std::string m_path;
    std::string m_name;
  };
public:
  OptionsWindow(Context* context, int& curSection)
    : m_pref(Preferences::instance())
    , m_globPref(m_pref.document(nullptr))
    , m_docPref(m_pref.document(context->activeDocument()))
    , m_curPref(&m_docPref)
    , m_checked_bg_color1(new ColorButton(app::Color::fromMask(), IMAGE_RGB))
    , m_checked_bg_color2(new ColorButton(app::Color::fromMask(), IMAGE_RGB))
    , m_pixelGridColor(new ColorButton(app::Color::fromMask(), IMAGE_RGB))
    , m_gridColor(new ColorButton(app::Color::fromMask(), IMAGE_RGB))
    , m_cursorColor(new ColorButton(m_pref.editor.cursorColor(), IMAGE_RGB))
    , m_curSection(curSection)
  {
    setSizeHint(gfx::Size(
      std::min(ui::display_w()*3/4, 540*guiscale()),
      std::min(ui::display_h()*3/4, 700*guiscale())));
    panelView()->setMaxSize(gfx::Size(0x7fffffff, ui::display_h()*3/4));
    sectionListbox()->Change.connect(base::Bind<void>(&OptionsWindow::onChangeSection, this));

    // Cursor
    cursorColorPlaceholder()->addChild(m_cursorColor);

    if (m_cursorColor->getColor().getType() == app::Color::MaskType) {
      cursorColorType()->setSelectedItemIndex(0);
      m_cursorColor->setVisible(false);
    }
    else {
      cursorColorType()->setSelectedItemIndex(1);
      m_cursorColor->setVisible(true);
    }
    cursorColorType()->Change.connect(base::Bind<void>(&OptionsWindow::onCursorColorType, this));

    // Brush preview
    brushPreview()->setSelectedItemIndex(
      (int)m_pref.editor.brushPreview());

    // Grid color
    m_gridColor->setId("grid_color");
    gridColorPlaceholder()->addChild(m_gridColor);

    // Pixel grid color
    m_pixelGridColor->setId("pixel_grid_color");
    pixelGridColorPlaceholder()->addChild(m_pixelGridColor);

    // Others
    if (m_pref.general.autoshowTimeline())
      autotimeline()->setSelected(true);

    if (m_pref.general.rewindOnStop())
      rewindOnStop()->setSelected(true);

    if (m_pref.general.expandMenubarOnMouseover())
      expandMenubarOnMouseover()->setSelected(true);

    if (m_pref.general.dataRecovery())
      enableDataRecovery()->setSelected(true);

    if (m_pref.general.showFullPath())
      showFullPath()->setSelected(true);

    dataRecoveryPeriod()->setSelectedItemIndex(
      dataRecoveryPeriod()->findItemIndexByValue(
        base::convert_to<std::string>(m_pref.general.dataRecoveryPeriod())));

    if (m_pref.editor.zoomFromCenterWithWheel())
      zoomFromCenterWithWheel()->setSelected(true);

    if (m_pref.editor.zoomFromCenterWithKeys())
      zoomFromCenterWithKeys()->setSelected(true);

    if (m_pref.editor.invertHorizontalScroll())
      invertHorizontalScroll()->setSelected(true);

    if (m_pref.editor.invertVerticalScroll())
      invertVerticalScroll()->setSelected(true);

    if (m_pref.selection.autoOpaque())
      autoOpaque()->setSelected(true);

    if (m_pref.selection.keepSelectionAfterClear())
      keepSelectionAfterClear()->setSelected(true);

    if (m_pref.experimental.useNativeCursor())
      nativeCursor()->setSelected(true);

    if (m_pref.experimental.useNativeFileDialog())
      nativeFileDialog()->setSelected(true);

    if (m_pref.experimental.flashLayer())
      flashLayer()->setSelected(true);

    if (m_pref.editor.showScrollbars())
      showScrollbars()->setSelected(true);

    // Scope
    gridScope()->addItem("Global");
    if (context->activeDocument()) {
      gridScope()->addItem("Current Document");
      gridScope()->setSelectedItemIndex(1);
      gridScope()->Change.connect(base::Bind<void>(&OptionsWindow::onChangeGridScope, this));
    }

    // Language
    language()->setSelectedItemIndex(
      language()->findItemIndexByValue(m_pref.general.language())
    );


    // Screen/UI Scale
    screenScale()->setSelectedItemIndex(
      screenScale()->findItemIndexByValue(
        base::convert_to<std::string>(m_pref.general.screenScale())));

    uiScale()->setSelectedItemIndex(
      uiScale()->findItemIndexByValue(
        base::convert_to<std::string>(m_pref.experimental.uiScale())));
    uiScale()->Change.connect([this]{updateScale();});

    if ((int(she::instance()->capabilities()) &
         int(she::Capabilities::GpuAccelerationSwitch)) == int(she::Capabilities::GpuAccelerationSwitch)) {
      gpuAcceleration()->setSelected(m_pref.general.gpuAcceleration());
    }
    else {
      gpuAcceleration()->setVisible(false);
    }

    // Right-click
    rightClickBehavior()->addItem("Paint with background color");
    rightClickBehavior()->addItem("Pick foreground color");
    rightClickBehavior()->addItem("Erase");
    rightClickBehavior()->addItem("Scroll");
    rightClickBehavior()->setSelectedItemIndex((int)m_pref.editor.rightClickMode());

    // Zoom with Scroll Wheel
    wheelZoom()->setSelected(m_pref.editor.zoomWithWheel());

    // Zoom sliding two fingers
#if __APPLE__
    slideZoom()->setSelected(m_pref.editor.zoomWithSlide());
#else
    slideZoom()->setVisible(false);
#endif

    // Checked background size
    checkedBgSize()->addItem("16x16");
    checkedBgSize()->addItem("8x8");
    checkedBgSize()->addItem("4x4");
    checkedBgSize()->addItem("2x2");

    // Checked background colors
    checkedBgColor1Box()->addChild(m_checked_bg_color1);
    checkedBgColor2Box()->addChild(m_checked_bg_color2);

    // Reset button
    reset()->Click.connect(base::Bind<void>(&OptionsWindow::onReset, this));

    // Links
    locateFile()->Click.connect(base::Bind<void>(&OptionsWindow::onLocateConfigFile, this));
#if _WIN32
    locateCrashFolder()->Click.connect(base::Bind<void>(&OptionsWindow::onLocateCrashFolder, this));
#else
    locateCrashFolder()->setVisible(false);
#endif

    // Undo preferences
    undoSizeLimit()->setTextf("%d", m_pref.undo.sizeLimit());
    undoGotoModified()->setSelected(m_pref.undo.gotoModified());
    undoAllowNonlinearHistory()->setSelected(m_pref.undo.allowNonlinearHistory());

    setupCrtControls();
    crtBlurUp()->Click.connect([this]{ moveCrtLayer("blur", -1); });
    crtBlurDown()->Click.connect([this]{ moveCrtLayer("blur", 1); });
    crtScanlinesUp()->Click.connect([this]{ moveCrtLayer("scanlines", -1); });
    crtScanlinesDown()->Click.connect([this]{ moveCrtLayer("scanlines", 1); });
    crtBloomUp()->Click.connect([this]{ moveCrtLayer("bloom", -1); });
    crtBloomDown()->Click.connect([this]{ moveCrtLayer("bloom", 1); });
    crtRgbUp()->Click.connect([this]{ moveCrtLayer("rgb_cells", -1); });
    crtRgbDown()->Click.connect([this]{ moveCrtLayer("rgb_cells", 1); });
    crtBlurCollapse()->Click.connect([this]{ toggleCrtBody(crtBlurBody(), crtBlurCollapse()); });
    crtScanlinesCollapse()->Click.connect([this]{ toggleCrtBody(crtScanlineBody(), crtScanlinesCollapse()); });
    crtBloomCollapse()->Click.connect([this]{ toggleCrtBody(crtBloomBody(), crtBloomCollapse()); });
    crtRgbCollapse()->Click.connect([this]{ toggleCrtBody(crtRgbCellsBody(), crtRgbCollapse()); });
    crtResetDefaults()->Click.connect(base::Bind<void>(&OptionsWindow::onCrtResetDefaults, this));
    crtSaveDefaults()->Click.connect(base::Bind<void>(&OptionsWindow::onCrtSaveDefaults, this));
    m_appliedCrtDefaults = currentCrtControls();
    bindLiveCrtControls();

    // Theme buttons
    themeList()->Change.connect(base::Bind<void>(&OptionsWindow::onThemeChange, this));
    selectTheme()->Click.connect(base::Bind<void>(&OptionsWindow::onSelectTheme, this));
    openThemeFolder()->Click.connect(base::Bind<void>(&OptionsWindow::onOpenThemeFolder, this));

    // Apply button
    buttonApply()->Click.connect(base::Bind<void>(&OptionsWindow::saveConfig, this));

    onChangeGridScope();
    sectionListbox()->selectIndex(m_curSection);
  }

  bool ok() {
    return (closer() == buttonOk());
  }

  void revertConfig() {
    m_liveUpdating = true;
    setCrtControls(m_appliedCrtDefaults);
    m_liveUpdating = false;
    applyCrtControlsToPreferences();
    reloadCrtPreview();
  }

  bool m_scaleWarningShown = false;
  void updateScale() {
    int newUIScale = base::convert_to<int>(uiScale()->getValue());
    if (newUIScale != m_pref.experimental.uiScale()) {
      m_pref.experimental.uiScale(newUIScale);
      m_pref.save();
      if (!m_scaleWarningShown) {
          m_scaleWarningShown = true;
          ui::Alert::show(PACKAGE
                          "<<Restart LibreSprite to apply this change"
                          "||&OK");
      }
    }
  }

  void saveConfig() {
    m_pref.general.autoshowTimeline(autotimeline()->isSelected());
    m_pref.general.rewindOnStop(rewindOnStop()->isSelected());
    m_pref.general.showFullPath(showFullPath()->isSelected());

    bool expandOnMouseover = expandMenubarOnMouseover()->isSelected();
    m_pref.general.expandMenubarOnMouseover(expandOnMouseover);
    ui::MenuBar::setExpandOnMouseover(expandOnMouseover);

    std::string warnings;

    int newPeriod = base::convert_to<int>(dataRecoveryPeriod()->getValue());
    if (enableDataRecovery()->isSelected() != m_pref.general.dataRecovery() ||
        newPeriod != m_pref.general.dataRecoveryPeriod()) {
      m_pref.general.dataRecovery(enableDataRecovery()->isSelected());
      m_pref.general.dataRecoveryPeriod(newPeriod);

      warnings += "<<- Automatically save recovery data every";
    }

    m_pref.editor.zoomFromCenterWithWheel(zoomFromCenterWithWheel()->isSelected());
    m_pref.editor.zoomFromCenterWithKeys(zoomFromCenterWithKeys()->isSelected());
    m_pref.editor.invertHorizontalScroll(invertHorizontalScroll()->isSelected());
    m_pref.editor.invertVerticalScroll(invertVerticalScroll()->isSelected());
    m_pref.editor.showScrollbars(showScrollbars()->isSelected());
    m_pref.editor.zoomWithWheel(wheelZoom()->isSelected());
#if __APPLE__
    m_pref.editor.zoomWithSlide(slideZoom()->isSelected());
#endif
    m_pref.editor.rightClickMode(static_cast<app::gen::RightClickMode>(rightClickBehavior()->getSelectedItemIndex()));
    m_pref.editor.cursorColor(m_cursorColor->getColor());
    m_pref.editor.brushPreview(static_cast<app::gen::BrushPreview>(brushPreview()->getSelectedItemIndex()));
    m_pref.selection.autoOpaque(autoOpaque()->isSelected());
    m_pref.selection.keepSelectionAfterClear(keepSelectionAfterClear()->isSelected());

    m_curPref->grid.color(m_gridColor->getColor());
    m_curPref->grid.opacity(gridOpacity()->getValue());
    m_curPref->grid.autoOpacity(gridAutoOpacity()->isSelected());
    m_curPref->pixelGrid.color(m_pixelGridColor->getColor());
    m_curPref->pixelGrid.opacity(pixelGridOpacity()->getValue());
    m_curPref->pixelGrid.autoOpacity(pixelGridAutoOpacity()->isSelected());
    m_curPref->bg.type(app::gen::BgType(checkedBgSize()->getSelectedItemIndex()));
    m_curPref->bg.zoom(checkedBgZoom()->isSelected());
    m_curPref->bg.color1(m_checked_bg_color1->getColor());
    m_curPref->bg.color2(m_checked_bg_color2->getColor());

    int undo_size_limit_value;
    undo_size_limit_value = undoSizeLimit()->textInt();
    undo_size_limit_value = MID(1, undo_size_limit_value, 9999);

    m_pref.undo.sizeLimit(undo_size_limit_value);
    m_pref.undo.gotoModified(undoGotoModified()->isSelected());
    m_pref.undo.allowNonlinearHistory(undoAllowNonlinearHistory()->isSelected());

    applyCrtControlsToPreferences();

    // Experimental features
    m_pref.experimental.useNativeCursor(nativeCursor()->isSelected());
    m_pref.experimental.useNativeFileDialog(nativeFileDialog()->isSelected());
    m_pref.experimental.flashLayer(flashLayer()->isSelected());
    ui::set_use_native_cursors(
      m_pref.experimental.useNativeCursor());

    bool reset_screen = false;
    int newScreenScale = base::convert_to<int>(screenScale()->getValue());
    if (newScreenScale != m_pref.general.screenScale()) {
      m_pref.general.screenScale(newScreenScale);
      reset_screen = true;
    }

    std::string newLanguage = language()->getValue();
    std::string oldLanguage = m_pref.general.language();
    if (newLanguage != oldLanguage) {
        m_pref.general.language(newLanguage);
        warnings += "<<- UI Language " + oldLanguage + " -> " + newLanguage;
    }

    bool newGpuAccel = gpuAcceleration()->isSelected();
    if (newGpuAccel != m_pref.general.gpuAcceleration()) {
      m_pref.general.gpuAcceleration(newGpuAccel);
      reset_screen = true;
    }

    m_pref.save();

    PreviewShaderStack stack;
    stack.loadPreferences();
    stack.saveConfig();

    if (App::instance()->mainWindow() &&
        App::instance()->mainWindow()->getPreviewEditor()) {
      App::instance()->mainWindow()->getPreviewEditor()->reloadCrtSettings();
    }

    m_appliedCrtDefaults = currentCrtControls();

    if (!warnings.empty()) {
      ui::Alert::show((PACKAGE "<<" + app::i18n("You must restart the program to see your changes to:") + warnings + "||&OK").c_str());
    }

    if (reset_screen) {
      ui::Manager* manager = ui::Manager::getDefault();
      she::Display* display = manager->getDisplay();
      she::instance()->setGpuAcceleration(newGpuAccel);
      display->setScale(newScreenScale);
      manager->setDisplay(display);
    }
  }

private:
  void onChangeSection() {
    ListItem* item = static_cast<ListItem*>(sectionListbox()->getSelectedChild());
    if (!item)
      return;

    panel()->showChild(findChild(item->getValue().c_str()));
    panelView()->updateView();
    m_curSection = sectionListbox()->getSelectedIndex();

    // Load themes
    if (item->getValue() == kSectionThemeId)
      loadThemes();
  }

  static int crtSliderValue(double value, double scale, int minValue, int maxValue) {
    return MID(minValue, int(std::round(value * scale)), maxValue);
  }

  static double crtDoubleValue(Slider* slider, double scale) {
    return double(slider->getValue()) / scale;
  }

  static void setCrtNumber(Slider* slider, Entry* entry, double value, double scale) {
    slider->setValue(crtSliderValue(value, scale, slider->getMinValue(), slider->getMaxValue()));
    entry->setTextf("%.3g", crtDoubleValue(slider, scale));
  }

  static void setCrtReversedZoom(Slider* slider, Entry* entry, double value) {
    int actual = MID(1, int(std::round(value)), 64);
    int displayed = 65 - actual;
    slider->setValue(displayed);
    entry->setTextf("%d", displayed);
  }

  void setCrtControls(const CrtDefaults& values) {
    setCrtLayerOrder(values.layerOrder);
    crtEnabled()->setSelected(values.enabled);
    crtHorizontalBlurEnabled()->setSelected(values.blurEnabled);
    crtScanlineEnabled()->setSelected(values.scanlineEnabled);
    crtBloomEnabled()->setSelected(values.bloomEnabled);
    crtRgbCellsEnabled()->setSelected(values.rgbCellsEnabled);

    setCrtNumber(crtStrength(), crtStrengthEntry(), values.strength, 100.0);
    setCrtNumber(crtHorizontalBlurRadius(), crtHorizontalBlurRadiusEntry(),
                 values.blurRadius * 40.0, 1.0);
    setCrtNumber(crtScanlineStrength(), crtScanlineStrengthEntry(), values.scanlineOpacity, 100.0);
    setCrtNumber(crtScanlinePower(), crtScanlinePowerEntry(), values.scanlineRange, 100.0);
    setCrtNumber(crtScanlineBrightnessCompensation(), crtScanlineBrightnessCompensationEntry(), values.scanlineBrightnessCompensation, 100.0);
    setCrtNumber(crtBloomStrength(), crtBloomStrengthEntry(), values.bloomStrength, 100.0);
    setCrtNumber(crtBloomRadius(), crtBloomRadiusEntry(), values.bloomRadius, 10.0);
    setCrtNumber(crtBloomThreshold(), crtBloomThresholdEntry(), values.bloomThreshold, 1.0);
    setCrtReversedZoom(crtRgbCellsFadeStartZoom(), crtRgbCellsFadeStartZoomEntry(), values.rgbCellsFadeStartZoom);
    setCrtNumber(crtRgbCellsFadePerZoom(), crtRgbCellsFadePerZoomEntry(), values.rgbCellsFadePerZoom, 10.0);
    setCrtNumber(crtRgbCellsMinStrength(), crtRgbCellsMinStrengthEntry(), values.rgbCellsMinStrength, 100.0);
    setCrtNumber(crtRgbCellsBrightnessCompensation(), crtRgbCellsBrightnessCompensationEntry(), values.rgbCellsBrightnessCompensation, 100.0);
    setCrtNumber(crtRgbCellsDotSize(), crtRgbCellsDotSizeEntry(), values.rgbCellsDotSize, 100.0);
    setCrtNumber(crtRedrawPadding(), crtRedrawPaddingEntry(), values.redrawPadding, 1.0);
  }

  void setCrtLayerOrder(const std::string& order) {
    m_crtLayerOrder = crtLayerOrder(order);
    reorderCrtLayerSections();
  }

  std::string joinCrtLayerOrder() const {
    return joinCrtLayerOrderString(m_crtLayerOrder);
  }

  void reorderCrtLayerSections() {
    crtLayerSections()->removeChild(crtBlurSection());
    crtLayerSections()->removeChild(crtScanlineSection());
    crtLayerSections()->removeChild(crtBloomSection());
    crtLayerSections()->removeChild(crtRgbCellsSection());
    for (int i=0; i<int(m_crtLayerOrder.size()); ++i) {
      const std::string& layer = m_crtLayerOrder[i];
      if (layer == "blur")
        crtLayerSections()->insertChild(i, crtBlurSection());
      else if (layer == "scanlines")
        crtLayerSections()->insertChild(i, crtScanlineSection());
      else if (layer == "bloom")
        crtLayerSections()->insertChild(i, crtBloomSection());
      else if (layer == "rgb_cells")
        crtLayerSections()->insertChild(i, crtRgbCellsSection());
    }
    layout();
  }

  void moveCrtLayer(const std::string& layer, int delta) {
    auto it = std::find(m_crtLayerOrder.begin(), m_crtLayerOrder.end(), layer);
    if (it == m_crtLayerOrder.end())
      return;
    int index = int(it - m_crtLayerOrder.begin());
    int newIndex = index + delta;
    if (newIndex < 0 || newIndex >= int(m_crtLayerOrder.size()))
      return;
    std::swap(m_crtLayerOrder[index], m_crtLayerOrder[newIndex]);
    reorderCrtLayerSections();
    onLiveCrtChange();
  }

  void applyCrtControlsToPreferences() {
    m_pref.preview.crtEnabled(crtEnabled()->isSelected());
    m_pref.preview.crtStrength(crtDoubleValue(crtStrength(), 100.0));
    m_pref.preview.crtHorizontalBlurEnabled(crtHorizontalBlurEnabled()->isSelected());
    m_pref.preview.crtHorizontalBlurRadius(
      crtDoubleValue(crtHorizontalBlurRadius(), 1.0) / 40.0);
    m_pref.preview.crtScanlineEnabled(crtScanlineEnabled()->isSelected());
    m_pref.preview.crtScanlineStrength(crtDoubleValue(crtScanlineStrength(), 100.0));
    m_pref.preview.crtScanlinePower(crtDoubleValue(crtScanlinePower(), 100.0));
    m_pref.preview.crtScanlineBrightnessCompensation(crtDoubleValue(crtScanlineBrightnessCompensation(), 100.0));
    m_pref.preview.crtBloomEnabled(crtBloomEnabled()->isSelected());
    m_pref.preview.crtBloomStrength(crtDoubleValue(crtBloomStrength(), 100.0));
    m_pref.preview.crtBloomRadius(crtDoubleValue(crtBloomRadius(), 10.0));
    m_pref.preview.crtBloomThreshold(crtDoubleValue(crtBloomThreshold(), 1.0));
    m_pref.preview.crtRgbCellsEnabled(crtRgbCellsEnabled()->isSelected());
    m_pref.preview.crtRgbCellsFadeStartZoom(65.0 - crtDoubleValue(crtRgbCellsFadeStartZoom(), 1.0));
    m_pref.preview.crtRgbCellsFadePerZoom(crtDoubleValue(crtRgbCellsFadePerZoom(), 10.0));
    m_pref.preview.crtRgbCellsMinStrength(crtDoubleValue(crtRgbCellsMinStrength(), 100.0));
    m_pref.preview.crtRgbCellsBrightnessCompensation(crtDoubleValue(crtRgbCellsBrightnessCompensation(), 100.0));
    m_pref.preview.crtRgbCellsDotSize(crtDoubleValue(crtRgbCellsDotSize(), 100.0));
    m_pref.preview.crtLayerOrder(joinCrtLayerOrder());
    m_pref.preview.crtRedrawPadding(crtRedrawPadding()->getValue());
  }

  void reloadCrtPreview() {
    if (App::instance()->mainWindow() &&
        App::instance()->mainWindow()->getPreviewEditor()) {
      App::instance()->mainWindow()->getPreviewEditor()->reloadCrtSettings();
    }
  }

  void onLiveCrtChange() {
    if (m_liveUpdating)
      return;
    applyCrtControlsToPreferences();
    reloadCrtPreview();
  }

  void bindLiveCrtControls() {
    auto live = [this] { onLiveCrtChange(); };
    crtEnabled()->Click.connect(live);
    crtHorizontalBlurEnabled()->Click.connect(live);
    crtScanlineEnabled()->Click.connect(live);
    crtBloomEnabled()->Click.connect(live);
    crtRgbCellsEnabled()->Click.connect(live);

    crtStrength()->Change.connect(live);
    crtHorizontalBlurRadius()->Change.connect(live);
    crtScanlineStrength()->Change.connect(live);
    crtScanlinePower()->Change.connect(live);
    crtScanlineBrightnessCompensation()->Change.connect(live);
    crtBloomStrength()->Change.connect(live);
    crtBloomRadius()->Change.connect(live);
    crtBloomThreshold()->Change.connect(live);
    crtRgbCellsFadeStartZoom()->Change.connect(live);
    crtRgbCellsFadePerZoom()->Change.connect(live);
    crtRgbCellsMinStrength()->Change.connect(live);
    crtRgbCellsBrightnessCompensation()->Change.connect(live);
    crtRgbCellsDotSize()->Change.connect(live);
    crtRedrawPadding()->Change.connect(live);

    crtStrengthEntry()->Change.connect(live);
    crtHorizontalBlurRadiusEntry()->Change.connect(live);
    crtScanlineStrengthEntry()->Change.connect(live);
    crtScanlinePowerEntry()->Change.connect(live);
    crtScanlineBrightnessCompensationEntry()->Change.connect(live);
    crtBloomStrengthEntry()->Change.connect(live);
    crtBloomRadiusEntry()->Change.connect(live);
    crtBloomThresholdEntry()->Change.connect(live);
    crtRgbCellsFadeStartZoomEntry()->Change.connect(live);
    crtRgbCellsFadePerZoomEntry()->Change.connect(live);
    crtRgbCellsMinStrengthEntry()->Change.connect(live);
    crtRgbCellsBrightnessCompensationEntry()->Change.connect(live);
    crtRgbCellsDotSizeEntry()->Change.connect(live);
    crtRedrawPaddingEntry()->Change.connect(live);
  }

  void toggleCrtBody(Widget* body, Button* button) {
    bool visible = !body->isVisible();
    body->setVisible(visible);
    button->setText(visible ? "-": "+");
    layout();
  }

  void bindCrtNumber(Slider* slider, Entry* entry, double scale) {
    slider->Change.connect([slider, entry, scale] {
      entry->setTextf("%.3g", crtDoubleValue(slider, scale));
    });
    entry->Change.connect([slider, entry, scale] {
      slider->setValue(crtSliderValue(
        entry->textDouble(),
        scale,
        slider->getMinValue(),
        slider->getMaxValue()));
      entry->setTextf("%.3g", crtDoubleValue(slider, scale));
    });
  }

  void bindCrtReversedZoom(Slider* slider, Entry* entry) {
    slider->Change.connect([slider, entry] {
      entry->setTextf("%d", slider->getValue());
    });
    entry->Change.connect([slider, entry] {
      int displayed = MID(slider->getMinValue(), entry->textInt(), slider->getMaxValue());
      slider->setValue(displayed);
      entry->setTextf("%d", displayed);
    });
  }

  void setupCrtControls() {
    auto& preview = m_pref.preview;

    setCrtControls({
      preview.crtEnabled(),
      preview.crtStrength(),
      preview.crtHorizontalBlurEnabled(),
      preview.crtHorizontalBlurRadius(),
      preview.crtScanlineEnabled(),
      preview.crtScanlineStrength(),
      preview.crtScanlinePower(),
      preview.crtScanlineBrightnessCompensation(),
      preview.crtBloomEnabled(),
      preview.crtBloomStrength(),
      preview.crtBloomRadius(),
      preview.crtBloomThreshold(),
      preview.crtRgbCellsEnabled(),
      preview.crtRgbCellsFadeStartZoom(),
      preview.crtRgbCellsFadePerZoom(),
      preview.crtRgbCellsMinStrength(),
      preview.crtRgbCellsBrightnessCompensation(),
      preview.crtRgbCellsDotSize(),
      preview.crtLayerOrder(),
      preview.crtRedrawPadding()
    });

    bindCrtNumber(crtStrength(), crtStrengthEntry(), 100.0);
    bindCrtNumber(crtHorizontalBlurRadius(), crtHorizontalBlurRadiusEntry(), 1.0);
    bindCrtNumber(crtScanlineStrength(), crtScanlineStrengthEntry(), 100.0);
    bindCrtNumber(crtScanlinePower(), crtScanlinePowerEntry(), 100.0);
    bindCrtNumber(crtScanlineBrightnessCompensation(), crtScanlineBrightnessCompensationEntry(), 100.0);
    bindCrtNumber(crtBloomStrength(), crtBloomStrengthEntry(), 100.0);
    bindCrtNumber(crtBloomRadius(), crtBloomRadiusEntry(), 10.0);
    bindCrtNumber(crtBloomThreshold(), crtBloomThresholdEntry(), 1.0);
    bindCrtReversedZoom(crtRgbCellsFadeStartZoom(), crtRgbCellsFadeStartZoomEntry());
    bindCrtNumber(crtRgbCellsFadePerZoom(), crtRgbCellsFadePerZoomEntry(), 10.0);
    bindCrtNumber(crtRgbCellsMinStrength(), crtRgbCellsMinStrengthEntry(), 100.0);
    bindCrtNumber(crtRgbCellsBrightnessCompensation(), crtRgbCellsBrightnessCompensationEntry(), 100.0);
    bindCrtNumber(crtRgbCellsDotSize(), crtRgbCellsDotSizeEntry(), 100.0);
    bindCrtNumber(crtRedrawPadding(), crtRedrawPaddingEntry(), 1.0);
  }

  CrtDefaults savedCrtDefaults() const {
    CrtDefaults values;
    values.enabled = get_config_bool(kCrtDefaultsSection, "Enabled", values.enabled);
    values.strength = get_config_double(kCrtDefaultsSection, "Strength", values.strength);
    values.blurEnabled = get_config_bool(kCrtDefaultsSection, "HorizontalBlurEnabled", values.blurEnabled);
    values.blurRadius = get_config_double(kCrtDefaultsSection, "HorizontalBlurRadius", values.blurRadius);
    values.scanlineEnabled = get_config_bool(kCrtDefaultsSection, "ScanlineEnabled", values.scanlineEnabled);
    values.scanlineOpacity = get_config_double(kCrtDefaultsSection, "ScanlineOpacity", values.scanlineOpacity);
    values.scanlineRange = get_config_double(kCrtDefaultsSection, "ScanlineRange", values.scanlineRange);
    values.scanlineBrightnessCompensation = get_config_double(kCrtDefaultsSection, "ScanlineBrightnessCompensation", values.scanlineBrightnessCompensation);
    values.bloomEnabled = get_config_bool(kCrtDefaultsSection, "BloomEnabled", values.bloomEnabled);
    values.bloomStrength = get_config_double(kCrtDefaultsSection, "BloomStrength", values.bloomStrength);
    values.bloomRadius = get_config_double(kCrtDefaultsSection, "BloomRadius", values.bloomRadius);
    values.bloomThreshold = get_config_double(kCrtDefaultsSection, "BloomThreshold", values.bloomThreshold);
    values.rgbCellsEnabled = get_config_bool(kCrtDefaultsSection, "RgbCellsEnabled", values.rgbCellsEnabled);
    values.rgbCellsFadeStartZoom = get_config_double(kCrtDefaultsSection, "RgbCellsFadeStartZoom", values.rgbCellsFadeStartZoom);
    values.rgbCellsFadePerZoom = get_config_double(kCrtDefaultsSection, "RgbCellsFadePerZoom", values.rgbCellsFadePerZoom);
    values.rgbCellsMinStrength = get_config_double(kCrtDefaultsSection, "RgbCellsMinStrength", values.rgbCellsMinStrength);
    values.rgbCellsBrightnessCompensation = get_config_double(kCrtDefaultsSection, "RgbCellsBrightnessCompensation", values.rgbCellsBrightnessCompensation);
    values.rgbCellsDotSize = get_config_double(kCrtDefaultsSection, "RgbCellsDotSize", values.rgbCellsDotSize);
    values.layerOrder = get_config_string(kCrtDefaultsSection, "LayerOrder", values.layerOrder.c_str());
    values.redrawPadding = get_config_int(kCrtDefaultsSection, "RedrawPadding", values.redrawPadding);
    return values;
  }

  CrtDefaults currentCrtControls() const {
    return {
      crtEnabled()->isSelected(),
      crtDoubleValue(crtStrength(), 100.0),
      crtHorizontalBlurEnabled()->isSelected(),
      crtDoubleValue(crtHorizontalBlurRadius(), 1.0) / 40.0,
      crtScanlineEnabled()->isSelected(),
      crtDoubleValue(crtScanlineStrength(), 100.0),
      crtDoubleValue(crtScanlinePower(), 100.0),
      crtDoubleValue(crtScanlineBrightnessCompensation(), 100.0),
      crtBloomEnabled()->isSelected(),
      crtDoubleValue(crtBloomStrength(), 100.0),
      crtDoubleValue(crtBloomRadius(), 10.0),
      crtDoubleValue(crtBloomThreshold(), 1.0),
      crtRgbCellsEnabled()->isSelected(),
      65.0 - crtDoubleValue(crtRgbCellsFadeStartZoom(), 1.0),
      crtDoubleValue(crtRgbCellsFadePerZoom(), 10.0),
      crtDoubleValue(crtRgbCellsMinStrength(), 100.0),
      crtDoubleValue(crtRgbCellsBrightnessCompensation(), 100.0),
      crtDoubleValue(crtRgbCellsDotSize(), 100.0),
      joinCrtLayerOrder(),
      crtRedrawPadding()->getValue()
    };
  }

  void saveCrtDefaults(const CrtDefaults& values) {
    set_config_bool(kCrtDefaultsSection, "Enabled", values.enabled);
    set_config_double(kCrtDefaultsSection, "Strength", values.strength);
    set_config_bool(kCrtDefaultsSection, "HorizontalBlurEnabled", values.blurEnabled);
    set_config_double(kCrtDefaultsSection, "HorizontalBlurRadius", values.blurRadius);
    set_config_bool(kCrtDefaultsSection, "ScanlineEnabled", values.scanlineEnabled);
    set_config_double(kCrtDefaultsSection, "ScanlineOpacity", values.scanlineOpacity);
    set_config_double(kCrtDefaultsSection, "ScanlineRange", values.scanlineRange);
    set_config_double(kCrtDefaultsSection, "ScanlineBrightnessCompensation", values.scanlineBrightnessCompensation);
    set_config_bool(kCrtDefaultsSection, "BloomEnabled", values.bloomEnabled);
    set_config_double(kCrtDefaultsSection, "BloomStrength", values.bloomStrength);
    set_config_double(kCrtDefaultsSection, "BloomRadius", values.bloomRadius);
    set_config_double(kCrtDefaultsSection, "BloomThreshold", values.bloomThreshold);
    set_config_bool(kCrtDefaultsSection, "RgbCellsEnabled", values.rgbCellsEnabled);
    set_config_double(kCrtDefaultsSection, "RgbCellsFadeStartZoom", values.rgbCellsFadeStartZoom);
    set_config_double(kCrtDefaultsSection, "RgbCellsFadePerZoom", values.rgbCellsFadePerZoom);
    set_config_double(kCrtDefaultsSection, "RgbCellsMinStrength", values.rgbCellsMinStrength);
    set_config_double(kCrtDefaultsSection, "RgbCellsBrightnessCompensation", values.rgbCellsBrightnessCompensation);
    set_config_double(kCrtDefaultsSection, "RgbCellsDotSize", values.rgbCellsDotSize);
    set_config_string(kCrtDefaultsSection, "LayerOrder", values.layerOrder.c_str());
    set_config_int(kCrtDefaultsSection, "RedrawPadding", values.redrawPadding);
  }

  void onCrtResetDefaults() {
    m_liveUpdating = true;
    setCrtControls(savedCrtDefaults());
    m_liveUpdating = false;
    onLiveCrtChange();
  }

  void onCrtSaveDefaults() {
    saveCrtDefaults(currentCrtControls());
  }

  void onChangeGridScope() {
    int item = gridScope()->getSelectedItemIndex();

    switch (item) {
      case 0: m_curPref = &m_globPref; break;
      case 1: m_curPref = &m_docPref; break;
    }

    m_gridColor->setColor(m_curPref->grid.color());
    gridOpacity()->setValue(m_curPref->grid.opacity());
    gridAutoOpacity()->setSelected(m_curPref->grid.autoOpacity());

    m_pixelGridColor->setColor(m_curPref->pixelGrid.color());
    pixelGridOpacity()->setValue(m_curPref->pixelGrid.opacity());
    pixelGridAutoOpacity()->setSelected(m_curPref->pixelGrid.autoOpacity());

    checkedBgSize()->setSelectedItemIndex(int(m_curPref->bg.type()));
    checkedBgZoom()->setSelected(m_curPref->bg.zoom());
    m_checked_bg_color1->setColor(m_curPref->bg.color1());
    m_checked_bg_color2->setColor(m_curPref->bg.color2());
  }

  void onReset() {
    // Reset global preferences (use default values specified in pref.xml)
    if (m_curPref == &m_globPref) {
      DocumentPreferences& pref = m_globPref;

      m_gridColor->setColor(pref.grid.color.defaultValue());
      gridOpacity()->setValue(pref.grid.opacity.defaultValue());
      gridAutoOpacity()->setSelected(pref.grid.autoOpacity.defaultValue());

      m_pixelGridColor->setColor(pref.pixelGrid.color.defaultValue());
      pixelGridOpacity()->setValue(pref.pixelGrid.opacity.defaultValue());
      pixelGridAutoOpacity()->setSelected(pref.pixelGrid.autoOpacity.defaultValue());

      checkedBgSize()->setSelectedItemIndex(int(pref.bg.type.defaultValue()));
      checkedBgZoom()->setSelected(pref.bg.zoom.defaultValue());
      m_checked_bg_color1->setColor(pref.bg.color1.defaultValue());
      m_checked_bg_color2->setColor(pref.bg.color2.defaultValue());
    }
    // Reset document preferences with global settings
    else {
      DocumentPreferences& pref = m_globPref;

      m_gridColor->setColor(pref.grid.color());
      gridOpacity()->setValue(pref.grid.opacity());
      gridAutoOpacity()->setSelected(pref.grid.autoOpacity());

      m_pixelGridColor->setColor(pref.pixelGrid.color());
      pixelGridOpacity()->setValue(pref.pixelGrid.opacity());
      pixelGridAutoOpacity()->setSelected(pref.pixelGrid.autoOpacity());

      checkedBgSize()->setSelectedItemIndex(int(pref.bg.type()));
      checkedBgZoom()->setSelected(pref.bg.zoom());
      m_checked_bg_color1->setColor(pref.bg.color1());
      m_checked_bg_color2->setColor(pref.bg.color2());
    }
  }

  void onLocateCrashFolder() {
    app::launcher::open_folder(base::get_file_path(app::memory_dump_filename()));
  }

  void onLocateConfigFile() {
    app::launcher::open_folder(app::main_config_filename());
  }

  void loadThemes() {
    // Themes already loaded
    if (themeList()->getItemsCount() > 0)
      return;

    auto userFolder = userThemeFolder();
    auto folders = themeFolders();
    std::sort(folders.begin(), folders.end());

    for (const auto& path : folders) {
      auto files = base::list_files(path);

      // Only one empty theme folder: the user folder
      if (files.empty() && path != userFolder)
        continue;

      themeList()->addChild(new ThemeItem(path, std::string()));
      std::sort(files.begin(), files.end());
      for (auto& fn : files) {
        if (!base::is_directory(base::join_path(path, fn)))
          continue;

        ThemeItem* item = new ThemeItem(path, fn);
        themeList()->addChild(item);

        // Selected theme
        if (fn == m_pref.theme.selected())
          themeList()->selectChild(item);
      }
    }

    themeList()->layout();
  }

  void onThemeChange() {
    ThemeItem* item = dynamic_cast<ThemeItem*>(themeList()->getSelectedChild());
    selectTheme()->setEnabled(item && item->canSelect());
  }

  void onSelectTheme() {
    ThemeItem* item = dynamic_cast<ThemeItem*>(themeList()->getSelectedChild());
    if (item &&
        item->themeName() != m_pref.theme.selected()) {
      m_pref.theme.selected(item->themeName());

      ui::Alert::show(PACKAGE
                      "<<You must restart the program to see the selected theme"
                      "||&OK");
    }
  }

  void onOpenThemeFolder() {
    ThemeItem* item = dynamic_cast<ThemeItem*>(themeList()->getSelectedChild());
    if (item)
      item->openFolder();
  }

  void onCursorColorType() {
    switch (cursorColorType()->getSelectedItemIndex()) {
      case 0:
        m_cursorColor->setColor(app::Color::fromMask());
        m_cursorColor->setVisible(false);
        break;
      case 1:
        m_cursorColor->setColor(app::Color::fromRgb(0, 0, 0, 255));
        m_cursorColor->setVisible(true);
        break;
    }
    layout();
  }

  static std::string userThemeFolder() {
    ResourceFinder rf;
    rf.includeDataDir("skins");

    // Create user folder to store skins
    try {
      if (!base::is_directory(rf.defaultFilename()))
        base::make_all_directories(rf.defaultFilename());
    }
    catch (...) {
      // Ignore errors
    }

    return base::normalize_path(rf.defaultFilename());
  }

  static std::vector<std::string> themeFolders() {
    ResourceFinder rf;
    rf.includeDataDir("skins");

    std::vector<std::string> paths;
    while (rf.next())
      paths.push_back(base::normalize_path(rf.filename()));
    return paths;
  }

  Preferences& m_pref;
  DocumentPreferences& m_globPref;
  DocumentPreferences& m_docPref;
  DocumentPreferences* m_curPref;
  ColorButton* m_checked_bg_color1;
  ColorButton* m_checked_bg_color2;
  ColorButton* m_pixelGridColor;
  ColorButton* m_gridColor;
  ColorButton* m_cursorColor;
  std::vector<std::string> m_crtLayerOrder;
  CrtDefaults m_appliedCrtDefaults;
  bool m_liveUpdating = false;
  int& m_curSection;
};

class OptionsCommand : public Command {
public:
  OptionsCommand();
  Command* clone() const override { return new OptionsCommand(*this); }

protected:
  void onExecute(Context* context) override;
};

OptionsCommand::OptionsCommand()
  : Command("Options",
            "Options",
            CmdUIOnlyFlag)
{
  Preferences& preferences = Preferences::instance();

  ui::MenuBar::setExpandOnMouseover(
    preferences.general.expandMenubarOnMouseover());
}

void OptionsCommand::onExecute(Context* context)
{
  static int curSection = 0;

  OptionsWindow window(context, curSection);
  window.openWindowInForeground();
  if (window.ok())
    window.saveConfig();
  else
    window.revertConfig();
}

Command* CommandFactory::createOptionsCommand()
{
  return new OptionsCommand;
}

} // namespace app
