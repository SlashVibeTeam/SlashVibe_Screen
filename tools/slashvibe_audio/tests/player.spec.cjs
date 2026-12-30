// Run from the source tree with Node.js, Playwright and Edge.
// node tools/slashvibe_audio/tests/player.spec.cjs [http://127.0.0.1:17652/]
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const { pathToFileURL } = require('node:url');
const { chromium } = require('playwright');

function wav(name) {
  // Eight seconds of mono PCM leaves time to pause, seek and switch tracks.
  const hz = 16000;
  const pcm = Buffer.alloc(8 * hz * 2);
  for (let i = 0; i < pcm.length / 2; i++) {
    pcm.writeInt16LE(Math.round(800 * Math.sin(2 * Math.PI * 440 * i / hz)), 2 * i);
  }
  const header = Buffer.alloc(44);
  header.write('RIFF');
  header.writeUInt32LE(36 + pcm.length, 4);
  header.write('WAVEfmt ', 8);
  header.writeUInt32LE(16, 16);
  header.writeUInt16LE(1, 20);
  header.writeUInt16LE(1, 22);
  header.writeUInt32LE(hz, 24);
  header.writeUInt32LE(hz * 2, 28);
  header.writeUInt16LE(2, 32);
  header.writeUInt16LE(16, 34);
  header.write('data', 36);
  header.writeUInt32LE(pcm.length, 40);
  return { name, mimeType: 'audio/wav', buffer: Buffer.concat([header, pcm]) };
}

async function run(page) {
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  page.setDefaultTimeout(8000);
  // Audio can live outside the DOM. Observe native playback and decoding without replacing them.
  await page.addInitScript(() => {
    const play = HTMLMediaElement.prototype.play;
    HTMLMediaElement.prototype.play = function () {
      window.playedMedia = this;
      this.addEventListener('playing', () => { window.playedDuration = this.duration; }, { once: true });
      return play.call(this);
    };
  });
  const url = process.argv[2] || pathToFileURL(resolve(__dirname, '../index.html')).href;
  await page.goto(url);
  await page.click('#output');
  await page.locator('#outputs button').first().waitFor();
  await page.keyboard.press('Escape');

  await page.setInputFiles('#files', [wav('Test track.wav'), wav('second.wav')]);
  await page.waitForFunction(() => document.querySelector('#seek').valueAsNumber > 0.05);
  assert.equal(await page.innerText('#title'), 'Test track');
  await page.click('#play');
  await page.waitForFunction(() => window.playedMedia.paused);
  await page.fill('#seek', '2');
  await page.waitForFunction(() => Math.abs(window.playedMedia.currentTime - 2) < 0.1);
  await page.fill('#volume', '12');
  assert.equal(await page.innerText('#percent'), '12%');
  await page.click('#play');
  await page.waitForFunction(() => window.playedMedia.currentTime > 2.05);
  for (const rate of ['44100', '48000', '0']) {
    const before = await page.evaluate(() => window.playedMedia.currentTime);
    await page.selectOption('#rate', rate);
    assert.equal(await page.inputValue('#rate'), rate);
    await page.waitForFunction(t => window.playedMedia.currentTime > t, before);
  }
  await page.click('#next');
  await page.waitForFunction(() => document.querySelector('#title').innerText === 'second');
  await page.click('#prev');
  await page.waitForFunction(() => document.querySelector('#title').innerText === 'Test track');
  await page.click('#stop');
  await page.waitForFunction(() => window.playedMedia.paused && window.playedMedia.currentTime === 0);

  const mp3 = readFileSync(resolve(__dirname, '../../../components/sv_sound_feedback/assets/invalid-drop.mp3'));
  await page.evaluate(bytes => {
    const dataTransfer = new DataTransfer();
    dataTransfer.items.add(new File([new Uint8Array(bytes)], 'drop.mp3', { type: 'audio/mpeg' }));
    for (const type of ['dragover', 'drop']) {
      document.body.dispatchEvent(new DragEvent(type, { dataTransfer, bubbles: true, cancelable: true }));
    }
  }, [...mp3]);
  await page.waitForFunction(() => document.querySelector('#title').innerText === 'drop'
    && window.playedDuration > 0 && window.playedDuration < 1);

  // Play each built-in track offline through the same local playback path.
  await page.waitForFunction(() => window.playedMedia.paused);
  await page.context().setOffline(true);
  const music = ['elise', 'canon', 'joy'];
  const demos = [...music, 'steps', 'chord', 'white', 'pink', 'sweep', 'low', '1000', '440'];
  const titles = new Set();
  for (const demo of demos) {
    await page.click('#tests');
    await page.click(`[data-demo="${demo}"]`);
    await page.waitForSelector('dialog[open]', { state: 'hidden' });
    await page.waitForFunction(() => !window.playedMedia.paused && window.playedMedia.currentTime > 0.05
      && window.playedMedia.currentSrc.startsWith('blob:') && !document.querySelector('#seek').disabled);
    titles.add(await page.innerText('#title'));
    if (music.includes(demo)) assert.ok(await page.evaluate(() => window.playedMedia.duration > 15), demo);
    if (demo === '440') {
      // Seek to the end and verify that the next test signal does not start automatically.
      const nearEnd = await page.evaluate(() => {
        window.testTone = window.playedMedia;
        window.testTone.addEventListener('ended', () => { window.toneEnded = true; }, { once: true });
        return window.testTone.duration - 0.3;
      });
      await page.fill('#seek', String(nearEnd));
      await page.waitForFunction(() => window.toneEnded);
      assert.ok(await page.evaluate(() => window.playedMedia === window.testTone && window.testTone.paused));
    } else {
      await page.click('#stop');
      await page.waitForFunction(() => window.playedMedia.paused && document.querySelector('#seek').valueAsNumber === 0);
    }
  }
  assert.equal(titles.size, demos.length);
  await page.context().setOffline(false);

  // Use fake Chromium devices to check that disconnection never falls back to the system speakers.
  await page.context().grantPermissions(['microphone']);
  await page.click('#output');
  await page.getByRole('button', { name: 'Fake Audio Output 1' }).click();
  await page.setInputFiles('#files', wav('router.wav'));
  await page.waitForFunction(() => document.querySelector('#state').textContent === 'Connected'
    && window.playedMedia.currentTime > 0);
  await page.evaluate(() => {
    navigator.mediaDevices.enumerateDevices = async () => [];
    navigator.mediaDevices.dispatchEvent(new Event('devicechange'));
  });
  await page.waitForSelector('#notice:visible');
  assert.equal(await page.innerText('#state'), 'Unavailable');
  assert.ok(await page.evaluate(() => window.playedMedia.paused));
  await page.click('#play');
  assert.equal(await page.innerText('#state'), 'Unavailable');
  await page.click('#output');
  await page.getByRole('button', { name: 'System default' }).click();
  await page.click('#play');
  await page.waitForFunction(() => !window.playedMedia.paused && window.playedMedia.currentTime > 0);
  await page.click('#stop');
  assert.deepEqual(errors, []);
  console.log('Edge player checks passed', url);
}

(async () => {
  const browser = await chromium.launch({
    channel: 'msedge', headless: true, args: ['--mute-audio', '--use-fake-device-for-media-stream'],
  });
  try {
    await run(await browser.newPage());
  } finally {
    await browser.close();
  }
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
