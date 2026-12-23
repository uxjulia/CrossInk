const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { test } = require("node:test");
const vm = require("node:vm");

const root = path.join(__dirname, "../..");
const script = fs.readFileSync(path.join(root, "web/pages/files.js"), "utf8");
const html = fs.readFileSync(path.join(root, "web/pages/files.html"), "utf8");

function uploader({ timeOut = false } = {}) {
  const elements = new Map();
  const element = (id) => {
    if (!elements.has(id)) elements.set(id, { checked: false, style: {}, addEventListener() {} });
    return elements.get(id);
  };
  let saved = null;
  let respond;
  let requestCount = 0;
  const context = vm.createContext({
    AbortController,
    setTimeout: timeOut ? queueMicrotask : setTimeout,
    clearTimeout,
    console: { log() {}, error() {}, warn() {} },
    window: { location: { search: "" }, addEventListener() {} },
    URLSearchParams,
    loadPlugins() {},
    navigator: { onLine: true },
    document: { getElementById: element, addEventListener() {}, querySelectorAll: () => [] },
    localStorage: {
      getItem: () => saved,
      setItem: (_, value) => { saved = value; },
      removeItem: () => { saved = null; },
    },
    fetch: (url, { signal }) => {
      assert.equal(url, "/api/status");
      requestCount++;
      return new Promise((resolve, reject) => {
        respond = resolve;
        signal.addEventListener("abort", () => reject(signal.reason), { once: true });
      });
    },
  });
  // Load the actual page script without fetching its unrelated file listing.
  vm.runInContext(script.replace(/\nhydrate\(\);/, ""), context);
  const evaluate = (expression) => vm.runInContext(expression, context);
  evaluate("setQualityPreset = setDeviceTarget = setHandedness = setOverlap = toggleConvertOptions = () => {}");
  const toggle = element("removeEmbeddedFontsToggle");
  return {
    evaluate, toggle,
    beginStatus: () => evaluate("ensureDeviceStatus()"),
    respond: (data) => respond({ ok: true, json: async () => data }),
    get count() { return requestCount; },
    get saved() { return JSON.parse(saved); },
  };
}

test("a fresh upload follows the firmware capability, not the image target", async () => {
  for (const [response, removes] of [[{ version: "S3", embeddedFonts: true }, false],
                                    [{ device: "X3", embeddedFonts: false }, true],
                                    [{ version: "older firmware" }, true],
                                    [{ embeddedFonts: "true" }, true]]) {
    const u = uploader();
    u.evaluate("restoreUploadSettingsFromStorage()");
    const pending = u.beginStatus();
    assert.equal(u.beginStatus(), pending);
    assert.equal(u.count, 1);
    assert.equal(u.toggle.checked, true);
    u.respond(response);
    await pending;
    assert.equal(u.toggle.checked, removes);
    assert.equal(u.evaluate("shouldRemoveEmbeddedFonts()"), removes);
    u.evaluate('DEVICE_TARGET = "X3"; restoreUploadSettingsFromStorage()');
    assert.equal(u.toggle.checked, removes);
  }
});

test("explicit keep and remove survive both a late status response and reopening the upload dialog", async () => {
  const handler = html.match(/id="removeEmbeddedFontsToggle"[^>]*onchange="([^"]+)"/)[1];
  for (const [explicit, firmware] of [[true, true], [false, false]]) {
    const u = uploader();
    u.evaluate("restoreUploadSettingsFromStorage()");
    const pending = u.beginStatus();
    u.evaluate('document.getElementById("rememberUploadSettings").checked = true');
    u.toggle.checked = explicit;
    u.evaluate(`(function () { ${handler} }).call(document.getElementById("removeEmbeddedFontsToggle"))`);
    u.respond({ embeddedFonts: firmware });
    await pending;
    assert.equal(u.toggle.checked, explicit);
    assert.equal(u.saved.removeEmbeddedFonts, explicit);
    u.evaluate("restoreUploadSettingsFromStorage()");
    assert.equal(u.toggle.checked, explicit);
    assert.equal(u.evaluate("shouldRemoveEmbeddedFonts()"), explicit);
  }
});

test("remembering other settings does not pin the provisional font default", async () => {
  const u = uploader();
  u.evaluate("restoreUploadSettingsFromStorage()");
  const pending = u.beginStatus();
  u.evaluate(`document.getElementById("rememberUploadSettings").checked = true;
              updateUploadSettingsPersistence()`);
  assert.equal(Object.hasOwn(u.saved, "removeEmbeddedFonts"), false);
  u.respond({ embeddedFonts: true });
  await pending;
  u.evaluate("restoreUploadSettingsFromStorage()");
  assert.equal(u.toggle.checked, false);
});

test("an unavailable status endpoint falls back to the existing remove behavior", async () => {
  const u = uploader({ timeOut: true });
  u.evaluate("restoreUploadSettingsFromStorage()");
  await u.beginStatus();
  assert.equal(u.toggle.checked, true);
  assert.equal(u.evaluate("shouldRemoveEmbeddedFonts()"), true);
});
