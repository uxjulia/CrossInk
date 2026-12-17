#pragma once
#include <GfxRenderer.h>
#include <I18n.h>
#include <MappedInputManager.h>

#include "CrossPointSettings.h"
#include "activities/Activity.h"
#include "components/UITheme.h"
#include "util/WordSelectNavigator.h"

namespace DictUtils {

// D-006: Back-cancel pattern — sets isCancelled=true and finishes the activity.
inline void cancelAndFinish(Activity& act) {
  ActivityResult r;
  r.isCancelled = true;
  act.setResult(std::move(r));
  act.finish();
}

// Dictionary screens follow configured short page actions. When both side
// buttons turn forward, reserve Up for previous navigation in the picker.
inline bool dictionaryPageButtonTriggered(MappedInputManager& input, const bool previous) {
  const MappedInputManager::Button button =
      SETTINGS.sideButtonUpShort == CrossPointSettings::PAGE_TURN &&
              SETTINGS.sideButtonDownShort == CrossPointSettings::PAGE_TURN
          ? (previous ? MappedInputManager::Button::Up : MappedInputManager::Button::Down)
          : (previous ? MappedInputManager::Button::PageBack : MappedInputManager::Button::PageForward);
  return input.wasReleased(button);
}

inline void drawWordSelectButtonHints(GfxRenderer& renderer, const MappedInputManager& mappedInput,
                                      const WordSelectNavigator& navigator) {
  const char* confirmLabel = navigator.isMultiSelecting() ? tr(STR_DONE) : tr(STR_LOOKUP_SHORT);
  const auto labels =
      mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), confirmLabel, tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

}  // namespace DictUtils
