// Ships and ground vehicles on the web page: the dialog, the menus, the panel, and civilian ships on the map.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { startSen } from './harness.js';
import { choose, more, openMenu, pick } from './page.js';

const { chromium } = createRequire(import.meta.url)('playwright');
let sen, fleet, browser, page;
const errors = [];

before(async () => {
    sen = await startSen('config/talos.yaml');
    fleet = await sen.connect();
    browser = await chromium.launch();
    page = await browser.newPage({ viewport: { width: 1280, height: 800 } });
    page.on('pageerror', error => errors.push(error.message));
    await page.goto(sen.page);
    await page.waitForFunction(() => globalThis.talosPage?.fleet.aircraft.size === 5 && talosPage.fleet.sea?.models && talosPage.world.earth);
});
after(async () => {
    await browser?.close();
    fleet?.close();
    await sen?.stop();
});

// Lets the page look from above at a place.
const lookAt = (lat, lon, away) => page.evaluate(([lat, lon, away]) => {
    const { world } = talosPage.app;
    talosPage.setView('map', null);
    world.begin(lat, lon);
    world.camera = { turn: 0, tilt: 89.9, away };
}, [lat, lon, away]);
const unit = name => fleet.surface.get(name);

test('nothing about them is on the main page until there are some', async () => {
    assert.equal(await page.locator('#units').isVisible(), false);
    assert.equal(await page.locator('#unit').isVisible(), false);
    assert.equal(await page.getByRole('button', { name: 'Ships and vehicles' }).isVisible(), false);
});

test('a vehicle from the dialog, which gets a panel, a row and orders', async () => {
    await lookAt(47.4, 11.2, 9000);
    await more(page, 'Ships and vehicles');
    const dialog = page.locator('#surface');
    await dialog.getByLabel('Add').selectOption({ label: 'M1A2 tank' });
    assert.equal(await dialog.getByLabel('Name').inputValue(), 'm1a2_1');
    await dialog.getByLabel('Team').selectOption('blue');
    await dialog.getByRole('button', { name: 'Add', exact: true }).click();
    await page.locator('#unit').waitFor();
    assert.equal(await dialog.isVisible(), false);
    assert.match(await page.locator('#unit_who').textContent(), /m1a2_1, M1A2 tank/);
    await page.locator('#unit_systems summary', { hasText: 'Engine' }).click();
    assert.match(await page.locator('#unit_systems').textContent(), /Temperature/);
    assert.equal(await page.locator('#others button').count(), 0, 'it is no contact of another program');

    await page.locator('#unit_orders').click();
    await choose(page, 'Go', 'Heading and speed');
    await page.locator('#orders').getByLabel('Heading, °').fill('45');
    await page.locator('#orders').getByLabel('Speed, km/h').fill('30');
    await page.locator('#orders').getByRole('button', { name: 'Go this way' }).click();
    await fleet.until(() => Math.abs(unit('m1a2_1').instruments.speedKt * 1.852 - 30) < 3, 30);
    await page.locator('#menu').waitFor({ state: 'hidden' });

    await page.locator('#units_list button').click({ button: 'right' });
    await choose(page, 'Failures', 'Fuel leak');
    await page.locator('#orders').getByRole('button', { name: 'Break it' }).click();
    await page.locator('#unit_troubles li', { hasText: 'Fuel leak' }).waitFor();
});

test('aircraft can be sent after it from the same menu', async () => {
    await pick(page, 'viper1');
    assert.equal(await page.locator('#unit').isVisible(), false);
    await page.locator('#units_list button').click({ button: 'right' });
    await choose(page, 'Aircraft', 'Chase');
    assert.equal(await page.locator('#orders select').first().inputValue(), 'm1a2_1');
    await page.keyboard.press('Escape');
    await openMenu(page, 'viper1');
    assert.equal(await page.locator('#choices').getByLabel('Go', { exact: true }).count(), 0);
    await page.keyboard.press('Escape');
});

test('a ship from a right click on the sea, and civilian ships around it', async () => {
    await lookAt(36.7, -7.1, 20000);
    await page.waitForFunction(() => Math.abs(talosPage.world.centre.lat - 36.7) < 0.01);
    await page.locator('#view').click({ button: 'right', position: { x: 640, y: 400 } });
    await choose(page, 'Ships, vehicles', 'F-100 frigate');
    await page.locator('#orders').getByRole('button', { name: 'Add' }).click();
    await page.locator('#unit_who', { hasText: 'frigate_1' }).waitFor();
    await page.keyboard.press('Escape');
    await more(page, 'Ships and vehicles');
    const dialog = page.locator('#surface');
    await dialog.locator('summary').click();
    await dialog.getByLabel('How many').fill('20');
    await dialog.getByRole('button', { name: 'Let them sail here' }).click();
    await fleet.until(() => fleet.ships.size === 20);
    await page.locator('#traffic_now', { hasText: '20 ships sail' }).waitFor();
    assert.match(await page.locator('#ais_now').textContent(), /It is off/);
    await dialog.getByRole('button', { name: 'Close' }).click();
    await page.waitForFunction(() => /20 civilian ships/.test(document.getElementById('link').textContent));
    assert.equal(await page.locator('#others button').count(), 0, 'they do not fill the lists');
    assert.equal(await page.locator('#contacts').isVisible(), false);
    assert.equal(await page.locator('#news li', { hasText: 'New contact' }).count(), 0);
    if (process.env.SHOT) await page.screenshot({ path: process.env.SHOT });
});

test('it is removed from the menu', async () => {
    await page.locator('#units_list button', { hasText: 'frigate_1' }).click({ button: 'right' });
    await page.locator('#menu').getByRole('button', { name: 'Remove' }).click();
    await fleet.until(() => !fleet.surface.has('frigate_1'));
    await page.locator('#unit').waitFor({ state: 'hidden' });
    assert.deepEqual(errors, []);
});
