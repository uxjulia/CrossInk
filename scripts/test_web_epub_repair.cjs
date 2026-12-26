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
      'semantic.xhtml': xhtml('<title>Typography</title><link rel="stylesheet" href="live.css"/><style>.embedded {background-image:url(\"pic.png\")}</style>',
        '<p class="Heading café глава" id="chapter">в&#160;библиотеке в\u202fбиблиотеке</p>'
        + '<p id="format">биб&#173;лиотеке A\u200bB C&#8204;D E\u200dF G&#8288;H I\ufeffJ \u200f\u202e\u202c\u2067\u2069 \u2764\ufe0f</p>'
        + '<p id="rtl" dir="rtl" role="doc-footnote" epub:type="footnote" style="background-image:url(pic.png);direction:rtl">Text</p><p id="hidden" hidden="">Hidden</p>'
        + '<p class="artwork" style="margin-top:1em; width:8em"><a href="#chapter"><img id="art" class="panel" style="width:3em;height:4em;float:left" role="img" dir="ltr" data-AmznRemoved-M8="1" src="wide.png" width="640" height="640" /></a></p>'
        + '<p><img id="sized" class="icon" style="height:1em" src="pic.png" width="5" height="5"/></p>'
        + '<p><img id="resized" class="wide" src="large.png" width="1000" height="500"/></p>'
        + '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" class="rasterWrap" style="width:2em" role="img"><image xlink:href="pic.png" class="rasterImage" /></svg>'),
      'cover.xhtml': xhtml('<title>Cover</title><link rel="stylesheet" href="live.css"/>',
        '<section epub:type="cover"><svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" class="coverArt"><image xlink:href="pic.png"/></svg></section>'),
      'declined.xhtml': xhtml('<title>Unclosed title', '<p id="guard">Keep the source & text</p>'),
      'comment.xhtml': xhtml('<title>Comment</title>', '<p>Keep my source</p><!-- Unclosed <p>Do not truncate</p>'),
      'encoding.xhtml': xhtml('<title>Legacy</title>', '<p>Café & thé</p>').replace('encoding="utf-8"', 'encoding="windows-1252"'),
    };
    const sent = await page.evaluate(async chapters => {
      const zip = new JSZip();
      zip.file('mimetype', 'application/epub+zip', { compression: 'STORE' });
      zip.file('META-INF/container.xml', '<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>');
      zip.file('OPS/content.opf', '<?xml version="1.0"?><package version="3.0" xmlns="http://www.idpf.org/2007/opf" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">fixture</dc:identifier><dc:title>Repair Test</dc:title><dc:language>en</dc:language></metadata><manifest><item id="c1" href="broken.xhtml" media-type="application/xhtml+xml"/><item id="c2" href="valid.xhtml" media-type="application/xhtml+xml"/><item id="sem" href="semantic.xhtml" media-type="application/xhtml+xml"/><item id="pic" href="pic.png" media-type="image/png"/><item id="wide" href="wide.png" media-type="image/png"/><item id="large" href="large.png" media-type="image/png"/><item id="cover" href="cover.xhtml" media-type="application/xhtml+xml"/><item id="css" href="live.css" media-type="text/css"/><item id="dep" href="chapter%20styles.css" media-type="text/css"/></manifest><spine><itemref idref="c1"/><itemref idref="c2"/><itemref idref="sem"/></spine></package>');
      for (const [name, text] of Object.entries(chapters)) {
        zip.file('OPS/' + name, name === 'encoding.xhtml' ? Uint8Array.from(text, c => c.charCodeAt(0)) : text);
      }
      const canvas = document.createElement('canvas');
      canvas.width = canvas.height = 8;
      const context = canvas.getContext('2d');
      context.fillStyle = 'black';
      context.fillRect(0, 0, 4, 4);
      zip.file('OPS/pic.png', await new Promise(resolve => canvas.toBlob(resolve, 'image/png')));
      canvas.width = canvas.height = 640;
      context.fillStyle = 'black';
      context.fillRect(0, 0, 160, 640);
      zip.file('OPS/wide.png', await new Promise(resolve => canvas.toBlob(resolve, 'image/png')));
      canvas.width = 1000;
      canvas.height = 500;
      context.fillRect(0, 0, 500, 250);
      zip.file('OPS/large.png', await new Promise(resolve => canvas.toBlob(resolve, 'image/png')));
      zip.file('OPS/live.css', '@import "chapter styles.css"; .Heading, #CHAPTER, .café, .глава {font-variant-caps:small-caps} .panel::first-letter {initial-letter:2} .pic.png {background-image:url("pic.png");content:"pic.png"} .unused {margin-top:1em} /* pic.png */');
      zip.file('OPS/chapter styles.css', '.Heading {white-space:break-spaces;direction:rtl}');
      const bytes = await zip.generateAsync({ type: 'uint8array' });
      const transfer = new DataTransfer();
      transfer.items.add(new File([bytes], 'Repair Test.epub', { type: 'application/epub+zip' }));
      document.getElementById('fileInput').files = transfer.files;
      document.getElementById('renameFromMetadataToggle').checked = false;
      document.getElementById('convertBeforeUpload').checked = true;
      imageStates['OPS/wide.png'] = 2;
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
      const semantic = parser.parseFromString(await zip.file('OPS/semantic.xhtml').async('string'), 'application/xhtml+xml');
      const cover = parser.parseFromString(await zip.file('OPS/cover.xhtml').async('string'), 'application/xhtml+xml');
      const resized = semantic.getElementById('resized');
      const resizedBitmap = await createImageBitmap(new Blob([await zip.file('OPS/large.jpg').async('arraybuffer')]));
      const resizedDimensions = [resizedBitmap.width, resizedBitmap.height];
      resizedBitmap.close();
      const panelImages = Array.from(semantic.querySelectorAll('img.panel'));
      const partSizes = [];
      for (const image of panelImages) {
        const data = await zip.file('OPS/' + image.getAttribute('src')).async('arraybuffer');
        const bitmap = await createImageBitmap(new Blob([data]));
        partSizes.push([bitmap.width, bitmap.height]);
        bitmap.close();
      }
      return {
        semantic: {
          invalid: Boolean(semantic.querySelector('parsererror')),
          preposition: semantic.getElementById('chapter')?.textContent,
          format: semantic.getElementById('format')?.textContent,
          dir: semantic.getElementById('rtl')?.getAttribute('dir'),
          role: semantic.getElementById('rtl')?.getAttribute('role'),
          epubType: semantic.getElementById('rtl')?.getAttributeNS('http://www.idpf.org/2007/ops', 'type'),
          hidden: semantic.getElementById('hidden')?.hasAttribute('hidden'),
          inlineCss: semantic.getElementById('rtl')?.getAttribute('style'),
          embeddedCss: semantic.querySelector('style')?.textContent,
          coverLink: cover.querySelector('link')?.getAttribute('href'),
          coverClass: cover.querySelector('img')?.getAttribute('class'),
          coverSrc: cover.querySelector('img')?.getAttribute('src'),
          resizedAttributes: [Number(resized.getAttribute('width')), Number(resized.getAttribute('height'))],
          resizedDimensions,
          link: semantic.querySelector('link')?.getAttribute('href'),
          styledImage: [...semantic.getElementById('sized').attributes].map(attr => [attr.name, attr.value]),
          raster: [...semantic.querySelector('img.rasterImage').attributes].map(attr => [attr.name, attr.value]),
          containerStyle: semantic.querySelector('.artwork')?.getAttribute('style'),
          parts: panelImages.map(image => ({
            src: image.getAttribute('src'), style: image.getAttribute('style'),
            role: image.getAttribute('role'), dir: image.getAttribute('dir'),
            fallbackMarker: image.getAttribute('data-AmznRemoved-M8'),
            link: image.closest('a')?.getAttribute('href'), id: image.getAttribute('id'),
            hasSizingAttrs: image.hasAttribute('width') || image.hasAttribute('height'),
          })),
          partSizes,
          css: await zip.file('OPS/live.css').async('string'),
          imported: await zip.file('OPS/chapter styles.css').async('string'),
        },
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
    assert.deepEqual(actual.image, [['src', 'pic.jpg'], ['width', '100'], ['height', '200']]);
    assert.equal(actual.imageExists, true);
    assert.equal(actual.semantic.invalid, false);
    assert.equal(actual.semantic.preposition, 'в\u00a0библиотеке в\u202fбиблиотеке');
    assert.equal(actual.semantic.format, 'биб\u00adлиотеке A\u200bB C\u200cD E\u200dF G\u2060H I\ufeffJ \u200f\u202e\u202c\u2067\u2069 \u2764\ufe0f');
    assert.equal(actual.semantic.dir, 'rtl');
    assert.equal(actual.semantic.role, 'doc-footnote');
    assert.equal(actual.semantic.epubType, 'footnote');
    assert.equal(actual.semantic.hidden, true);
    assert.equal(actual.semantic.inlineCss, 'background-image:url("pic.jpg");direction:rtl');
    assert.equal(actual.semantic.embeddedCss, '.embedded {background-image:url("pic.jpg")}');
    assert.equal(actual.semantic.coverLink, 'live.css');
    assert.equal(actual.semantic.coverClass, 'coverArt');
    assert.equal(actual.semantic.coverSrc, 'pic.jpg');
    assert.deepEqual(actual.semantic.resizedAttributes, actual.semantic.resizedDimensions);
    assert.ok(actual.semantic.resizedDimensions[0] < 1000);
    assert.equal(actual.semantic.resizedDimensions[0], 2 * actual.semantic.resizedDimensions[1]);
    assert.equal(actual.semantic.link, 'live.css');
    assert.deepEqual(Object.fromEntries(actual.semantic.styledImage), {
      id: 'sized', class: 'icon', style: 'height:1em', src: 'pic.jpg', width: '5', height: '5',
    });
    const raster = Object.fromEntries(actual.semantic.raster);
    assert.equal(raster.class, 'rasterWrap rasterImage');
    assert.equal(raster.style, 'width:2em');
    assert.equal(raster.role, 'img');
    assert.equal(raster.src, 'pic.jpg');
    assert.match(actual.semantic.containerStyle, /margin-top:1em/);
    assert.ok(actual.semantic.parts.length > 1);
    for (const [index, part] of actual.semantic.parts.entries()) {
      assert.equal(part.src, `wide_part${index + 1}.jpg`);
      assert.match(part.style, /float:left/);
      assert.match(part.style, /width:auto!important;height:auto!important/);
      assert.equal(part.role, 'img');
      assert.equal(part.dir, 'ltr');
      assert.equal(part.fallbackMarker, '1');
      assert.equal(part.link, '#chapter');
      assert.equal(part.id, index === 0 ? 'art' : null);
      assert.equal(part.hasSizingAttrs, false);
    }
    assert.ok(actual.semantic.partSizes.every(([w, h]) => w > 0 && h > w));
    assert.ok(actual.semantic.partSizes.every(([w, h]) => w === actual.semantic.partSizes[0][0] && h === actual.semantic.partSizes[0][1]));
    assert.equal(actual.semantic.css, '@import "chapter styles.css"; .Heading, #CHAPTER, .café, .глава {font-variant-caps:small-caps} .panel::first-letter {initial-letter:2} .pic.png {background-image:url("pic.jpg");content:"pic.png"} .unused {margin-top:1em} /* pic.png */');
    assert.equal(actual.semantic.imported, '.Heading {white-space:break-spaces;direction:rtl}');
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
    const sizing = await page.evaluate(async () => {
      const toggle = document.getElementById('normalizeBodyFontSizeToggle');
      const initial = toggle.checked;
      const run = async (fixed) => {
        const zip = new JSZip();
        zip.file('mimetype', 'application/epub+zip');
        zip.file('OPS/content.opf', '<package xmlns="http://www.idpf.org/2007/opf"><metadata>' +
          (fixed ? '<meta property="rendition:layout">pre-paginated</meta>' : '') +
          '</metadata><manifest><item id="c" href="body.xhtml" media-type="application/xhtml+xml"/></manifest>' +
          '<spine><itemref idref="c"/></spine></package>');
        zip.file('META-INF/container.xml', '<container><rootfiles><rootfile full-path="OPS/content.opf"/></rootfiles></container>');
        zip.file('other.opf', '<package/>');
        zip.file('OPS/body.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Body</title></head><body>' +
          '<p class="small">“Hello!”</p><p class="small">A regular paragraph with a publisher-defined size and some words.</p>' +
          '<p class="caption">This is a longer caption with a deliberately smaller size.</p></body></html>');
        const file = new File([await zip.generateAsync({ type: 'uint8array' })], 'Sizing.epub');
        const out = await JSZip.loadAsync(await convertEpubFile(file));
        const manifest = JSON.parse(await out.file('META-INF/crossink/optimizer-v1.json').async('string'));
        if (!out.file('other.opf')) throw new Error('Lost alternate package');
        const text = await out.file('OPS/body.xhtml').async('string');
        const doc = new DOMParser().parseFromString(text, 'application/xhtml+xml');
        return [manifest.features.normalizeBodyFontSize, ...Array.from(doc.querySelectorAll('p'), p =>
          p.getAttribute('style')?.includes('font-size: 1em !important') ?? false)];
      };
      const regular = await run(false);
      const fixed = await run(true);
      applyUploadSettings({ rememberSettings: true, normalizeBodyFontSize: false });
      updateUploadSettingsPersistence();
      toggle.checked = true;
      restoreUploadSettingsFromStorage();
      const optedOut = await run(false);
      applyUploadSettings();
      updateUploadSettingsPersistence();
      return { initial, regular, fixed, optedOut };
    });
    assert.deepEqual(sizing, {
      initial: true, regular: [true, true, true, false],
      fixed: [true, false, false, false], optedOut: [false, false, false, false]
    });
    // The malformed chapters above deliberately force a fail-closed CSS
    // graph. Exercise actual pruning through the same optimizer with a
    // separate strict XHTML EPUB and a transitive dependency graph.
    const pruning = await page.evaluate(async (raw) => {
      const zip = await JSZip.loadAsync(Uint8Array.from(raw));
      for (const name of ['broken.xhtml', 'valid.xhtml', 'declined.xhtml', 'comment.xhtml', 'encoding.xhtml', 'cover.xhtml']) {
        zip.remove('OPS/' + name);
      }
      zip.file('OPS/content.opf', '<?xml version="1.0"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>CSS Pruning Fixture</dc:title><dc:language>ru</dc:language></metadata><manifest><item id="sem" href="semantic.xhtml" media-type="application/xhtml+xml"/><item id="pic" href="pic.png" media-type="image/png"/><item id="wide" href="wide.png" media-type="image/png"/><item id="large" href="large.png" media-type="image/png"/><item id="main" href="live.css" media-type="text/css"/><item id="dep" href="chapter%20styles.css" media-type="text/css"/><item id="emptyImported" href="empty%20import.css" media-type="text/css"/><item id="inlineImported" href="inline.css" media-type="text/css"/><item id="deadLinked" href="dead.css" media-type="text/css"/><item id="orphan" href="orphan.css" media-type="text/css"/></manifest><spine><itemref idref="sem"/></spine></package>');
      let chapter = await zip.file('OPS/semantic.xhtml').async('string');
      chapter = chapter.replace('</head>', '<link rel="stylesheet" href="dead.css"/><style>@import url("/OPS/inline.css");</style></head>');
      zip.file('OPS/semantic.xhtml', chapter);
      zip.file('OPS/live.css', '@import "chapter styles.css"; @import url("empty import.css"); .heading {text-align:center} #CHAPTER {margin-top:2em} .café {font-size:1.2rem} .глава {text-indent:1em} p.panel::first-letter {initial-letter:2} .panel {float:left} p[data-unknown] {white-space:pre-wrap} .unknown\\:name {direction:rtl} p:not(.missing) {break-before:page} .dead {font-size:99px} p > .dead {margin-top:0} @media screen {.dead {text-align:right}}');
      zip.file('OPS/chapter styles.css', '.Heading {font-variant-caps:small-caps} .missing {font-size:2em}');
      zip.file('OPS/empty import.css', '.unusedImported {visibility:hidden}');
      zip.file('OPS/inline.css', '#chapter {direction:rtl}');
      zip.file('OPS/dead.css', '.totallyMissing {margin-top:2em}');
      zip.file('OPS/orphan.css', '.Heading {font-size:3em}');
      const optimize = async (z) => JSZip.loadAsync(await convertEpubFile(new File([
        await z.generateAsync({ type: 'uint8array' })
      ], 'CssFixture.epub', { type: 'application/epub+zip' })));
      const optimized = await optimize(zip);
      const css = await optimized.file('OPS/live.css').async('string');
      const imported = await optimized.file('OPS/chapter styles.css').async('string');
      const manifest = JSON.parse(await optimized.file('META-INF/crossink/optimizer-v1.json').async('string'));
      const parser = new DOMParser();
      const opf = parser.parseFromString(await optimized.file('OPS/content.opf').async('string'), 'application/xml');
      const doc = parser.parseFromString(await optimized.file('OPS/semantic.xhtml').async('string'), 'application/xhtml+xml');

      // The manifest can identify XHTML independently of its file extension.
      // Only the unscanned chapter links orphan.css and uses .dead.
      const originalOpf = await zip.file('OPS/content.opf').async('string');
      zip.file('OPS/content.opf', originalOpf.replace('</manifest>',
        '<item id="extra" href="extra" media-type="application/xhtml+xml"/></manifest>'));
      zip.file('OPS/extra', chapter.replace('live.css', 'orphan.css').replace('Heading', 'dead'));
      const incomplete = await optimize(zip);
      zip.remove('OPS/extra');
      zip.file('OPS/content.opf', originalOpf);

      // An encoded leading space belongs to the ZIP entry name.
      zip.file('OPS/ layout.css', '.Heading {color:navy}');
      zip.file('OPS/layout.css', '.Heading {color:gray}');
      zip.file('OPS/semantic.xhtml', chapter.replace('dead.css', '%20layout.css'));
      const spaced = await optimize(zip);
      zip.file('OPS/semantic.xhtml', chapter);

      // Unknown CSS syntax is not evidence of an unused file. Abort pruning,
      // keep even the orphan/linked sheets and the original declarations.
      const uncertainSource = '@import url("unterminated.css"; .dead {margin:0}';
      zip.file('OPS/live.css', uncertainSource);
      const uncertain = await optimize(zip);
      const uncertainManifest = JSON.parse(await uncertain.file('META-INF/crossink/optimizer-v1.json').async('string'));
      return {
        css, imported,
        keptSpaced: Boolean(spaced.file('OPS/ layout.css')),
        keptLookalike: Boolean(spaced.file('OPS/layout.css')),
        keptExtraSheet: Boolean(incomplete.file('OPS/orphan.css')),
        keptExtraRule: (await incomplete.file('OPS/live.css').async('string')).includes('.dead {font-size:99px}'),
        emptyImported: await optimized.file('OPS/empty import.css').async('string'),
        hasInlineImported: Boolean(optimized.file('OPS/inline.css')),
        deadLinked: Boolean(optimized.file('OPS/dead.css')),
        orphan: Boolean(optimized.file('OPS/orphan.css')),
        itemIds: Array.from(opf.getElementsByTagNameNS('*', 'item'), item => item.getAttribute('id')),
        links: Array.from(doc.querySelectorAll('link'), link => link.getAttribute('href')),
        cssRemoved: manifest.features.cssRemoved,
        uncertainCss: await uncertain.file('OPS/live.css').async('string'),
        uncertainKeptDead: Boolean(uncertain.file('OPS/dead.css')),
        uncertainKeptOrphan: Boolean(uncertain.file('OPS/orphan.css')),
        uncertainRemoved: uncertainManifest.features.cssRemoved,
        uncertainSource,
      };
    }, sent);
    assert.equal(pruning.keptSpaced, true);
    assert.equal(pruning.keptLookalike, false);
    assert.equal(pruning.keptExtraSheet, true);
    assert.equal(pruning.keptExtraRule, true);
    assert.equal(pruning.cssRemoved, true);
    for (const kept of ['@import "chapter styles.css"', '@import url("empty import.css")',
      '.heading {text-align:center}', '#CHAPTER {margin-top:2em}', '.café {font-size:1.2rem}',
      '.глава {text-indent:1em}', '.panel {float:left}', 'p[data-unknown]', '.unknown\\:name',
      'p:not(.missing)', '@media screen {.dead {text-align:right}}']) {
      assert.ok(pruning.css.includes(kept), `expected live/uncertain CSS: ${kept}`);
    }
    assert.ok(!pruning.css.includes('.dead {font-size:99px}'));
    assert.ok(!pruning.css.includes('p > .dead {margin-top:0}'));
    assert.equal(pruning.imported.trim(), '.Heading {font-variant-caps:small-caps}');
    assert.equal(pruning.emptyImported.trim(), '');
    assert.equal(pruning.hasInlineImported, true);
    assert.equal(pruning.deadLinked, false);
    assert.equal(pruning.orphan, false);
    assert.ok(pruning.itemIds.includes('emptyImported'));
    assert.ok(pruning.itemIds.includes('inlineImported'));
    assert.ok(!pruning.itemIds.includes('deadLinked'));
    assert.ok(!pruning.itemIds.includes('orphan'));
    assert.deepEqual(pruning.links, ['live.css']);
    assert.equal(pruning.uncertainCss, pruning.uncertainSource);
    assert.equal(pruning.uncertainKeptDead, true);
    assert.equal(pruning.uncertainKeptOrphan, true);
    assert.equal(pruning.uncertainRemoved, false);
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
