// Smoke test for the browser build in headless Chromium (Playwright).
//
//   node web/smoke/smoke.cjs <url> <out-dir> [--phone]
//
// Plays the way a person does, with real keys, mouse moves and (on the phone profile) touch events
// through the browser's input layer: walks, runs into nothing silly, looks around, takes off, climbs,
// lands, and loses and gets back the graphics context. Fails on any page error, on a frame that is
// flat, and on a tile that fails to download. On the phone, every control is on screen, at least 44
// CSS px, and none overlaps another or the map, upright or on its side. Writes PNGs to <out-dir>.
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');
const { chromium, devices } = require('playwright');

const [url, outDir] = process.argv.slice(2);
const phone = process.argv.includes('--phone');
if (!url || !outDir) {
  console.error('usage: smoke.cjs <url> <out-dir> [--phone]');
  process.exit(2);
}
fs.mkdirSync(outDir, { recursive: true });

// Minimal PNG decoder (8-bit RGB/RGBA, non-interlaced: what Chromium writes).
function decodePng(buf) {
  let pos = 8, width = 0, height = 0, channels = 0;
  const idat = [];
  while (pos < buf.length) {
    const len = buf.readUInt32BE(pos);
    const type = buf.toString('ascii', pos + 4, pos + 8);
    const data = buf.subarray(pos + 8, pos + 8 + len);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      channels = { 2: 3, 6: 4 }[data[9]];
      if (data[8] !== 8 || !channels || data[12] !== 0) throw new Error('unsupported PNG');
    } else if (type === 'IDAT') idat.push(data);
    pos += 12 + len;
  }
  const raw = zlib.inflateSync(Buffer.concat(idat));
  const stride = width * channels, out = Buffer.alloc(stride * height);
  for (let y = 0; y < height; y++) {
    const line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    const filter = raw[y * (stride + 1)];
    for (let x = 0; x < stride; x++) {
      const a = x >= channels ? out[y * stride + x - channels] : 0;
      const b = y ? out[(y - 1) * stride + x] : 0;
      const c = x >= channels && y ? out[(y - 1) * stride + x - channels] : 0;
      let p = 0;
      if (filter === 1) p = a;
      else if (filter === 2) p = b;
      else if (filter === 3) p = (a + b) >> 1;
      else if (filter === 4) {
        const q = a + b - c, pa = Math.abs(q - a), pb = Math.abs(q - b), pc = Math.abs(q - c);
        p = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      }
      out[y * stride + x] = (line[x] + p) & 255;
    }
  }
  return { width, height, channels, data: out };
}

// The share of two same-sized pictures that differs by more than a little.
function changed(fileA, fileB) {
  const a = decodePng(fs.readFileSync(fileA)), b = decodePng(fs.readFileSync(fileB));
  let moved = 0, seen = 0;
  for (let i = 0; i < a.data.length; i += a.channels * 7, seen++) {
    if (Math.abs(a.data[i] - b.data[i]) + Math.abs(a.data[i + 1] - b.data[i + 1]) + Math.abs(a.data[i + 2] - b.data[i + 2]) > 30) moved++;
  }
  return moved / seen;
}

// Pixels bright enough to be a light: at night nothing else in the frame comes near, signs apart.
function brightPixels(file) {
  const img = decodePng(fs.readFileSync(file));
  let bright = 0;
  for (let i = 0; i < img.data.length; i += img.channels) if (img.data[i] > 120 && img.data[i] > img.data[i + 2] * 1.3) bright++;
  return bright;
}

// Distinct coarse colours in a screenshot: a flat frame has a handful.
function colours(file) {
  const img = decodePng(fs.readFileSync(file));
  const seen = new Set();
  for (let i = 0; i < img.data.length; i += img.channels * 7) {
    seen.add((img.data[i] >> 3) << 10 | (img.data[i + 1] >> 3) << 5 | (img.data[i + 2] >> 3));
  }
  return seen.size;
}

const check = (ok, what) => {
  if (!ok) throw new Error('FAILED: ' + what);
  console.log('ok: ' + what);
};
// No waiting on the clock: a software renderer's frame takes seconds here and milliseconds on a real GPU, so every
// step waits on what the page shows (its status, its text, its frame count) with a limit generous enough for the
// slowest machine; a stuck step fails at the limit instead of passing or failing by luck.
const SLOW = 300000;
const framesOn = async (tab, n = 2) => {  // n more frames drawn: what a key or touch needs to be seen by the walk
  const start = await tab.evaluate(() => window.oldTownWalk.kit.stats().frames);
  await tab.waitForFunction(([from, more]) => window.oldTownWalk.kit.stats().frames >= from + more, [start, n], { timeout: SLOW });
};
const SOLID = { east: 493580, north: 4492960 };  // inside a building, from the pinned map

(async () => {
  const browser = await chromium.launch({
    args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'],
  });
  const context = await browser.newContext(
    phone ? { ...devices['iPhone 13'], hasTouch: true } : { viewport: { width: 1280, height: 720 } });
  context.setDefaultTimeout(SLOW);  // clicks wait for a frame or two to settle: seconds, not milliseconds, in software
  const page = await context.newPage();
  const errors = [], requests = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
  page.on('request', (r) => requests.push(r.url()));
  page.on('response', (r) => { if (r.status() >= 400 && !r.url().endsWith('favicon.ico')) errors.push(`${r.status()} ${r.url()}`); });

  // Headless Chromium has no display to hold the page back, so it queues frames faster than a software
  // renderer draws them and the page stops answering: each frame here waits for the GPU process, then
  // leaves a gap for input to get through.
  // Pictures come straight off the canvas, in the task that drew them. page.screenshot goes through
  // the compositor, which falls tens of seconds behind a scene this size, so it times out; this reads
  // what GL drew, without the page's controls on top.
  await context.addInitScript(() => {
    const getContext = HTMLCanvasElement.prototype.getContext;
    let gl = null;
    HTMLCanvasElement.prototype.getContext = function (kind, ...rest) {
      const made = getContext.call(this, kind, ...rest);
      if (kind === 'webgl2' && made) gl = made;
      return made;
    };
    // Two clocks the page keeps for itself are slower than a person on a machine that draws a frame in seconds:
    // the four seconds that a message or the offer to undo a reset lasts. Messages are logged as they appear, so that
    // a check sees one that has come and gone between two looks, and the page's clock can be held still for the length
    // of a step that has to finish inside such a window (its own timers wait with it, then run in the page's time).
    const rawTimeout = window.setTimeout.bind(window), realNow = performance.now.bind(performance);
    let heldAt = null, skew = 0;
    const waiting = [];
    performance.now = () => (heldAt === null ? realNow() - skew : heldAt);
    // A timer set while the clock is held gets an id of its own, so that clearTimeout still cancels it: with the id 0 the
    // page's offer to undo a reset (cleared and set again on every reset) left its old timer running, and it fired in a
    // later held step and closed that step's window early.
    const rawClear = window.clearTimeout.bind(window), released = new Map();
    let nextId = -1;
    window.setTimeout = (fn, ms, ...rest) => {
      if (heldAt === null) return rawTimeout(fn, ms, ...rest);
      waiting.push([fn, ms, rest, nextId]);
      return nextId--;
    };
    window.clearTimeout = (id) => {
      const at = waiting.findIndex((w) => w[3] === id);
      if (at >= 0) waiting.splice(at, 1);
      else if (released.has(id)) { rawClear(released.get(id)); released.delete(id); }
      else rawClear(id);
    };
    window.__holdClock = (on) => {
      if (on && heldAt === null) heldAt = realNow() - skew;
      if (!on && heldAt !== null) {
        skew = realNow() - heldAt;
        heldAt = null;
        for (const [fn, ms, rest, id] of waiting.splice(0)) released.set(id, rawTimeout(fn, ms, ...rest));
      }
    };
    window.__notes = [];
    new MutationObserver(() => {
      const n = document.getElementById('note');
      if (n && n.style.display === 'block' && n.textContent && window.__notes[window.__notes.length - 1] !== n.textContent) window.__notes.push(n.textContent);
    }).observe(document, { subtree: true, childList: true, characterData: true, attributes: true });
    const raf = window.requestAnimationFrame.bind(window);
    window.requestAnimationFrame = (draw) => rawTimeout(() => raf((now) => {
      draw(now);
      if (gl) gl.finish();
      if (window.takeFrame) {
        window.takeFrame(document.getElementById('view').toDataURL('image/png'));
        window.takeFrame = null;
      }
    }), 100);
  });
  await page.goto(url, { waitUntil: 'domcontentloaded' });  // then the walk's own ready flag, not the load event, which a busy machine delays
  const status = () => page.evaluate(() => window.oldTownWalk.status());
  const frames = (n) => framesOn(page, n);
  const until = (test, arg, timeout = SLOW) => page.waitForFunction(test, arg, { timeout });
  const shoot = async (file) => {
    const png = await page.evaluate(() => new Promise((done) => { window.takeFrame = done; }));
    fs.writeFileSync(file, Buffer.from(png.split(',')[1], 'base64'));
  };
  await page.waitForFunction(() => window.oldTownWalk && window.oldTownWalk.status().ready === 1, null, { timeout: SLOW });
  const first = await status();
  check(first.yaw === 225, 'the walk begins facing down Old Town Square');
  console.log('ready', JSON.stringify(first));
  await page.waitForFunction(() => window.oldTownWalk.status().street !== '', null, { timeout: SLOW });
  const named = await status();
  check(named.street.length > 0, `the status names the street (${named.street})`);
  check(named.signs > 0, `street signs stand nearby (${named.signs})`);
  check(requests.filter((r) => /\.tile\.gz$/.test(r)).length >= 4, 'tiles arrive on demand');
  check(requests.every((r) => r.startsWith(new URL(url).origin) || r.startsWith('data:') || r.startsWith('blob:')), 'nothing is fetched from another site');
  await page.waitForFunction(() => document.querySelector('.sk-loader') === null ||
    getComputedStyle(document.querySelector('.sk-loader')).display === 'none' ||
    getComputedStyle(document.querySelector('.sk-loader')).opacity === '0', null, { timeout: SLOW });

  const help = page.locator('#help');
  check(await help.isVisible(), 'the controls show without a keyboard');
  check(!(await page.locator('#settings').isVisible()), 'the welcome leaves Settings out of the way');
  await page.locator('#start').click();
  check(!(await help.isVisible()), 'Start closes them');
  let notesSeen = 0;  // the message log is read in order, so that two messages that follow each other are both found
  const noted = async (text) => {
    const found = await page.waitForFunction(([t, from]) => {
      const at = window.__notes.findIndex((n, i) => i >= from && n.includes(t));
      return at < 0 ? false : at;
    }, [text, notesSeen], { timeout: SLOW });
    notesSeen = (await found.jsonValue()) + 1;
  };
  const holdClock = async (steps) => {  // a step that has to finish inside a four-second window, whatever the frame rate
    await page.evaluate(() => window.__holdClock(true));
    try { return await steps(); } finally { await page.evaluate(() => window.__holdClock(false)); }
  };
  await frames(3);
  const groundShot = path.join(outDir, 'ground.png');
  await shoot(groundShot);
  check(colours(groundShot) > 40, 'the street is drawn');
  const shows = (id) => page.locator(id).textContent();
  const onBody = (name) => page.evaluate((n) => document.body.classList.contains(n), name);
  const mapShown = () => page.locator('#map').isVisible();
  const savedMap = () => page.evaluate(() => JSON.parse(localStorage.getItem('old-town-walk-settings') || '{}').map);
  let tapAt = (x, y) => page.mouse.click(x, y);
  check(await mapShown(), 'the map shows');
  await page.waitForFunction(() => {  // the arrow is where the player is: the pixel under the spot is the accent colour
    const c = document.getElementById('map'), s = window.oldTownWalk.status(), p = window.oldTownWalk.mapPoint(s.east, s.north), k = c.width / c.clientWidth;
    const [r, g, b, a] = c.getContext('2d').getImageData(Math.round(p.x * k), Math.round(p.y * k), 1, 1).data;
    return r > 230 && g > 170 && g < 200 && b < 90 && a > 250;
  }, null, { timeout: SLOW });
  check(true, 'the map is drawn with its arrow');
  // Every box that matters, on foot and in the air, pairwise: the map against all of them and the controls against each other.
  const overlaps = () => page.evaluate(() => {
    const find = () => ['#brand', '#bikeBtn', '#flyBtn', '#mapBtn', '#helpBtn', '#status', '#stick', '#height', '#speed', '#jumpBtn', '#guide', '#map']
      .map((sel) => [sel, document.querySelector(sel).getBoundingClientRect()]).filter(([, b]) => b.width > 0);
    const clashes = (boxes) => boxes.flatMap(([a, p], i) => boxes.slice(i + 1).filter(([, q]) =>
      p.left < q.right && q.left < p.right && p.top < q.bottom && q.top < p.bottom).map(([b]) => `${a} on ${b}`));
    const flying = document.body.classList.contains('flying'), out = [];
    for (const on of [false, true]) {
      document.body.classList.toggle('flying', on);
      const boxes = find();
      out.push(...clashes(boxes));
      for (const [sel, b] of boxes) if (b.left < 0 || b.top < 0 || b.right > innerWidth || b.bottom > innerHeight) out.push(`${sel} off screen`);
    }
    document.body.classList.toggle('flying', flying);
    return out;
  });
  const reset = page.locator('#resetBtn');
  const level = await status();
  check(Math.abs(level.pitch) < 15, `starting does not swing the view (pitch ${level.pitch})`);

  if (phone) {
    const cdp = await context.newCDPSession(page);
    const touch = (type, points) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: points });
    const middle = async (sel) => {
      const b = await page.locator(sel).boundingBox();
      return { x: b.x + b.width / 2, y: b.y + b.height / 2 };
    };
    for (const sel of ['#flyBtn', '#mapBtn', '#helpBtn', '#stick', '#jumpBtn']) {
      const b = await page.locator(sel).boundingBox();
      check(b && b.width >= 44 && b.height >= 44 && b.x >= 0 && b.y >= 0 &&
        b.x + b.width <= 390 && b.y + b.height <= page.viewportSize().height, `${sel} is on screen and big enough`);
    }
    tapAt = async (x, y) => {
      await touch('touchStart', [{ x, y, id: 6 }]);
      await touch('touchEnd', []);
      await frames(2);
    };
    // The map stays clear of everything on the phones it has to fit, upright and on its side.
    const profile = page.viewportSize();
    for (const [width, height] of [[390, 844], [320, 568], [844, 390], [568, 320], [profile.width, profile.height]]) {
      await page.setViewportSize({ width, height });
      const clash = await overlaps();
      check(clash.length === 0 && await mapShown(), `at ${width}x${height} nothing overlaps${clash.length ? ': ' + clash.join(', ') : ''}`);
    }
    // The guided walk's bar stays clear of the controls too.
    await page.evaluate(() => window.oldTownWalk.guide.start());
    for (const [width, height] of [[390, 844], [320, 568], [844, 390], [568, 320], [profile.width, profile.height]]) {
      await page.setViewportSize({ width, height });
      const clash = await overlaps();
      const bar = await page.locator('#guide').boundingBox();
      check(clash.length === 0 && bar && bar.width > 150, `at ${width}x${height} the guided walk's bar overlaps nothing${clash.length ? ': ' + clash.join(', ') : ''}`);
    }
    await page.evaluate(() => window.oldTownWalk.guide.stop());
    await tapAt(...Object.values(await middle('#mapBtn')));
    check(!(await mapShown()) && await savedMap() === false, 'the Map button hides the map, and that is kept');
    await tapAt(...Object.values(await middle('#mapBtn')));
    check(await mapShown() && await savedMap() === true, 'and brings it back');
    // Walk with the stick while a second finger looks.
    const c = await middle('#stick');
    const before = await status();
    await touch('touchStart', [{ x: c.x, y: c.y, id: 1 }]);
    await touch('touchMove', [{ x: c.x, y: c.y - 40, id: 1 }]);
    await touch('touchStart', [{ x: c.x, y: c.y - 40, id: 1 }, { x: 300, y: 300, id: 2 }]);
    for (let i = 1; i <= 6; i++) {
      await touch('touchMove', [{ x: c.x, y: c.y - 40, id: 1 }, { x: 300 - i * 6, y: 300, id: 2 }]);
    }
    await until(([x, z, yaw]) => { const s = window.oldTownWalk.status(); return Math.hypot(s.x - x, s.z - z) > 0.5 && Math.abs(s.yaw - yaw) > 3; }, [before.x, before.z, before.yaw]);
    await touch('touchEnd', []);
    const after = await status();
    check(Math.hypot(after.x - before.x, after.z - before.z) > 0.5, `the stick walks (${Math.hypot(after.x - before.x, after.z - before.z).toFixed(1)} m)`);
    check(Math.abs(after.yaw - before.yaw) > 3, 'a second finger looks at the same time');
    // Take off, climb, come down.
    const tap = async (sel) => {
      const p = await middle(sel);
      await touch('touchStart', [{ x: p.x, y: p.y, id: 3 }]);
      await touch('touchEnd', []);
      await frames(2);
    };
    // The kit's "drawing slowly" bar must not cover the Jump button: the element hit at the middle of it is that button.
    const hitIs = (sel) => page.evaluate((s) => { const b = document.querySelector(s).getBoundingClientRect(); const t = document.elementFromPoint(b.x + b.width / 2, b.y + b.height / 2); return !!t && t.closest(s) !== null; }, sel);
    await page.evaluate(() => window.StrataLoader.slow());
    check(await page.locator('.sk-slow').count() === 1, 'the slow bar can be shown');
    check(await hitIs('#jumpBtn'), 'the slow bar does not cover the Jump button');
    await page.evaluate(() => document.querySelector('.sk-slow').remove());
    const leap = await middle('#jumpBtn');
    await touch('touchStart', [{ x: leap.x, y: leap.y, id: 5 }]);
    await touch('touchEnd', []);
    await page.waitForFunction(() => window.oldTownWalk.status().height > 2, null, { timeout: SLOW });
    check(true, 'the Jump button jumps');
    await tap('#bikeBtn');
    await noted('push the stick');
    check(true, 'a phone is told how to ride with the stick');
    const panelBox = await page.locator('#status').boundingBox(), noteBox = await page.locator('#note').boundingBox();
    check(noteBox.y >= panelBox.y + panelBox.height, 'the message clears the status panel');
    await tap('#bikeBtn');
    await tap('#flyBtn');
    check((await status()).flying === 1, 'Fly takes off');
    await noted('climbs');
    check(true, 'taking off says how to climb');
    for (const sel of ['#fasterBtn', '#slowerBtn']) {
      const b = await page.locator(sel).boundingBox();
      check(b && b.width >= 44 && b.height >= 44 && b.x >= 0 && b.x + b.width <= 390, `${sel} is on screen and big enough`);
    }
    await page.locator('#fasterBtn').click();
    await page.waitForFunction(() => document.getElementById('status').textContent.includes('31 m/s'), null, { timeout: SLOW });
    check(true, 'the + button flies faster');
    const low = await status();
    const up = await middle('#upBtn');
    await touch('touchStart', [{ x: up.x, y: up.y, id: 4 }]);
    await until((y) => window.oldTownWalk.status().y > y + 5, low.y);
    await touch('touchEnd', []);
    const high = await status();
    check(high.y > low.y + 5, `the climb button climbs (${(high.y - low.y).toFixed(1)} m)`);
    const air = path.join(outDir, 'air.png');
    await shoot(air);
    check(colours(air) > 25, 'the view from the air is drawn');
    await tap('#flyBtn');
    check((await status()).flying === 0, 'Fly lands');
    await tap('#helpBtn');
    check(await page.locator('#homeBtn').isVisible(), 'the controls offer a way back to the start');
    // The kit's "drawing slowly" bar must not cover the panel's button: the element hit at the middle of Start walking is that button.
    await page.evaluate(() => window.StrataLoader.slow());
    check(await page.locator('.sk-slow').count() === 1, 'the slow bar can be shown');
    await page.locator('#start').scrollIntoViewIfNeeded();
    check(await hitIs('#start'), 'the slow bar does not cover the panel button (Start walking)');
    await page.evaluate(() => document.querySelector('.sk-slow').remove());
    // Settings by finger: every control is big enough, inside the panel, and answers a tap.
    const fingerTap = async (sel) => {
      await page.locator(sel).scrollIntoViewIfNeeded();
      await tap(sel);
    };
    await fingerTap('#settings summary');
    check(await page.locator('#viewUp').isVisible(), 'a tap opens Settings');
    check(!(await page.locator('#sensitivityRow').isVisible()), 'a touch screen is not offered mouse sensitivity');
    const edges = await page.evaluate(() => {
      const panel = document.getElementById('help'), box = panel.getBoundingClientRect();
      return {
        sideways: panel.scrollWidth > panel.clientWidth || document.documentElement.scrollWidth > innerWidth,
        tall: box.height > innerHeight * 0.9 + 1,
        controls: [...panel.querySelectorAll('#settings summary, #settings button')].filter((c) => c.offsetParent).map((c) => {
          const b = c.getBoundingClientRect();
          return {height: b.height, inside: b.left >= box.left && b.right <= box.right};
        }),
      };
    });
    check(!edges.sideways && !edges.tall, 'the panel fits the screen and scrolls only up and down');
    check(edges.controls.every((c) => c.height >= 44 && c.inside), `all ${edges.controls.length} settings controls are at least 44 px and inside the panel`);
    const walking = await shows('#speedValue'), reach = await shows('#viewValue'), hour = await shows('#timeValue');
    await fingerTap('#speedUp');
    await fingerTap('#viewDown');
    await fingerTap('#timeUp');
    check(await shows('#speedValue') !== walking, `the speed stepper changes the speed (${await shows('#speedValue')})`);
    check(await shows('#viewValue') !== reach, `the view stepper changes the view (${await shows('#viewValue')})`);
    check(await shows('#timeValue') !== hour, `the time stepper moves the sun (${await shows('#timeValue')})`);
    await fingerTap('#timePresets button:nth-child(3)');
    check(await shows('#timeValue') === '20:15' && (await shows('#shareSaid')).includes('Dusk'), 'the Dusk button sets dusk, and says so in the panel');
    await fingerTap('#timePresets button:nth-child(2)');
    check(await shows('#timeValue') === '12:00', 'the Noon button brings daylight back');
    const changed = await shows('#viewValue');
    await holdClock(async () => {
      await fingerTap('#resetBtn');
      check(await shows('#resetBtn') === 'Undo reset' && await shows('#viewValue') === reach, 'Reset goes to the defaults and offers to undo');
      await fingerTap('#resetBtn');
      check(await shows('#viewValue') === changed, 'tapping again undoes it');
    });
    await page.locator('#homeBtn').click();
    await noted('Back at the start');
    check(!(await help.isVisible()), 'and it closes them');
  } else {
    const before = await status();
    await page.keyboard.down('KeyW');
    await page.waitForFunction(({ x, z }) => {
      const s = window.oldTownWalk.status();
      return Math.hypot(s.x - x, s.z - z) > 0.6;
    }, { x: before.x, z: before.z }, { timeout: SLOW });
    await page.keyboard.up('KeyW');
    const walked = await status();
    const dist = Math.hypot(walked.x - before.x, walked.z - before.z);
    check(dist > 0.5, `W walks (${dist.toFixed(1)} m)`);
    // Under pointer lock, Playwright's mouse reports absolute jumps that a real one never does, so
    // the locked path gets a known movement, and real mouse input goes through drag to look.
    check(await page.evaluate(() => document.pointerLockElement === document.getElementById('view')), 'clicking takes the mouse');
    const clash = await overlaps();
    check(clash.length === 0, `nothing overlaps${clash.length ? ': ' + clash.join(', ') : ''}`);
    await page.keyboard.press('KeyM');
    check(!(await mapShown()) && await savedMap() === false, 'M hides the map, and that is kept');
    await page.keyboard.press('KeyM');
    check(await mapShown() && await savedMap() === true, 'and M brings it back');
    await page.keyboard.press('Shift+KeyM');
    check(await onBody('map-open'), 'Shift+M opens the large map');
    await page.waitForFunction(() => document.pointerLockElement === null, null, { timeout: SLOW });
    check(true, 'the large map frees the mouse');
    await page.keyboard.press('KeyM');
    check(!(await onBody('map-open')) && await mapShown(), 'M closes it and the small map stays');
    await page.waitForFunction(() => document.pointerLockElement === document.getElementById('view'), null, { timeout: SLOW });
    check(true, 'and the mouse goes back');
    // The small map is a button: a tab stop, opened with Enter from the keyboard.
    check(await page.evaluate(() => document.getElementById('map').tabIndex === 0 && document.getElementById('stick').getAttribute('role') === 'group'), 'the small map is a tab stop, and the stick has a role');
    await page.evaluate(() => document.getElementById('map').focus());
    await page.keyboard.press('Enter');
    check(await onBody('map-open'), 'Enter on the focused map opens the large map');
    await page.keyboard.press('KeyM');
    check(!(await onBody('map-open')), 'and M closes it');
    await page.evaluate(() => {
      const view = document.getElementById('view');
      for (let i = 0; i < 6; i++) view.dispatchEvent(new PointerEvent('pointermove', { movementX: 40, movementY: 0, bubbles: true }));
    });
    await page.waitForFunction((yaw) => window.oldTownWalk.status().yaw !== yaw, before.yaw, { timeout: SLOW });
    const lockedLook = await status();
    check(Math.abs(lockedLook.yaw - before.yaw) > 5, `a locked mouse looks (${(lockedLook.yaw - before.yaw).toFixed(1)} degrees)`);
    await page.evaluate(() => {
      const view = document.getElementById('view');
      view.requestPointerLock = () => {};
      document.exitPointerLock();
    });
    await frames(2);
    await page.mouse.move(640, 360);
    await page.mouse.down();
    await page.mouse.move(760, 360, { steps: 8 });
    await page.mouse.up();
    await until((yaw) => window.oldTownWalk.status().yaw !== yaw, lockedLook.yaw);
    const turned = await status();
    check(turned.yaw !== lockedLook.yaw, 'dragging the mouse looks');
    check(Math.abs(turned.pitch) < 25, `a sideways move stays level (pitch ${turned.pitch})`);
    await page.keyboard.press('KeyF');
    await until(() => window.oldTownWalk.status().flying === 1);
    check((await status()).flying === 1, 'F takes off');
    const low = await status();
    await page.keyboard.down('KeyE');
    await until((y) => window.oldTownWalk.status().y > y + 5, low.y);
    await page.keyboard.up('KeyE');
    const high = await status();
    check(high.y > low.y + 5, `E climbs (${(high.y - low.y).toFixed(1)} m)`);
    await page.keyboard.down('ArrowDown');
    await until(() => window.oldTownWalk.status().pitch < -5);
    await page.keyboard.up('ArrowDown');
    await frames(2);
    const tilted = await status();
    check(tilted.pitch < -5 && tilted.pitch > -85, `the arrow keys tilt the view (pitch ${tilted.pitch})`);
    const air = path.join(outDir, 'air.png');
    await shoot(air);
    check(colours(air) > 25, 'the view from the air is drawn');
    await page.keyboard.press('KeyF');
    await until(() => window.oldTownWalk.status().flying === 0);
    check((await status()).flying === 0, 'F lands');
    // The bike goes where its wheels point: it builds up speed, turns in an arc and keeps rolling.
    await page.keyboard.press('KeyB');
    await page.waitForFunction(() => window.oldTownWalk.status().riding === 1, null, { timeout: SLOW });
    check(true, 'B gets on the bike');
    await page.keyboard.down('KeyW');
    await page.waitForFunction(() => window.oldTownWalk.status().speed > 1, null, { timeout: SLOW });
    check(true, 'W pedals');
    const straight = await status();
    await page.keyboard.down('KeyD');
    await page.waitForFunction((yaw) => Math.abs(window.oldTownWalk.status().yaw - yaw) > 5, straight.yaw, { timeout: SLOW });
    await page.keyboard.up('KeyD');
    await page.keyboard.up('KeyW');
    await shoot(path.join(outDir, 'bike.png'));
    check(true, 'D steers the bike');
    // Asked for less motion mid-ride, the lean goes at once and the steering stays. The first wait shows it was there to go.
    const roll = () => new DOMMatrix(getComputedStyle(document.getElementById('view')).transform).b;
    await page.keyboard.down('KeyW');
    await page.keyboard.down('KeyD');
    await page.waitForFunction(`(${roll})() !== 0`, null, { timeout: SLOW });
    check(true, 'the bike leans the canvas');
    await page.emulateMedia({ reducedMotion: 'reduce' });
    await page.waitForFunction(() => getComputedStyle(document.getElementById('view')).transform === 'none', null, { timeout: SLOW });
    const level = await status();
    await page.waitForFunction((yaw) => Math.abs(window.oldTownWalk.status().yaw - yaw) > 5, level.yaw, { timeout: SLOW });
    check((await status()).riding === 1, 'the bike still steers with reduced motion');
    check(await page.evaluate(() => getComputedStyle(document.getElementById('view')).transform === 'none'), 'reduced motion keeps the canvas level through a turn');
    await page.emulateMedia({ reducedMotion: 'no-preference' });
    await page.waitForFunction(`(${roll})() !== 0`, null, { timeout: SLOW });
    check(true, 'the lean comes back with the preference');
    await page.keyboard.up('KeyD');
    await page.keyboard.up('KeyW');
    await page.keyboard.press('PageUp');
    await noted('Bike top speed 15 m/s');
    check(true, 'a speed change says the new top speed');
    await page.keyboard.press('PageDown');
    await page.keyboard.press('KeyB');
    await page.waitForFunction(() => window.oldTownWalk.status().riding === 0, null, { timeout: SLOW });
    check(true, 'B gets off the bike');
    // Speed and view, then a jump on the ground. Every one of these is a setting the player can see.
    const panel = () => page.locator('#status').textContent();
    await page.mouse.move(640, 360);
    await page.mouse.wheel(0, -100);
    await page.waitForFunction(() => document.getElementById('status').textContent.includes('1.8 m/s'), null, { timeout: SLOW });
    check(true, 'the wheel sets the speed');
    await page.keyboard.press('Equal');
    await noted('View 800 m');
    check(true, 'a view change says the new reach');
    await page.keyboard.press('Tab');
    await noted('Tab brings it back');
    await page.keyboard.press('Tab');
    check(true, 'hiding the panel says how to bring it back');
    await holdClock(async () => {
      await page.keyboard.press('Backspace');
      await noted('again to undo');
      await page.keyboard.press('Backspace');
      await noted('Your settings are back');
      check(JSON.parse(await page.evaluate(() => localStorage.getItem('old-town-walk-settings'))).view === 800, 'a second Backspace undoes the first');
    });
    await page.keyboard.down('Shift');
    await page.keyboard.down('KeyW');
    await page.waitForFunction(() => document.getElementById('status').textContent.includes('running'), null, { timeout: SLOW });
    await page.keyboard.up('KeyW');
    await page.keyboard.up('Shift');
    check(true, 'Shift shows on the status panel');
    await page.keyboard.down('Control');
    await page.keyboard.press('KeyF');
    await page.keyboard.up('Control');
    check((await status()).flying === 0, 'Ctrl+F is left to the browser');
    check(JSON.parse(await page.evaluate(() => localStorage.getItem('old-town-walk-settings') || '{}')).view > 0, 'settings are kept in the browser');
    await page.waitForFunction(() => document.getElementById('status').textContent.includes('H help'), null, { timeout: SLOW });
    const plain = await panel();
    check(!/fps|tiles|height|view|clock/.test(plain) && plain.includes('street') && plain.includes('facing'), 'the status panel is plain by default');
    await page.keyboard.press('KeyH');
    await page.locator('#settings').evaluate((d) => { d.open = true; });
    await page.locator('#detailsValue').click();
    await page.keyboard.press('Escape');
    await page.waitForFunction(() => document.getElementById('status').textContent.includes('tiles'), null, { timeout: SLOW });
    check((await panel()).includes('fps'), 'Technical details adds the frame rate to the status panel');
    check(JSON.parse(await page.evaluate(() => localStorage.getItem('old-town-walk-settings'))).details === true, 'the choice is kept');
    await page.keyboard.press('KeyH');
    await page.locator('#detailsValue').click();
    await page.locator('#settings').evaluate((d) => { d.open = false; });  // later checks open it themselves
    await page.keyboard.press('Escape');
    await page.keyboard.down('Space');
    await page.waitForFunction(() => window.oldTownWalk.status().height > 2, null, { timeout: SLOW });
    await page.keyboard.up('Space');
    check(true, 'Space jumps');
    await page.keyboard.press('KeyH');
    check(await help.isVisible(), 'H shows the controls');
    await page.keyboard.press('KeyH');
    check(!(await help.isVisible()), 'H hides them');
    await page.keyboard.press('KeyH');
    await page.keyboard.press('Escape');
    check(!(await help.isVisible()), 'Esc hides them too');
    // Settings with the mouse and keys: keys show in the panel, and a focused control keeps its keys.
    await page.keyboard.press('KeyH');
    await page.locator('#settings summary').click();
    check(await page.locator('#sensitivityRow').isVisible(), 'a mouse is offered sensitivity');
    const reach = parseInt(await shows('#viewValue'));
    await page.keyboard.press('Equal');
    check(parseInt(await shows('#viewValue')) === reach + 100, 'a key changes what the panel shows');
    await page.keyboard.press('KeyF');
    check(await shows('#speedName') === 'Flying speed', 'the panel follows the mode');
    await page.keyboard.press('KeyF');
    const hour = await shows('#timeValue');
    await page.keyboard.press('BracketRight');
    check(await shows('#timeValue') !== hour, '] shows in the panel');
    // Presets: keys 1 to 4 with the panel open answer in the panel; its buttons do the same.
    await page.keyboard.press('Digit1');
    check(await shows('#timeValue') === '05:45' && (await shows('#shareSaid')).includes('Dawn'), '1 sets dawn, and the panel says so');
    for (const [key, name, clock] of [['Digit2', 'Noon', '12:00'], ['Digit3', 'Dusk', '20:15'], ['Digit4', 'Night', '23:00']]) {
      await page.keyboard.press(key);
      check(await shows('#timeValue') === clock && (await shows('#shareSaid')).includes(name), `${key.slice(5)} sets ${name.toLowerCase()} (${clock}), and the panel says so`);
    }
    await page.locator('#timePresets button', { hasText: 'Dusk' }).click();
    check(await shows('#timeValue') === '20:15', 'the Dusk button sets dusk');
    await page.locator('#timePresets button', { hasText: 'Noon' }).click();
    check(await shows('#timeValue') === '12:00', 'the Noon button sets noon, which the rest of the run needs for daylight');
    // Weather: C steps it and Shift+C the season; the Settings rows show them, the sky and the ground follow, the choice is kept.
    const weather = () => page.evaluate(() => window.oldTownWalk.weather());
    check(await shows('#weatherValue') === 'Auto' && await shows('#seasonValue') === 'Auto', 'weather and season start on Auto');
    await page.keyboard.press('KeyC');
    check(await shows('#weatherValue') === 'Clear' && (await weather()).sky === 'Clear', 'C steps the weather to Clear, and the panel says so');
    await page.keyboard.press('KeyC');
    await page.keyboard.press('KeyC');
    await framesOn(page, 3);
    const rain = await weather();
    check(await shows('#weatherValue') === 'Rain' && rain.sky === 'Rain' && rain.lines > 0, `rain falls (${rain.lines} line vertices)`);
    await page.keyboard.press('KeyC');
    await framesOn(page, 3);
    const snow = await weather();
    check(snow.sky === 'Snow' && snow.snow === 1 && snow.points > 0, `snow falls (${snow.points} flakes) and lies`);
    await page.keyboard.press('Shift+KeyC');
    check(await shows('#seasonValue') === 'Spring', 'Shift+C steps the season');
    check(JSON.parse(await page.evaluate(() => localStorage.getItem('old-town-walk-settings'))).weather === 4, 'the weather is kept in the browser');
    await page.locator('#weatherDown').click();
    check(await shows('#weatherValue') === 'Rain', 'the Weather row steps back');
    for (const key of ['KeyC', 'KeyC', 'KeyC']) await page.keyboard.press(key);   // snow, fog, auto
    for (const key of ['Shift+KeyC', 'Shift+KeyC', 'Shift+KeyC', 'Shift+KeyC']) await page.keyboard.press(key);   // summer, autumn, winter, auto
    check(await shows('#weatherValue') === 'Auto' && await shows('#seasonValue') === 'Auto', 'both come round to Auto, which the rest of the run needs');
    // Christmas lights: X steps by-the-date, on and off; the Settings row shows it and the tiles carry bulbs when on.
    const holiday = () => page.evaluate(() => window.oldTownWalk.holiday());
    check(await shows('#holidayValue') === 'Auto', 'the holiday lights start on Auto');
    await page.keyboard.press('KeyX');
    await framesOn(page, 30);
    const lit = await holiday();
    check(await shows('#holidayValue') === 'On' && lit.up && lit.bulbs > 1000, `X puts the lights up (${lit.bulbs} bulbs)`);
    await page.keyboard.press('KeyX');
    check(await shows('#holidayValue') === 'Off' && !(await holiday()).up, 'and takes them down');
    await page.keyboard.press('KeyX');
    check(await shows('#holidayValue') === 'Auto', 'and comes back to Auto');
    // With the panel closed the same keys answer in the message line, and the sun follows.
    await page.keyboard.press('Escape');
    const sunBefore = await page.evaluate(() => window.oldTownWalk.sunTime);
    await page.keyboard.press('Digit3');
    await noted('Dusk, 20:15');
    check(Math.abs((await page.evaluate(() => window.oldTownWalk.sunTime)) - sunBefore - 8.25 * 3600) < 60 , '3 with the panel closed sets dusk in the message line, and moves the sun by the hours between');
    await page.keyboard.press('Digit2');
    await noted('Noon, 12:00');
    check(Math.abs((await page.evaluate(() => window.oldTownWalk.sunTime)) - sunBefore) < 60, '2 brings noon back');
    await page.keyboard.press('KeyH');
    await page.keyboard.press('BracketLeft');
    await frames(2);
    const steady = await status();
    await page.locator('#viewUp').click();
    check(parseInt(await shows('#viewValue')) === reach + 200, 'a click steps the view');
    await page.keyboard.press('Enter');
    check(parseInt(await shows('#viewValue')) === reach + 300, 'Enter on a focused stepper steps it once');
    await page.keyboard.press('Space');
    check(parseInt(await shows('#viewValue')) === reach + 400, 'Space on a focused stepper steps it once');
    await page.keyboard.down('ArrowLeft');
    await frames(3);
    await page.keyboard.up('ArrowLeft');
    await frames(2);
    const still = await status();
    check(still.yaw === steady.yaw && Math.abs(still.height - steady.height) < 0.3, 'keys on a focused stepper neither turn the view nor jump');
    await page.keyboard.press('Tab');
    check(await page.evaluate(() => document.activeElement.id === 'resetBtn' || document.activeElement.id === 'timeDown'), 'Tab moves to the next control');
    check(!(await page.evaluate(() => document.body.classList.contains('no-status'))), 'and leaves the status panel alone');
    await holdClock(async () => {
      await reset.focus();
      await page.keyboard.down('Enter');
      await page.keyboard.down('Enter');  // the rest come through as repeats
      await page.keyboard.down('Enter');
      await page.keyboard.up('Enter');
      check(await shows('#resetBtn') === 'Undo reset', 'holding Enter on Reset presses it once');
      await reset.click();
      check(parseInt(await shows('#viewValue')) === reach + 400, 'clicking Undo reset brings the settings back');
      await page.keyboard.press('Backspace');
      check(await shows('#resetBtn') === 'Undo reset', 'Backspace and the button are the same reset');
    });
    await page.waitForFunction(() => document.getElementById('resetBtn').textContent === 'Reset to defaults', null, { timeout: SLOW });
    check(true, 'the offer to undo goes away');
    await page.keyboard.press('Escape');
    check(await page.evaluate(() => document.activeElement === document.getElementById('view')), 'closing the panel gives the keys back to the map');
    await page.keyboard.press('KeyR');
    await page.waitForFunction(() => document.getElementById('note').textContent.includes('start'), null, { timeout: SLOW });
    check(true, 'R goes back to the start');
    const home = await status();
    check(Math.hypot(home.x - first.x, home.z - first.z) < 0.5 && home.yaw === first.yaw, 'R returns to the spot the walk began');
    const sun = await page.evaluate(() => window.oldTownWalk.sunTime);
    await page.keyboard.press('BracketRight');
    check((await page.evaluate(() => window.oldTownWalk.sunTime)) > sun, '] moves the sun');
    // Zoom, field of view and the saved picture, from the start, where there is plenty in the frame.
    check((await status()).fov === 70, 'the field of view starts at 70');
    const drawn = () => page.evaluate(() => window.oldTownWalk.kit.stats().frames);
    const drag = async () => {  // two frames later, every step of the drag has reached the walker
      const from = (await status()).yaw;
      await page.mouse.move(640, 360);
      await page.mouse.down();
      await page.mouse.move(760, 360, { steps: 8 });
      await page.mouse.up();
      await page.waitForFunction((f) => window.oldTownWalk.kit.stats().frames >= f, (await drawn()) + 2, { timeout: SLOW });
      return Math.abs((((await status()).yaw - from + 540) % 360) - 180);
    };
    const wideTurn = await drag();
    const wideShot = path.join(outDir, 'wide.png'), zoomShot = path.join(outDir, 'zoomed.png');
    await shoot(wideShot);
    await page.keyboard.down('KeyZ');
    await page.waitForFunction(() => window.oldTownWalk.status().fov < 21.5, null, { timeout: SLOW });
    await shoot(zoomShot);
    const zoomTurn = await drag();
    await page.keyboard.up('KeyZ');
    check(changed(wideShot, zoomShot) > 0.2, 'holding Z closes in on the picture');
    check(zoomTurn > wideTurn * 0.2 && zoomTurn < wideTurn * 0.45, `zoomed, the mouse turns less (${zoomTurn.toFixed(1)} against ${wideTurn.toFixed(1)} degrees)`);
    await page.waitForFunction(() => window.oldTownWalk.status().fov > 69.5, null, { timeout: SLOW });
    check(true, 'letting go of Z goes back to the full view');
    await page.keyboard.press('Digit0');
    await noted('Field of view 75');
    await page.waitForFunction(() => window.oldTownWalk.status().fov === 75, null, { timeout: SLOW });
    check(true, '0 widens the view');
    check(JSON.parse(await page.evaluate(() => localStorage.getItem('old-town-walk-settings'))).fov === 75, 'the field of view is kept with the settings');
    await holdClock(async () => {
      await page.keyboard.press('Backspace');
      await noted('again to undo');
      await page.waitForFunction(() => window.oldTownWalk.status().fov === 70, null, { timeout: SLOW });
      await page.keyboard.press('Backspace');
      await noted('Your settings are back');
      await page.waitForFunction(() => window.oldTownWalk.status().fov === 75, null, { timeout: SLOW });
      check(true, 'Backspace resets the field of view and a second one undoes it');
    });
    await page.keyboard.press('Digit9');
    await noted('Field of view 70');
    for (let i = 0; i < 7; i++) await page.keyboard.press('Digit9');  // six reach 40, and the seventh finds the end
    await noted('That is the narrowest view');
    await page.waitForFunction(() => window.oldTownWalk.status().fov === 40, null, { timeout: SLOW });
    check(true, '9 stops at the desktop\'s narrowest');
    for (let i = 0; i < 6; i++) await page.keyboard.press('Digit0');
    await noted('Field of view 70');
    const [saved] = await Promise.all([page.waitForEvent('download', { timeout: SLOW }), page.keyboard.press('KeyP')]);
    check(saved.suggestedFilename() === 'old-town-walk-000.png', 'P saves a numbered PNG');
    await noted('Saved old-town-walk-000.png');
    const savedFile = path.join(outDir, 'saved.png');
    await saved.saveAs(savedFile);
    const savedSize = decodePng(fs.readFileSync(savedFile)), viewSize = await page.evaluate(() => [document.getElementById('view').width, document.getElementById('view').height]);
    check(savedSize.width === viewSize[0] && savedSize.height === viewSize[1], `the picture is the game view alone (${savedSize.width}x${savedSize.height})`);
    check(colours(savedFile) > 25, 'the picture is not blank');
  }

  // Travel sets the player down clear of any building, and refuses a spot off the map.
  const here = await status();
  const went = await page.evaluate(([e, n]) => window.oldTownWalk.travel({east: e + 300, north: n - 200, yaw: 90}), [here.east, here.north]);
  check(went, 'travel goes to a spot on the map');
  await page.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const there = await status();
  check(Math.hypot(there.east - here.east - 300, there.north - here.north + 200) < 90 && there.yaw === 90, 'and sets the player down there');
  check(!(await page.evaluate(([e, n]) => window.oldTownWalk.travel({east: e + 90000, north: n}), [here.east, here.north])), 'travel refuses a spot off the map');

  // The large map: opening and closing it moves nothing, a tap off the map stays put, and a tap on it goes there.
  const openMap = async () => {
    const b = await page.locator('#map').boundingBox();
    await tapAt(b.x + b.width / 2, b.y + b.height / 2);
    await page.waitForFunction(() => document.body.classList.contains('map-open'), null, { timeout: SLOW });
    await frames(2);
    // Past the guard against a double tap, which the page measures on its own clock: a quick machine draws two frames sooner.
    const opened = await page.evaluate(() => performance.now());
    await page.waitForFunction((t) => performance.now() - t > 500, opened, { timeout: SLOW });
  };
  await openMap();
  const fitted = await page.evaluate(() => {
    const c = document.getElementById('map').getBoundingClientRect();
    return { width: c.width, height: c.height, screen: [innerWidth, innerHeight] };
  });
  check(fitted.width === fitted.screen[0] && fitted.height === fitted.screen[1], 'the large map fills the screen');
  await page.keyboard.press('Escape');
  check(!(await onBody('map-open')), 'Esc closes the large map');
  await frames(2);
  const unmoved = await status();
  check(Math.hypot(unmoved.east - there.east, unmoved.north - there.north) < 2 && unmoved.yaw === there.yaw, 'and nothing moved');
  await openMap();
  await page.locator('#mapBtn').click();
  check(!(await onBody('map-open')), 'the Map button closes it too');
  await openMap();
  await tapAt(3, Math.round(fitted.screen[1] / 2));
  await noted('off the map');
  check(await onBody('map-open') && (await status()).arriving === 0, 'a tap off the map goes nowhere and leaves it open');
  const goal = { east: there.east - 300, north: there.north + 200 };
  const spot = await page.evaluate(({ east, north }) => window.oldTownWalk.mapPoint(east, north), goal);
  await tapAt(spot.x, spot.y);
  await page.waitForFunction(() => !document.body.classList.contains('map-open'), null, { timeout: SLOW });
  await page.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const mapped = await status(), missed = Math.hypot(mapped.east - goal.east, mapped.north - goal.north);
  check(missed < 90 && mapped.yaw === there.yaw, `a tap on the large map goes there and closes it (${missed.toFixed(1)} m off)`);
  await page.locator('#mapBtn').click();
  check(await savedMap() === false, 'the map can be left off');
  await holdClock(async () => {
    await page.keyboard.press('Backspace');
    await noted('again to undo');
    check(await mapShown(), 'and a reset brings it back');
    await page.keyboard.press('Backspace');
    await noted('Your settings are back');
    check(!(await mapShown()), 'which a second Backspace undoes');
  });
  await page.locator('#mapBtn').click();

  // The Places list goes to a landmark, closes the panel, names the place and tells its history, once.
  await page.keyboard.press('KeyH');
  await page.locator('#places summary').click();
  const placeButton = page.locator('#placeList button', { hasText: 'Armstrong Hotel' });
  const placeBox = await placeButton.boundingBox();
  check(placeBox.height >= 44, `a place's button is big enough to tap (${placeBox.height})`);
  check(await page.locator('#placeList button').count() >= 8, 'the panel lists the places');
  const facing = (await status()).yaw;
  await placeButton.click();
  check(!(await page.locator('#help').evaluate((e) => e.classList.contains('on'))), 'choosing a place closes the panel');
  await page.waitForFunction(() => window.oldTownWalk.status().place === 'Armstrong Hotel', null, { timeout: SLOW });
  await noted('Armstrong Hotel: This three-story');
  const atPlace = await status();
  check(atPlace.arriving === 0 && atPlace.yaw === facing, 'the place is named, and the view stays where the player left it');
  await frames(3);
  check((await status()).arrivals === atPlace.arrivals, 'and it says so once');
  // Buses: the status counts what is drawn, and where the site has a bus timetable V hides them and brings them back
  // (the timetable is built from Transfort's feed in CI, and the page works without it, so its absence is not a failure).
  check(typeof atPlace.buses === 'number' && typeof atPlace.bus === 'string', 'the status reports the buses');
  if (await page.locator('#busBtn').isVisible()) {
    const pressed = () => page.locator('#busBtn').getAttribute('aria-pressed');
    check((await pressed()) === 'true', 'buses start on');
    await page.keyboard.press('KeyV');
    check((await pressed()) === 'false', 'V hides the buses');
    await frames(2);
    check((await status()).buses === 0, 'and none are drawn');
    await page.keyboard.press('KeyV');
    check((await pressed()) === 'true', 'V brings them back');
  } else {
    console.log('no bus timetable in this site: the bus checks are skipped');
  }
  // Street lamps and lit windows: only the posts by day, and at night they light up what is otherwise black.
  const night = () => page.evaluate(() => window.oldTownWalk.night());
  const noon = await night();
  check(noon.level === 0 && noon.posts > 0 && noon.points === 0 && noon.lights === 0, `lamp posts stand unlit by day (${JSON.stringify(noon)})`);
  check(noon.lamps > 300, `lamps stand along the streets (${noon.lamps})`);
  await page.evaluate(([e, n]) => window.oldTownWalk.travel({east: e, north: n, yaw: 90, pitch: -25, mode: 2, height: 95}), [there.east, there.north]);
  await page.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  await page.evaluate(() => window.oldTownWalk.shiftSun(10));
  await page.waitForFunction(() => window.oldTownWalk.night().level === 1, null, { timeout: SLOW });
  await page.waitForFunction(() => window.oldTownWalk.night().points > 0, null, { timeout: SLOW });
  const dark = await night();
  await frames(4);  // the textures and the lights have settled
  const litShot = path.join(outDir, 'night-lamps.png'), unlitShot = path.join(outDir, 'night-no-lamps.png');
  await shoot(litShot);
  await page.evaluate(() => window.oldTownWalk.setLamps(false));
  await page.waitForFunction(() => window.oldTownWalk.night().level === 0, null, { timeout: SLOW });
  await frames(3);
  await shoot(unlitShot);
  await page.evaluate(() => window.oldTownWalk.setLamps(true));
  await page.evaluate(() => window.oldTownWalk.shiftSun(-10));
  const lit = brightPixels(litShot), unlit = brightPixels(unlitShot);
  check(lit > unlit + 200, `lamps and windows light the night (${lit} bright pixels against ${unlit}; ${JSON.stringify(dark)})`);

  // Back to the start first: where a run ends depends on the machine's frame rate, and a wall or pavement filling the
  // frame has too few colours to tell a real picture from a flat one.
  await page.keyboard.press('KeyR');
  await page.waitForFunction(() => Math.abs(window.oldTownWalk.status().pitch) < 1 && window.oldTownWalk.status().flying === 0, null, { timeout: SLOW });
  await frames(3);

  // A lost context is rebuilt, and the map comes back. It reloads what this spot needs, which is what it needed at the
  // start: the count now can be higher, with tiles left over from travelling that nothing asks for again.
  const held = first.tiles;
  check(await page.evaluate(() => window.oldTownWalk.kit.loseContext()), 'the context can be lost');
  await page.waitForFunction(() => window.oldTownWalk.kit.lost === true, null, { timeout: SLOW });
  await page.evaluate(() => window.oldTownWalk.kit.restoreContext());
  await page.waitForFunction((n) => window.oldTownWalk.kit.lost === false && window.oldTownWalk.status().tiles >= n,
    held, { timeout: SLOW });
  check(true, `a lost context comes back with ${held} tiles`);
  await frames(3);
  const backShot = path.join(outDir, 'restored.png');
  await shoot(backShot);
  check(colours(backShot) > 25, 'the frame after a restore is drawn');

  // Share from somewhere other than the start, which a link that did nothing would also land on. After the lost context,
  // since tiles loaded out here would still be in the count that check waits for.
  await page.evaluate(([e, n]) => window.oldTownWalk.travel({east: e + 300, north: n - 200, yaw: 90}), [first.east, first.north]);
  await page.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const sharedSpot = await status();
  // Stand-ins for the clipboard and the share sheet, so that a refusal can be tested too.
  await page.evaluate(() => {
    window.sent = [];
    const sender = (refusal, read) => async (what) => {
      if (window[refusal]) throw new DOMException('refused', window[refusal]);
      window.sent.push(read(what));
    };
    Object.defineProperty(navigator, 'clipboard', { value: { writeText: sender('refuseCopy', (text) => text) } });
    Object.defineProperty(navigator, 'share', { value: sender('refuseShare', (data) => data.url) });
  });
  const said = (text) => page.waitForFunction((t) => document.getElementById('shareSaid').textContent.includes(t), text, { timeout: SLOW });
  const lastSent = () => page.evaluate(() => window.sent[window.sent.length - 1]);
  const answer = phone ? 'Link shared' : 'Link copied';
  const shareBtn = page.locator('#shareBtn'), shareField = page.locator('#shareLink');
  await page.locator('#helpBtn').click();
  await shareBtn.click();
  await said(answer);
  check(true, `the Share button says what happened, in the panel that hides the messages (${answer})`);
  const sharedLink = new URL(await lastSent());
  const linked = Object.fromEntries(sharedLink.searchParams);
  check(Object.keys(linked).sort().join() === 'e,h,m,n,p,t,y', `the link holds the spot and nothing else (${sharedLink.search})`);
  check(sharedLink.origin + sharedLink.pathname === new URL(url).origin + new URL(url).pathname, 'the link points to the page itself');
  check(+linked.e === Math.floor(sharedSpot.east) && +linked.n === Math.floor(sharedSpot.north) && +linked.y === 90 && +linked.m === 0, 'the link holds where the player is');
  if (phone) {
    await page.evaluate(() => { window.refuseShare = 'AbortError'; window.sent = []; });
    await shareBtn.click();
    await frames(2);
    check((await shows('#shareSaid')) === '' && (await page.evaluate(() => window.sent.length)) === 0, 'cancelling the share sheet does nothing more');
    await page.evaluate(() => { window.refuseShare = 'NotAllowedError'; });
    await shareBtn.click();
    await said('Link copied');
    check(true, 'a refused share sheet falls back to the clipboard');
  }
  await page.evaluate(() => { window.refuseCopy = 'NotAllowedError'; });
  await shareBtn.click();
  await said('could not be copied');
  check(await shareField.isVisible() && (await shareField.inputValue()) === sharedLink.href, 'a refused copy shows the link in a field');
  check(await page.evaluate(() => {
    const field = document.getElementById('shareLink');
    return document.activeElement === field && field.selectionEnd === field.value.length && getComputedStyle(field).userSelect === 'text';
  }), 'and the field can be selected, on a page that cannot');
  await page.evaluate(() => { window.refuseCopy = window.refuseShare = null; });
  await page.locator('#start').click();
  check(!(await shareField.isVisible()) && (await shows('#shareSaid')) === '', 'closing the panel clears the answer');
  await page.keyboard.press('KeyL');
  await noted(answer);
  check(true, 'L shares too, and says so where it can be seen');


  const end = await status();
  console.log('end', JSON.stringify(end), 'frame ms', await page.evaluate(() => window.oldTownWalk.kit.frameMs));
  check(end.peak <= 256, 'meshes stay under Strata\'s limit');
  check(errors.length === 0, 'no page errors' + (errors.length ? ': ' + errors.slice(0, 4).join(' | ') : ''));

  // Links, each followed in a page of its own, the way a person would.
  await page.close();
  const follow = async (query, newVisitor) => {
    const tab = await context.newPage(), problems = [];
    tab.on('pageerror', (e) => problems.push(String(e)));
    tab.on('console', (m) => { if (m.type() === 'error') problems.push(m.text()); });
    if (newVisitor) await tab.addInitScript(() => localStorage.removeItem('old-town-walk-seen'));
    await tab.goto(`${url}${url.includes('?') ? '&' : '?'}${query}`, { waitUntil: 'domcontentloaded' });
    await tab.waitForFunction(() => window.oldTownWalk && window.oldTownWalk.status().ready === 1 && window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
    const walk = await tab.evaluate(() => ({...window.oldTownWalk.status(), sunTime: window.oldTownWalk.sunTime,
      clock: document.getElementById('timeValue').textContent, note: document.getElementById('note').textContent,
      said: document.getElementById('shareSaid').textContent, welcome: document.getElementById('help').classList.contains('on'),
      share: !document.getElementById('shareBtn').hidden, nodes: document.querySelectorAll('#note *, #shareSaid *, body > img').length}));
    await tab.close();
    check(problems.length === 0, `${query}: no page errors` + (problems.length ? ': ' + problems.slice(0, 4).join(' | ') : ''));
    return walk;
  };
  const landed = await follow(sharedLink.search.slice(1));
  check(Math.hypot(landed.east - linked.e, landed.north - linked.n) < 2 && landed.yaw === 90 && !landed.flying && !landed.riding, 'a shared link lands on the spot, on foot, facing the same way');
  const inAir = await follow('e=493300&n=4492700&y=45&p=-20&h=80&m=2&t=1290');
  check(inAir.flying === 1 && Math.abs(inAir.height - 80) < 1 && inAir.yaw === 45 && inAir.pitch === -20 && Math.hypot(inAir.east - 493300, inAir.north - 4492700) < 1, 'a link can be in the air, at its height');
  check(inAir.clock === '21:30', `and sets the time of day (${inAir.clock})`);
  const onBike = await follow('e=493300&n=4492700&y=180&m=1');
  check(onBike.riding === 1 && onBike.flying === 0 && onBike.height < 3, 'a link can be on the bike');
  const atStart = (walk) => Math.hypot(walk.east - first.east, walk.north - first.north) < 0.5 && walk.yaw === first.yaw && !walk.flying && !walk.riding && walk.sunTime === Date.UTC(2026, 6, 15, 21) / 1000;
  for (const junk of ['e=NaN&n=NaN&y=Infinity', 'e=99999999999999999999&n=1e999&h=-5', 'e=%3Cimg%20src=x%20onerror=alert(1)%3E&n=hello&t=noon', 'e=493300&n=4492700&m=1.5']) {
    const ignored = await follow(junk);
    check(atStart(ignored) && ignored.nodes === 0 && ignored.note.includes('could not be read'), `${junk} is ignored, and the player is told`);
  }
  // New visitors last: the first of them forgets, for every later page, that the controls have been seen.
  const welcomed = await follow(`e=${SOLID.east}&n=${SOLID.north}&y=10`, true);
  const moved = Math.hypot(welcomed.east - SOLID.east, welcomed.north - SOLID.north);
  check(moved > 0.5 && moved < 90, `a link into a building lands outside it (${moved.toFixed(1)} m)`);
  check(welcomed.welcome && !welcomed.share, 'and a new visitor still gets the welcome');
  const offMap = await follow('e=300000&n=4492700&m=2&t=60', true);
  check(atStart(offMap) && offMap.said.includes('off the map'), 'a spot off the map is ignored, and the player is told, above the welcome');
  // A returning visit that left off somewhere else offers to carry on from there; a link still wins, and junk is ignored.
  const returning = async (saved, query = '') => {
    const tab = await context.newPage(), problems = [];
    tab.on('pageerror', (e) => problems.push(String(e)));
    await tab.addInitScript((value) => {
      localStorage.setItem('old-town-walk-seen', '1');
      if (value) localStorage.setItem('old-town-walk-last', value); else localStorage.removeItem('old-town-walk-last');
    }, saved && JSON.stringify(saved));
    await tab.goto(`${url}${url.includes('?') ? '&' : '?'}${query}`, { waitUntil: 'domcontentloaded' });
    await tab.waitForFunction(() => window.oldTownWalk && window.oldTownWalk.status().ready === 1 && window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
    await framesOn(tab, 2);
    check(problems.length === 0, 'returning visit: no page errors' + (problems.length ? ': ' + problems.join(' | ') : ''));
    return tab;
  };
  const manifest = await (await fetch(new URL('tiles/manifest.txt', url).href)).text();
  const landmarks = [...manifest.matchAll(/^place (\S+) (\S+) ([^|]+)\|(.*)$/gm)].map((m) => ({ east: +m[1], north: +m[2], name: m[3], sentence: m[4] }));
  check(landmarks.length >= 8, `the manifest names ${landmarks.length} landmarks`);
  // How far a spot is from the nearest stretch of road whose street name matches, from the manifest's road lines.
  const streetNames = new Map([...manifest.matchAll(/^street (\S+) (.+)$/gm)].map((m) => [m[1], m[2]]));
  const roadLines = [...manifest.matchAll(/^road (\S+) (.+)$/gm)].map((m) => ({ name: streetNames.get(m[1]) || '', pts: m[2].trim().split(/\s+/).map(Number) }));
  const metresFrom = (spot, pattern) => Math.min(...roadLines.filter((r) => pattern.test(r.name)).flatMap(({ pts }) => {
    const out = [];
    for (let i = 0; i + 3 < pts.length; i += 2) {
      const [ax, ay, bx, by] = [pts[i], pts[i + 1], pts[i + 2], pts[i + 3]], dx = bx - ax, dy = by - ay;
      const t = Math.max(0, Math.min(1, ((spot.east - ax) * dx + (spot.north - ay) * dy) / (dx * dx + dy * dy || 1)));
      out.push(Math.hypot(spot.east - (ax + t * dx), spot.north - (ay + t * dy)));
    }
    return out;
  }));
  // The street the page should name for a spot: the nearest named road within 40 m, as the Continue button says it.
  const streetAt = (spot) => {
    let best = '', nearest = 40;
    for (const { name, pts } of roadLines) {
      for (let i = 0; i + 3 < pts.length; i += 2) {
        const [ax, ay, bx, by] = [pts[i], pts[i + 1], pts[i + 2], pts[i + 3]], dx = bx - ax, dy = by - ay;
        const t = Math.max(0, Math.min(1, ((spot.e - ax) * dx + (spot.n - ay) * dy) / (dx * dx + dy * dy || 1)));
        const d = Math.hypot(spot.e - (ax + t * dx), spot.n - (ay + t * dy));
        if (d <= nearest && name) { nearest = d; best = name; }
      }
    }
    return best;
  };
  const labelFor = (spot) => streetAt(spot) ? `Continue where you left off: ${streetAt(spot)}` : 'Continue where you left off';
  const lastSpot = { e: +linked.e, n: +linked.n, y: 90, p: 0, h: 2, m: 0 };
  const back = await returning(lastSpot);
  const carryOn = back.locator('#continueBtn');
  check(await back.locator('#help').isVisible() && await carryOn.isVisible(), 'a returning visit offers "Continue where you left off" in the welcome panel');
  check((await carryOn.textContent()) === labelFor(lastSpot), `the Continue button names where that was (${await carryOn.textContent()})`);
  const carryBox = await carryOn.boundingBox();
  check(carryBox.height >= 44 && carryBox.x >= 0 && carryBox.x + carryBox.width <= back.viewportSize().width, 'the Continue button is big enough and inside the screen');
  await carryOn.click();
  await back.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const carried = await back.evaluate(() => window.oldTownWalk.status());
  check(Math.hypot(carried.east - lastSpot.e, carried.north - lastSpot.n) < 3 && carried.yaw === 90, 'Continue goes back to the spot, facing the same way');
  check(!(await back.locator('#help').isVisible()) && (await back.locator('#note').textContent()).includes('left off'), 'and closes the panel, saying so');
  await back.close();
  const linkedBack = await returning(lastSpot, 'e=493300&n=4492700&y=45');
  check(!(await linkedBack.locator('#continueBtn').isVisible()) && !(await linkedBack.locator('#help').isVisible()), 'a shared link wins over the last spot');
  await linkedBack.close();
  for (const junk of [{ e: 'x' }, { ...lastSpot, e: 5 }, { ...lastSpot, m: 1.5 }]) {
    const ignored = await returning(junk);
    check(!(await ignored.locator('#continueBtn').isVisible()) && !(await ignored.locator('#help').isVisible()), `a saved spot that cannot be believed is ignored (${JSON.stringify(junk)})`);
    await ignored.close();
  }
  // The guided walk, by keyboard and in the panel: leads to each landmark in turn, tells its sentence on arrival, skips and stops.
  // Left off on a named street: the button says which, and Continue takes the player there.
  // The middle of the stretch of Mountain Avenue nearest the start, so that the walk there is short.
  const mountainBits = roadLines.filter((r) => /Mountain/.test(r.name)).flatMap(({ pts }) => {
    const out = [];
    for (let i = 0; i + 3 < pts.length; i += 2) out.push({ e: (pts[i] + pts[i + 2]) / 2, n: (pts[i + 1] + pts[i + 3]) / 2 });
    return out;
  }).filter((b) => Math.hypot(b.e - first.east, b.n - first.north) > 60).sort((p, q) => Math.hypot(p.e - first.east, p.n - first.north) - Math.hypot(q.e - first.east, q.n - first.north));
  const onMountain = { e: Math.floor(mountainBits[0].e), n: Math.floor(mountainBits[0].n), y: 180, p: 0, h: 2, m: 0 };
  const onStreetTab = await returning(onMountain);
  const streetLabel = await onStreetTab.locator('#continueBtn').textContent();
  check(/Mountain/.test(streetLabel) && streetLabel === labelFor(onMountain), `a spot on a street is offered by its name (${streetLabel})`);
  await onStreetTab.locator('#continueBtn').click();
  await onStreetTab.waitForFunction(() => document.getElementById('note').textContent.includes('left off') && window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const onMountainNow = await onStreetTab.evaluate(() => window.oldTownWalk.status());
  check(Math.hypot(onMountainNow.east - onMountain.e, onMountainNow.north - onMountain.n) < 3, `Continue lands on the saved spot (${JSON.stringify([onMountainNow.east, onMountainNow.north, onMountainNow.yaw, onMountainNow.street])})`);
  check(onMountainNow.street !== '', `and the status names the street there (${onMountainNow.street})`);
  await onStreetTab.close();
  const walker = await returning(null);
  const hud = (sel) => walker.locator(sel).textContent();
  await walker.keyboard.press('KeyH');
  await walker.locator('#places summary').click();
  const guideBtn = walker.locator('#guideBtn');
  check((await guideBtn.boundingBox()).height >= 44 && (await guideBtn.textContent()) === 'Walk the landmarks', 'Places offers "Walk the landmarks" in a big button');
  await guideBtn.click();
  check(!(await walker.locator('#help').isVisible()) && await walker.locator('#guide').isVisible(), 'it closes the panel and shows the guide');
  check((await hud('#guideNext')).startsWith(`Next: ${landmarks[0].name}, `) && /m$/.test(await hud('#guideNext')), `the guide names the first landmark and its distance (${await hud('#guideNext')})`);
  check(/straight ahead|behind you|to your (left|right)/.test(await hud('#guideWhere')), `and says which way (${await hud('#guideWhere')})`);
  await walker.keyboard.press('KeyT');
  check((await hud('#guideNext')).startsWith(`Next: ${landmarks[1].name}, `), 'T skips to the next landmark');
  await walker.evaluate(() => document.exitPointerLock());  // a locked mouse has no cursor to click with; a real Esc frees it, as the help says
  await walker.locator('#guideSkip').click();
  check((await hud('#guideNext')).startsWith(`Next: ${landmarks[2].name}, `), 'the Skip button does the same');
  await walker.evaluate((p) => window.oldTownWalk.travel({ east: p.east, north: p.north }), landmarks[2]);
  await walker.waitForFunction((name) => window.oldTownWalk.status().arriving === 0 && document.getElementById('guideNext').textContent.startsWith('Next: ' + name), landmarks[3].name, { timeout: SLOW });
  check((await hud('#note')).includes(landmarks[2].sentence.slice(0, 30)), 'arriving tells the landmark\'s sentence and moves on to the next');
  await walker.keyboard.press('KeyH');
  const before = (await hud('#guideNext'));
  await walker.keyboard.press('KeyT');
  check(await hud('#guideNext') === before, 'with the panel open, the guide waits');
  await walker.keyboard.press('KeyH');
  await walker.keyboard.press('Shift+KeyT');
  check(!(await walker.locator('#guide').isVisible()) && (await hud('#note')).includes('stopped'), 'Shift+T stops the guided walk');
  await walker.keyboard.press('KeyT');
  check(await walker.locator('#guide').isVisible(), 'and T starts it again');
  await walker.evaluate(() => document.exitPointerLock());
  await walker.locator('#guideStop').click();
  check(!(await walker.locator('#guide').isVisible()), 'the Stop button ends it');
  await walker.keyboard.press('KeyG');
  check(await walker.locator('#help').isVisible() && await walker.locator('#placeList').isVisible(), 'G opens the panel at the Places list');
  await walker.keyboard.press('KeyG');
  check(!(await walker.locator('#help').isVisible()), 'and G again closes it');
  // Street search: names only, from the manifest. Typing must not trigger the keys (M is the map), and Enter takes the first match.
  await walker.keyboard.press('KeyH');
  await walker.locator('#streets summary').click();
  const searchBox = walker.locator('#streetSearch');
  check((await searchBox.boundingBox()).height >= 44, 'the street search box is big enough to tap');
  await searchBox.fill('');
  await searchBox.pressSequentially('mountain');
  const found = await walker.locator('#streetResults button').allTextContents();
  check(found.length >= 2 && found.every((n) => /Mountain/.test(n)), `typing finds streets by name (${found.join(', ')})`);
  check(!(await walker.evaluate(() => document.body.classList.contains('map-open'))), 'typing an M in the box does not open the map');
  const heights = await walker.locator('#streetResults button').evaluateAll((bs) => bs.map((b) => b.getBoundingClientRect().height));
  check(heights.every((h) => h >= 44), 'the results are big enough to tap');
  await walker.locator('#streetResults button').first().click();
  check(!(await walker.locator('#help').isVisible()), 'choosing a street closes the panel');
  await walker.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const onStreet = await walker.evaluate(() => window.oldTownWalk.status());
  check(metresFrom(onStreet, /Mountain/) < 15, `and goes there (${metresFrom(onStreet, /Mountain/).toFixed(1)} m from it, on ${onStreet.street})`);
  // A short list is not mistaken for every match: when there are more than the list holds, it says how many.
  await walker.keyboard.press('KeyH');
  await searchBox.fill('st');
  const crowded = await walker.locator('#streetResults button').count();
  const crowdedSaid = await walker.locator('#streetSaid').textContent();
  check(crowded === 6 && /^6 of \d+ streets match/.test(crowdedSaid), `more matches than rows says how many (${crowdedSaid})`);
  await searchBox.fill('college ave');
  check((await walker.locator('#streetSaid').textContent()) === '', 'and says nothing when the list is the whole answer');
  await walker.keyboard.press('KeyH');
  await searchBox.fill('zzzz');
  check((await walker.locator('#streetSaid').textContent()).includes('No street') && (await walker.locator('#streetResults button').count()) === 0, 'a name that is not on the map says so');
  await searchBox.fill('college ave');
  await searchBox.press('Enter');
  check(!(await walker.locator('#help').isVisible()), 'Enter takes the first match');
  await walker.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  check(metresFrom(await walker.evaluate(() => window.oldTownWalk.status()), /College/) < 15, 'and goes there');
  // Bookmarks: save the spot under a name, go back to it from elsewhere, delete it, and stop at the cap.
  const markSpot = await walker.evaluate(() => window.oldTownWalk.status());
  await walker.keyboard.press('KeyH');
  await walker.locator('#bookmarks summary').click();
  const nameBox = walker.locator('#bookmarkName'), saveBtn = walker.locator('#bookmarkSave');
  check((await nameBox.boundingBox()).height >= 44 && (await saveBtn.boundingBox()).height >= 44, 'the bookmark box and Save button are big enough to tap');
  await nameBox.fill('Test corner');
  await nameBox.press('Enter');
  check((await walker.locator('#bookmarkList .bookmark button').first().textContent()) === 'Test corner' && (await walker.locator('#shareSaid').textContent()).includes('Saved Test corner'), 'Enter saves the spot under its name, and the panel says so');
  const keptMarks = await walker.evaluate(() => JSON.parse(localStorage.getItem('old-town-walk-bookmarks')));
  check(keptMarks.length === 1 && keptMarks[0].name === 'Test corner' && keptMarks[0].e === Math.floor(markSpot.east) && keptMarks[0].n === Math.floor(markSpot.north), 'it is kept in the browser with where it is');
  await walker.evaluate(([e, n]) => window.oldTownWalk.travel({ east: e, north: n }), [landmarks[5].east, landmarks[5].north]);
  await walker.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  await walker.keyboard.press('KeyH');
  const markButtons = await walker.locator('#bookmarkList button').evaluateAll((bs) => bs.map((b) => b.getBoundingClientRect().height));
  check(markButtons.length === 2 && markButtons.every((h) => h >= 44), 'a bookmark and its delete button are big enough to tap');
  await walker.locator('#bookmarkList .bookmark button').first().click();
  check(!(await walker.locator('#help').isVisible()), 'choosing a bookmark closes the panel');
  await walker.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const returned = await walker.evaluate(() => window.oldTownWalk.status());
  check(Math.hypot(returned.east - markSpot.east, returned.north - markSpot.north) < 3, 'and goes back to it');
  await walker.keyboard.press('KeyH');
  for (let i = 0; i < 19; i++) await saveBtn.click();
  check((await walker.locator('#bookmarkList .bookmark').count()) === 20, 'twenty bookmarks fit');
  await saveBtn.click({ force: true });
  check((await walker.locator('#bookmarkList .bookmark').count()) === 20 && (await walker.locator('#shareSaid').textContent()).includes('is the most'), 'a twenty-first is refused, and the panel says why');
  await walker.getByRole('button', { name: 'Delete Test corner' }).click();
  check((await walker.locator('.bookmarkUndo').textContent()) === 'Undo: put back Test corner' && (await walker.locator('#shareSaid').textContent()).includes('Deleted Test corner'), 'a delete offers "Undo: put back <name>" in the row, and the panel says what was deleted');
  check((await walker.locator('.bookmarkUndo').boundingBox()).height >= 44, 'the Undo row is big enough to tap');
  check((await walker.locator('#bookmarkList .bookmark').count()) === 19 && (await walker.evaluate(() => JSON.parse(localStorage.getItem('old-town-walk-bookmarks')).length)) === 19, 'the delete button removes one, and that is kept');
  await walker.locator('.bookmarkUndo').click();
  check((await walker.locator('#bookmarkList .bookmark button').first().textContent()) === 'Test corner' && (await walker.evaluate(() => JSON.parse(localStorage.getItem('old-town-walk-bookmarks')).length)) === 20 && !(await walker.locator('.bookmarkUndo').count()), 'Undo puts a deleted bookmark back where it was');
  check((await walker.locator('#shareSaid').textContent()).includes('Put back Test corner'), 'and says so');
  // The bookmark that came back still goes where it was saved.
  await walker.evaluate(([e, n]) => window.oldTownWalk.travel({ east: e, north: n }), [landmarks[6].east, landmarks[6].north]);
  await walker.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  await walker.locator('#bookmarkList .bookmark button').first().click();
  await walker.waitForFunction(() => window.oldTownWalk.status().arriving === 0, null, { timeout: SLOW });
  const restored = await walker.evaluate(() => window.oldTownWalk.status());
  check(Math.hypot(restored.east - markSpot.east, restored.north - markSpot.north) < 3, 'the bookmark that Undo put back still goes to where it was saved');
  // The Undo row lasts while the panel is open, and goes when it closes: the bookmark stays deleted.
  await walker.keyboard.press('KeyH');
  await walker.getByRole('button', { name: 'Delete Test corner' }).click();
  check(await walker.locator('.bookmarkUndo').count() === 1, 'a second delete offers Undo again');
  await walker.keyboard.press('Escape');
  await walker.keyboard.press('KeyH');
  check(await walker.locator('.bookmarkUndo').count() === 0 && (await walker.locator('#bookmarkList .bookmark').count()) === 19, 'the Undo row goes once the panel closes, and the bookmark stays deleted');
  await walker.evaluate(() => localStorage.setItem('old-town-walk-bookmarks', JSON.stringify([{ name: 'ok', e: 493300, n: 4492700, y: 1, p: 0, h: 2, m: 0 }, { name: 'bad', e: 'x' }, { name: '', e: 493300, n: 4492700, y: 1, p: 0, h: 2, m: 0 }, 7, null])));
  await walker.reload();
  await walker.waitForFunction(() => window.oldTownWalk && window.oldTownWalk.status().ready === 1, null, { timeout: SLOW });
  check((await walker.locator('#bookmarkList .bookmark').count()) === 1, 'saved bookmarks that cannot be believed are ignored');
  await walker.close();
  const atTheStart = await returning({ e: Math.floor(first.east), n: Math.floor(first.north), y: 225, p: 0, h: 2, m: 0 });
  check(!(await atTheStart.locator('#continueBtn').isVisible()) && !(await atTheStart.locator('#help').isVisible()), 'a last spot at the usual start offers nothing');
  await atTheStart.close();
  // First-load failures: each ends on a message with a next step and a "Try again" button, never a blank page.
  const fails = async (label, setup, wanted) => {
    const ctx = await browser.newContext({ viewport: { width: 390, height: 700 } });
    await setup(ctx);
    const tab = await ctx.newPage();
    await tab.goto(url);
    const shown = await tab.waitForFunction(() => document.querySelector('.sk-loader.sk-fallback .otw-retry') && document.querySelector('.sk-loader').innerText, null, { timeout: SLOW }).then((h) => h.jsonValue(), () => '');
    const retry = await tab.locator('.otw-retry').boundingBox().catch(() => null);
    check(shown.includes(wanted) && retry && retry.height >= 44, `${label}: says what went wrong and offers "Try again"`);
    await ctx.close();
  };
  await fails('no WebGL 2', (c) => c.addInitScript(() => {
    const get = HTMLCanvasElement.prototype.getContext;
    HTMLCanvasElement.prototype.getContext = function (t, ...a) { return t === 'webgl2' ? null : get.call(this, t, ...a); };
  }), 'hardware acceleration');
  await fails('the wasm is blocked', (c) => c.route('**/walk.wasm', (r) => r.abort()), 'Check your connection');
  await fails('walk.js is missing', (c) => c.route('**/walk.js', (r) => r.fulfill({ status: 404, body: '' })), 'Check your connection');
  await browser.close();
})().catch((e) => { console.error(e); process.exit(1); });
