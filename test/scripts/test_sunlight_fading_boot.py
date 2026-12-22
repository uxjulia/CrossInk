#!/usr/bin/env python3
"""Keep the saved sunlight-fading policy active before boot rendering starts."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
main = (ROOT / "src/main.cpp").read_text()
initializer = main[main.index("void setupDisplayAndFonts("):main.index("void setup() {")]
setup = main[main.index("void setup() {"):main.index("static bool handleSlideSwitch()")]
policy = "renderer.setFadingFix(SETTINGS.fadingFix && CrossPointSettings::fadingFixSupported());"

# The render task can paint as soon as ActivityManager::begin() runs. Both
# silent Home and network activities share the display initialization path.
assert initializer.index("renderer.begin();") < initializer.index(policy) < initializer.index("activityManager.begin(")
loaded = setup.index("SETTINGS.loadFromFile();")
assert loaded < setup.index("setupDisplayAndFonts(true, true, true);", loaded)
assert loaded < setup.index("setupDisplayAndFonts(SleepWakePolicy::", loaded)
assert main.index(policy, main.index("void loop()")) > main.index("void loop()")
