import assert from 'node:assert/strict';
import fs from 'node:fs';
import vm from 'node:vm';

const context = vm.createContext({
  TextDecoder, Uint8Array, Blob, FormData, atob, setInterval: () => 1,
  setTimeout, clearTimeout, console: {warn() {}}
});
context.window = context;
vm.runInContext(fs.readFileSync(new URL('../../web/assets/plugin-host.js', import.meta.url), 'utf8'), context);
const host = context.CrossPoint;
let calls = [];
let replies = [];
context.fetch = async (url, init) => {
  calls.push({url, body: init?.body && JSON.parse(init.body)});
  return {ok: true, json: async () => replies.shift()};
};
replies = [{status: 200, bytes: 5, complete: false}, {status: 206, bytes: 8, complete: true}];
assert.equal((await host.fetchToSd('fixture', 'https://example.test/book', '/book')).bytes, 8);
assert.equal(calls[0].body.offset, 0);
assert.equal(calls[1].body.offset, 5);
for (const reply of [
  {status: 404, bytes: 0, complete: true},
  {status: 200, error: 'sd write failed', bytes: 8, complete: true},
  {status: 200, bytes: 0, complete: false}
]) {
  replies = [reply];
  await assert.rejects(() => host.fetchToSd('fixture', 'https://example.test/book', '/book'));
}
replies = [{status: 200, bytes: 4, complete: true}];
await host.fetchToSd('fixture', 'https://example.test/book', '/book', {}, {method: 'post', body: 'data'});
assert.deepEqual(calls.at(-1).body, {
  plugin: 'fixture', url: 'https://example.test/book', dest: '/book', headers: {}, method: 'POST', body: 'data'
});
replies = [{status: 400, complete: false, body: 'reason'}];
await assert.rejects(
  () => host.fetchToSd('fixture', 'https://example.test/book', '/book', {}, {method: 'POST'}),
  error => error.result.body === 'reason'
);
// Unknown action names must never resolve inherited methods, and an
// unserializable result must not leave all later jobs stuck behind it.
host.registerAction('__proto__', 'refresh', () => { const cyclic = {}; cyclic.self = cyclic; return cyclic; });
assert.equal(Object.getPrototypeOf(host._actions), null);
assert.equal(Object.getPrototypeOf(host._actions.__proto__), null);
for (const action of ['toString', 'refresh']) {
  replies = [{id: 3, claim: 9, action, args: {}}, {ok: true}];
  await host._pollJobs();
  assert.equal(calls.at(-1).body.ok, false);
  assert.equal(calls.at(-1).body.claim, 9);
  assert.match(calls.at(-1).body.result.error, /unknown action|not JSON-serializable/);
}
assert.equal(host._pendingCompletion, null);
// The embedded runner must not fetch a device-only plugin. A slow or failed
// browser renderer must not prevent the remaining plugins from starting.
const create = () => ({
  style: {}, children: [], appendChild(value) { this.children.push(value); },
  replaceChildren(...children) { this.children = children; }
});
const container = create();
const loadedScripts = [];
context.document = {
  getElementById: () => container,
  createElement: kind => kind === 'script' ? {} : create(),
  body: {appendChild(script) {
    const name = new URL(script.src, 'https://fixture.invalid').searchParams.get('name');
    loadedScripts.push(name);
    context.document.currentScript = script;
    if (name === 'slow') host.registerPlugin(() => new Promise(() => {}));
    else host.registerPlugin(async () => { throw new Error('fixture rejection'); });
    context.document.currentScript = null;
    script.onload();
  }}
};
replies = [[{name: 'native', hasPluginJs: false}, {name: 'slow'}, {name: 'fixture'}]];
assert.equal(await context.loadPlugins(null), true);
assert.deepEqual(loadedScripts, ['slow', 'fixture']);
assert.equal(container.children[1].children[1].textContent, 'Failed to load plugin.');
replies = [{error: 'out of memory'}];
assert.equal(await context.loadPlugins(null), false);
// Companion apps use the upstream URL; old CrossInk clients keep their alias.
// The HTTP smoke test additionally verifies that both serve identical bytes.
const routes = fs.readFileSync(new URL('../../src/network/CrossPointWebServer.cpp', import.meta.url), 'utf8');
assert.match(routes, /on\("\/js\/plugin-host\.js", HTTP_GET, servePluginHost\)/);
assert.match(routes, /on\("\/plugin-host\.js", HTTP_GET, servePluginHost\)/);
const webBuild = fs.readFileSync(new URL('../../scripts/build_web.py', import.meta.url), 'utf8');
assert.match(webBuild, /<script src="\/js\/plugin-host\.js"><\/script>/);
console.log('Plugin host contract tests passed.');
