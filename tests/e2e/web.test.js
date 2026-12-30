// The web page in a real browser. Set SHOTS to a folder to keep pictures.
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
    page.on('pageerror', error => problems.push(error.message));
    // The relief comes from the internet. The page has to work without it, and here it always has to.
    await page.route(/amazonaws/, route => route.abort());
    await page.goto(sen.page);
    await page.waitForFunction(() => document.querySelectorAll('#list button').length === 5);
});
after(async () => {
    await browser?.close();
    fleet?.close();
    await sen?.stop();
});

const shot = async name => { if (process.env.SHOTS) await page.screenshot({ path: join(process.env.SHOTS, `${name}.png`) }); };
const mission = name => fleet.aircraft.get(name).mission;
const pick = (name, options) => on.pick(page, name, options);
const choose = (box, order) => on.choose(page, box, order);
const more = name => on.more(page, name);
const press = name => page.locator('#menu').getByRole('button', { name, exact: true }).click();
const closed = () => page.locator('#menu').waitFor({ state: 'hidden' });

test('it lists the aircraft and shows the instruments', async () => {
    await pick('viper1');
    await page.waitForFunction(() => /\d+ kt/.test(document.querySelector('#numbers dd').textContent));
    assert.match(await page.locator('#who').textContent(), /viper1, F-16C/);
    // The view really draws something: land, sky and aircraft are not one colour.
    await sleep(3);
    const colours = await page.evaluate(() => {
        talosPage.world.draw(performance.now());
        const gl = document.querySelector('#view').getContext('webgl2'), pixel = new Uint8Array(4), seen = new Set();
        for (let x = 0.05; x < 1; x += 0.05) for (let y = 0.05; y < 1; y += 0.05) {
            gl.readPixels(x * gl.drawingBufferWidth, y * gl.drawingBufferHeight, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
            seen.add(pixel.join());
        }
        return seen.size;
    });
    assert.ok(colours > 3, `${colours} colours`);
    await shot('one');
});

test('orders to one aircraft', async () => {
    await pick('viper1');
    await choose('Fly', 'Turn');
    await page.locator('#orders').getByLabel('Heading, °').fill('200');
    await press('Turn');
    await fleet.until(() => Math.abs(mission('viper1').targetHeadingDeg - 200) < 0.5, 5);
    await closed(); // it did it
    await choose('Fly', 'Climb or descend');
    await page.locator('#orders').getByLabel('Altitude, ft').fill('24000');
    await press('Climb or descend');
    await fleet.until(() => Math.abs(mission('viper1').targetAltitudeFt - 24000) < 1, 5);
    await closed();
    await choose('Aerobatics', 'Barrel roll');
    await press('Fly it');
    await fleet.until(() => /barrel roll/.test(mission('viper1').task), 5);
    await page.locator('#moving summary').click();
    await page.waitForFunction(() => document.querySelectorAll('.parts i').length === 15);
});

test('orders to several at once: a formation', async () => {
    await pick('viper2');
    await pick('mustang', { modifiers: ['Control'] });
    await pick('herky', { modifiers: ['Control'] });
    assert.equal(await page.locator('#who').textContent(), '3 aircraft');
    await choose('Formation', 'Echelon right');
    await page.getByLabel('Leader').selectOption('herky');
    await page.getByLabel('Spacing, m').fill('200');
    await press('Join up');
    await fleet.until(() => ['viper2', 'mustang'].every(n => mission(n).leader === 'herky'), 5);
    assert.equal(mission('herky').leader, '');
});

test('flares and an explosion', async () => {
    await pick('airbus');
    await page.getByRole('button', { name: 'Around' }).click();
    await choose('Fly', 'Flares');
    await page.getByLabel('How many').first().fill('12');
    await press('Drop flares');
    await page.waitForFunction(() => talosPage.fleet.flares.size >= 6);
    await shot('flares');
    await more('Explosion');
    await page.mouse.click(620, 600);
    await page.waitForFunction(() => /an explosion/.test(document.querySelector('#news').textContent));
    await shot('explosion');
    assert.equal(await page.locator('#hint').isVisible(), false);
});

test('a missile and bullets', async () => {
    await pick('viper1');
    await choose('Fly', 'Bullets');
    await press('Fire bullets');
    await page.waitForFunction(() => talosPage.fleet.shots.size >= 3);
    await closed();
    await choose('Chase, fight', 'Missile');
    await page.locator('#orders').getByLabel('After').selectOption('herky');
    await press('Fire missile');
    await page.waitForFunction(() => [...talosPage.fleet.shots.values()].some(s => s.missile));
    await sleep(1);
    await shot('missile');
    await page.waitForFunction(() => /a missile from viper1/.test(document.querySelector('#news').textContent), null, { timeout: 40000 });
});

test('a route marked on the ground', async () => {
    await pick('airbus');
    await page.getByRole('button', { name: 'Map' }).click();
    await choose('Go to', 'Route');
    await press('Mark points');
    await page.mouse.click(560, 300);
    await page.mouse.click(800, 480);
    await page.waitForFunction(() => document.querySelectorAll('#labels .point').length === 2);
    await shot('route');
    await press('Fly the route');
    await fleet.until(() => mission('airbus').route.length === 2, 5);
    const [a, b] = mission('airbus').route;
    // On the map north is up and east is right.
    assert.ok(a.latitudeDeg > b.latitudeDeg && a.longitudeDeg < b.longitudeDeg);
});

test('from one runway to another', async () => {
    // Over Innsbruck, whose runway is the first in the list.
    await more('Add aircraft');
    const dialog = page.locator('#spawn');
    await dialog.getByLabel('Model').selectOption('c172');
    await dialog.getByLabel('Name').fill('cessna');
    await dialog.locator('[name=where]').selectOption('runway');
    await page.waitForFunction(() => document.querySelector('#spawn [name=airport]').options.length > 3);
    assert.ok(!await dialog.getByLabel('Heading, °').isVisible());
    await dialog.locator('[name=airport]').selectOption('LOWI');
    await dialog.locator('[name=runway]').selectOption('26');
    await shot('add-on-runway');
    await dialog.getByRole('button', { name: 'Add', exact: true }).click();
    await fleet.until(() => fleet.aircraft.get('cessna')?.mission?.runway === 'LOWI 26', 8);
    await page.waitForFunction(() => /cessna/.test(document.querySelector('#who').textContent));
    await sleep(1);
    await choose('Runway', 'Take off');
    await press('Take off');
    await closed();
    await fleet.until(() => /take|taking/i.test(`${mission('cessna').task} ${mission('cessna').phase}`), 5);
    await shot('take-off');
    await fleet.until(() => !mission('cessna').onGround, 60);
    // What is up already cannot take off, but land.
    await choose('Runway', 'Land');
    await page.waitForFunction(() => document.querySelector('#orders [name=airport]').options.length > 3);
    assert.match(await page.locator('#choices').getByLabel('Runway', { exact: true }).textContent(), /Take off \(none stands on a runway\)/);
    await shot('land');
    await page.locator('#orders [name=airport]').selectOption('LOWI');
    await page.locator('#orders [name=runway]').selectOption('08');
    await press('Touch and go');
    await closed();
    await fleet.until(() => mission('cessna').runway === 'LOWI 08' || fleet.aircraft.get('cessna'), 5);
    await fleet.remove('cessna');
    await pick('viper1');
});

test('adding a group, a mock fight against another team, and removing it', async () => {
    await more('Add aircraft');
    const dialog = page.locator('#spawn');
    await dialog.getByLabel('Model').selectOption('a4');
    await dialog.getByLabel('Name').fill('halcon_1');
    await dialog.getByLabel('How many').fill('3');
    await dialog.getByLabel('Team').selectOption('red');
    await dialog.getByRole('button', { name: 'Add', exact: true }).click();
    await fleet.until(() => ['halcon_1', 'halcon_2', 'halcon_3'].every(n => fleet.aircraft.has(n)), 8);
    await page.waitForFunction(() => document.querySelector('#who').textContent === '3 aircraft');
    await choose('Chase, fight', 'Mock fight');
    assert.equal(await page.getByLabel('Rivals').inputValue(), 'blue');
    await press('Start the mock fight');
    await fleet.until(() => /mock fight/.test(mission('halcon_2').task), 5);
    await closed();
    // For all that are chosen, as it is one of them.
    await on.openMenu(page, 'halcon_2');
    assert.equal(await page.locator('#menu_who').textContent(), '3 aircraft');
    await press('Remove');
    await page.getByRole('button', { name: 'Remove all 3?' }).click();
    await fleet.until(() => fleet.aircraft.size === 5, 5);
    await page.waitForFunction(() => document.querySelectorAll('#list button').length === 5);
});

test('several figures in a row, a test pilot\'s exercise, and what an airliner may do', async () => {
    await pick('viper1');
    await choose('Aerobatics', 'Several in a row');
    for (const figure of ['Slow roll', 'Loop']) {
        await page.getByLabel('Figure').selectOption({ label: figure });
        await press('Add');
    }
    assert.equal(await page.locator('.sequence').textContent(), 'Slow roll, Loop');
    await press('Fly them');
    await fleet.until(() => /slow roll, then 1 more/.test(mission('viper1').task), 5);
    await pick('viper2');
    await choose('Aerobatics', 'Slow flight');
    await press('Fly it');
    await fleet.until(() => /slow flight/.test(mission('viper2').task), 5);
    await pick('airbus');
    await page.locator('#menu_open').click();
    const disabled = id => page.locator(`#choices option[value=${id}]`).evaluate(o => o.disabled);
    assert.ok(await disabled('spin'));
    assert.ok(!await disabled('chandelle'));
});

test('a holding pattern, a search, an appointment and a line in the sky', async () => {
    await pick('airbus');
    await page.getByRole('button', { name: 'Map' }).click();
    const mark = async name => { await press(name); await page.mouse.click(620, 420); };
    await choose('Go to', 'Holding pattern');
    await mark('Mark the point');
    await press('Hold there');
    await fleet.until(() => /holding pattern/.test(mission('airbus').task), 5);
    await closed();
    await choose('Go to', 'Circle a point');
    await mark('Mark the point');
    await press('Circle there');
    // Too tight for it: the menu says so, and keeps the point for another try.
    await page.waitForFunction(() => /needs a circle of at least/.test(document.querySelector('#menu_says').textContent));
    await page.getByLabel('Radius, km').fill('30');
    await press('Circle there');
    await fleet.until(() => /orbit, radius 30/.test(mission('airbus').task), 5);
    await closed();
    await choose('Go to', 'Search an area');
    await mark('Mark the middle');
    await page.getByLabel('Width, km').fill('60');
    await page.getByLabel('Between lines, km').fill('15');
    await press('Search');
    await fleet.until(() => mission('airbus').route.length > 4, 5);
    await closed();
    await choose('Go to', 'Be there on time');
    await mark('Mark the point');
    await page.getByLabel('In, s').fill('1500');
    await press('Arrive then');
    await fleet.until(() => /due over a point/.test(mission('airbus').task), 5);
    await closed();
    await choose('Go to', 'Line in the sky');
    await press('Draw');
    for (const [x, y] of [[560, 300], [640, 340], [740, 320]]) await page.mouse.click(x, y);
    await page.waitForFunction(() => document.querySelectorAll('.profile circle').length === 3);
    const dot = page.locator('.profile circle').nth(1);
    await dot.scrollIntoViewIfNeeded();
    const { x, y, width, height } = await dot.boundingBox();
    await page.mouse.move(x + width / 2, y + height / 2);
    await page.mouse.down();
    await page.mouse.move(x + width / 2, y + height / 2 - 20);
    await page.mouse.up();
    assert.ok(await dot.evaluate(c => c.cy.baseVal.value < c.parentNode.querySelector('circle').cy.baseVal.value - 5), 'the point went up');
    await shot('line');
    await press('Follow the line');
    await fleet.until(() => /drawn line/.test(mission('airbus').task), 5);
});

test('flying by hand with the keyboard', async () => {
    await pick('viper2');
    await on.openMenu(page, 'viper2');
    await press('Fly it yourself');
    await fleet.until(() => /by hand/.test(mission('viper2').task), 5);
    const before = fleet.aircraft.get('viper2').instruments.rollDeg;
    await page.keyboard.down('ArrowRight');
    await sleep(1);
    await page.keyboard.up('ArrowRight');
    assert.ok(Math.abs(fleet.aircraft.get('viper2').instruments.rollDeg - before) > 5, 'it rolls');
    await page.keyboard.press('Escape');
    await fleet.until(() => !/by hand/.test(mission('viper2').task), 5);
    assert.ok(await page.locator('header').isVisible());
});

test('tactics for one and for a team, a display and smoke', async () => {
    await pick('viper1');
    await choose('Chase, fight', 'Identification pass');
    await page.locator('#orders').getByLabel('Against').selectOption('herky');
    await press('Fly it');
    await fleet.until(() => /identification pass, herky/.test(mission('viper1').task), 5);
    await pick('viper2', { modifiers: ['Control'] });
    await choose('Team', 'Combat air patrol');
    const go = page.locator('#menu').getByRole('button', { name: 'Go', exact: true });
    assert.ok(await go.isDisabled(), 'not without a place');
    await press('Mark the place');
    await page.mouse.click(620, 420);
    await shot('team');
    await go.click();
    await fleet.until(() => ['viper1', 'viper2'].every(n => /patrol, 2 aircraft/.test(mission(n).task)), 5);
    await closed();
    await choose('Display', 'Red smoke');
    assert.ok(await page.locator('#choices option[value=skyWriting]').evaluate(o => o.disabled), 'writing takes five');
    await press('Let it out');
    await fleet.until(() => fleet.aircraft.get('viper2').instruments.smoke === 'red', 5);
    await closed();
    await choose('Display', 'Crossover break');
    await go.click();
    await fleet.until(() => /crossover break/.test(mission('viper1').task), 5);
    await page.locator('[data-view=behind]').click();
    await sleep(3);
    await shot('smoke');
});

test('a light aircraft tows a glider', async () => {
    const start = { name: 'tug', model: 'c172', team: 'neutral', latitudeDeg: 47.2, longitudeDeg: 11.3, altitudeFt: 9000, headingDeg: 90, speedKt: 70 };
    assert.ok((await fleet.spawn(start)).accepted);
    await fleet.until(() => fleet.aircraft.has('tug'), 5);
    await pick('tug');
    await choose('Fly', 'Tow a glider');
    await press('Tow a glider');
    await fleet.until(() => mission('tug').towing === 'tug_glider' && /on the rope/.test(mission('tug_glider')?.phase), 60);
    await sleep(8);
    assert.equal(mission('tug').towing, 'tug_glider', 'the rope holds');
    assert.ok(await page.evaluate(() => talosPage.world.ropes.visible));
    await page.locator('[data-view=behind]').click();
    await sleep(3);
    await shot('tow');
    assert.equal((await fleet.order('viper1', 'towGlider')).accepted, false, 'a fighter is too fast');
    await choose('Fly', 'Let go of the rope');
    await press('Let go of the rope');
    await fleet.until(() => mission('tug').towing === '' && /gliding/.test(mission('tug_glider').phase), 40);
    for (const name of ['tug', 'tug_glider']) await fleet.remove(name);
    await fleet.until(() => !fleet.aircraft.has('tug_glider'), 5);
    await pick('viper1');
});

test('the menu opens with a right click in the view, and only without a drag', async () => {
    await page.getByRole('button', { name: 'Behind' }).click();
    await pick('viper2');
    await pick('viper1');
    await sleep(1);
    const menu = page.locator('#menu'), at = await page.evaluate(() => {
        const { left, top, width, height } = [...document.querySelectorAll('#labels .plane')].find(l => l.textContent.startsWith('viper1')).getBoundingClientRect();
        return { x: left + width / 2, y: top + height / 2 };
    });
    await pick('viper2');
    await page.evaluate(() => talosPage.world.look('behind', 'viper1'));
    await sleep(0.5);
    await page.mouse.click(at.x, at.y, { button: 'right' });
    assert.equal(await page.locator('#menu_who').textContent(), 'viper1');
    assert.deepEqual(await page.locator('#choices label').evaluateAll(all => all.map(l => l.firstChild.textContent)), ['Fly', 'Go to', 'Runway', 'Aerobatics', 'Formation', 'Chase, fight', 'Team', 'Failures', 'Display']);
    // A second order takes the place of the first one.
    await choose('Fly', 'Speed');
    await choose('Formation', 'Vic');
    assert.equal(await page.locator('#choices select').first().inputValue(), '');
    assert.equal(await page.locator('#orders form').count(), 1);
    await shot('menu');
    await page.keyboard.press('Escape');
    assert.ok(!await menu.isVisible());
    // A drag with the right button moves the view, as before.
    await page.mouse.move(at.x, at.y);
    await page.mouse.down({ button: 'right' });
    await page.mouse.move(at.x + 60, at.y + 40, { steps: 4 });
    await page.mouse.up({ button: 'right' });
    assert.ok(!await menu.isVisible());
    // It stays inside the window, wherever it opens.
    await page.evaluate(() => talosPage.menu.open(innerWidth - 5, innerHeight - 5));
    await choose('Go to', 'Line in the sky');
    await sleep(0.2);
    const box = await menu.boundingBox();
    assert.ok(box.x >= 0 && box.y >= 0 && box.x + box.width <= 1360 && box.y + box.height <= 820, JSON.stringify(box));
    // A click elsewhere closes it.
    await page.locator('#link').click();
    assert.ok(!await menu.isVisible());
});

test('a right click on the ground opens a menu for that place', async () => {
    await page.getByRole('button', { name: 'Map' }).click();
    const free = await page.evaluate(() => {
        const taken = [...document.querySelectorAll('#labels .plane:not([hidden])')].map(l => l.getBoundingClientRect()), { world } = talosPage;
        for (let y = 200; y < 700; y += 20) for (let x = 460; x < 980; x += 20) if (world.groundAt(x, y) && !taken.some(r => x > r.left - 60 && x < r.right + 60 && y > r.top - 60 && y < r.bottom + 60)) return { x, y, at: world.groundAt(x, y) };
    });
    await page.mouse.click(free.x, free.y, { button: 'right' });
    assert.equal(await page.locator('#menu_who').textContent(), 'This place');
    assert.match(await page.locator('#menu_note').textContent(), /^\d\d°\d\d\.\d′N 0\d\d°/);
    assert.ok(!await page.locator('#menu_look').isVisible());
    await choose('Explosion', 'Small');
    const heard = new Promise(resolve => { fleet.addEventListener('detonated', ({ detail }) => resolve(detail), { once: true }); });
    await shot('menu-place');
    await press('Set it off');
    const [lat, lon, , size] = await heard;
    assert.ok(Math.abs(lat - free.at.lat) < 1e-3 && Math.abs(lon - free.at.lon) < 1e-3 && size === 'small', `${lat} ${lon} ${size}`);
    await closed();
    assert.equal(await page.locator('#labels .point').count(), 0);
    // An aircraft gets its own menu again.
    await on.openMenu(page, 'viper1');
    assert.ok(await page.locator('#menu_look').isVisible());
    await page.keyboard.press('Escape');
});

test('More keeps the world in a part of its own', async () => {
    await page.locator('#more_open').click();
    const weather = page.locator('#more').getByRole('button', { name: 'Weather and time' }), world = page.locator('#more').getByRole('button', { name: 'World' });
    assert.ok(!await weather.isVisible());
    await world.click();
    assert.ok(await weather.isVisible());
    await shot('more-world');
    await page.keyboard.press('Escape');
    // It is closed again the next time.
    await page.locator('#more_open').click();
    assert.ok(!await weather.isVisible());
    await page.keyboard.press('Escape');
});

test('when nobody can do it, the menu says why and stays', async () => {
    await on.openMenu(page, 'airbus');
    await choose('Fly', 'Climb or descend');
    await page.locator('#orders').getByLabel('Altitude, ft').fill('90000');
    await press('Climb or descend');
    await page.waitForFunction(() => document.querySelector('#menu_says').textContent.length > 5);
    assert.equal(await page.locator('#orders').getByLabel('Altitude, ft').inputValue(), '90000');
    await press('Close the menu');
    await closed();
});

test('weather and the conversation with the commander', async () => {
    await more('Weather and time');
    await page.locator('#weather').getByLabel('Wind, kt').fill('35');
    await page.locator('#weather').getByRole('button', { name: 'Set', exact: true }).click();
    await fleet.until(() => fleet.weather.windKt === 35, 5);

    // By name, then changed by hand, together with a time of day.
    await more('Weather and time');
    const dialog = page.locator('#weather');
    await dialog.getByText('to be seen in Iris').click(); // folded away until somebody wants them
    await dialog.getByRole('button', { name: 'Rain' }).click();
    await dialog.getByLabel('Visibility, km').fill('6');
    await dialog.getByRole('group', { name: 'Clouds 2' }).getByRole('combobox').selectOption('cirrus');
    await dialog.getByLabel('Date, UTC').fill('2026-06-21');
    await dialog.getByRole('button', { name: 'Sunset' }).click();
    await dialog.getByLabel('Stands still').check();
    await dialog.getByRole('button', { name: 'Set', exact: true }).click();
    await fleet.until(() => fleet.weather.precipitation === 'rain' && fleet.dayTime.frozen, 5);
    assert.equal(fleet.weather.visibilityKm, 6);
    assert.equal(fleet.weather.windKt, 35, 'the wind stays');
    assert.deepEqual(fleet.weather.clouds.map(c => c.kind), ['stratus', 'cirrus']);
    assert.match(new Date(fleet.dayTime.unixSeconds * 1000).toISOString(), /^2026-06-21T19:[12]/); // over Innsbruck
    await page.waitForFunction(() => /^19:.*stands still/.test(document.querySelector('#read_clock').textContent));
    await page.getByLabel('Order in plain language').fill('<b>climb</b>');
    await page.getByRole('button', { name: 'Send' }).click();
    await page.locator('#talk').waitFor(); // the radio comes to the front
    await page.waitForFunction(() => /start the commander/.test(document.querySelector('#talk').textContent));
    // What people write is shown as text, never as part of the page.
    assert.match(await page.locator('#talk .you').first().textContent(), /<b>climb/);
});

test('a place gets a weather of its own', async () => {
    await more('Weather and time');
    const dialog = page.locator('#weather'), where = dialog.getByLabel('Where'), set = dialog.getByRole('button', { name: 'Set', exact: true });
    assert.ok(!await dialog.getByLabel('Up to, km around').isVisible());
    await where.selectOption({ label: 'New, in this view' });
    assert.ok(!await dialog.getByLabel('Date, UTC').isVisible(), 'the time is the same everywhere');
    assert.ok(!await dialog.getByRole('button', { name: 'End this weather' }).isVisible());
    await dialog.getByRole('button', { name: 'Storm' }).click();
    await dialog.getByLabel('Up to, km around').fill('15');
    if (!await dialog.getByLabel('Snow on the ground, cm').isVisible()) await dialog.getByText('to be seen in Iris').click();
    await dialog.getByLabel('Snow on the ground, cm').fill('5');
    await dialog.locator('select[name=ground]').selectOption('puddles');
    await shot('weather-place');
    await set.click();
    await fleet.until(() => fleet.localWeather.length === 1, 5);
    const centre = await page.evaluate(() => ({ ...talosPage.world.centre })), near = (a, b) => assert.ok(Math.abs(a - b) < 0.05, `${a} instead of ${b}`);
    const [storm] = fleet.localWeather;
    near(storm.latitudeDeg, centre.lat);
    near(storm.longitudeDeg, centre.lon);
    assert.deepEqual([storm.name, storm.radiusKm, storm.weather.windKt, storm.weather.snowDepthCm, storm.weather.ground], ['Storm', 15, 45, 5, 'puddles']);
    assert.equal(fleet.weather.windKt, 35, 'elsewhere it stays');
    await shot('weather-map');

    // Changed, and then ended.
    await page.waitForFunction(() => talosPage.fleet.localWeather.length === 1);
    await more('Weather and time');
    assert.equal(await dialog.getByLabel('Snow on the ground, cm').inputValue(), '', 'it begins with everywhere');
    await where.selectOption({ label: 'Storm' });
    assert.equal(await dialog.getByLabel('Wind, kt').inputValue(), '45');
    await dialog.getByLabel('Wind, kt').fill('30');
    await set.click();
    await fleet.until(() => fleet.localWeather[0].weather.windKt === 30, 5);
    assert.equal(fleet.localWeather[0].latitudeDeg, storm.latitudeDeg);
    await page.waitForFunction(() => talosPage.fleet.localWeather[0].weather.windKt === 30);
    await more('Weather and time');
    await where.selectOption({ label: 'Storm' });
    await dialog.getByRole('button', { name: 'End this weather' }).click();
    await fleet.until(() => fleet.localWeather.length === 0, 5);

    // From the menu of a place, which can end it too.
    await page.waitForFunction(() => talosPage.fleet.localWeather.length === 0);
    const at = { lat: 47.5, lon: 12 }, open = () => page.evaluate(spot => talosPage.menu.openGround(400, 200, spot), at);
    await open();
    await choose('Weather here', 'Fog');
    await page.locator('#orders').getByLabel('Up to, km around').fill('8');
    await press('Set the weather here');
    await fleet.until(() => fleet.localWeather.length === 1, 5);
    assert.deepEqual([fleet.localWeather[0].name, fleet.localWeather[0].latitudeDeg, fleet.localWeather[0].radiusKm, fleet.localWeather[0].weather.windKt], ['Fog', 47.5, 8, 35]);
    await closed();
    await page.waitForFunction(() => talosPage.fleet.localWeather.length === 1);
    await open();
    await choose('Weather here', 'End “Fog”');
    await press('As everywhere else');
    await fleet.until(() => fleet.localWeather.length === 0, 5);
    await closed();
});

test('the scenario starts from the page', async () => {
    await more('Scenario');
    assert.deepEqual(await page.locator('#play_which option').allTextContents(), ['Huelva: the big mock fight', 'Display team: seven with smoke']);
    await page.locator('#scenario').getByRole('button', { name: 'Play' }).click();
    await fleet.until(() => fleet.aircraft.size === 23, 40);
    await page.getByRole('button', { name: 'Tour' }).click();
    await sleep(4);
    await shot('scenario');
    assert.equal(await page.locator('#list button').count(), 23);
});

test('what is not needed now is out of the way', async () => {
    const seen = selector => page.locator(selector).isVisible(), box = selector => page.locator(selector).boundingBox();
    await page.evaluate(() => talosPage.select([]));
    assert.equal(await seen('#panel'), false, 'nobody is chosen, and the tip was read');
    const input = page.getByLabel('Order in plain language'), send = page.getByRole('button', { name: 'Send' });
    await input.fill('');
    assert.equal(await send.isVisible(), false);
    await input.fill('viper1, climb');
    assert.equal(await send.isVisible(), true);
    await input.fill('');
    // Every button of the menu lies inside it.
    await page.locator('#list button').first().click({ button: 'right' });
    const menu = await box('#menu');
    for (const button of await page.locator('#menu .quick button').all()) {
        const { x, width } = await button.boundingBox();
        assert.ok(x >= menu.x && x + width <= menu.x + menu.width - 8, await button.textContent());
    }
    await page.locator('#menu_close').click();
    // The panels on the right end above the sign of the assistant.
    await page.locator('#moving summary').click();
    const panel = await box('#panel'), core = await box('#core');
    assert.ok(panel.y + panel.height <= core.y, `${panel.y + panel.height} ${core.y}`);
});

test('nothing went wrong on the page', () => assert.deepEqual(problems, []));
