// Airports: aircraft that start on a runway, take off, and land; first with the published runways, then where Iris says that they are.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { metres, startSen, startTogether, withoutGuests } from './harness.js';

const guests = { skip: withoutGuests && 'there is no stand-in for Iris in a release' };
let sen, iris, fleet;

before(async () => {
    sen = await startSen('config/talos.yaml', { online: !withoutGuests });
    fleet = await sen.connect();
});
after(async () => {
    fleet?.close();
    await Promise.all([sen?.stop(), iris?.stop()]);
});

const add = async start => {
    const reply = await fleet.spawnAtAirport(start);
    assert.ok(reply.accepted, reply.message);
    await fleet.until(() => fleet.aircraft.get(start.name)?.instruments, 5);
    return fleet.aircraft.get(start.name);
};
const told = async (name, ...order) => {
    const reply = await fleet.order(name, ...order);
    assert.ok(reply.accepted, reply.message);
    return reply.message;
};
const refused = async (reply, why) => {
    const { accepted, message } = await reply;
    assert.equal(accepted, false, message);
    assert.match(message, why);
};
const LEZL = { 27: { latitudeDeg: 37.417999, longitudeDeg: -5.8741 }, '09': { latitudeDeg: 37.4179, longitudeDeg: -5.91208 } };
const height = a => a.instruments.altitudeFt * 0.3048;
const away = (a, place) => metres({ ...a.instruments, altitudeFt: 0 }, { ...place, altitudeFt: 0 });

let lands; // on its way down while the others do their part

test('one is about to land', async () => {
    lands = await add({ name: 'lands', model: 'f16', airport: 'Seville', runway: '09', onFinal: true });
    assert.ok(!lands.mission.onGround && lands.mission.runway === 'LEZL 09');
    await refused(fleet.spawnAtAirport({ name: 'lands2', model: 'f16', airport: 'LEZL', runway: '09', onFinal: true }), /there already/);
});

test('the airports around a place', async () => {
    const near = await fleet.findAirports({ lat: 37.26, lon: -6.95 }, 150, 2000);
    const seville = near.find(a => a.code === 'LEZL');
    assert.ok(near.length >= 3 && seville, near.map(a => a.code).join());
    assert.deepEqual(near.map(a => a.distanceKm), near.map(a => a.distanceKm).sort((a, b) => a - b));
    assert.deepEqual(seville.runways.map(r => r.name).sort(), ['09', '27']);
    assert.ok(seville.runways.every(r => r.paved && Math.abs(r.lengthM - 3360) < 60));
});

test('one stands on the runway, refuses to fly, takes off, and does what it was told meanwhile', async () => {
    const a = await add({ name: 'stands', model: 'f16', airport: 'SVQ', runway: '27', team: 'blue' });
    assert.ok(away(a, LEZL[27]) < 60, `${away(a, LEZL[27])} m from the beginning of the runway`);
    assert.ok(Math.abs(height(a) - 34) < 4, `at ${height(a)} m`);
    assert.ok(a.mission.onGround && a.mission.runway === 'LEZL 27' && a.team === 'blue' && Math.abs(a.instruments.headingDeg - 270) < 3);
    await refused(fleet.order('stands', 'flyHeading', 90, 'shortest'), /take off first/);
    await refused(fleet.order('stands', 'takeStick', 0, 0, 0, 1, false), /take off first/);
    await refused(fleet.order('stands', 'land', 'LEZL', '', false), /./);
    const second = await add({ name: 'next', model: 'f16', airport: 'LEZL', runway: '27' });
    assert.ok(metres(a.instruments, second.instruments) > 80, 'they stand in each other');
    await fleet.remove('next');
    await told('stands', 'takeOff', 4000);
    assert.match(await told('stands', 'flyHeading', 360, 'right'), /after the take-off/);
    await fleet.until(() => !a.mission.onGround, 60);
    await fleet.until(() => a.instruments.altitudeFt > 1500 && Math.min(a.instruments.headingDeg, 360 - a.instruments.headingDeg) < 5, 120);
    await fleet.until(() => Math.abs(a.instruments.altitudeFt - 4000) < 300, 120);
});

test('what cannot be is refused', async () => {
    await refused(fleet.spawnAtAirport({ name: 'x', model: 'f16', airport: 'nowhere at all' }), /no airport/);
    await refused(fleet.spawnAtAirport({ name: 'x', model: 'f16', airport: '' }), /which airport/);
    await refused(fleet.spawnAtAirport({ name: 'x', model: 'f16', airport: 'LEZL', runway: '18' }), /no runway 18/);
    await refused(fleet.spawnAtAirport({ name: 'x', model: 'sgs233', airport: 'LEZL' }), /cannot take off/);
    await refused(fleet.spawnAtAirport({ name: 'stands', model: 'f16', airport: 'LEZL' }), /already/);
    await refused(fleet.order('viper1', 'land', 'LEZL', '', false), /too far/);
    await refused(fleet.order('viper1', 'takeOff', 0), /in the air already/);
    assert.ok(!fleet.aircraft.has('x'));
});

test('it touches down and stops, and starts again from there', async () => {
    const a = lands;
    await fleet.until(() => a.mission.onGround, 300);
    await fleet.until(() => a.instruments.groundSpeedKt < 0.5, 120);
    assert.ok(Math.abs(a.instruments.latitudeDeg - 37.41795) < 0.0001, 'beside the middle of the runway');
    await fleet.until(() => a.mission.task && !/land/.test(a.mission.task), 20);
    await told('lands', 'takeOff', 0);
    await fleet.until(() => a.instruments.heightFt > 300, 120);
});

test('Iris says where the runway really is', guests, async () => {
    await startTogether(async () => {
        iris = await startSen('tests/guests/iris.yaml');
        await fleet.until(() => fleet.terrain.connected, 15);
    }, () => iris?.stop());
    const news = [];
    fleet.addEventListener('news', ({ detail }) => news.push(`${detail.name}: ${detail.text}`));
    // Its ground is higher, and it knows an airfield of its own.
    const a = await add({ name: 'higher', model: 'c172', airport: 'LEZL', runway: '27' });
    assert.ok(Math.abs(height(a) - 130) < 4, `at ${height(a)} m`);
    const b = await add({ name: 'own', model: 'f16', airport: 'ZZTEST', onFinal: true });
    assert.match(b.mission.runway, /^ZZTEST (18|36)$/);
    await told('stands', 'land', 'ZZTEST', '', false);
    await fleet.until(() => fleet.aircraft.get('stands').mission.runway.startsWith('ZZTEST'), 10);
    // What nobody knows is only told after Iris has been asked.
    assert.match((await fleet.spawnAtAirport({ name: 'lost', model: 'c172', airport: 'XQXQ' })).message, /as soon as Iris/);
    await fleet.until(() => news.some(n => /^Fleet: lost cannot come: there is no airport XQXQ/.test(n)), 5);
    // The published runway of who is in the air already gets the heights of Iris.
    await fleet.until(() => b.mission.onGround, 300);
    assert.ok(Math.abs(height(b) - 210) < 4, `touched down at ${height(b)} m`);
    assert.ok(sen.running);
});
