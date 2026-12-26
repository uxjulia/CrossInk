#include "ControlsOptionsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <iterator>

#include "CrossPointSettings.h"
#include "DeviceCapabilities.h"
#include "MappedInputManager.h"
#include "QuickActions.h"
#include "SettingsList.h"
#include "activities/settings/ButtonRemapActivity.h"
#include "activities/settings/QuickActionsActivity.h"
#include "components/SettingsHelpText.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"

namespace fui = freeink::ui;

namespace {
uint8_t enumDisplayIndexForRawValue(const SettingInfo& setting, uint8_t rawValue) {
  if (setting.enumRawValues.empty()) {
    return rawValue;
  }

  auto it = std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), rawValue);
  if (it == setting.enumRawValues.end()) {
    return 0;
  }
  return static_cast<uint8_t>(std::distance(setting.enumRawValues.begin(), it));
}

uint8_t enumRawValueForDisplayIndex(const SettingInfo& setting, uint8_t displayIndex) {
  if (setting.enumRawValues.empty()) {
    return displayIndex;
  }
  if (displayIndex >= setting.enumRawValues.size()) {
    return setting.enumRawValues.front();
  }
  return setting.enumRawValues[displayIndex];
}

fui::BitmapRef swipeActionIcon(const StrId nameId) {
  switch (nameId) {
    case StrId::STR_LEFT_EDGE_UP:
    case StrId::STR_RIGHT_EDGE_UP:
      return fui::bitmapFromIcon(icon_arrow_up_24);
    case StrId::STR_LEFT_EDGE_DOWN:
    case StrId::STR_RIGHT_EDGE_DOWN:
      return fui::bitmapFromIcon(icon_arrow_down_24);
    case StrId::STR_TWO_FINGER_SWIPE_UP:
      return fui::bitmapFromIcon(icon_arrows_up_24);
    case StrId::STR_TWO_FINGER_SWIPE_DOWN:
      return fui::bitmapFromIcon(icon_arrows_down_24);
    case StrId::STR_TWO_FINGER_SWIPE_LEFT:
      return fui::bitmapFromIcon(icon_arrows_left_24);
    case StrId::STR_TWO_FINGER_SWIPE_RIGHT:
      return fui::bitmapFromIcon(icon_arrows_right_24);
    default:
      return {};
  }
}

bool isTwoFingerSwipeSetting(const uint8_t CrossPointSettings::* const valuePtr) {
  return valuePtr == &CrossPointSettings::twoFingerSwipeUp || valuePtr == &CrossPointSettings::twoFingerSwipeDown ||
         valuePtr == &CrossPointSettings::twoFingerSwipeLeft || valuePtr == &CrossPointSettings::twoFingerSwipeRight;
}
}  // namespace

void ControlsOptionsActivity::onEnter() {
  Activity::onEnter();

  activeSubmenu = SettingAction::None;
  parentSubmenu = SettingAction::None;
  rebuildSettingsList();
  uiReady = false;
  visibleRows = 1;
  topIndex = 0;
  applySharedUiTheme(app, uiTarget);
  app.on(ACTION_ROW, &ControlsOptionsActivity::onRowEvent, this);
  app.setScreen(&ControlsOptionsActivity::optionsScreen, this);
  requestUpdate();
}

void ControlsOptionsActivity::rebuildSettingsList() {
  settings.clear();
  powerSettings.clear();
  homeButtonSettings.clear();
  frontButtonSettings.clear();
  sideButtonSettings.clear();
  pageTurnDirectionsSettings.clear();
  tapsGesturesSettings.clear();
  twoFingerSwipeSettings.clear();
  edgeGestureSettings.clear();

  const auto allSettings = getSettingsList();
  settings = buildControlsSettingsParentList(allSettings);
  powerSettings = buildControlsPowerSettingsList(allSettings);
  homeButtonSettings = buildControlsHomeButtonSettingsList(allSettings);
  tapsGesturesSettings = buildControlsTapsGesturesSettingsList(allSettings);
  twoFingerSwipeSettings = buildControlsTwoFingerSwipeSettingsList(allSettings);
  edgeGestureSettings = buildControlsEdgeGestureSettingsList(allSettings);
  hapticsSettings = buildControlsHapticsSettingsList(allSettings);
  // Match the parent menu and global Settings: Metalio has remappable
  // bezel buttons even while its touchscreen is available.
  // cppcheck-suppress knownConditionTrueFalse
  if (deviceHasFrontButtons()) {
    frontButtonSettings = buildControlsFrontButtonSettingsList(allSettings);
  }
  sideButtonSettings = buildControlsSideButtonSettingsList(allSettings);
  pageTurnDirectionsSettings = buildPageTurnDirectionsSettingsList(allSettings);

  setCurrentSettings();
  selectedIndex = 0;
}

void ControlsOptionsActivity::refreshOrientationOptions(uint8_t CrossPointSettings::* field) {
  if (field == &CrossPointSettings::frontButtonOrientationAware) {
    frontButtonSettings = buildControlsFrontButtonSettingsList(getSettingsList());
  } else if (field == &CrossPointSettings::sideButtonOrientationAware) {
    sideButtonSettings = buildControlsSideButtonSettingsList(getSettingsList());
  } else {
    return;
  }
  setCurrentSettings();
}

void ControlsOptionsActivity::setCurrentSettings() {
  switch (activeSubmenu) {
    case SettingAction::ControlsPowerButton:
      currentSettings = &powerSettings;
      break;
    case SettingAction::ControlsHomeButton:
      currentSettings = &homeButtonSettings;
      break;
    case SettingAction::ControlsFrontButtons:
      currentSettings = &frontButtonSettings;
      break;
    case SettingAction::ControlsSideButtons:
      currentSettings = &sideButtonSettings;
      break;
    case SettingAction::ControlsPageTurnDirections:
      currentSettings = &pageTurnDirectionsSettings;
      break;
    case SettingAction::ControlsTapsGestures:
      currentSettings = &tapsGesturesSettings;
      break;
    case SettingAction::ControlsTwoFingerSwipe:
      currentSettings = &twoFingerSwipeSettings;
      break;
    case SettingAction::ControlsEdgeGestures:
      currentSettings = &edgeGestureSettings;
      break;
    case SettingAction::ControlsHaptics:
      currentSettings = &hapticsSettings;
      break;
    default:
      currentSettings = &settings;
      break;
  }
  settingsCount = static_cast<int>(currentSettings->size());
}

StrId ControlsOptionsActivity::activeSubmenuTitleId() const {
  switch (activeSubmenu) {
    case SettingAction::ControlsPowerButton:
      return StrId::STR_POWER_BUTTON;
    case SettingAction::ControlsHomeButton:
      return StrId::STR_HOME_BUTTON;
    case SettingAction::ControlsFrontButtons:
      return StrId::STR_FRONT_BUTTONS;
    case SettingAction::ControlsSideButtons:
      return StrId::STR_SIDE_BUTTONS;
    case SettingAction::ControlsPageTurnDirections:
      return StrId::STR_PAGE_TURN_DIRECTIONS;
    case SettingAction::ControlsTapsGestures:
      return StrId::STR_TAPS_AND_GESTURES;
    case SettingAction::ControlsTwoFingerSwipe:
      return StrId::STR_TWO_FINGER_SWIPE;
    case SettingAction::ControlsEdgeGestures:
      return StrId::STR_EDGE_GESTURES;
    case SettingAction::ControlsHaptics:
      return StrId::STR_HAPTICS;
    default:
      return StrId::STR_NONE_OPT;
  }
}

void ControlsOptionsActivity::openSubmenu(SettingAction action) {
  parentSubmenu = activeSubmenu;
  activeSubmenu = action;
  setCurrentSettings();
  selectedIndex = 0;
  topIndex = 0;
  if (settingsCount > 0 && (*currentSettings)[selectedIndex].type == SettingType::SECTION_HEADER) moveSelection(true);
}

void ControlsOptionsActivity::closeSubmenu() {
  activeSubmenu = parentSubmenu;
  parentSubmenu = SettingAction::None;
  setCurrentSettings();
  selectedIndex = 0;
  topIndex = 0;
}

void ControlsOptionsActivity::moveSelection(bool forward) {
  if (settingsCount <= 0) return;
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
  if (hasMetalioGestureGuide()) {
    if (isMetalioGestureFooterPage()) {
      selectedIndex = forward ? 0 : settingsCount - 1;
      topIndex = followListSelection(selectedIndex, 0, visibleRows, settingsCount);
      return;
    }
    if (forward && selectedIndex == settingsCount - 1 && !metalioGestureGuideShown) {
      topIndex = settingsCount;
      return;
    }
  }
#endif

  for (int i = 0; i < settingsCount; i++) {
    selectedIndex = forward ? ButtonNavigator::nextIndex(selectedIndex, settingsCount)
                            : ButtonNavigator::previousIndex(selectedIndex, settingsCount);
    if ((*currentSettings)[selectedIndex].type != SettingType::SECTION_HEADER) {
      topIndex = followListSelection(selectedIndex, topIndex, visibleRows, settingsCount);
      break;
    }
  }
}

bool ControlsOptionsActivity::currentSettingUsesOptionMenu(const SettingInfo& setting) {
  return setting.type == SettingType::ENUM && setting.valuePtr != nullptr &&
         (settingEnumOptionCount(setting) > 2 || setting.valuePtr == &CrossPointSettings::menuNavigation);
}

void ControlsOptionsActivity::openEnumOptionPicker(const SettingInfo& setting) {
  const size_t optionCount = settingEnumOptionCount(setting);
  if (optionCount == 0) return;

  std::vector<std::string> options;
  options.reserve(optionCount);
  for (uint8_t i = 0; i < optionCount; i++) {
    options.push_back(sideButtonOptionLabel(setting, i));
  }

  uint8_t currentIndex = 0;
  if (setting.valuePtr != nullptr) {
    currentIndex = enumDisplayIndexForRawValue(setting, SETTINGS.*(setting.valuePtr));
  }
  if (currentIndex >= optionCount) currentIndex = 0;

  const SettingInfo selectedSetting = setting;
  const auto note = setting.valuePtr == &CrossPointSettings::sideButtonChordAction && mappedInput.hasTouchHardware()
                        ? OptionPopup::Note{tr(STR_NOTE), tr(STR_TOUCHSCREEN_ESCAPE_HATCH_NOTE)}
                        : OptionPopup::Note{};
  optionPopup.show(
      setting.nameId, options, currentIndex,
      [this, selectedSetting](int selectedIndex) {
        if (selectedSetting.valuePtr != nullptr) {
          SETTINGS.*(selectedSetting.valuePtr) =
              enumRawValueForDisplayIndex(selectedSetting, static_cast<uint8_t>(selectedIndex));
          if (isTwoFingerSwipeSetting(selectedSetting.valuePtr)) {
            CrossPointSettings::normalizeTwoFingerSwipeActions(SETTINGS, selectedSetting.valuePtr);
          }
          QuickActions::settingChanged(SETTINGS, selectedSetting.valuePtr);
          SETTINGS.saveToFile();
          refreshOrientationOptions(selectedSetting.valuePtr);
        }
      },
      note);
  if (setting.valuePtr == &CrossPointSettings::menuNavigation) {
    menuNavigationNote.apply(optionPopup);
  }
  requestUpdate();
}

#if CROSSINK_APP_METALIO_GESTURE_GUIDE
bool ControlsOptionsActivity::hasMetalioGestureGuide() const {
  return activeSubmenu == SettingAction::ControlsTapsGestures || activeSubmenu == SettingAction::ControlsTwoFingerSwipe;
}

#ifdef SIMULATOR
freeink::ui::Rect ControlsOptionsActivity::simulatorMetalioGestureContinuationRect() const {
  const int16_t x = renderer.getScreenWidth() / 2;
  for (int16_t y = 0; y < renderer.getScreenHeight(); y += 4) {
    freeink::ui::Interaction hit;
    if (app.hitPublished(x, y, ACTION_ROW, hit) && hit.value == settingsCount) return hit.rect;
  }
  return {};
}
#endif
#endif

void ControlsOptionsActivity::toggleCurrentSetting() {
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
  if (isMetalioGestureFooterPage()) return;
#endif
  if (selectedIndex < 0 || selectedIndex >= settingsCount) return;
  const auto& setting = (*currentSettings)[selectedIndex];
  if (isPageGestureSettingDisabled(setting)) return;

  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
    const bool cur = SETTINGS.*(setting.valuePtr);
    SETTINGS.*(setting.valuePtr) = !cur;
    SETTINGS.saveToFile();
    refreshOrientationOptions(setting.valuePtr);
  } else if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr) {
    if (currentSettingUsesOptionMenu(setting)) {
      openEnumOptionPicker(setting);
      return;
    }
    const uint8_t cur = SETTINGS.*(setting.valuePtr);
    const uint8_t currentIndex = enumDisplayIndexForRawValue(setting, cur);
    const size_t optionCount = settingEnumOptionCount(setting);
    if (optionCount == 0) return;
    const uint8_t nextIndex = (currentIndex + 1) % static_cast<uint8_t>(optionCount);
    SETTINGS.*(setting.valuePtr) = enumRawValueForDisplayIndex(setting, nextIndex);
    if (isTwoFingerSwipeSetting(setting.valuePtr)) {
      CrossPointSettings::normalizeTwoFingerSwipeActions(SETTINGS, setting.valuePtr);
    }
    QuickActions::settingChanged(SETTINGS, setting.valuePtr);
    SETTINGS.saveToFile();
    refreshOrientationOptions(setting.valuePtr);
  } else if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr) {
    const int8_t cur = SETTINGS.*(setting.valuePtr);
    if (cur + setting.valueRange.step > setting.valueRange.max) {
      SETTINGS.*(setting.valuePtr) = setting.valueRange.min;
    } else {
      SETTINGS.*(setting.valuePtr) = cur + setting.valueRange.step;
    }
    SETTINGS.saveToFile();
  } else if (setting.type == SettingType::ACTION) {
    if (setting.action == SettingAction::QuickActions) {
      startActivityForResult(std::make_unique<QuickActionsActivity>(renderer, mappedInput),
                             [](const ActivityResult&) { SETTINGS.saveToFile(); });
      return;
    }
    if (setting.action == SettingAction::RemapFrontButtons) {
      startActivityForResult(std::make_unique<ButtonRemapActivity>(renderer, mappedInput, false, true),
                             [](const ActivityResult&) { SETTINGS.saveToFile(); });
      return;
    }
    if (setting.action == SettingAction::RemapFrontButtonsReader) {
      startActivityForResult(std::make_unique<ButtonRemapActivity>(renderer, mappedInput, true, true),
                             [](const ActivityResult&) { SETTINGS.saveToFile(); });
      return;
    }
  } else if (setting.type == SettingType::SUBMENU) {
    openSubmenu(setting.action);
    return;
  }
}

void ControlsOptionsActivity::loop() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer)) {
    if (activeSubmenu != SettingAction::None) {
      closeSubmenu();
      requestUpdate();
      return;
    }
    SETTINGS.saveToFile();
    finish();
    return;
  }
  if (mappedInput.wasHomeGesture()) {
    finish();
    return;
  }
  if (uiReady) {
    const fui::InputSnapshot snap = touchSnapshotFrom(mappedInput);
    if (snap.touchPressed || snap.touchReleased) {
      const auto event = routeUiWithHaptics(app, snap);
      if (app.invalidated()) requestUpdate();
      if (event) return;
    }
  }

  if (mappedInput.hasTouch()) {
    const auto swipe = mappedInput.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
      const int delta = swipe == MappedInputManager::SwipeDir::Up ? visibleRows : -visibleRows;
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
      int next = scrollListBy(topIndex, delta, visibleRows, settingsCount);
      if (hasMetalioGestureGuide()) {
        if (isMetalioGestureFooterPage()) {
          next = delta > 0 ? topIndex : scrollListBy(settingsCount, 0, visibleRows, settingsCount);
        } else if (delta > 0 && next == topIndex && !metalioGestureGuideShown) {
          next = settingsCount;
        }
      }
#else
      const int next = scrollListBy(topIndex, delta, visibleRows, settingsCount);
#endif
      if (next != topIndex) {
        topIndex = next;
        requestUpdate();
      }
      return;
    }
  }

  buttonNavigator.onNextRelease([this] {
    moveSelection(true);
    requestUpdate();
  });

  buttonNavigator.onPreviousRelease([this] {
    moveSelection(false);
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (mappedInput.isCapacitiveFrontEdge(MappedInputManager::Button::Confirm, true)) {
      haptic_feedback::touch();
    }
    toggleCurrentSetting();
    requestUpdate();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (activeSubmenu != SettingAction::None) {
      closeSubmenu();
      requestUpdate();
      return;
    }
    SETTINGS.saveToFile();
    finish();
    return;
  }
}

void ControlsOptionsActivity::optionsScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<ControlsOptionsActivity*>(user)->buildOptionsScreen(screen);
}

void ControlsOptionsActivity::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<ControlsOptionsActivity*>(user);
  if (self->optionPopup.isActive()) return;
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
  if (self->hasMetalioGestureGuide() && event.value == self->settingsCount) {
    self->topIndex = self->settingsCount;
    self->app.clearTapFlash();
    self->requestUpdate();
    return;
  }
#endif
  if (event.value < 0 || event.value >= self->settingsCount) return;
  if ((*self->currentSettings)[event.value].type == SettingType::SECTION_HEADER) return;
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
  if (self->isMetalioGestureFooterPage()) {
    self->topIndex = scrollListBy(self->settingsCount, 0, self->visibleRows, self->settingsCount);
  }
#endif
  self->selectedIndex = event.value;
  self->app.clearTapFlash();
  self->toggleCurrentSetting();
}

void ControlsOptionsActivity::buildOptionsScreen(UiApp::ScreenType& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, !mappedInput.hasTouchHardware(), false);
  setUiContentMargin(screen, renderer,
                     fui::Insets{static_cast<int16_t>(TouchHeaderBackButton::contentTop(renderer, mappedInput, safe.y)),
                                 static_cast<int16_t>(renderer.getScreenWidth() - safe.x - safe.width),
                                 static_cast<int16_t>(renderer.getScreenHeight() - safe.y - safe.height),
                                 static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  const StrId submenuTitleId = activeSubmenuTitleId();
  if (submenuTitleId != StrId::STR_NONE_OPT) {
    fui::TextStyle titleStyle = screen.theme().smallText;
    titleStyle.bold = true;
    titleStyle.maxLines = 1;
    const int16_t titleHeight = screen.target().lineHeight(titleStyle.font);
    fui::Rect titleRect = screen.takeTop(titleHeight, static_cast<int16_t>(metrics.verticalSpacing));
    const int16_t sidePadding = static_cast<int16_t>(metrics.contentSidePadding);
    titleRect.x = static_cast<int16_t>(titleRect.x + sidePadding);
    titleRect.width = static_cast<int16_t>(titleRect.width > sidePadding * 2 ? titleRect.width - sidePadding * 2 : 0);
    screen.target().text(titleRect, I18N.get(submenuTitleId), titleStyle);
  }

  if (activeSubmenu == SettingAction::ControlsPageTurnDirections) {
#ifdef SIMULATOR
    simulatorPageTurnHelpComplete =
#endif
        drawSettingsHelpText(screen, renderer, static_cast<int16_t>(metrics.contentSidePadding),
                             tr(STR_PAGE_TURN_DIRECTIONS_HELP));
  }

  const auto& currentSettingsList = *currentSettings;
  const std::string leftUpLabel = sideButtonGroupLabel(true);
  const std::string rightDownLabel = sideButtonGroupLabel(false);
  std::vector<std::string> values(currentSettingsList.size());
  std::vector<fui::ListItem> items;
  items.reserve(currentSettingsList.size());
  for (size_t i = 0; i < currentSettingsList.size(); ++i) {
    const auto& setting = currentSettingsList[i];
    if (isPageGestureSettingDisabled(setting)) {
      values[i] = tr(STR_DISABLED);
    } else if (settingShowsNavigationCaret(setting)) {
      values[i] = ">";
    } else if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
      values[i] = SETTINGS.*(setting.valuePtr) ? tr(STR_ON) : tr(STR_OFF);
    } else if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr) {
      const uint8_t displayValue = enumDisplayIndexForRawValue(setting, SETTINGS.*(setting.valuePtr));
      values[i] = sideButtonOptionLabel(setting, displayValue < settingEnumOptionCount(setting) ? displayValue : 0);
    } else if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr) {
      values[i] = std::to_string(SETTINGS.*(setting.valuePtr));
    }

    const bool isSectionHeader = setting.type == SettingType::SECTION_HEADER;
    fui::ListItem item;
    item.enabled = !isPageGestureSettingDisabled(setting);
    const fui::BitmapRef directionIcon = swipeActionIcon(setting.nameId);
    const char* sectionLabel =
        activeSubmenu == SettingAction::ControlsSideButtons
            ? (setting.nameId == StrId::STR_DIR_LEFT ? leftUpLabel.c_str() : rightDownLabel.c_str())
            : I18N.get(setting.nameId);
    item.label = isSectionHeader ? uiListSectionHeaderLabel(values[i], sectionLabel)
                                 : (directionIcon ? "" : I18N.get(setting.nameId));
    item.icon = directionIcon;
    if (!isSectionHeader && !values[i].empty()) item.value = values[i].c_str();
    item.isHeader = isSectionHeader;
    item.toggle = !isSectionHeader && setting.type == SettingType::TOGGLE;
    if (item.toggle) {
      item.toggleChecked = setting.valuePtr != nullptr && SETTINGS.*(setting.valuePtr) != 0;
      item.value = nullptr;
    }
    item.actionValue = static_cast<int16_t>(i);
    items.push_back(item);
  }

  auto props = makeUiListProps();
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.selectedIndex = static_cast<int16_t>(selectedIndex);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.valueInset = 8;
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = 2;
  if (activeSubmenu == SettingAction::ControlsSideButtons ||
      (deviceUsesMetalioFrontButtons() && activeSubmenu == SettingAction::ControlsFrontButtons)) {
    props.headerText = screen.theme().smallText;
    props.headerText.bold = true;
  }
  configureUiListSectionHeaders(props, screen.theme());
  const auto rows = configureUiList(props, screen.theme(), screen.body());
#ifdef SIMULATOR
  if (activeSubmenu == SettingAction::ControlsPageTurnDirections) simulatorPageTurnHelpComplete &= rows > 0;
#endif
  visibleRows = rows > 0 ? rows : 1;
#if CROSSINK_APP_METALIO_GESTURE_GUIDE
  const bool footerPage = isMetalioGestureFooterPage();
  if (!footerPage) topIndex = scrollListBy(topIndex, 0, visibleRows, settingsCount);
  props.topIndex = static_cast<uint16_t>(topIndex);
  metalioGestureGuideShown =
      hasMetalioGestureGuide() &&
      drawMetalioGestureFooter(screen, renderer, static_cast<int16_t>(metrics.contentSidePadding), props, footerPage);
#ifdef SIMULATOR
  simulatorMetalioGestureGuideComplete = metalioGestureGuideShown;
#endif
  if (!metalioGestureGuideShown && !footerPage) {
    if (hasMetalioGestureGuide()) {
      drawMetalioGestureContinuation(screen, props, items);
    } else {
      screen.list(props);
    }
  }
#else
  topIndex = scrollListBy(topIndex, 0, visibleRows, settingsCount);
  props.topIndex = static_cast<uint16_t>(topIndex);
  screen.list(props);
#endif
}

void ControlsOptionsActivity::render(RenderLock&&) {
  if (optionPopup.processRender(renderer, mappedInput)) return;

  renderer.clearScreen();

  Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, !mappedInput.hasTouchHardware(), false);
  header.x = safe.x;
  header.width = safe.width;
  if (mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, uiTarget, header, tr(STR_CAT_CONTROLS), true);
  } else {
    GUI.drawHeader(renderer, header, tr(STR_CAT_CONTROLS), nullptr, true);
  }

  uiReady = false;
  renderUiApp(app, uiTarget);
  uiReady = true;

  const bool currentIsAction = selectedIndex >= 0 && selectedIndex < settingsCount &&
                               ((*currentSettings)[selectedIndex].type == SettingType::ACTION ||
                                (*currentSettings)[selectedIndex].type == SettingType::SUBMENU ||
                                currentSettingUsesOptionMenu((*currentSettings)[selectedIndex]));
  const auto labels =
      mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), currentIsAction ? tr(STR_SELECT) : tr(STR_TOGGLE),
                            tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4, true);

  renderer.displayBuffer();
}
