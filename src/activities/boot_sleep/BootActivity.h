#pragma once
#include "activities/Activity.h"

class BootActivity final : public Activity {
  const bool resumingEpub;

 public:
  explicit BootActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool resumingEpub)
      : Activity("Boot", renderer, mappedInput), resumingEpub(resumingEpub) {}
  void onEnter() override;
};
