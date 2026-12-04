// Build: python3 scripts/build_web.py
// Run with Playwright: node --test scripts/test_web_epub_repair.cjs
// The generated portal and vendored JSZip run in Chromium; the reader's API is mocked.
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { readFileSync, writeFileSync } = require('node:fs');
const { join } = require('node:path');
const { gunzipSync } = require('node:zlib');
const { chromium } = require('playwright');

const htmlDir = join(__dirname, '../src/network/html');
const header = readFileSync(join(htmlDir, 'FilesPageHtml.generated.h'), 'utf8');
const portal = gunzipSync(Buffer.from(header.match(/0x[0-9a-f]{2}/gi).map(byte => parseInt(byte, 16))));
const jszip = readFileSync(join(htmlDir, 'js/jszip.min.js'));

test('HTTPS File Transfer uploads repaired EPUBs without changing valid chapters', { timeout: 30000 }, async () => {
  const browser = await chromium.launch({ headless: true, executablePath: process.env.CHROMIUM_PATH });
  try {
    const page = await browser.newPage();
    const uploads = [];
    const pageErrors = [];
    page.on('pageerror', err => pageErrors.push(err.message));
    await page.route('https://reader.test/**', async route => {
      const request = route.request();
      const path = new URL(request.url()).pathname;
      if (path === '/files') return route.fulfill({ contentType: 'text/html', body: portal });
      if (path === '/js/jszip.min.js') return route.fulfill({ contentType: 'application/javascript', body: jszip });
      if (path === '/js/plugin-host.js') {
        return route.fulfill({ contentType: 'application/javascript', body: 'function loadPlugins() {}' });
      }
      if (path === '/upload') {
        const parts = new Response(request.postDataBuffer(), { headers: request.headers() });
        const part = (await parts.formData()).get('file');
        uploads.push({ name: part.name, content: Buffer.from(await part.arrayBuffer()), url: request.url() });
        return route.fulfill({ body: 'OK' });
      }
      if (path === '/api/status') return route.fulfill({ json: {} });
      if (path.startsWith('/api/')) return route.fulfill({ json: [] });
      return route.fulfill({ body: '' });
    });
    await page.goto('https://reader.test/files?path=%2Fbooks');
    assert.equal(await page.evaluate(() => {
      try {
        new WebSocket(getWsUrl()).close();
        return 'not blocked';
      } catch (error) {
        return error.name;
      }
    }), 'SecurityError', 'exercise a real synchronous mixed-content refusal');
    const xhtml = (head, body) =>
      '<?xml version="1.0" encoding="utf-8"?>\n<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head>'
      + head + '</head><body>' + body + '</body></html>';
    const chapters = {
      'broken.xhtml': xhtml('<title/><style><![CDATA[p > span { color: black; }]]></style>',
        '<div><p id="copyright">Copyright & acknowledgments</p>'
        + '<table>\n<tr><td>Cell text</td></tr>\n</table>'
        + '<p id="spaced"><span>Hello</span> <span>world</span><br>After the break &mdash; yes.</p>'
        + '<p><![CDATA[Literal <text> & more.]]></p><p epub:type="footnote" id="note">A footnote</p>'
        + '<pre id="poem">\nFirst line\n  Second line</pre><img src="pic.png" width="100" height="200">'),
      'valid.xhtml': xhtml('<title>Untouched</title>',
        '<p id="control">Original &amp; valid. <a href="broken.xhtml#note">Go to note</a></p>'
        + '<pre>One\n  Two</pre><parsererror>Authored markup</parsererror>'),
      'declined.xhtml': xhtml('<title>Unclosed title', '<p id="guard">Keep the source & text</p>'),
      'comment.xhtml': xhtml('<title>Comment</title>', '<p>Keep my source</p><!-- Unclosed <p>Do not truncate</p>'),
      'encoding.xhtml': xhtml('<title>Legacy</title>', '<p>Café & thé</p>').replace('encoding="utf-8"', 'encoding="windows-1252"'),
    };
    const sent = await page.evaluate(async chapters => {
      const zip = new JSZip();
      zip.file('mimetype', 'application/epub+zip', { compression: 'STORE' });
      zip.file('META-INF/container.xml', '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>');
      zip.file('OPS/content.opf', '<?xml version="1.0"?><package version="3.0" xmlns="http://www.idpf.org/2007/opf" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">fixture</dc:identifier><dc:title>Repair Test</dc:title><dc:language>en</dc:language></metadata><manifest><item id="c1" href="broken.xhtml" media-type="application/xhtml+xml"/><item id="c2" href="valid.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="c1"/><itemref idref="c2"/></spine></package>');
      for (const [name, text] of Object.entries(chapters)) {
        zip.file('OPS/' + name, name === 'encoding.xhtml' ? Uint8Array.from(text, c => c.charCodeAt(0)) : text);
      }
      const canvas = document.createElement('canvas');
      canvas.width = canvas.height = 8;
      const context = canvas.getContext('2d');
      context.fillStyle = 'black';
      context.fillRect(0, 0, 4, 4);
      zip.file('OPS/pic.png', await new Promise(resolve => canvas.toBlob(resolve, 'image/png')));
      const bytes = await zip.generateAsync({ type: 'uint8array' });
      const transfer = new DataTransfer();
      transfer.items.add(new File([bytes], 'Repair Test.epub', { type: 'application/epub+zip' }));
      document.getElementById('fileInput').files = transfer.files;
      document.getElementById('renameFromMetadataToggle').checked = false;
      document.getElementById('convertBeforeUpload').checked = true;
      await uploadFile();
      return Array.from(bytes);
    }, chapters);
    await page.waitForFunction(() => document.getElementById('progress-text').textContent === 'All uploads complete!');
    assert.equal(uploads.length, 1);
    assert.equal(uploads[0].name, 'Repair Test.epub');
    assert.equal(uploads[0].url, 'https://reader.test/upload?path=%2Fbooks');
    const actual = await page.evaluate(async bytes => {
      const zip = await JSZip.loadAsync(Uint8Array.from(bytes));
      const parser = new DOMParser();
      const broken = await zip.file('OPS/broken.xhtml').async('string');
      const valid = await zip.file('OPS/valid.xhtml').async('string');
      const declined = await zip.file('OPS/declined.xhtml').async('string');
      const doc = parser.parseFromString(broken, 'application/xhtml+xml');
      const repair = text => repairMalformedXhtml(text, text, parser);
      return {
        invalid: Boolean(doc.querySelector('parsererror')),
        poem: doc.getElementById('poem')?.textContent,
        image: Array.from(doc.querySelector('img')?.attributes ?? [], attr => [attr.name, attr.value]),
        imageExists: Boolean(zip.file('OPS/pic.jpg')),
        openComment: await zip.file('OPS/comment.xhtml').async('string'),
        legacy: await zip.file('OPS/encoding.xhtml').async('string'),
        copyright: doc.getElementById('copyright')?.textContent,
        spaced: doc.getElementById('spaced')?.textContent,
        table: doc.querySelector('td')?.textContent,
        bodyContainsMarker: doc.querySelector('body')?.textContent.includes('__CROSSINK_PRESERVE_WS_'),
        cdata: Array.from(doc.querySelectorAll('p')).some(p => p.textContent === 'Literal <text> & more.'),
        style: doc.querySelector('style')?.textContent,
        footnote: doc.getElementById('note')?.getAttributeNS('http://www.idpf.org/2007/ops', 'type'),
        valid,
        declined,
        opf: await zip.file('OPS/content.opf').async('string'),
        lossyDeclined: [
          '<html><body><plaintext>Text</body></html>',
          '<html><body><script src="chapter.js"/><p>A & B</p></body></html>',
          '<html><body><svg><foreignObject/></svg><p>A & B</p></body></html>',
          '<!DOCTYPE html [<!ENTITY x "y">]><html><body>&x;</body></html>',
          '<html><body><p><![CDATA[missing end</p></body></html>',
          '<html><body><p foo:bar="1">A & B</p></body></html>',
        ].every(text => repair(text) === null),
        // Processing instructions and foreign namespace metadata must not be silently rewritten.
        piDeclined: repair('<?xml-stylesheet href="sheet.css"?><html><body>A & B</body></html>') === null,
      };
    }, Array.from(uploads[0].content));
    assert.equal(actual.invalid, false);
    assert.equal(actual.poem, '\nFirst line\n  Second line');
    assert.deepEqual(actual.image, [['src', 'pic.jpg']]);
    assert.equal(actual.imageExists, true);
    assert.ok(actual.openComment.includes('<!-- Unclosed <p>Do not truncate</p>'));
    assert.match(actual.legacy, /^<\?xml [^?]*encoding="UTF-8"/);
    assert.ok(actual.legacy.includes('Café &amp; thé'));
    assert.equal(actual.copyright, 'Copyright & acknowledgments');
    assert.equal(actual.spaced, 'Hello worldAfter the break — yes.');
    assert.equal(actual.table, 'Cell text');
    assert.equal(actual.bodyContainsMarker, false);
    assert.equal(actual.cdata, true);
    assert.equal(actual.style, 'p > span { color: black; }');
    assert.equal(actual.footnote, 'footnote');
    assert.ok(actual.valid.includes(chapters['valid.xhtml'].split('</head>')[1]));
    assert.ok(actual.declined.includes('<title>Unclosed title'));
    assert.match(actual.opf, /<itemref idref="c1"\s*\/>/);
    assert.match(actual.opf, /<itemref idref="c2"\s*\/>/);
    assert.equal(actual.lossyDeclined, true);
    assert.equal(actual.piDeclined, true);
    assert.deepEqual(pageErrors, []);
    if (process.env.WEB_EPUB_FIXTURE_DIR) {
      // Optional emulator inputs, written only to caller-owned scratch.
      writeFileSync(join(process.env.WEB_EPUB_FIXTURE_DIR, 'before.epub'), Buffer.from(sent));
      writeFileSync(join(process.env.WEB_EPUB_FIXTURE_DIR, 'after.epub'), uploads[0].content);
    }
  } finally {
    await browser.close();
  }
});
