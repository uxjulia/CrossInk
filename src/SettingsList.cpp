#include "SettingsList.h"

#include <span>

#include "SettingLabels.h"
#include "sync/DocumentMatching.h"
#include "util/ImageDisplayMode.h"

namespace {
using Settings = CrossPointSettings;

// Static definitions are plain data, so the labels, values and field pointers
// live in flash. Only the descriptor currently being visited is expanded.
struct SettingDef {
  StrId name;
  SettingType type;
  uint8_t Settings::* field = nullptr;
  uint16_t Settings::* field16 = nullptr;
  std::initializer_list<StrId> labels{};
  std::initializer_list<uint8_t> raw{};
  SettingInfo::ValueRange range{};
  SettingAction action = SettingAction::None;
  const char* key = nullptr;
  StrId category = StrId::STR_NONE_OPT;
};

constexpr SettingDef toggle(StrId name, uint8_t Settings::* field, const char* key = nullptr,
                            StrId category = StrId::STR_NONE_OPT) {
  return {.name = name, .type = SettingType::TOGGLE, .field = field, .key = key, .category = category};
}

constexpr SettingDef value(StrId name, uint8_t Settings::* field, SettingInfo::ValueRange range,
                           const char* key = nullptr, StrId category = StrId::STR_NONE_OPT) {
  return {.name = name, .type = SettingType::VALUE, .field = field, .range = range, .key = key, .category = category};
}

constexpr SettingDef value16(StrId name, uint16_t Settings::* field, SettingInfo::ValueRange range,
                             const char* key = nullptr, StrId category = StrId::STR_NONE_OPT) {
  return {.name = name, .type = SettingType::VALUE, .field16 = field, .range = range, .key = key, .category = category};
}

constexpr SettingDef submenu(StrId name, SettingAction action) {
  return {.name = name, .type = SettingType::SUBMENU, .action = action};
}

template <size_t N>
constexpr bool validDefinitions(const SettingDef (&defs)[N]) {
  for (const auto& def : defs) {
    if ((def.type == SettingType::TOGGLE || def.type == SettingType::ENUM || def.type == SettingType::VALUE) &&
        (bool(def.field) == bool(def.field16) || !def.key))
      return false;
    if (def.type == SettingType::VALUE && (def.range.max < def.range.min || !def.range.step)) return false;
    if (def.type == SettingType::ENUM &&
        (def.labels.size() == 0 || (def.raw.size() != 0 && def.labels.size() != def.raw.size())))
      return false;
  }
  return true;
}

void emitDefinitions(std::span<const SettingDef> defs, SettingVisitor visitor, void* context) {
  for (const auto& def : defs) {
    SettingInfo setting{};
    setting.nameId = def.name;
    setting.type = def.type;
    setting.valuePtr = def.field;
    setting.value16Ptr = def.field16;
    if (def.labels.size()) setting.enumValues.assign(def.labels);
    if (def.raw.size()) setting.enumRawValues.assign(def.raw);
    setting.valueRange = def.range;
    setting.action = def.action;
    setting.key = def.key;
    setting.category = def.category;
    visitor(std::move(setting), context);
  }
}
}  // namespace

// Stream one descriptor at a time for persistence. No process-lifetime catalog,
// and saving settings never needs a full temporary UI list.
void forEachBaseSetting(SettingVisitor visitor, void* context) {
  const auto add = [visitor, context](SettingInfo setting) { visitor(std::move(setting), context); };
  // --- Display ---
  {
    auto sleepScreen = buildSleepScreenSetting();
    if (!gpio.deviceIsX3()) {
      removeEnumRawValue(sleepScreen, static_cast<uint8_t>(CrossPointSettings::MINIMAL_STATS_SLEEP));
    }
    add(std::move(sleepScreen));
  }
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_SLEEP_COVER_MODE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::sleepScreenCoverMode,
         .labels = {StrId::STR_FIT, StrId::STR_CROP},
         .key = "sleepScreenCoverMode",
         .category = StrId::STR_CAT_DISPLAY},
        {.name = StrId::STR_SLEEP_COVER_FILTER,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::sleepScreenCoverFilter,
         .labels = {StrId::STR_NONE_OPT, StrId::STR_FILTER_CONTRAST, StrId::STR_INVERTED},
         .key = "sleepScreenCoverFilter",
         .category = StrId::STR_CAT_DISPLAY},
        toggle(StrId::STR_QUICK_RESUME_TIMEOUT, &CrossPointSettings::quickResumeSleepScreen, "quickResumeSleepScreen",
               StrId::STR_CAT_DISPLAY),
        {.name = StrId::STR_HIDE_CLOCK,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::hideClock,
         .labels = {StrId::STR_NEVER, StrId::STR_IN_READER, StrId::STR_ALWAYS},
         .raw = {CrossPointSettings::HIDE_CLOCK_NEVER, CrossPointSettings::HIDE_CLOCK_IN_READER,
                 CrossPointSettings::HIDE_CLOCK_ALWAYS},
         .key = "hideClock",
         .category = StrId::STR_CAT_DISPLAY},
        {.name = StrId::STR_REFRESH_FREQ,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::refreshFrequency,
         .labels = {StrId::STR_PAGES_1, StrId::STR_PAGES_5, StrId::STR_PAGES_10, StrId::STR_PAGES_15,
                    StrId::STR_PAGES_30, StrId::STR_NEVER},
         .raw = {CrossPointSettings::REFRESH_1, CrossPointSettings::REFRESH_5, CrossPointSettings::REFRESH_10,
                 CrossPointSettings::REFRESH_15, CrossPointSettings::REFRESH_30, CrossPointSettings::REFRESH_NEVER},
         .key = "refreshFrequency",
         .category = StrId::STR_CAT_DISPLAY},
        toggle(StrId::STR_READER_DARK_MODE, &CrossPointSettings::screenInverted, "screenInverted",
               StrId::STR_CAT_DISPLAY),
        toggle(StrId::STR_DARK_MODE_SCHEDULE, &CrossPointSettings::darkModeScheduleEnabled, "darkModeScheduleEnabled",
               StrId::STR_CAT_DISPLAY),
        value(StrId::STR_DARK_MODE_ON_AT, &CrossPointSettings::darkModeOnSlot, {0, DarkModeSchedule::kSlotCount - 1, 1},
              "darkModeOnSlot", StrId::STR_CAT_DISPLAY),
        value(StrId::STR_DARK_MODE_OFF_AT, &CrossPointSettings::darkModeOffSlot,
              {0, DarkModeSchedule::kSlotCount - 1, 1}, "darkModeOffSlot", StrId::STR_CAT_DISPLAY),
        {.name = StrId::STR_UI_THEME,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::uiTheme,
         .labels = {StrId::STR_THEME_CLASSIC, StrId::STR_THEME_MINIMAL, StrId::STR_THEME_DASHBOARD,
                    StrId::STR_THEME_LYRA, StrId::STR_THEME_LYRA_EXTENDED, StrId::STR_THEME_LYRA_CAROUSEL,
                    StrId::STR_THEME_ROUNDEDRAFF, StrId::STR_THEME_COVER_GRID},
         .raw = {CrossPointSettings::UI_THEME::CLASSIC, CrossPointSettings::UI_THEME::MINIMAL,
                 CrossPointSettings::UI_THEME::DASHBOARD, CrossPointSettings::UI_THEME::LYRA,
                 CrossPointSettings::UI_THEME::LYRA_3_COVERS, CrossPointSettings::UI_THEME::LYRA_CAROUSEL,
                 CrossPointSettings::UI_THEME::ROUNDEDRAFF, CrossPointSettings::UI_THEME::COVER_GRID},
         .key = "uiTheme",
         .category = StrId::STR_CAT_DISPLAY},
        toggle(StrId::STR_SWAP_LIBRARY_FILE_BROWSER, &CrossPointSettings::swapLibraryFileBrowser,
               "swapLibraryFileBrowser", StrId::STR_CAT_DISPLAY),
        {.name = StrId::STR_UI_SCALE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::uiScale,
         .labels = {StrId::STR_SMALL, StrId::STR_LARGE},
         .raw = {CrossPointSettings::UI_SCALE_SMALL, CrossPointSettings::UI_SCALE_LARGE},
         .key = "uiScale",
         .category = StrId::STR_CAT_DISPLAY},
        toggle(StrId::STR_LIBRARY_USE_METADATA, &CrossPointSettings::libraryUseMetadata, "libraryUseMetadata",
               StrId::STR_CAT_DISPLAY),
        toggle(StrId::STR_SUNLIGHT_FADING_FIX, &CrossPointSettings::fadingFix, "fadingFix", StrId::STR_CAT_DISPLAY),
        toggle(StrId::STR_RESTORE_LIGHT_ON_WAKE, &CrossPointSettings::frontlightRestoreOnWake,
               "frontlightRestoreOnWake", StrId::STR_CAT_DISPLAY),

        // Kept in the shared catalog for persistence and the web API. On-device,
        // these values are presented only by Display > Frontlight.
        toggle(StrId::STR_FRONTLIGHT_SCHEDULE, &CrossPointSettings::frontlightScheduleEnabled,
               "frontlightScheduleEnabled", StrId::STR_CAT_DISPLAY),
        value16(StrId::STR_START, &CrossPointSettings::frontlightScheduleStart,
                {0, FrontlightSchedule::kUnsetTimeOfDay, 1}, "frontlightScheduleStart", StrId::STR_CAT_DISPLAY),
        value16(StrId::STR_END, &CrossPointSettings::frontlightScheduleEnd, {0, FrontlightSchedule::kUnsetTimeOfDay, 1},
                "frontlightScheduleEnd", StrId::STR_CAT_DISPLAY),

        // --- Reader ---
        // Built-in font-family entry. Replaced per-call with a registry-aware
        // version when SD fonts are installed.
        {.name = StrId::STR_FONT_FAMILY,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::fontFamily,
         .labels = {StrId::STR_LEXEND_DECA, StrId::STR_BITTER},
         .key = "fontFamily",
         .category = StrId::STR_CAT_READER},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  add(buildBuiltinFontSizeSetting());
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_SD_FONT_SIZE_RANGE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::sdFontSizeRange,
         .labels = {StrId::STR_FONT_RANGE_TEENSY, StrId::STR_FONT_RANGE_TINY, StrId::STR_FONT_RANGE_XLARGE,
                    StrId::STR_FONT_RANGE_ALL},
         .raw = {CrossPointSettings::SD_FONT_RANGE_TEENSY, CrossPointSettings::SD_FONT_RANGE_TINY,
                 CrossPointSettings::SD_FONT_RANGE_XLARGE, CrossPointSettings::SD_FONT_RANGE_ALL},
         .key = "sdFontSizeRange",
         .category = StrId::STR_CAT_READER},
        value(StrId::STR_LINE_SPACING, &CrossPointSettings::lineHeightPercent,
              {CrossPointSettings::MIN_LINE_HEIGHT_PERCENT, CrossPointSettings::MAX_LINE_HEIGHT_PERCENT,
               CrossPointSettings::LINE_HEIGHT_PERCENT_STEP},
              "lineHeightPercent", StrId::STR_CAT_READER),
        toggle(StrId::STR_EPUB_AUTO_FIT_LINE_SPACING, &CrossPointSettings::epubAutoFitLineSpacing,
               "epubAutoFitLineSpacing", StrId::STR_CAT_READER),
        value(StrId::STR_WORD_SPACING, &CrossPointSettings::wordSpacing, {0, CrossPointSettings::MAX_WORD_SPACING, 1},
              "wordSpacing", StrId::STR_CAT_READER),
        value(StrId::STR_CHARACTER_SPACING, &CrossPointSettings::characterSpacing,
              {0, CrossPointSettings::MAX_CHARACTER_SPACING, 1}, "characterSpacing", StrId::STR_CAT_READER),
        {.name = StrId::STR_ORIENTATION,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::orientation,
         .labels = SettingLabels::orientation,
         .raw = {CrossPointSettings::PORTRAIT, CrossPointSettings::LANDSCAPE_CW, CrossPointSettings::LANDSCAPE_CCW,
                 CrossPointSettings::INVERTED},
         .key = "orientation",
         .category = StrId::STR_CAT_READER},
        submenu(StrId::STR_SCREEN_MARGIN, SettingAction::ScreenMargin),
        value(StrId::STR_TOP_BOTTOM, &CrossPointSettings::screenMarginVertical,
              {CrossPointSettings::MIN_SCREEN_MARGIN, CrossPointSettings::MAX_SCREEN_MARGIN,
               CrossPointSettings::SCREEN_MARGIN_SMALL_STEP},
              "screenMarginVertical", StrId::STR_CAT_READER),
        value(StrId::STR_LEFT_RIGHT, &CrossPointSettings::screenMarginHorizontal,
              {CrossPointSettings::MIN_SCREEN_MARGIN, CrossPointSettings::MAX_SCREEN_MARGIN,
               CrossPointSettings::SCREEN_MARGIN_SMALL_STEP},
              "screenMarginHorizontal", StrId::STR_CAT_READER),
        toggle(StrId::STR_PUBLISHER_PAGE_NUMBERS, &CrossPointSettings::publisherPageNumbers, "publisherPageNumbers",
               StrId::STR_CAT_READER),
        {.name = StrId::STR_PARA_ALIGNMENT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::paragraphAlignment,
         .labels = SettingLabels::alignment,
         .key = "paragraphAlignment",
         .category = StrId::STR_CAT_READER},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#if CROSSINK_SCALABLE_FONTS
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_PUBLISHER_FONTS,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::publisherFonts,
         .labels = SettingLabels::publisherFonts,
         .key = "publisherFonts",
         .category = StrId::STR_CAT_READER},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#endif
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_EMBEDDED_STYLE, &CrossPointSettings::embeddedStyle, "embeddedStyle", StrId::STR_CAT_READER),
        toggle(StrId::STR_HYPHENATION, &CrossPointSettings::hyphenationEnabled, "hyphenationEnabled",
               StrId::STR_CAT_READER),
        {.name = StrId::STR_RULED_LINES,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::ruledLines,
         .labels = SettingLabels::ruledLines,
         .key = "ruledLines",
         .category = StrId::STR_CAT_READER},
        {.name = StrId::STR_TEXT_DARKNESS,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::textDarkness,
         .labels = SettingLabels::textDarkness,
         .key = "textDarkness",
         .category = StrId::STR_CAT_READER},
        toggle(StrId::STR_TEXT_AA, &CrossPointSettings::textAntiAliasing, "textAntiAliasing", StrId::STR_CAT_READER),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#if FREEINK_DEVICE_EEGO_A4
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_TWO_TONE_TEXT_AA, &CrossPointSettings::twoToneTextAA, "twoToneTextAA", StrId::STR_CAT_READER),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#endif
  add(SettingInfo::DynamicEnum(
      StrId::STR_IMAGES, SettingLabels::images,
      [] { return ImageDisplayMode::selected(SETTINGS.imageRendering, SETTINGS.imageGrayscale); },
      [](const uint8_t mode) { ImageDisplayMode::apply(mode, SETTINGS.imageRendering, SETTINGS.imageGrayscale); },
      "imageRendering", StrId::STR_CAT_READER));
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_DISABLE_TOUCHSCREEN, &CrossPointSettings::disableReaderTouchscreen,
               "disableReaderTouchscreen", StrId::STR_CAT_READER),
        toggle(StrId::STR_EXTRA_SPACING, &CrossPointSettings::extraParagraphSpacing, "extraParagraphSpacing",
               StrId::STR_CAT_READER),
        {.name = StrId::STR_PARAGRAPH_INDENTATION,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::paragraphIndentation,
         .labels = SettingLabels::paragraphIndentation,
         .key = "paragraphIndentation",
         .category = StrId::STR_CAT_READER},
        toggle(StrId::STR_FOCUS_READING, &CrossPointSettings::focusReadingEnabled, "focusReadingEnabled",
               StrId::STR_CAT_READER),
        toggle(StrId::STR_GUIDE_READING, &CrossPointSettings::guideReadingEnabled, "guideReadingEnabled",
               StrId::STR_CAT_READER),
        {.name = StrId::STR_INDEXING_METHOD,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::indexingMethod,
         .labels = {StrId::STR_INDEXING_INCREMENTAL, StrId::STR_INDEXING_FULL_SECTION},
         .key = "indexingMethod",
         .category = StrId::STR_CAT_READER},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }

  // --- Controls ---
#if FREEINK_DEVICE_METALIO_EINK4_PLUS || defined(SIMULATOR_DEVICE_METALIO_EINK4_PLUS)
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_HAPTIC_PAGE_TURNS, &CrossPointSettings::hapticPageTurns, "hapticPageTurns",
               StrId::STR_CAT_CONTROLS),
        toggle(StrId::STR_HAPTIC_MENUS, &CrossPointSettings::hapticMenus, "hapticMenus", StrId::STR_CAT_CONTROLS),
        {.name = StrId::STR_HAPTIC_STRENGTH,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::hapticStrength,
         .labels = {StrId::STR_SENSITIVITY_LOW, StrId::STR_MEDIUM, StrId::STR_SENSITIVITY_HIGH},
         .key = "hapticStrength",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#endif
#if CROSSINK_APP_CAP_TOUCH
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_WORD_HOLD_ACTION,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::wordHoldAction,
         .labels = {StrId::STR_LOOKUP_SHORT, StrId::STR_CLIP, StrId::STR_ASK},
         .key = "wordHoldAction",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#endif
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_PINCH_FONT_RESIZE, &CrossPointSettings::pinchFontResizeEnabled, "pinchFontResizeEnabled",
               StrId::STR_CAT_CONTROLS),
        toggle(StrId::STR_TWO_FINGER_ROTATION, &CrossPointSettings::twoFingerRotationEnabled,
               "twoFingerRotationEnabled", StrId::STR_CAT_CONTROLS),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  static constexpr std::initializer_list<StrId> twoFingerSwipeActions = {
      StrId::STR_NOT_SET,          StrId::STR_INCREASE_BRIGHTNESS, StrId::STR_DECREASE_BRIGHTNESS,
      StrId::STR_INCREASE_WARMTH,  StrId::STR_DECREASE_WARMTH,     StrId::STR_NEXT_CHAPTER,
      StrId::STR_PREVIOUS_CHAPTER, StrId::STR_INCREASE_FONT_SIZE,  StrId::STR_DECREASE_FONT_SIZE,
      StrId::STR_BACK_HOME,        StrId::STR_HOME_READER,         StrId::STR_SELECT_CHAPTER,
      StrId::STR_SEARCH_BOOK,      StrId::STR_ZOOM_IMAGE,          StrId::STR_DISABLE_PAGE_TURN_GESTURES,
      StrId::STR_ROTATE_CCW,       StrId::STR_ROTATE_CW,
  };
  static constexpr std::initializer_list<uint8_t> twoFingerSwipeActionValues = {
      CrossPointSettings::TWO_FINGER_SWIPE_NOT_SET,
      CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_BRIGHTNESS,
      CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_BRIGHTNESS,
      CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_WARMTH,
      CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_WARMTH,
      CrossPointSettings::TWO_FINGER_SWIPE_NEXT_CHAPTER,
      CrossPointSettings::TWO_FINGER_SWIPE_PREVIOUS_CHAPTER,
      CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_FONT_SIZE,
      CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_FONT_SIZE,
      CrossPointSettings::TWO_FINGER_SWIPE_BACK_HOME,
      CrossPointSettings::TWO_FINGER_SWIPE_HOME_READER,
      CrossPointSettings::TWO_FINGER_SWIPE_SELECT_CHAPTER,
      CrossPointSettings::TWO_FINGER_SWIPE_SEARCH_BOOK,
      CrossPointSettings::TWO_FINGER_SWIPE_ZOOM_IMAGE,
      CrossPointSettings::TWO_FINGER_SWIPE_TOGGLE_PAGE_TURN_GESTURES,
      CrossPointSettings::TWO_FINGER_SWIPE_ROTATE_CCW,
      CrossPointSettings::TWO_FINGER_SWIPE_ROTATE_CW,
  };
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_TWO_FINGER_SWIPE_UP,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::twoFingerSwipeUp,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "twoFingerSwipeUp",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_TWO_FINGER_SWIPE_DOWN,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::twoFingerSwipeDown,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "twoFingerSwipeDown",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_TWO_FINGER_SWIPE_LEFT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::twoFingerSwipeLeft,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "twoFingerSwipeLeft",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_TWO_FINGER_SWIPE_RIGHT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::twoFingerSwipeRight,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "twoFingerSwipeRight",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#if defined(CROSSINK_APP_CAP_TOUCH) && CROSSINK_APP_CAP_TOUCH
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_LEFT_EDGE_UP,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::leftEdgeUp,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "leftEdgeUp",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_LEFT_EDGE_DOWN,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::leftEdgeDown,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "leftEdgeDown",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_RIGHT_EDGE_UP,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::rightEdgeUp,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "rightEdgeUp",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_RIGHT_EDGE_DOWN,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::rightEdgeDown,
         .labels = twoFingerSwipeActions,
         .raw = twoFingerSwipeActionValues,
         .key = "rightEdgeDown",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#endif
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_ORIENTATION_AWARE, &CrossPointSettings::sideButtonOrientationAware,
               "sideButtonOrientationAware", StrId::STR_CAT_CONTROLS),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  add(buildSideButtonActionSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::sideButtonUpShort,
                                   "sideButtonUpShort"));
  add(buildSideButtonActionSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::sideButtonUpLong,
                                   "sideButtonUpLong"));
  add(buildSideButtonActionSetting(StrId::STR_DOUBLE_PRESS_ACTION, &CrossPointSettings::sideButtonUpDouble,
                                   "sideButtonUpDouble"));
  add(buildSideButtonActionSetting(StrId::STR_DOUBLE_PRESS_ACTION, &CrossPointSettings::sideButtonDownDouble,
                                   "sideButtonDownDouble"));
  add(buildSideButtonActionSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::sideButtonDownShort,
                                   "sideButtonDownShort"));
  add(buildSideButtonActionSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::sideButtonDownLong,
                                   "sideButtonDownLong"));
  if constexpr (deviceUsesMetalioFrontButtons()) {
    add(buildShortcutSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::sideShortcutPressAction,
                             "sideShortcutPressAction", ShortcutOptionCatalog::SideShortcut));
    add(buildShortcutSetting(StrId::STR_DOUBLE_PRESS_ACTION, &CrossPointSettings::sideShortcutDoubleTapAction,
                             "sideShortcutDoubleTapAction", ShortcutOptionCatalog::SideShortcutOptional));
    add(buildShortcutSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::sideShortcutLongPressAction,
                             "sideShortcutLongPressAction", ShortcutOptionCatalog::SideShortcutOptional));
  }
  {
    static constexpr std::initializer_list<StrId> metalioLabels = {StrId::STR_OFF, StrId::STR_ON};
    static constexpr std::initializer_list<StrId> standardLabels = {StrId::STR_NO, StrId::STR_NAV_BUTTONS,
                                                                    StrId::STR_ALL_BUTTONS};
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_ORIENTATION_AWARE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::frontButtonOrientationAware,
         .labels = deviceUsesMetalioFrontButtons() ? metalioLabels : standardLabels,
         .key = "frontButtonOrientationAware",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }

  {
    const auto addPageTurnDirection = [&](const StrId label, uint8_t CrossPointSettings::* ptr, const char* key) {
      add(SettingInfo::Enum(label, ptr, {StrId::STR_PREV_PAGE, StrId::STR_NEXT_PAGE}, key, StrId::STR_CAT_CONTROLS)
              .withEnumRawValues(
                  {CrossPointSettings::PAGE_DIRECTION_PREVIOUS, CrossPointSettings::PAGE_DIRECTION_NEXT}));
    };
    addPageTurnDirection(StrId::STR_PAGE_TURN_LEFT, &CrossPointSettings::pageTurnLeft, "pageTurnLeft");
    addPageTurnDirection(StrId::STR_PAGE_TURN_RIGHT, &CrossPointSettings::pageTurnRight, "pageTurnRight");
    addPageTurnDirection(StrId::STR_PAGE_TURN_UP, &CrossPointSettings::pageTurnUp, "pageTurnUp");
    addPageTurnDirection(StrId::STR_PAGE_TURN_DOWN, &CrossPointSettings::pageTurnDown, "pageTurnDown");
  }

  add(buildShortcutSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::shortPwrBtn, "shortPwrBtn",
                           ShortcutOptionCatalog::PowerButton));
  auto doublePower = buildShortcutSetting(StrId::STR_DOUBLE_PRESS_ACTION, &CrossPointSettings::doublePwrBtn,
                                          "doublePwrBtn", ShortcutOptionCatalog::PowerButton);
  // Double-press recognition runs only while awake; waking remains a separate setting.
  removeEnumRawValue(doublePower, CrossPointSettings::WAKE_ONLY);
  removeEnumRawValue(doublePower, CrossPointSettings::SLEEP);
  add(std::move(doublePower));
  // Persist IMU preferences even when the hardware probe fails.
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_TILT_PAGE_TURN, &CrossPointSettings::tiltPageTurn, "tiltPageTurn", StrId::STR_CAT_CONTROLS),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  add(SettingInfo::Enum(StrId::STR_TILT_PAGE_TURN_DIRECTION, &CrossPointSettings::tiltPageTurnDirection,
#if CROSSINK_APP_DEVICE_X4CLASSIC || defined(SIMULATOR_DEVICE_X4_CLASSIC)
                        // X4 Classic's X-axis has the opposite sign from the original X3 calibration.
                        // Keep the stored direction, but name its physical motion accurately.
                        {StrId::STR_TILT_DIRECTION_LEFT_RIGHT_INVERTED, StrId::STR_TILT_DIRECTION_LEFT_RIGHT,
                         StrId::STR_TILT_DIRECTION_FORWARD_BACK, StrId::STR_TILT_DIRECTION_FORWARD_BACK_INVERTED},
#else
                        {StrId::STR_TILT_DIRECTION_LEFT_RIGHT, StrId::STR_TILT_DIRECTION_LEFT_RIGHT_INVERTED,
                         StrId::STR_TILT_DIRECTION_FORWARD_BACK, StrId::STR_TILT_DIRECTION_FORWARD_BACK_INVERTED},
#endif
                        "tiltPageTurnDirection", StrId::STR_CAT_CONTROLS));
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_TILT_SENSITIVITY,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::tiltSensitivity,
         .labels = {StrId::STR_SENSITIVITY_LOW, StrId::STR_SENSITIVITY_NORMAL, StrId::STR_SENSITIVITY_HIGH},
         .key = "tiltSensitivity",
         .category = StrId::STR_CAT_CONTROLS},
        toggle(StrId::STR_TILT_NEXT_PAGE_ONLY, &CrossPointSettings::tiltNextPageOnly, "tiltNextPageOnly",
               StrId::STR_CAT_CONTROLS),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  add(buildShortcutSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::longPwrBtn, "longPwrBtn",
                           ShortcutOptionCatalog::PowerButton));
  add(buildShortcutSetting(StrId::STR_POWER_BUTTON_CHORD, &CrossPointSettings::powerChordAction, "powerChordAction",
                           ShortcutOptionCatalog::ButtonChord));
  add(buildShortcutSetting(StrId::STR_SIDE_BUTTON_CHORD, &CrossPointSettings::sideButtonChordAction,
                           "sideButtonChordAction", ShortcutOptionCatalog::ButtonChord));
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_IN_READER,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::homeButtonInReaderEnabled,
         .labels = {StrId::STR_ENABLED, StrId::STR_DISABLED},
         .raw = {1, 0},
         .key = "homeButtonInReaderEnabled",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  add(buildHomeButtonActionSetting(StrId::STR_HOME_BUTTON_TAP, &CrossPointSettings::homeButtonTapAction,
                                   "homeButtonTapAction"));
  add(buildHomeButtonActionSetting(StrId::STR_HOME_BUTTON_DOUBLE_TAP, &CrossPointSettings::homeButtonDoubleTapAction,
                                   "homeButtonDoubleTapAction"));
  add(buildHomeButtonActionSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::homeButtonLongPressAction,
                                   "homeButtonLongPressAction"));
  if constexpr (deviceUsesMetalioFrontButtons()) {
    const auto addFrontAction = [&](StrId label, uint8_t CrossPointSettings::* member, const char* key) {
      auto setting = buildSideButtonActionSetting(label, member, key);
      // These require a registered Quick Actions/Quick Lock trigger.
      removeEnumRawValue(setting, CrossPointSettings::QUICK_ACTIONS);
      removeEnumRawValue(setting, CrossPointSettings::QUICK_LOCK);
      add(std::move(setting));
    };
    addFrontAction(StrId::STR_HOME_BUTTON_DOUBLE_TAP, &CrossPointSettings::frontButtonLeftDouble,
                   "frontButtonLeftDouble");
    addFrontAction(StrId::STR_SHORT_PRESS_LEFT_ACTION, &CrossPointSettings::frontButtonLeftShort,
                   "frontButtonLeftShort");
    addFrontAction(StrId::STR_HOME_BUTTON_DOUBLE_TAP, &CrossPointSettings::frontButtonRightDouble,
                   "frontButtonRightDouble");
    addFrontAction(StrId::STR_SHORT_PRESS_RIGHT_ACTION, &CrossPointSettings::frontButtonRightShort,
                   "frontButtonRightShort");
  }
  add(buildSideButtonActionSetting(StrId::STR_LONG_PRESS_LEFT_ACTION, &CrossPointSettings::frontButtonLeftLong,
                                   "frontButtonLeftLong"));
  add(buildSideButtonActionSetting(StrId::STR_LONG_PRESS_RIGHT_ACTION, &CrossPointSettings::frontButtonRightLong,
                                   "frontButtonRightLong"));
  add(buildShortcutSetting(StrId::STR_LONG_PRESS_BACK_ACTION, &CrossPointSettings::longPressBackAction,
                           "longPressBackAction", ShortcutOptionCatalog::LongPress));
  add(buildShortcutSetting(StrId::STR_LONG_PRESS_MENU_ACTION, &CrossPointSettings::longPressMenuAction,
                           "longPressMenuAction", ShortcutOptionCatalog::LongPress));
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_PWR_BTN_FOOTNOTE_BACK, &CrossPointSettings::pwrBtnFootnoteBack, "pwrBtnFootnoteBack",
               StrId::STR_CAT_CONTROLS),
        {.name = StrId::STR_NEXT_PAGE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::pageTurnGesture,
         .labels = {StrId::STR_TAP_AND_SWIPE, StrId::STR_TAP_ONLY, StrId::STR_SWIPE_ONLY, StrId::STR_INVERTED_TAP,
                    StrId::STR_DISABLED},
         .key = "pageTurnGesture",
         .category = StrId::STR_CAT_CONTROLS},
        {.name = StrId::STR_PREV_PAGE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::previousPageGesture,
         .labels = {StrId::STR_TAP_AND_SWIPE, StrId::STR_TAP_ONLY, StrId::STR_SWIPE_ONLY, StrId::STR_INVERTED_TAP,
                    StrId::STR_DISABLED},
         .key = "previousPageGesture",
         .category = StrId::STR_CAT_CONTROLS},
        toggle(StrId::STR_TAP_HIDE_STATUS_BAR, &CrossPointSettings::tapToHideStatusBar, "tapToHideStatusBar",
               StrId::STR_CAT_CONTROLS),
        {.name = StrId::STR_MENU_NAVIGATION,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::menuNavigation,
         .labels = {StrId::STR_MENU_DIRECTIONAL, StrId::STR_MENU_CLASSIC},
         .key = "menuNavigation",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }

#if FREEINK_DEVICE_PICCO
  {
    static constexpr SettingDef rows[] = {
        {.name = StrId::STR_SLIDE_SWITCH,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::slideSwitchAction,
         .labels = {StrId::STR_FRONTLIGHT, StrId::STR_READER_DARK_MODE, StrId::STR_TOGGLE_TOUCHSCREEN,
                    StrId::STR_TILT_PAGE_TURN},
         .key = "slideSwitchAction",
         .category = StrId::STR_CAT_CONTROLS},
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
#endif

  // --- System ---
  {
    static constexpr SettingDef rows[] = {
        value16(StrId::STR_LONG_PRESS_DURATION, &CrossPointSettings::longPressDurationMs,
                {0, ButtonPressTiming::LONG.max, ButtonPressTiming::LONG.step}, "longPressDurationMs"),
        value16(StrId::STR_DOUBLE_PRESS_THRESHOLD, &CrossPointSettings::doublePressThresholdMs,
                {0, ButtonPressTiming::DOUBLE.max, ButtonPressTiming::DOUBLE.step}, "doublePressThresholdMs"),
        toggle(StrId::STR_BATTERY_LOGGING, &CrossPointSettings::batteryLogging, "batteryLogging",
               StrId::STR_CAT_SYSTEM),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  add(SettingInfo::Enum(StrId::STR_WIFI_TRANSMIT_POWER, &CrossPointSettings::wifiTransmitPower,
                        {StrId::STR_DEFAULT_VALUE, StrId::STR_WIFI_TX_POWER_15, StrId::STR_WIFI_TX_POWER_8_5,
                         StrId::STR_WIFI_TX_POWER_5, StrId::STR_WIFI_TX_POWER_2},
                        "wifiTransmitPower", StrId::STR_CAT_SYSTEM)
          .withEnumRawValues(std::vector<uint8_t>(std::begin(WifiTransmitPower::TRANSMIT_POWER_LEVELS),
                                                  std::end(WifiTransmitPower::TRANSMIT_POWER_LEVELS))));
  add(SettingInfo::String(StrId::STR_DEVICE_NAME, SETTINGS.deviceName, sizeof(SETTINGS.deviceName), "deviceName",
                          StrId::STR_CAT_SYSTEM));
  {
    static constexpr SettingDef rows[] = {
        value(StrId::STR_TIME_TO_SLEEP, &CrossPointSettings::sleepTimeoutMinutes,
              {CrossPointSettings::MIN_SLEEP_TIMEOUT_MINUTES, CrossPointSettings::MAX_SLEEP_TIMEOUT_MINUTES, 1},
              "sleepTimeoutMinutes", StrId::STR_CAT_SYSTEM),
        toggle(StrId::STR_CUSTOM_BOOTSCREEN, &CrossPointSettings::customBootscreenEnabled, "customBootscreenEnabled",
               StrId::STR_CAT_SYSTEM),
        toggle(StrId::STR_SHOW_HIDDEN_FILES, &CrossPointSettings::showHiddenFiles, "showHiddenFiles",
               StrId::STR_CAT_SYSTEM),
        toggle(StrId::STR_HIDE_FILE_EXTENSION, &CrossPointSettings::hideFileExtension, "hideFileExtension",
               StrId::STR_CAT_SYSTEM),
        {.name = StrId::STR_FILE_BROWSER_DISPLAY,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::fileBrowserDisplay,
         .labels = {StrId::STR_FILE_BROWSER_DISPLAY_1_LINE, StrId::STR_FILE_BROWSER_DISPLAY_2_LINES},
         .key = "fileBrowserDisplay",
         .category = StrId::STR_CAT_SYSTEM},
        toggle(StrId::STR_REMOVE_READ_FROM_RECENTS, &CrossPointSettings::removeReadBooksFromRecents,
               "removeReadBooksFromRecents", StrId::STR_CAT_SYSTEM),
        toggle(StrId::STR_MOVE_FINISHED_TO_READ, &CrossPointSettings::moveFinishedToReadFolder,
               "moveFinishedToReadFolder", StrId::STR_CAT_SYSTEM),
        toggle(StrId::STR_AUTO_BACKUP_STATS, &CrossPointSettings::autoBackupStats, "autoBackupStats",
               StrId::STR_CAT_SYSTEM),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
  // Persisted and available to the web settings API, but category-less because
  // the on-device editor lives under System > OPDS Servers.
  add(SettingInfo::String(StrId::STR_OPDS_DEFAULT_FOLDER, SETTINGS.opdsDownloadFolder,
                          sizeof(SETTINGS.opdsDownloadFolder), "opdsDownloadFolder"));
  // Persisted here, but edited from the nearby receive screen's folder picker.
  add(SettingInfo::String(StrId::STR_NEARBY_RECEIVE_FOLDER, SETTINGS.nearbyReceiveFolder,
                          sizeof(SETTINGS.nearbyReceiveFolder), "nearbyReceiveFolder"));
  {
    static constexpr SettingDef rows[] = {
        value(StrId::STR_IDLE_TIME_THRESHOLD, &CrossPointSettings::readingIdleTimeThresholdUnits,
              {CrossPointSettings::MIN_READING_IDLE_TIME_THRESHOLD_UNITS,
               CrossPointSettings::MAX_READING_IDLE_TIME_THRESHOLD_UNITS, 1},
              "readingIdleTimeThresholdUnits", StrId::STR_CAT_SYSTEM),
        toggle(StrId::STR_TRACK_READING_STATS, &CrossPointSettings::trackReadingStats, "trackReadingStats",
               StrId::STR_CAT_SYSTEM),

        // Frontlight quick-panel state: persisted + web-exposed, category-less so
        // it stays off the Settings screen (edited from the swipe-down panel).
        value(StrId::STR_BRIGHTNESS, &CrossPointSettings::frontlightBrightness, {0, 100, 5}, "frontlightBrightness"),
        value(StrId::STR_WARMTH, &CrossPointSettings::frontlightWarmth, {0, 100, 5}, "frontlightWarmth"),
        toggle(StrId::STR_FRONTLIGHT, &CrossPointSettings::frontlightOn, "frontlightOn"),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }

  // --- KOReader Sync (web-only, uses KOReaderCredentialStore) ---
  add(SettingInfo::DynamicEnum(
      StrId::STR_SERVER_TYPE, {StrId::STR_CROSSPOINT, StrId::STR_KOSYNC_SERVER, StrId::STR_OTHER},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getServerType()); },
      [](uint8_t value) {
        KOREADER_STORE.setServerType(static_cast<KOReaderServerType>(value));
        KOREADER_STORE.saveToFile();
      },
      "koServerType", StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicString(
      StrId::STR_CUSTOM_HEADER_1, [] { return formatHttpHeaderLine(KOREADER_STORE.getCustomHeaders()[0], true); },
      [](const std::string& value) {
        if (value == formatHttpHeaderLine(KOREADER_STORE.getCustomHeaders()[0], true)) return;
        HttpHeader header;
        if (parseHttpHeaderLine(value, header) && KOREADER_STORE.setCustomHeader(0, header.name, header.value))
          KOREADER_STORE.saveToFile();
      },
      "koCustomHeader1", StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicString(
      StrId::STR_CUSTOM_HEADER_2, [] { return formatHttpHeaderLine(KOREADER_STORE.getCustomHeaders()[1], true); },
      [](const std::string& value) {
        if (value == formatHttpHeaderLine(KOREADER_STORE.getCustomHeaders()[1], true)) return;
        HttpHeader header;
        if (parseHttpHeaderLine(value, header) && KOREADER_STORE.setCustomHeader(1, header.name, header.value))
          KOREADER_STORE.saveToFile();
      },
      "koCustomHeader2", StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicString(
      StrId::STR_KOREADER_USERNAME, [] { return KOREADER_STORE.getUsername(); },
      [](const std::string& v) {
        KOREADER_STORE.setCredentials(v, KOREADER_STORE.getPassword());
        KOREADER_STORE.saveToFile();
      },
      "koUsername", StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicString(
      StrId::STR_KOREADER_PASSWORD, [] { return KOREADER_STORE.getPassword(); },
      [](const std::string& v) {
        KOREADER_STORE.setCredentials(KOREADER_STORE.getUsername(), v);
        KOREADER_STORE.saveToFile();
      },
      "koPassword", StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicString(
      StrId::STR_SYNC_SERVER_URL, [] { return KOREADER_STORE.getServerUrl(); },
      [](const std::string& v) {
        KOREADER_STORE.setServerUrl(v);
        KOREADER_STORE.saveToFile();
      },
      "koServerUrl", StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicEnum(
      StrId::STR_DOCUMENT_MATCHING, {StrId::STR_FILENAME, StrId::STR_BINARY},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getMatchMethod()); },
      // The web settings page warns before saving a change.
      [](uint8_t v) { DocumentMatching::set(static_cast<DocumentMatchMethod>(v)); }, "koMatchMethod",
      StrId::STR_SYNC_SERVER));
  add(SettingInfo::DynamicEnum(
      StrId::STR_SEND_METADATA, {StrId::STR_OFF, StrId::STR_ON},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getSendMetadata()); },
      [](uint8_t v) {
        KOREADER_STORE.setSendMetadata(v != 0);
        KOREADER_STORE.saveToFile();
      },
      "koSendMetadata", StrId::STR_SYNC_SERVER));

  add(SettingInfo::DynamicEnum(
      StrId::STR_SYNC_BEHAVIOR, {StrId::STR_ASK_EVERY_TIME, StrId::STR_SMART_SYNC},
      [] { return static_cast<uint8_t>(KOREADER_STORE.getSyncBehavior()); },
      [](uint8_t v) {
        KOREADER_STORE.setSyncBehavior(static_cast<KOReaderSyncBehavior>(v));
        KOREADER_STORE.saveToFile();
      },
      "koSyncBehavior", StrId::STR_SYNC_SERVER));

  // Legacy fields stay in JSON for one-time status bar migration; the web
  // editor uses /api/status-bars instead of exposing these controls.
  {
    static constexpr SettingDef rows[] = {
        toggle(StrId::STR_CHAPTER_PAGE_COUNT, &CrossPointSettings::statusBarChapterPageCount,
               "statusBarChapterPageCount", StrId::STR_STATUS_BARS),
        toggle(StrId::STR_STABLE_PAGE_NUMBERS, &CrossPointSettings::stablePageNumbers, "stablePageNumbers",
               StrId::STR_STATUS_BARS),
        toggle(StrId::STR_BOOK_PROGRESS_PERCENTAGE, &CrossPointSettings::statusBarBookProgressPercentage,
               "statusBarBookProgressPercentage", StrId::STR_STATUS_BARS),
        {.name = StrId::STR_PERCENTAGE_FORMAT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::statusBarBookPercentageFormat,
         .labels = {StrId::STR_PERCENTAGE_FORMAT_WHOLE, StrId::STR_PERCENTAGE_FORMAT_ONE_DECIMAL,
                    StrId::STR_PERCENTAGE_FORMAT_TWO_DECIMALS},
         .key = "statusBarBookPercentageFormat",
         .category = StrId::STR_STATUS_BARS},
        {.name = StrId::STR_PROGRESS_BAR,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::statusBarProgressBar,
         .labels = {StrId::STR_HIDE, StrId::STR_BOOK, StrId::STR_CHAPTER},
         .raw = {CrossPointSettings::HIDE_PROGRESS, CrossPointSettings::BOOK_PROGRESS,
                 CrossPointSettings::CHAPTER_PROGRESS},
         .key = "statusBarProgressBar",
         .category = StrId::STR_STATUS_BARS},
        {.name = StrId::STR_PROGRESS_BAR_THICKNESS,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::statusBarProgressBarThickness,
         .labels = {StrId::STR_PROGRESS_BAR_THIN, StrId::STR_PROGRESS_BAR_MEDIUM, StrId::STR_PROGRESS_BAR_THICK},
         .key = "statusBarProgressBarThickness",
         .category = StrId::STR_STATUS_BARS},
        {.name = StrId::STR_TITLE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::statusBarTitle,
         .labels = {StrId::STR_HIDE, StrId::STR_BOOK, StrId::STR_CHAPTER},
         .raw = {CrossPointSettings::HIDE_TITLE, CrossPointSettings::BOOK_TITLE, CrossPointSettings::CHAPTER_TITLE},
         .key = "statusBarTitle",
         .category = StrId::STR_STATUS_BARS},
        {.name = StrId::STR_TIME_LEFT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::statusBarTimeLeft,
         .labels = {StrId::STR_HIDE, StrId::STR_CHAPTER, StrId::STR_BOOK},
         .key = "statusBarTimeLeft",
         .category = StrId::STR_STATUS_BARS},
        toggle(StrId::STR_BATTERY, &CrossPointSettings::statusBarBattery, "statusBarBattery", StrId::STR_STATUS_BARS),
        {.name = StrId::STR_XTC_STATUS_BAR,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::xtcStatusBarMode,
         .labels = {StrId::STR_HIDE, StrId::STR_BOTTOM, StrId::STR_TOP, StrId::STR_STATUS_BAR_BOTH},
         .key = "xtcStatusBarMode",
         .category = StrId::STR_STATUS_BARS},
        {.name = StrId::STR_STATUS_BAR_TEXT_SIZE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::statusBarTextSize,
         .labels = {StrId::STR_SMALL, StrId::STR_MEDIUM, StrId::STR_LARGE},
         .key = "statusBarTextSize",
         .category = StrId::STR_STATUS_BARS},
        {.name = StrId::STR_STATUS_BAR_TEXT_SIZE,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::displayStatusBarTextSize,
         .labels = {StrId::STR_SMALL, StrId::STR_MEDIUM, StrId::STR_LARGE},
         .key = "displayStatusBarTextSize",
         .category = StrId::STR_CAT_DISPLAY},

        // Clock detail entries live under System > Device in the device UI.
        // Range 0..104 = quarter-hour steps from UTC-12:00 to UTC+14:00, biased by 48.
        value(StrId::STR_CLOCK_UTC_OFFSET, &CrossPointSettings::clockUtcOffsetQ, {0, 104, 1}, "clockUtcOffsetQ",
              StrId::STR_CAT_SYSTEM),
        {.name = StrId::STR_CLOCK_FORMAT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::clockFormat,
         .labels = {StrId::STR_CLOCK_FORMAT_24H, StrId::STR_CLOCK_FORMAT_12H},
         .key = "clockFormat",
         .category = StrId::STR_CAT_SYSTEM},
        {.name = StrId::STR_DATE_FORMAT,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::dateFormat,
         .labels = {StrId::STR_DATE_FORMAT_MONTH_DAY_YEAR_LONG, StrId::STR_DATE_FORMAT_DAY_MONTH_YEAR_LONG,
                    StrId::STR_DATE_FORMAT_MONTH_DAY_YEAR_NUMERIC, StrId::STR_DATE_FORMAT_DAY_MONTH_YEAR_NUMERIC,
                    StrId::STR_DATE_FORMAT_YEAR_MONTH_DAY_NUMERIC, StrId::STR_DATE_FORMAT_MONTH_DAY_NUMERIC,
                    StrId::STR_DATE_FORMAT_DAY_MONTH_NUMERIC, StrId::STR_DATE_FORMAT_MONTH_DAY_LONG,
                    StrId::STR_DATE_FORMAT_DAY_MONTH_LONG},
         .key = "dateFormat",
         .category = StrId::STR_CAT_SYSTEM},
        {.name = StrId::STR_DATE_SEPARATOR,
         .type = SettingType::ENUM,
         .field = &CrossPointSettings::dateSeparator,
         .labels = {StrId::STR_DATE_SEPARATOR_PERIOD, StrId::STR_DATE_SEPARATOR_HYPHEN,
                    StrId::STR_DATE_SEPARATOR_SLASH},
         .key = "dateSeparator",
         .category = StrId::STR_CAT_SYSTEM},

        // Persistence flag for NTP debounce. Resetting from the web UI forces a re-sync
        // on next WiFi connect, which is useful when crossing time zones.
        toggle(StrId::STR_CLOCK_SYNCED, &CrossPointSettings::clockHasBeenSynced, "clockHasBeenSynced",
               StrId::STR_CAT_SYSTEM),
    };
    static_assert(validDefinitions(rows));
    emitDefinitions(rows, visitor, context);
  }
}

std::vector<SettingInfo> getBaseSettingsList() {
  std::vector<SettingInfo> settings;
  settings.reserve(getBaseSettingsCapacity());
  forEachBaseSetting([&settings](SettingInfo&& setting) { settings.push_back(std::move(setting)); });
  return settings;
}
