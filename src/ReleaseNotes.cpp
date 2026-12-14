#include "ReleaseNotes.h"

#include <I18n.h>

#include <cstring>

namespace {
constexpr StrId CHARGING_PATH[] = {StrId::STR_SETTINGS_TITLE, StrId::STR_CAT_SYSTEM, StrId::STR_PREPARE_BOOKS_CHARGING};
constexpr StrId SYNC_PATH[] = {StrId::STR_SETTINGS_TITLE, StrId::STR_CAT_SYSTEM, StrId::STR_SYNC_SERVER,
                               StrId::STR_SYNC_ON_SLEEP};
static_assert(sizeof(CHARGING_PATH) / sizeof(StrId) <= RELEASE_NOTES_MAX_PATH);
static_assert(sizeof(SYNC_PATH) / sizeof(StrId) <= RELEASE_NOTES_MAX_PATH);
}  // namespace

const ReleaseNoteItem RELEASE_NOTES[] = {
    {StrId::STR_NOTES_2_1_0_CHARGING_TITLE, StrId::STR_NOTES_2_1_0_CHARGING_BODY, CHARGING_PATH,
     sizeof(CHARGING_PATH) / sizeof(StrId), nullptr},
    {StrId::STR_NOTES_2_1_0_SYNC_TITLE, StrId::STR_NOTES_2_1_0_SYNC_BODY, SYNC_PATH, sizeof(SYNC_PATH) / sizeof(StrId),
     nullptr},
    {StrId::STR_NOTES_2_1_0_INDIC_TITLE, StrId::STR_NOTES_2_1_0_INDIC_BODY, nullptr, 0, nullptr},
    {StrId::STR_RELEASE_NOTES_FULL_CHANGELOG, StrId::_COUNT, nullptr, 0, RELEASE_NOTES_CHANGELOG_URL},
};
const size_t RELEASE_NOTES_COUNT = sizeof(RELEASE_NOTES) / sizeof(RELEASE_NOTES[0]);

bool releaseNotesNeedLanguageUpdate() {
  for (size_t i = 0; i < RELEASE_NOTES_COUNT; ++i) {
    const ReleaseNoteItem& item = RELEASE_NOTES[i];
    if (!I18N.hasTranslation(item.title)) return true;
    if (item.body != StrId::_COUNT && !I18N.hasTranslation(item.body)) return true;
  }
  return false;
}

bool releaseNotesOfferLanguageUpdate(const char* preferredCode, const char* activeCode, const uint16_t updateTried) {
  if (!preferredCode || !activeCode || updateTried >= RELEASE_NOTES_REVISION) return false;
  if (!std::strcmp(preferredCode, "EN") || !I18n::supportedDownload(preferredCode)) return false;
  return std::strcmp(preferredCode, activeCode) != 0 || releaseNotesNeedLanguageUpdate();
}
