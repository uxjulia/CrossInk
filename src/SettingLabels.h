#pragma once

#include <I18n.h>

#include <initializer_list>

// These lists follow the persisted raw values/order. Use them for both the
// global settings catalog and the book-specific reader drawer.
namespace SettingLabels {
inline constexpr std::initializer_list<StrId> orientation = {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW,
                                                             StrId::STR_LANDSCAPE_CCW, StrId::STR_ORIENTATION_INVERTED};
inline constexpr std::initializer_list<StrId> alignment = {StrId::STR_JUSTIFY, StrId::STR_DIR_LEFT, StrId::STR_CENTER,
                                                           StrId::STR_DIR_RIGHT, StrId::STR_BOOK_S_STYLE};
inline constexpr std::initializer_list<StrId> paragraphIndentation = {
    StrId::STR_BOOK_S_STYLE, StrId::STR_INDENT_AUTO, StrId::STR_INDENT_0, StrId::STR_INDENT_1,
    StrId::STR_INDENT_2,     StrId::STR_INDENT_3,    StrId::STR_INDENT_4, StrId::STR_INDENT_5};
inline constexpr std::initializer_list<StrId> publisherFonts = {StrId::STR_OFF, StrId::STR_PUBLISHER_FONTS_ACCENTS,
                                                                StrId::STR_PUBLISHER_FONTS_ALL};
inline constexpr std::initializer_list<StrId> images = {StrId::STR_IMAGES_DISPLAY, StrId::STR_IMAGES_DISPLAY_BW,
                                                        StrId::STR_IMAGES_PLACEHOLDER, StrId::STR_IMAGES_SUPPRESS};
inline constexpr std::initializer_list<StrId> textDarkness = {StrId::STR_SENSITIVITY_NORMAL, StrId::STR_DARK,
                                                              StrId::STR_DARKER};
inline constexpr std::initializer_list<StrId> ruledLines = {StrId::STR_OFF, StrId::STR_LIGHT, StrId::STR_MEDIUM,
                                                            StrId::STR_DARK};
}  // namespace SettingLabels
