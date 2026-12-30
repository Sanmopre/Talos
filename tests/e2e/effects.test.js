// The effects of the page: each shows what is really there, goes away with its switch, and leaves a slow computer alone. Set SHOTS to a folder to keep pictures.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { join } from 'node:path';
import { sleep, startSen } from './harness.js';
import * as on from './page.js';

const { chromium } = createRequire(import.meta.url)('playwright');
let sen, fleet, browser, page;
const problems = [];

before(async () => {
    sen = await startSen();
    fleet = await sen.connect();
    browser = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
    page = await browser.newPage({ viewport: { width: 1360, height: 820 } });
    page.setDefaultTimeout(60000);
    page.on('pageerror', error => problems.push(error.message));
    page.on('console', message => { if (message.type() === 'error' && !/Failed to load resource/.test(message.text())) problems.push(message.text()); });
    await page.route(/amazonaws/, route => route.abort());
    await open();
});
after(async () => {
    await browser?.close();
    fleet?.close();
    await sen?.stop();
});

async function open() {
    await page.goto(sen.page);
    await page.waitForFunction(count => document.querySelectorAll('#list button').length === count, fleet.aircraft.size);
}
// Without a graphics card the page leaves most effects out. This makes it draw all of them, however long it takes.
const best = () => page.evaluate(() => { talosPage.world.best = true; });
const state = () => page.evaluate(() => talosPage.app.effects.state);
const until = (test, arg) => page.waitForFunction(test, arg);
const shot = async name => { if (process.env.SHOTS) await page.screenshot({ path: join(process.env.SHOTS, `${name}.png`) }); };

test('without a graphics card nothing flies about, and what is said is still there', async () => {
    await until(() => talosPage.world.plain);
    assert.equal(await page.evaluate(() => talosPage.app.effects.dive()), false);
    await on.pick(page, 'viper1');
    await until(() => /20,\d{3} ft/.test(document.querySelector('.target:not([hidden])')?.textContent));
    const { lock, windows, glow, beam } = await state();
    assert.deepEqual([lock, windows, glow, beam], ['viper1', [], 0, 0]);
});

test('down from space to the aircraft, or at once for whoever takes the mouse', async () => {
    await best();
    await until(() => talosPage.world.soft);
    const away = await page.evaluate(() => { talosPage.setView('around', null); talosPage.world.frame([...talosPage.fleet.aircraft.keys()]); return talosPage.app.effects.dive(); });
    assert.equal(away, true);
    await until(() => talosPage.world.diving > 0.1);
    assert.ok(await page.evaluate(() => talosPage.world.away) > 1e6);
    await shot('dive');
    await until(() => talosPage.world.diving === null);
    const end = await page.evaluate(() => talosPage.world.away);
    assert.ok(end < 300000, `${end} m`);
    await page.evaluate(() => { talosPage.app.effects.dive(); talosPage.world.draw(performance.now()); });
    const begin = Date.now();
    await page.mouse.move(640, 420);
    await page.mouse.wheel(0, 1);
    await until(() => talosPage.world.diving === null);
    assert.ok(Date.now() - begin < 5000, 'it did not wait for the end');
});

test('the land rises as a hologram, the radar turns, and everybody has a path ahead', async () => {
    await until(() => { const { glow, beam } = talosPage.app.effects.state; return glow === 1 && beam === 1; });
    await shot('land');
    await page.getByRole('button', { name: 'Map', exact: true }).click();
    await until(() => talosPage.app.effects.state.glow === 0);
    await page.getByRole('button', { name: 'Around' }).click();
});

test('a target lock flies there and shows what is true, also in two live pictures', async () => {
    assert.equal(await page.evaluate(() => talosPage.app.effects.lock('nobody')), false);
    await page.evaluate(() => talosPage.app.effects.lock('herky'));
    await until(() => talosPage.app.selected.has('herky') && talosPage.world.away <= 700.1);
    // Its real height, which may drift a foot from the 16,000 ft where it began.
    await until(() => {
        const [, feet] = /C-130.*?([\d,]+) ft/.exec(document.querySelector('.target:not([hidden])')?.textContent) ?? [];
        return feet && Math.abs(Number(feet.replace(',', '')) - talosPage.fleet.aircraft.get('herky').instruments.altitudeFt) < 5;
    });
    // Also from so close that the brackets leave no room beside them.
    const away = await page.evaluate(() => { const { away, tilt } = talosPage.world; talosPage.world.camera = { turn: 30, tilt, away: 60 }; return away; });
    const inside = () => { const e = document.querySelector('.target'), b = e.getBoundingClientRect(); return !e.hidden && b.left > document.querySelector('#roster').getBoundingClientRect().right && b.right < document.querySelector('#panel').getBoundingClientRect().left; };
    await sleep(1);
    await until(inside);
    await page.evaluate(away => { talosPage.world.camera = { turn: 30, tilt: 22, away }; }, away);
    await until(() => talosPage.app.effects.state.windows.length === 2);
    await page.evaluate(() => talosPage.app.effects.watch('mustang'));
    await until(() => talosPage.app.effects.state.windows.join() === 'herky,mustang');
    await sleep(2);
    // There is something to see in both: light and dark.
    const range = await page.evaluate(() => [...document.querySelectorAll('.live canvas')].map(c => {
        const { data } = c.getContext('2d').getImageData(c.width * 0.2, c.height * 0.2, c.width * 0.6, c.height * 0.5), light = data.filter((_, i) => i % 4 === 0);
        return light.reduce((a, b) => Math.max(a, b)) - light.reduce((a, b) => Math.min(a, b));
    }));
    assert.ok(range.every(r => r > 60), `${range}`);
    await shot('lock');
    await page.getByLabel('Close live picture 2').click();
    await until(() => talosPage.app.effects.state.windows.join() === 'herky');
});

test('a missile is told, pulses on the map, and counts down to whom it was fired at', async () => {
    await fleet.order('viper1', 'fireMissile', 'herky');
    await until(() => { const { events, targets } = talosPage.app.effects.state; return events.includes('Missile away') && targets.join() === 'herky'; });
    assert.match(await page.locator('#events').textContent(), /viper1 has fired a missile at herky/);
    await shot('missile');
});

test('the hologram comes apart, and what breaks turns red', async () => {
    await on.pick(page, 'airbus');
    await page.locator('#hologram_open').click();
    await until(() => talosPage.app.effects.state.hologram === 'airbus');
    const button = page.locator('#hologram').getByRole('button', { name: 'Put together' });
    await button.waitFor(); // it has come apart by itself
    const red = () => page.evaluate(() => {
        talosPage.world.draw(performance.now());
        const canvas = document.querySelector('#hologram canvas'), copy = new OffscreenCanvas(canvas.width, canvas.height), pen = copy.getContext('2d');
        pen.drawImage(canvas, 0, 0);
        const { data } = pen.getImageData(0, 0, canvas.width, canvas.height);
        let red = 0, light = 0;
        for (let i = 0; i < data.length; i += 4) { light += data[i + 2] > 120 && data[i + 3] > 120; red += data[i] > 120 && data[i + 2] < data[i] * 0.6 && data[i + 1] < data[i] * 0.6; }
        return { red, light };
    });
    await sleep(3);
    const before = await red();
    assert.ok(before.light > 300, `${before.light} bright points`);
    assert.ok(before.red < 20, `${before.red} red points`);
    await fleet.order('airbus', 'fail', 'engineFire', 1);
    await until(() => talosPage.app.effects.state.events.includes('Malfunction'));
    await sleep(1);
    assert.ok((await red()).red > 40);
    await shot('hologram');
    await button.click();
    await page.locator('#hologram').getByRole('button', { name: 'Take apart' }).waitFor();
    await page.keyboard.press('Escape');
    await until(() => talosPage.app.effects.state.hologram === null);
    await fleet.order('airbus', 'repair');
});

test('everybody becomes a hologram of lines, and solid again', async () => {
    await page.evaluate(() => { talosPage.app.effects.lock('herky'); talosPage.world.hurry(); });
    await until(() => talosPage.world.away <= 700.1);
    await page.evaluate(() => { talosPage.world.camera = { turn: 40, tilt: 20, away: 90 }; });
    // How many points in the middle of the view are neither ground nor the plain colour of a solid aircraft: bright, nearly white lines.
    const lines = () => page.evaluate(() => {
        const { world } = talosPage, { canvas } = world, w = Math.round(canvas.width * 0.3), h = Math.round(canvas.height * 0.3), pen = new OffscreenCanvas(w, h).getContext('2d');
        world.draw(performance.now());
        pen.drawImage(canvas, (canvas.width - w) / 2, (canvas.height - h) / 2, w, h, 0, 0, w, h);
        const { data } = pen.getImageData(0, 0, w, h);
        let count = 0;
        for (let i = 0; i < data.length; i += 4) count += Math.min(data[i], data[i + 1], data[i + 2]) > 130;
        return count;
    });
    assert.equal((await state()).wire, false, 'nobody asked for it yet');
    const solid = await lines();
    await on.more(page, 'Effects');
    const dialog = page.locator('#effects_choice');
    await dialog.getByLabel('Everybody as a hologram').check();
    await dialog.getByRole('button', { name: 'Close' }).click();
    assert.equal((await state()).wire, true);
    const drawn = await lines();
    await shot('wire');
    assert.ok(drawn > solid + 300, `${drawn} bright points, and ${solid} of the solid one`);
    await page.evaluate(() => talosPage.app.effects.set({ wire: false }));
    const again = await lines();
    assert.ok(again < drawn / 2, `${again} bright points, and ${drawn} as a hologram`); // the ground and the lines on it change a little
});

test('the afterburner is a flame, or a plume of light behind a hologram, and only while it burns', async () => {
    const seen = await page.evaluate(async () => {
        const { buildPlane } = await import('./js/planes.js'), f15 = buildPlane('f15', 'blue');
        const count = () => {
            const looks = { flame: 0, plume: 0 };
            f15.group.traverseVisible(({ material }) => { if (material?.userData.plume) ++looks.plume; else if (material?.color.getHex() === 0xffb25a) ++looks.flame; });
            return [looks.flame, looks.plume];
        };
        const all = [];
        for (const [on, burning] of [[false, false], [false, true], [true, true], [true, false]]) {
            f15.hologram(on);
            f15.update([], burning, 0.1);
            all.push(count());
        }
        f15.dispose();
        return all;
    });
    assert.deepEqual(seen, [[0, 0], [2, 0], [0, 4], [0, 0]]); // two engines, and each plume has a core and a glow
});

test('one switch turns all of it off, and the browser remembers', async () => {
    await on.more(page, 'Effects');
    const dialog = page.locator('#effects_choice');
    await dialog.getByLabel('Radar sweep').uncheck();
    await until(() => talosPage.app.effects.state.beam === 0);
    await dialog.getByLabel('Effects', { exact: true }).uncheck();
    await dialog.getByRole('button', { name: 'Close' }).click();
    const nothing = () => {
        const { windows, glow, beam } = talosPage.app.effects.state;
        return !windows.length && !glow && !beam && document.querySelector('#events').hidden && document.querySelector('#lives').hidden && document.querySelector('.target').hidden && !talosPage.world.soft;
    };
    await until(nothing);
    await open();
    await best();
    await on.pick(page, 'viper1');
    await sleep(1.5);
    assert.ok(await page.evaluate(nothing));
    await page.evaluate(() => talosPage.app.effects.set({ on: true }));
    assert.deepEqual(await page.evaluate(() => ['on', 'sweep', 'lock'].map(key => talosPage.app.effects.has(key))), [true, false, true]);
    await until(() => !document.querySelector('.target').hidden);
});

test('nothing went wrong on the page', () => assert.deepEqual(problems, []));
