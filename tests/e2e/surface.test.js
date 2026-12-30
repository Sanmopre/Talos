// Ships, ground vehicles and ship traffic: what surfaceManager does, what others see of it on the bus, and the AIS receiver.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'node:net';
import { distanceBetween } from '../../web/js/fleet.js';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { sleep, startSen, talkTo } from './harness.js';

const SEA = { lat: 36.7, lon: -7.1 };   // off Huelva
const LAND = { lat: 47.4, lon: 11.2 };
// Real messages from the standard and its examples: a position of class A, and the two parts of what a ship says about itself.
const NMEA = [
    '!AIVDM,1,1,,B,177KQJ5000G?tO`K>RA1wUbN0TKH,0*5C',
    '!AIVDM,2,1,1,A,55?MbV02;H;s<HtKR20EHE:0@T4@Dn2222222216L961O5Gf0NSQEp6ClRp8,0*1C',
    '!AIVDM,2,2,1,A,88888888880,2*25',
];
let sen, fleet, other, receiver, feedPort;
const entities = new Map(), messages = [], folder = mkdtempSync(join(tmpdir(), 'surface-'));

before(async () => {
    receiver = createServer(socket => {
        socket.on('error', () => {});
        const timer = setInterval(() => socket.write(`${NMEA.join('\r\n')}\r\n`), 300);
        socket.on('close', () => clearInterval(timer));
    });
    await new Promise(resolve => receiver.listen(0, '127.0.0.1', resolve));
    feedPort = receiver.address().port;
    sen = await startSen('config/talos.yaml', { edit: text => text.replace(/aisFeed: \{.*\}/, `aisFeed: {kind: tcp, host: 127.0.0.1, port: ${feedPort}}`).replace('recordingFolder: recordings', () => `recordingFolder: '${folder}'`) });
    fleet = await sen.connect();
    other = await talkTo(sen);
    await other.watch('entities', 'SELECT rpr.Platform FROM ig.result', {
        events: false,
        added: (name, values, type) => entities.set(name, { type, ...values }),
        changed: (name, values) => Object.assign(entities.get(name) ?? {}, values),
        removed: name => entities.delete(name),
    });
    await other.watch('ais', 'SELECT ais.AisEventSource FROM talos.ais', { event: (name, event, args) => messages.push([event, args]) });
    await fleet.until(() => fleet.sea?.models?.length === 14);
});
after(async () => {
    fleet?.close();
    other?.close();
    receiver?.close();
    await sen?.stop();
    rmSync(folder, { recursive: true, force: true });
});

const add = async (name, model, at, more = {}) => {
    const reply = await fleet.spawnUnit({ name, model, latitudeDeg: at.lat, longitudeDeg: at.lon, ...more });
    if (reply.accepted) await fleet.until(() => fleet.surface.has(name) && fleet.contacts.has(name) && entities.has(name), 10);
    return reply;
};
const unit = name => fleet.surface.get(name);
const say = async (name, method, ...args) => {
    const reply = await fleet.orderUnit(name, method, ...args);
    assert.ok(reply.accepted, `${method}: ${reply.message}`);
};
const place = name => ({ lat: unit(name).instruments.latitudeDeg, lon: unit(name).instruments.longitudeDeg });

test('a ship and a vehicle are there for everybody, as the platforms of RPR', async () => {
    assert.ok((await add('navarra', 'frigate', SEA, { headingDeg: 180, speedKt: 12, team: 'blue' })).accepted);
    assert.ok((await add('leo', 'm1a2', LAND, { headingDeg: 90, team: 'red' })).accepted);
    assert.match(entities.get('navarra').type, /SurfaceVessel/);
    assert.match(entities.get('leo').type, /GroundVehicle/);
    assert.deepEqual([unit('navarra').kind, unit('navarra').team, unit('leo').kind, unit('leo').team], ['surfaceVessel', 'blue', 'groundVehicle', 'red']);
    assert.ok(unit('navarra').gauges.length > 10, 'a ship tells about its systems');
    assert.ok(unit('leo').gauges.length > 5, 'a vehicle tells about its systems');
    for (const name of ['navarra', 'leo']) assert.ok(entities.get(name).articulatedParametersArray?.length > 1, `${name} has a turret`);
});

test('what cannot be is refused, with the reason', async () => {
    for (const [name, model, at, why] of [['navarra', 'tug', SEA, /name|there/], ['x1', 'submarine', SEA, /model/], ['x2', 'tug', { lat: 40, lon: -4 }, /land|water|sea/], ['viper1', 'tug', SEA, /name|there/], ['a b', 'tug', SEA, /name/]]) {
        const { accepted, message } = await add(name, model, at);
        assert.equal(accepted, false, `${model} ${name}`);
        assert.match(message, why);
    }
});

test('they do what they are told', async () => {
    const [from, start] = [place('leo'), Date.now()];
    await say('leo', 'steer', 90, 20);
    await say('leo', 'aim', 0, 5);
    await say('leo', 'openHatch', true);
    await say('navarra', 'steer', 220, 20);
    await say('navarra', 'setAis', true);
    await fleet.until(() => unit('leo').instruments.speedKt > 15 && Math.abs(((unit('leo').instruments.turretDeg + 540) % 360) - 90) < 4, 40);
    assert.ok(unit('leo').duty.hatchOpen);
    const way = distanceBetween(from, place('leo')), seconds = (Date.now() - start) / 1000;
    assert.ok(way > 8 && way < 10.5 * seconds, `${way} m in ${seconds} s`);
    await fleet.until(() => unit('navarra').instruments.headingDeg > 190, 60);
    // Others see the same movement.
    assert.ok(Math.abs(fleet.contacts.get('leo').instruments.speedKt - unit('leo').instruments.speedKt) < 4);
    await say('leo', 'stop');
    await fleet.until(() => unit('leo').instruments.speedKt < 0.3, 20);
});

test('something breaks, and is mended', async () => {
    assert.ok((await fleet.orderUnit('leo', 'fail', 'engineFire', 0)).accepted);
    await fleet.until(() => unit('leo').troubles.some(t => t.failure === 'engineFire'));
    assert.equal((await fleet.orderUnit('leo', 'fail', 'flooding', 0)).accepted, false);
    await say('leo', 'repair');
    await fleet.until(() => !unit('leo').troubles.length);
});

test('civilian ships sail about, and tell who they are by AIS', async () => {
    messages.length = 0;
    const traffic = { latitudeDeg: SEA.lat, longitudeDeg: SEA.lon, radiusKm: 30, ships: 25 };
    assert.ok((await fleet.askSea('setTraffic', traffic)).accepted);
    await fleet.until(() => fleet.ships.size === 25 && [...fleet.ships.keys()].every(n => entities.has(n)), 20);
    for (const [name, ship] of fleet.ships) {
        assert.equal(ship.real, false);
        assert.match(entities.get(name).type, /SurfaceVessel/);
    }
    await fleet.until(() => new Set(messages.map(([event]) => event)).size >= 2, 30);
    assert.equal((await fleet.askSea('setTraffic', { ...traffic, ships: 100000 })).accepted, false);
    assert.ok((await fleet.askSea('setTraffic', { ...traffic, ships: 0 })).accepted);
    await fleet.until(() => fleet.ships.size === 0, 10);
});

test('the real ships of an AIS receiver', async () => {
    assert.ok((await fleet.askSea('setAisArea', { on: true, latitudeDeg: 47.58, longitudeDeg: -122.35, radiusKm: 100 })).accepted);
    await fleet.until(() => fleet.sea.aisStatus.connected && fleet.ships.has('ais_477553000'), 20);
    assert.ok(fleet.ships.get('ais_477553000').real);
    const { latitudeDeg, longitudeDeg } = await fleet.until(() => fleet.contacts.get('ais_477553000')).then(() => fleet.contacts.get('ais_477553000').instruments);
    assert.ok(Math.abs(latitudeDeg - 47.5828) < 0.001 && Math.abs(longitudeDeg + 122.3458) < 0.001, `${latitudeDeg} ${longitudeDeg}`);
    assert.ok((await fleet.askSea('setAisArea', { ...fleet.sea.aisArea, on: false })).accepted);
    await fleet.until(() => fleet.ships.size === 0 && !fleet.sea.aisStatus.connected, 10);
});

test('a recording shows them again, and then they go on', async () => {
    const reply = await fleet.askSea('setTraffic', { latitudeDeg: SEA.lat, longitudeDeg: SEA.lon, radiusKm: 30, ships: 5 });
    assert.ok(reply.accepted);
    await fleet.until(() => fleet.ships.size === 5, 10);
    assert.ok((await fleet.record()).accepted);
    await sleep(2);
    assert.ok((await fleet.stopRecorder()).accepted);
    await fleet.until(() => fleet.recorder.state === 'idle');
    await sleep(1); // until it is written
    const before = place('navarra'), played = await fleet.play(fleet.recorder.path);
    assert.ok(played.accepted, played.message);
    await fleet.until(() => fleet.recorder.state === 'playing');
    await fleet.until(() => fleet.surface.has('navarra') && fleet.ships.size === 5 && fleet.contacts.has('navarra'), 10);
    assert.ok(distanceBetween(before, place('navarra')) < 100);
    assert.match((await add('late', 'tug', SEA)).message, /recording/);
    await fleet.until(() => fleet.recorder.state === 'idle', 15);
    await fleet.until(() => fleet.surface.has('navarra') && fleet.surface.has('leo') && fleet.ships.size === 5, 10);
    await sleep(1);
    await say('navarra', 'setSpeed', 10);
    assert.ok((await fleet.askSea('setTraffic', { ...fleet.sea.traffic, ships: 0 })).accepted);
});

test('they are taken away', async () => {
    for (const name of ['navarra', 'leo']) assert.ok((await fleet.askSea('remove', name)).accepted);
    await fleet.until(() => !fleet.surface.size && !entities.has('leo') && !entities.has('navarra'));
    await sleep(0.5);
    assert.ok(sen.running);
    assert.doesNotMatch(sen.output, /\[error\]/);
});
