// Aircraft change hands in mid-flight, with NETN-TMR: between TALOS and a program of others, and between two of TALOS.
import { after, before, describe, test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { metres, sleep, startSen, startTogether, talkTo } from './harness.js';
import { choose, openMenu, pick } from './page.js';

const { chromium } = createRequire(import.meta.url)('playwright');
const now = (fleet, name) => fleet.aircraft.get(name);
const listen = (fleet, news) => fleet.addEventListener('news', ({ detail: { text } }) => news.push(text));
const heard = async (fleet, news, text, seconds = 15) => {
    try {
        await fleet.until(() => news.some(n => text.test(n)), seconds);
    } catch {
        assert.fail(`waited in vain for ${text}: ${news.join('\n')}`);
    }
};

// Watches the bus as a third program would: when each platform was there, by our clock, and who it is.
async function bystander(program) {
    const seen = { here: new Map(), gaps: new Map(), jumps: new Map() }, left = new Map();
    const placeOf = ({ value: { worldLocation: { x, y, z }, velocityVector: { xVelocity: u = 0, yVelocity: v = 0, zVelocity: w = 0 } = {} } }) => ({ at: [x, y, z], v: [u, v, w], time: Date.now() });
    await program.watch('platforms', 'SELECT rpr.Platform FROM ig.result', {
        properties: ['spatial', 'uniqueId', 'entityIdentifier'], events: false,
        added: (name, values) => {
            const old = seen.here.get(name), before = old ? { ...old, gone: Date.now() } : left.get(name);
            const after = { ...values, uniqueId: JSON.stringify(values.uniqueId), entityIdentifier: JSON.stringify(values.entityIdentifier), last: placeOf(values.spatial), twice: Boolean(old) };
            seen.here.set(name, after);
            if (!before) return;
            const t = (after.last.time - before.last.time) / 1000;
            seen.gaps.set(name, after.last.time - before.gone);
            seen.jumps.set(name, Math.hypot(...after.last.at.map((p, i) => p - before.last.at[i] - before.last.v[i] * t)));
        },
        // When one goes and another with the same name comes in the same moment, sen's web server may tell about the new one first.
        removed: name => {
            const it = seen.here.get(name);
            if (it.twice) it.twice = false;
            else { left.set(name, { ...it, gone: Date.now() }); seen.here.delete(name); }
        },
        changed: (name, { spatial }) => { if (spatial && seen.here.has(name)) seen.here.get(name).last = placeOf(spatial); },
    });
    return seen;
}

// It is the same aircraft as before, and nobody has missed it.
async function smooth(fleet, seen, name, before) {
    await fleet.until(() => seen.gaps.has(name) && seen.here.has(name), 5);
    const after = seen.here.get(name);
    assert.equal(after.uniqueId, before.uniqueId);
    assert.equal(after.entityIdentifier, before.entityIdentifier);
    console.log(`${name}: gone for ${seen.gaps.get(name)} ms, then ${seen.jumps.get(name).toFixed(1)} m from where it was expected`);
    assert.ok(seen.gaps.get(name) < 1000, `gone for ${seen.gaps.get(name)} ms`);
    // The times of the messages are only known to some 0.05 s, in which it flies 12 m.
    assert.ok(seen.jumps.get(name) < 60, `${seen.jumps.get(name)} m off`);
    seen.gaps.delete(name); // for the next time
}

describe('with a program of others', () => {
    let sen, allies, fleet, ally, browser, seen, result = '', flown = '';
    const news = [];
    const setUp = async () => {
        [sen, allies] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/ally.yaml')]);
        fleet = await sen.connect();
        listen(fleet, news);
        ally = await talkTo(allies);
        const keep = (name, values) => { result = values.result ?? result; flown = values.flown ?? flown; };
        await ally.watch('ally', 'SELECT guests.Ally FROM local.guests', { added: keep, changed: keep });
        seen = await bystander(ally);
        await fleet.until(() => fleet.contacts.get('eagle')?.federate === 'ally' && fleet.federates.includes('ally') && seen.here.has('viper1') && seen.here.has('eagle'));
    };
    const tearDown = async () => {
        await browser?.close();
        fleet?.close();
        ally?.close();
        await Promise.all([sen?.stop(), allies?.stop()]);
    };
    before(() => startTogether(setUp, tearDown));
    after(tearDown);
    const behave = how => ally.invoke('ally', 'ally', 'behave', how);

    test('who says no, says nothing or breaks its word does not get it', async () => {
        await behave('refuse');
        assert.ok((await fleet.handOver('viper1', 'ally')).accepted);
        await heard(fleet, news, /ally does not take viper1: it is busy/);
        await behave('lose');
        assert.ok((await fleet.handOver('viper1', 'ally')).accepted);
        assert.match((await fleet.handOver('viper1', 'ally')).message, /already/);
        await heard(fleet, news, /viper1 with ally has failed, it flies on here/);
        await behave('silent');
        assert.ok((await fleet.takeOver('eagle')).accepted);
        await heard(fleet, news, /ally does not answer about eagle/);
        assert.ok(!fleet.aircraft.has('eagle'));
        await fleet.until(() => fleet.aircraft.has('viper1') && seen.here.has('viper1'), 5);
        await behave('well');
        for (const [reply, why] of [[fleet.handOver('nobody', 'ally'), /no aircraft/], [fleet.handOver('viper1', 'nobody'), /no program/], [fleet.takeOver('nobody'), /cannot be taken over/]]) {
            const { accepted, message } = await reply;
            assert.equal(accepted, false);
            assert.match(message, why);
        }
    });

    test('the page hands it over, and the wingman stays with it', async () => {
        const problems = [];
        browser = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
        const page = await browser.newPage({ viewport: { width: 1360, height: 820 } });
        page.on('pageerror', error => problems.push(error.message));
        await page.route(/amazonaws/, route => route.abort());
        await page.goto(sen.page);
        await page.waitForFunction(() => document.querySelectorAll('#list button').length === 5 && document.querySelectorAll('#others button').length === 1);
        assert.ok((await fleet.order('viper2', 'joinFormation', 'viper1', 200, 200, 0)).accepted);
        const before = seen.here.get('viper1');
        await pick(page, 'viper1');
        await choose(page, 'Handover', 'Hand over');
        await page.locator('#orders button').click();
        await fleet.until(() => !fleet.aircraft.has('viper1') && fleet.contacts.get('viper1')?.federate === 'ally' && seen.here.has('viper1') && flown.includes('viper1'), 15);
        await smooth(fleet, seen, 'viper1', before);
        assert.equal(now(fleet, 'viper2').mission.leader, 'viper1');

        // And back, with nobody chosen. The other one has not turned it, so it only keeps its height and speed.
        const height = fleet.contacts.get('viper1').instruments.altitudeFt;
        await sleep(2);
        await page.keyboard.press('Escape');
        await openMenu(page, 'viper1');
        await page.locator('#choices').getByLabel('Handover', { exact: true }).selectOption({ label: 'Take over' });
        await page.locator('#orders button').click();
        await fleet.until(() => fleet.aircraft.has('viper1') && !fleet.contacts.has('viper1'), 15);
        await smooth(fleet, seen, 'viper1', before);
        assert.equal(now(fleet, 'viper2').mission.leader, 'viper1');
        assert.equal(now(fleet, 'viper1').model.id, 'f16');
        await sleep(6);
        assert.ok(Math.abs(now(fleet, 'viper1').instruments.altitudeFt - height) < 300, `${now(fleet, 'viper1').instruments.altitudeFt} ft instead of ${height}`);
        assert.ok((await fleet.order('viper1', 'flyHeading', 180, 'shortest')).accepted);
        assert.deepEqual(problems, []);
        await browser.close();
    });

    test('others ask for it, or tell us to', async () => {
        const before = seen.here.get('mustang');
        await ally.invoke('ally', 'ally', 'request', 'talos', 'mustang', true);
        await fleet.until(() => result === 'offered' && !fleet.aircraft.has('mustang') && flown.includes('mustang') && fleet.contacts.has('mustang'), 15);
        await smooth(fleet, seen, 'mustang', before);
        const eagle = seen.here.get('eagle');
        await ally.invoke('ally', 'ally', 'request', 'talos', 'eagle', false);
        await fleet.until(() => fleet.aircraft.has('eagle') && seen.here.has('eagle'), 15);
        await smooth(fleet, seen, 'eagle', eagle);
        await ally.invoke('ally', 'ally', 'initiate', 'talos', 'ally', 'eagle', false);
        await fleet.until(() => !fleet.aircraft.has('eagle') && flown.includes('eagle'), 15);
        await ally.invoke('ally', 'ally', 'request', 'talos', 'nobody', true);
        await fleet.until(() => result === 'refused', 5);
    });
});

describe('between two of TALOS', () => {
    const fleets = [], sens = [], news = [[], []];
    const setUp = async () => {
        // Whatever both have the same name for needs a bus of its own.
        const second = text => text.replace(/\btalos\.(control|aircraft)\b/g, 'other.$1').replace('effectBus: ig.result', 'effectBus: other.effects').replace('detonationBus: ig.result', 'detonationBus: other.effects')
            .replace('environmentBus: ig.env', 'environmentBus: other.env').replace('federateName: talos', 'federateName: hermes').replace(/^ +- \{name: .*speedKt.*\n/gm, '').replace(/scenario:\s*\n/, 'scenario: []\n');
        sens.push(...await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('config/talos.yaml', { online: true, edit: second })]));
        fleets.push(...await Promise.all(sens.map(s => s.connect())));
        fleets.forEach((f, i) => listen(f, news[i]));
        await fleets[1].until(() => fleets[0].federates.includes('hermes') && fleets[1].federates.includes('talos') && fleets[1].contacts.get('viper1')?.federate === 'talos');
    };
    const tearDown = async () => {
        fleets.splice(0).forEach(f => f.close());
        await Promise.all(sens.splice(0).map(s => s.stop()));
    };
    before(() => startTogether(setUp, tearDown));
    after(tearDown);

    test('a formation of two goes over in the middle of a turn, and comes back', async () => {
        const [talos, hermes] = fleets;
        assert.ok((await talos.order('viper2', 'joinFormation', 'viper1', 60, 60, 0)).accepted);
        await talos.until(() => now(talos, 'viper2').mission.phase === 'in position', 120);
        assert.ok((await talos.order('viper1', 'flyHeading', 270, 'left')).accepted);
        await sleep(3);
        const before = now(talos, 'viper1').instruments;
        assert.ok((await talos.handOver('viper1', 'hermes')).accepted);
        await hermes.until(() => hermes.aircraft.has('viper1') && !talos.aircraft.has('viper1') && talos.contacts.has('viper1'), 15);
        await heard(talos, news[0], /viper1 now flies with hermes/);
        await heard(hermes, news[1], /viper1 now flies here, from talos/);
        const after = now(hermes, 'viper1').instruments;
        assert.ok(Math.abs(after.speedKt - before.speedKt) < 25, `${before.speedKt} kt before, ${after.speedKt} after`);
        assert.ok(metres(before, after) < 2500);
        await talos.until(() => talos.contacts.get('viper1').samples.length > 2, 5);
        // The wingman stays with the leader, whoever flies it.
        assert.equal(now(talos, 'viper2').mission.leader, 'viper1');
        await talos.until(() => now(talos, 'viper2').mission.phase === 'in position', 60);
        assert.ok((await hermes.takeOver('viper2')).accepted);
        await hermes.until(() => hermes.aircraft.has('viper2') && !talos.aircraft.has('viper2'), 15);
        await heard(talos, news[0], /viper2 now flies with hermes/);
        assert.ok((await hermes.order('viper2', 'joinFormation', 'viper1', 60, 60, 0)).accepted);
        assert.ok((await talos.takeOver('viper1')).accepted);
        await talos.until(() => talos.aircraft.has('viper1') && hermes.contacts.has('viper1'), 15);
        assert.equal(now(hermes, 'viper2').mission.leader, 'viper1');
        // What stands on the ground stays.
        assert.ok((await talos.spawnAtAirport({ name: 'grounded', model: 'c172', airport: 'LOWI' })).accepted);
        await talos.until(() => talos.aircraft.has('grounded'), 15);
        assert.match((await talos.handOver('grounded', 'hermes')).message, /on the ground/);
    });
});
