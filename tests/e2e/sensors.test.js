// Radars, jammers and lines of sight, together with another program that has them too, and with a stand-in for Iris that knows a mountain.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { join } from 'node:path';
import { sleep, startSen, startTogether, talkTo, withoutGuests } from './harness.js';
import { choose, openMenu, pick } from './page.js';

const { chromium } = createRequire(import.meta.url)('playwright');
const options = { skip: withoutGuests && 'there is no other program in a release' };
let sen, guests, iris, fleet, other, there, browser;
const beams = new Map(); // what is on the bus of the other program: radars, jammers and what they are part of
const news = [];

const setUp = async () => {
    [sen, guests] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/guests.yaml')]);
    fleet = await sen.connect();
    fleet.addEventListener('news', ({ detail: { name, text } }) => news.push(`${name}: ${text}`));
    other = await talkTo(guests);
    await other.watch('host', 'SELECT guests.GuestHost FROM local.guests');
    const known = (name, values, type) => beams.set(name, { ...beams.get(name), ...values, ...(typeof type === 'string' && { type }) });
    for (const kind of ['EmitterSystem', 'EmitterBeam'])
        await other.watch(kind, `SELECT rpr.${kind} FROM ig.result`, { events: false, added: known, changed: (name, values) => known(name, values), removed: name => beams.delete(name) });
    await fleet.until(() => fleet.aircraft.size === 5 && fleet.contacts.size === 6 && beams.has('viper1_radar'));
};
const tearDown = async () => {
    fleet?.close();
    other?.close();
    await Promise.all([sen?.stop(), guests?.stop()]);
    beams.clear();
};
before(() => options.skip || startTogether(setUp, tearDown));
after(async () => {
    await browser?.close();
    there?.close();
    await Promise.all([tearDown(), iris?.stop()]);
});

const order = async (name, ...what) => {
    const reply = await fleet.order(name, ...what);
    assert.ok(reply.accepted, `${name} ${what.join(' ')}: ${reply.message}`);
};
const sensors = name => fleet.aircraft.get(name).sensors;
const sees = (name, whom) => sensors(name).contacts.some(c => c.name === whom);
const emit = (...args) => other.invoke('host', 'host', 'emit', ...args);

test('a radar is off until somebody uses it, and then everybody can see its beam', options, async () => {
    assert.equal(sensors('viper1').radar, 'off');
    assert.equal(beams.has('viper1_radar_beam'), false);
    assert.equal(beams.get('viper1_radar').hostObjectIdentifier, 'viper1');
    assert.match(beams.get('viper1_radar').emitterType, /apg68/i);
    assert.equal(beams.has('mustang_radar'), false);
    assert.match((await fleet.order('mustang', 'useRadar', 'search', '')).message, /no radar/);
    assert.match((await fleet.order('viper1', 'useRadar', 'track', 'rafale')).message, /does not see rafale/);

    await order('viper1', 'useRadar', 'search', '');
    await fleet.until(() => sees('viper1', 'rafale') && beams.get('viper1_radar_beam')?.beamFunctionCode === 'search', 15);
    const beam = beams.get('viper1_radar_beam');
    assert.equal(beam.emitterSystemIdentifier, 'viper1_radar');
    assert.ok(Math.abs(beam.beamAzimuthSweep - Math.PI / 3) < 0.01 && Math.abs(beam.effectiveRadiatedPower - 100) < 0.1);
    assert.equal(sensors('viper1').contacts.find(c => c.name === 'rafale').team, 'red');
    assert.equal(sees('viper1', 'airbus'), false, 'it sees behind itself');

    await order('viper1', 'useRadar', 'track', 'rafale');
    await fleet.until(() => beams.get('viper1_radar_beam')?.trackObjectIdentifiers?.includes('rafale') && beams.get('viper1_radar_beam').beamFunctionCode === 'tracking', 5);
    assert.equal(sensors('viper1').target, 'rafale');
});

test('the radar and the jammer of another program', options, async () => {
    await emit('rafale', '', '');
    await fleet.until(() => sensors('viper1').warnings.some(w => w.from === 'rafale' && !w.locked), 10);
    await emit('rafale', 'viper1', '');
    await fleet.until(() => sensors('viper1').warnings.some(w => w.from === 'rafale' && w.locked), 10);
    assert.ok(news.some(n => /^viper1: rafale has its radar locked on me/.test(n)));

    await order('viper1', 'useJammer', true);
    await fleet.until(() => beams.get('viper1_jammer_beam')?.jammedObjectIdentifiers?.includes('rafale_beam'), 5);
    assert.equal(beams.get('viper1_jammer_beam').emitterSystemIdentifier, 'viper1_jammer');
    await emit('rafale', '', 'viper1_radar_beam');
    await fleet.until(() => sensors('viper1').jammedFrom.length === 1, 10);
    assert.ok(news.some(n => /^viper1: my radar is jammed from/.test(n)));

    await emit('rafale', '', '');
    await order('viper1', 'useJammer', false);
    await order('viper1', 'useRadar', 'off', '');
    await fleet.until(() => !beams.has('viper1_radar_beam') && !beams.has('viper1_jammer_beam') && beams.has('viper1_radar'), 5);
    // The aircraft is another object: its news may come a moment later.
    await fleet.until(() => !sensors('viper1').contacts.length && !sensors('viper1').jammedFrom.length, 5);
});

test('the page: one box in the menu of an aircraft, and one line about it', options, async () => {
    // Somebody who stays in front of it.
    const { latitudeDeg, longitudeDeg } = fleet.aircraft.get('viper1').instruments;
    const reply = await fleet.spawn({ name: 'bandit', model: 'f15', latitudeDeg, longitudeDeg: longitudeDeg + 0.5, altitudeFt: 21000, headingDeg: 90, team: 'red' });
    assert.ok(reply.accepted, reply.message);
    const problems = [];
    browser = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
    const page = await browser.newPage({ viewport: { width: 1360, height: 820 } });
    page.on('pageerror', error => problems.push(error.message));
    await page.route(/amazonaws/, route => route.abort());
    await page.goto(sen.page);
    await page.waitForFunction(() => document.querySelectorAll('#list button').length === 6);
    await pick(page, 'viper1');
    assert.equal(await page.locator('#sensing').isVisible(), false, 'it tells about a radar that is off');
    await openMenu(page, 'viper1');
    await choose(page, 'Sensors', 'Radar');
    await page.getByRole('button', { name: 'Search', exact: true }).click();
    await page.waitForFunction(() => /Radar searching, [1-9]/.test(document.querySelector('#sensing').textContent));
    await choose(page, 'Sensors', 'Radar'); // it closed after the order
    await page.waitForFunction(() => [...document.querySelectorAll('#menu [name=target] option')].some(o => o.value === 'bandit'));
    await page.locator('#menu').getByLabel('Lock on').selectOption('bandit');
    await page.getByRole('button', { name: 'Lock', exact: true }).click();
    await page.waitForFunction(() => /Radar locked on bandit/.test(document.querySelector('#sensing').textContent));
    if (process.env.SHOTS) await page.screenshot({ path: join(process.env.SHOTS, 'sensors.png') });
    await choose(page, 'Sensors', 'Jammer');
    await page.getByRole('button', { name: 'Jam', exact: true }).click();
    await page.waitForFunction(() => /Jammer on/.test(document.querySelector('#sensing').textContent));
    await choose(page, 'Sensors', 'Jammer');
    await page.getByRole('button', { name: 'Stop', exact: true }).click();
    await fleet.until(() => !sensors('viper1').jammer, 5);
    // The one without either cannot be asked for it.
    await pick(page, 'mustang');
    await openMenu(page, 'mustang');
    assert.ok(await page.locator('#choices').getByLabel('Sensors', { exact: true }).locator('option', { hasText: 'Radar' }).evaluate(o => o.disabled));
    assert.deepEqual(problems, []);
});

test('nobody sees through a mountain: not a radar, not a pilot, not a camera', options, async () => {
    await startTogether(async () => {
        iris = await startSen('tests/guests/iris.yaml');
        there = await talkTo(iris);
        await fleet.until(() => fleet.terrain.connected, 15);
    }, () => { there?.close(); return iris?.stop(); });
    // The mountain is 4000 m high and in the middle between them, 8 km from each.
    const start = (name, longitudeDeg, altitudeFt, team) => fleet.spawn({ name, model: 'f16', latitudeDeg: 47.10, longitudeDeg, altitudeFt, headingDeg: name === 'west' ? 90 : 0, team });
    for (const reply of await Promise.all([start('west', 11.255, 6500, 'blue'), start('east', 11.462, 6500, 'red'), start('high', 11.462, 26000, 'red')])) assert.ok(reply.accepted, reply.message);
    await fleet.until(() => ['west', 'east', 'high'].every(n => fleet.aircraft.get(n)?.instruments));
    await fleet.watchCameras();
    const camera = {
        name: 'valley', fov: null, clip: null, mirror: 'none', sensorObject: '',
        kind: { type: 'talos.FreeCamera', value: { position: { lat: 47.10, lon: 11.255, alt: 1900 }, orientation: { yaw: 90, pitch: 0, roll: 0 } } },
    };
    const reply = await fleet.setCamera(camera);
    assert.ok(reply.accepted, reply.message);
    await order('west', 'chase', 'east', 300);
    await order('west', 'useRadar', 'search', '');
    const sight = target => fleet.sights.find(s => s.camera === 'valley' && s.target === target);
    await fleet.until(() => sight('east')?.clear === false && sight('high')?.clear === true, 10);
    await fleet.until(() => news.includes('west: lost sight of east'), 10);
    // Climbing over the mountain it finds the other one again.
    await fleet.until(() => news.includes('west: east in sight again'), 150);
    assert.ok(sen.running);
});
