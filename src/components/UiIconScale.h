#pragma once

#include "components/DeviceUiScale.h"
#include "components/icons/denseKeyboardIcons.h"
#include "components/icons/denseLibraryIcons.h"
#include "components/icons/denseListIcons.h"
#include "components/icons/denseReadingStatsIcons.h"
#include "components/icons/denseTouchHeaderIcons.h"
#include "components/icons/keyboardIcons.h"
#include "components/icons/libraryIcons.h"
#include "components/icons/listIcons.h"
#include "components/icons/readingStatsIcons.h"
#include "components/icons/touchHeaderIcons.h"

// Select the native mask, not a resampled 1-bit bitmap. maxSide is the
// actual room inside a widget (after padding), not its hit area.
// On legacy panels the original assets are unchanged and the dense masks
// are never referenced by firmware.
inline const freeink::Icon& uiLucideIcon(const freeink::Icon& standard, const int maxSide = 32767) {
  if constexpr (device_ui::scaled) {
#define DENSE_ICON(name, base, dense)                                                                                 \
  if (&standard == &icon_##name##_##base && maxSide >= dense && 2 * (device_ui::pixels(base) - base) >= dense - base) \
  return icon_##name##_##dense
    DENSE_ICON(folder, 24, 36);
    DENSE_ICON(folder, 32, 48);
    DENSE_ICON(file_text, 24, 36);
    DENSE_ICON(file_text, 32, 48);
    DENSE_ICON(image, 24, 36);
    DENSE_ICON(image, 32, 48);
    DENSE_ICON(book_open, 24, 36);
    DENSE_ICON(book_open, 32, 48);
    DENSE_ICON(book, 24, 36);
    DENSE_ICON(book, 32, 48);
    DENSE_ICON(book_check, 24, 36);
    DENSE_ICON(book_check, 32, 48);
    DENSE_ICON(book_marked, 24, 36);
    DENSE_ICON(book_marked, 32, 48);
    DENSE_ICON(file, 24, 36);
    DENSE_ICON(file, 32, 48);
    DENSE_ICON(wifi, 24, 36);
    DENSE_ICON(wifi, 32, 48);
    DENSE_ICON(lyra_library, 24, 36);
    DENSE_ICON(lyra_library, 32, 48);
    DENSE_ICON(landmark, 24, 36);
    DENSE_ICON(landmark, 32, 48);
    DENSE_ICON(radio_tower, 24, 36);
    DENSE_ICON(radio_tower, 32, 48);
    DENSE_ICON(history, 24, 36);
    DENSE_ICON(history, 32, 48);
    DENSE_ICON(lyra_settings, 24, 36);
    DENSE_ICON(lyra_settings, 32, 48);
    DENSE_ICON(cog, 24, 36);
    DENSE_ICON(cog, 32, 48);
    DENSE_ICON(case_sensitive, 24, 36);
    DENSE_ICON(case_sensitive, 32, 48);
    DENSE_ICON(text_align_start, 24, 36);
    DENSE_ICON(text_align_start, 32, 48);
    DENSE_ICON(bookmark, 24, 36);
    DENSE_ICON(bookmark, 32, 48);
    DENSE_ICON(ellipsis, 24, 36);
    DENSE_ICON(ellipsis, 32, 48);
    DENSE_ICON(transfer, 24, 36);
    DENSE_ICON(transfer, 32, 48);
    DENSE_ICON(usb, 24, 36);
    DENSE_ICON(usb, 32, 48);
    DENSE_ICON(lyra_transfer, 24, 36);
    DENSE_ICON(lyra_transfer, 32, 48);
    DENSE_ICON(chevrons_left_right_ellipsis, 24, 36);
    DENSE_ICON(chevrons_left_right_ellipsis, 32, 48);
    DENSE_ICON(menu, 24, 36);
    DENSE_ICON(menu, 32, 48);
    DENSE_ICON(home, 24, 36);
    DENSE_ICON(home, 32, 48);
    DENSE_ICON(search, 24, 36);
    DENSE_ICON(search, 32, 48);
    DENSE_ICON(chevron_up, 24, 36);
    DENSE_ICON(chevron_up, 32, 48);
    DENSE_ICON(chevron_down, 24, 36);
    DENSE_ICON(chevron_down, 32, 48);
    DENSE_ICON(arrow_up, 24, 36);
    DENSE_ICON(arrow_up, 32, 48);
    DENSE_ICON(arrow_down, 24, 36);
    DENSE_ICON(arrow_down, 32, 48);
    DENSE_ICON(sliders_horizontal, 24, 36);
    DENSE_ICON(sliders_horizontal, 32, 48);
    DENSE_ICON(arrows_up, 24, 36);
    DENSE_ICON(arrows_up, 32, 48);
    DENSE_ICON(arrows_down, 24, 36);
    DENSE_ICON(arrows_down, 32, 48);
    DENSE_ICON(arrows_left, 24, 36);
    DENSE_ICON(arrows_left, 32, 48);
    DENSE_ICON(arrows_right, 24, 36);
    DENSE_ICON(arrows_right, 32, 48);
    DENSE_ICON(trash_2, 24, 36);
    DENSE_ICON(trash_2, 32, 48);
    DENSE_ICON(puzzle, 24, 36);
    DENSE_ICON(puzzle, 32, 48);
    DENSE_ICON(back, 32, 48);
    DENSE_ICON(close, 32, 48);
    DENSE_ICON(backspace, 28, 42);
    DENSE_ICON(reading_stats, 32, 48);
    DENSE_ICON(arrow_down_wide_narrow, 32, 48);
    DENSE_ICON(arrow_up_narrow_wide, 32, 48);
    DENSE_ICON(refresh_cw, 32, 48);
    DENSE_ICON(ellipsis_vertical, 32, 48);
#undef DENSE_ICON
  }
  return standard;
}
