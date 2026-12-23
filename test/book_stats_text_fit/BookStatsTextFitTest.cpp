#include <EpdFont.h>

#include <cassert>
#include <string>

#include "BookStatsTextFit.h"
#include "builtinFonts/inter_10_bold.h"
#include "builtinFonts/inter_12_bold.h"
#include "builtinFonts/inter_8_regular.h"

int main() {
  const EpdFont large(&inter_12_bold), medium(&inter_10_bold), small(&inter_8_regular);
  const auto actual = [&](int points, const char* text) {
    int width = 0, height = 0;
    (points == 12 ? large : points == 10 ? medium : small).getTextDimensions(text, &width, &height);
    return width;
  };
  constexpr std::array fonts{12, 10, 8};
  constexpr const char* duration = "64h 40m";
  assert(actual(12, duration) > actual(10, duration));
  assert(actual(10, duration) > actual(8, duration));
  assert(BookStatsTextFit::chooseFont(fonts, duration, actual(12, duration), actual) == 12);
  assert(BookStatsTextFit::chooseFont(fonts, duration, actual(10, duration), actual) == 10);
  assert(BookStatsTextFit::chooseFont(fonts, duration, actual(8, duration), actual) == 8);

  // Third-width cards on 360/400/480/552 px layouts, including calibrated insets.
  for (int card : {300, 344, 416, 448, 520, 768}) {
    for (const auto* text : {duration, "64h 40 min", "< 1m", "183 days", "2.4", "10,000"}) {
      const int budget = card / 3 - 8;
      const int selected = BookStatsTextFit::chooseFont(fonts, text, budget, actual);
      assert(actual(selected, text) <= budget);
    }
    const char* date = "2026-12-02";
    const int dateBudget = card / 2 - 8;
    assert(actual(BookStatsTextFit::chooseFont(fonts, date, dateBudget, actual), date) <= dateBudget);
  }
  const auto tiny = [&](const char* text) { return actual(8, text); };
  const auto extreme = BookStatsTextFit::split("1193046h 28 min", 100, tiny);
  assert(!extreme[0].empty());
  assert(extreme[0] + " " + extreme[1] == "1193046h 28 min");
  assert(tiny(extreme[0].c_str()) <= 100 && tiny(extreme[1].c_str()) <= 100);
  const auto translated = BookStatsTextFit::split("Durchschnittliche Lesezeit", 145, tiny);
  assert(translated[0] + " " + translated[1] == "Durchschnittliche Lesezeit");
  assert(BookStatsTextFit::split("NoBreak", 2, tiny)[0].empty());
}
