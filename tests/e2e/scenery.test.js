// The buildings and lights of Iris, from the page: the menu of a place, the dialog and the news. A stand-in for Iris in a program of its own
// answers (tests/guests/iris.cpp).
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { join } from 'node:path';
import { factsText, partText, useText } from '../../web/js/scenery.js';
import { startSen, startTogether, talkTo } from './harness.js';
import * as on from './page.js';

const { chromium } = createRequire(import.meta.url)('playwright');
const TOWER = { lat: 47.2, lon: 11.3 }, PLAIN = { lat: 47.2, lon: 11.353 }, SEVILLA = { lat: 37.42, lon: -5.9 };
let sen, iris, fleet, there, browser, page, control, buildings;
const problems = [];

const setUp = async () => {
    [sen, iris] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/iris.yaml')]);
    fleet = await sen.connect();
    await fleet.watchCameras();
    there = await talkTo(iris);
    const keep = set => ({ added: (_, values) => set(values), changed: (_, values) => set(values) });
    await there.watch('control', 'SELECT iris.IrisControl FROM iris.control', keep(values => { control = { ...control, ...values }; }));
    await there.watch('buildings', 'SELECT iris.BuildingManager FROM iris.control', keep(values => { buildings = { ...buildings, ...values }; }));
    await fleet.until(() => fleet.aircraft.size === 5 && fleet.scenery.canLight && fleet.scenery.canBuild);
    browser = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
    page = await browser.newPage({ viewport: { width: 1360, height: 820 } });
    page.setDefaultTimeout(10000);
    page.on('pageerror', error => problems.push(error.message));
    await page.route(/amazonaws/, route => route.abort());
    await page.goto(sen.page);
    await page.waitForFunction(() => document.querySelectorAll('#list button').length === 5 && talosPage.fleet.scenery.canBuild && talosPage.fleet.scenery.airports[0]?.lat).catch(() => { throw new Error('waited in vain'); });
};
const tearDown = async () => {
    await browser?.close();
    fleet?.close();
    there?.close();
    await Promise.all([sen?.stop(), iris?.stop()]);
};
before(() => startTogether(setUp, tearDown));
after(tearDown);

const shot = async name => { if (process.env.SHOTS) await page.screenshot({ path: join(process.env.SHOTS, `${name}.png`) }); };
const until = check => fleet.until(check, 8).catch(() => { throw new Error(`waited in vain for ${check}`); });
const openAt = place => page.evaluate(at => talosPage.menu.openGround(500, 200, at), place);
const boxes = () => page.locator('#choices label').evaluateAll(all => all.map(l => l.firstChild.textContent));
const inBox = name => page.locator('#choices').getByLabel(name, { exact: true }).locator('option:not([value=""])').allTextContents();
const press = name => page.locator('#orders').getByRole('button', { name, exact: true }).click();
const set = (label, value) => page.locator('#orders').getByLabel(label).selectOption({ label: value });
const closed = () => page.waitForFunction(() => !document.querySelector('#menu').checkVisibility());
const news = text => page.waitForFunction(t => document.querySelector('#news').textContent.includes(t), text);
const dialog = () => page.locator('#scenery');

test('what Iris calls things, in words', () => {
    assert.equal(useText('1_residential'), 'residential');
    assert.equal(useText('4_3_publicServices'), 'public services');
    assert.equal(factsText({ height: 12.4, levels: 1, yearBuilt: 0, state: 'intact' }), '12 m high, 1 floor');
    assert.equal(factsText({ height: 31, levels: 9, yearBuilt: 1926, state: 'damaged' }), '31 m high, 9 floors, built in 1926, damaged');
    assert.equal(partText('09-27/papi'), 'Runway 09/27, PAPI');
    assert.equal(partText('taxiway_edge'), 'Taxiway edge');
});

test('the menu of a place knows the building there', async () => {
    await openAt(TOWER);
    await page.waitForFunction(() => document.querySelector('#menu_who').textContent === 'Torre de Prueba');
    assert.match(await page.locator('#menu_note').textContent(), /31 m high, 9 floors, built in 1926/);
    assert.deepEqual(await boxes(), ['Building', 'Lights', 'Explosion']);
    assert.deepEqual(await inBox('Building'), ['Damaged', 'Collapsed']);
    await on.choose(page, 'Building', 'Collapsed');
    await shot('menu-building');
    await press('Bring it down');
    await closed();
    await until(() => buildings.changedBuildings[0]?.state === 'collapsed');
    await news('Torre de Prueba has collapsed');
});

test('a building without a damaged version says so', async () => {
    await openAt(PLAIN);
    await page.waitForFunction(() => document.querySelector('#menu_who').textContent === 'Building, residential');
    assert.match(await page.locator('#menu_note').textContent(), /no damaged version/);
    assert.deepEqual(await boxes(), ['Lights', 'Explosion']);
    // Nor is there anything of it on open ground.
    await openAt({ lat: 47.4, lon: 11.3 });
    assert.equal(await page.locator('#menu_who').textContent(), 'This place');
    await page.keyboard.press('Escape');
});

test('a blackout around a place, and back', async () => {
    await openAt(TOWER);
    await on.choose(page, 'Lights', 'City around here');
    await set('Within', '2 km');
    await shot('menu-lights');
    await press('Set the lights');
    await closed();
    await until(() => control.lightAreas.length === 1);
    const [area] = control.lightAreas;
    assert.deepEqual([area.latitude, area.longitude, area.radius, area.level], [47.2, 11.3, 2000, 0]);
    // The same place again changes it, and does not add another one.
    await openAt(TOWER);
    await on.choose(page, 'Lights', 'City around here');
    await set('Brightness', 'Dim');
    await press('Set the lights');
    await closed();
    await until(() => Math.abs(control.lightAreas[0].level - 0.4) < 1e-6);
    assert.equal(control.lightAreas.length, 1);
    await openAt(TOWER);
    await on.choose(page, 'Lights', 'Back to normal here');
    await press('Switch them on again');
    await closed();
    await until(() => control.lightAreas.length === 0);
});

test('an airport and its runway', async () => {
    await openAt(SEVILLA);
    assert.deepEqual(await inBox('Lights'), ['City around here', 'Whole airport', 'Runway 09/27', 'Runway 09/27, PAPI', 'Apron']);
    await on.choose(page, 'Lights', 'Runway 09/27');
    await press('Set the lights');
    await closed();
    await until(() => control.lightGroupLevels.some(l => l.group === 'airport/SVQ/09-27' && l.level === 0));
    // The whole airport counts for its runway as well, whatever was set for that.
    await openAt(SEVILLA);
    await on.choose(page, 'Lights', 'Whole airport');
    await set('Brightness', 'On');
    await press('Set the lights');
    await closed();
    await until(() => control.lightGroupLevels.length === 2 && control.lightGroupLevels.every(l => l.level === 1));
});

test('the dialog for all buildings and lights', async () => {
    await page.evaluate(at => talosPage.fleet.scenery.setArea(at, 5000, 0), TOWER);
    await page.locator('#more_open').click();
    assert.ok(!await page.locator('#more').getByRole('button', { name: 'Buildings and lights' }).isVisible(), 'it is not on the main screen');
    await page.keyboard.press('Escape');
    await on.more(page, 'Buildings and lights');
    await dialog().getByText(/Dark within 5 km, near/).waitFor();
    await dialog().getByText('Torre de Prueba, collapsed').waitFor();
    assert.equal(await dialog().getByLabel('City').locator('option:checked').textContent(), 'On', 'as a place of its own does not count for all');
    await dialog().getByLabel('City').selectOption({ label: 'Off' });
    await until(() => control.lightGroupLevels.some(l => l.group === 'city' && l.level === 0));
    await shot('scenery');
    await dialog().getByLabel('Explosion damage').uncheck();
    await until(() => buildings.detonationDamage === false);
    await dialog().getByRole('button', { name: /^Repair: Torre/ }).click();
    await until(() => buildings.changedBuildings.length === 0);
    await news('Torre de Prueba is intact again');
    await dialog().getByRole('button', { name: /^All lights/ }).click();
    await until(() => !control.lightAreas.length && !control.lightGroupLevels.length);
    await page.waitForFunction(() => !document.querySelector('#scenery_areas').childElementCount && document.querySelector('#scenery_normal').disabled);
    await page.keyboard.press('Escape');
});

test('without Iris the page says so, and offers nothing', async () => {
    await iris.stop();
    await page.waitForFunction(() => !talosPage.fleet.scenery.canLight && !talosPage.fleet.scenery.canBuild, null, { timeout: 30000 });
    await openAt(TOWER);
    assert.deepEqual(await boxes(), ['Explosion']);
    await page.keyboard.press('Escape');
    await on.more(page, 'Buildings and lights');
    assert.match(await page.locator('#scenery_note').textContent(), /Iris is not here/);
    assert.deepEqual(problems, []);
});
