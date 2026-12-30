// The buses come from the configuration: with a bus for everything, each object is on its own and nothing is on the usual ones.
import { after, test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, relative } from 'node:path';
import { root, startSen } from './harness.js';

let sen, fleet;
const stop = async () => {
    fleet?.close();
    await sen?.stop();
    fleet = sen = undefined;
};
after(stop);

// Follows everything on a bus: { objects: name -> class, events: [[name, event, arguments]] }
async function listen(bus) {
    const heard = { objects: new Map(), events: [] };
    await fleet.sen.watch(bus, `SELECT * FROM ${bus}`, {
        added: (name, _, type) => heard.objects.set(name, type),
        event: (...event) => heard.events.push(event),
    });
    return heard;
}

test('everything is on the bus that the configuration names', async () => {
    sen = await startSen('tests/e2e/buses.yaml');
    fleet = await sen.connect();
    assert.deepEqual(fleet.buses, {
        aircraftBus: 'my.aircraft', contactBus: 'my.contacts', entityBus: 'my.entities', effectBus: 'my.effects',
        detonationBus: 'my.detonations', platformBus: 'their.platforms',
        recordingBus: 'my.recordings', signalBus: 'my.signals', radioBus: 'my.radio',
    });
    const heard = {};
    for (const bus of ['my.manager', 'my.commands', 'my.aircraft', 'my.entities', 'my.effects', 'my.detonations', 'my.contacts', 'my.recordings',
        'my.cameras', 'my.heights', 'my.views', 'my.environment', 'my.signals', 'my.radio', 'ig.env', 'ig.result', 'talos.aircraft', 'talos.control', 'local.contacts']) heard[bus] = await listen(bus);

    await fleet.until(() => fleet.aircraft.has('viper1') && fleet.contacts.has('rafale'));
    assert.ok((await fleet.order('viper1', 'chase', 'rafale', 300)).accepted);
    assert.ok((await fleet.order('viper1', 'dropFlares', 1)).accepted);
    assert.ok((await fleet.order('viper1', 'fireBullets', 1)).accepted);
    assert.ok((await fleet.detonate(47.1, 11.4, 5000)).accepted);
    await fleet.until(() => fleet.flares.size > 0 && fleet.shots.size > 0, 5);
    await fleet.watchCameras();
    const settings = { fov: null, clip: null, mirror: 'none', sensorObject: '' };
    const situation = { position: { x: 3, y: 0, z: 1 }, orientation: { yaw: 0, pitch: 0, roll: 0 } };
    assert.ok((await fleet.setCamera({ name: 'nose', ...settings, kind: { type: 'talos.AttachedCamera', value: { entity: 'viper1', situation } } })).accepted);
    await fleet.report('nobody');
    await fleet.until(() => fleet.online && heard['my.detonations'].events.length > 0 && heard['my.views'].objects.size > 0, 5);

    const [room] = [...heard['my.signals'].objects.keys()].filter(name => /^talos_[0-9a-f]{6}_radio$/.test(name));
    const seen = Object.fromEntries(Object.entries(heard).map(([bus, { objects }]) => [bus, Object.fromEntries(objects)]));
    assert.deepEqual(seen, {
        'my.manager': { fleetManager: 'talos.FleetManager' },
        'my.commands': { commandManager: 'talos.CommandPost' },
        'my.aircraft': { viper1: 'talos.SmartAircraft' },
        'my.entities': { viper1: 'rpr.Aircraft' },
        'my.effects': { flare_1: 'rpr.Expendables', bullet_1: 'rpr.Munition' },
        'my.detonations': { detonationManager: 'base.MunitionEventSource' },
        'my.contacts': { rafale: 'talos.Contact' },
        'my.cameras': { cameraManager: 'talos.CameraManager' },
        'my.heights': { heightManager: 'talos.HeightManager' },
        'my.views': { nose: 'iris.AttachView' },
        'my.environment': {
            talos_metoc: 'netn.Service', talos_weather: 'netn.Weather', talos_sea: 'netn.WaterSurface', talos_fog: 'netn.TroposphereLayer', talos_time: 'ig_interface.CelestialSphere',
            talos_clouds_1: 'netn.TroposphereLayer', talos_clouds_2: 'netn.TroposphereLayer', talos_clouds_3: 'netn.TroposphereLayer',
        },
        'my.signals': { viper1_iff: 'rpr.NatoIFFTransponder', viper1_radio: 'rpr.RadioTransmitter', [room]: 'rpr.RadioTransmitter' },
        'my.radio': { radioManager: 'talos.RadioManager' },
        'my.recordings': { recordingManager: 'talos.RecordingManager' },
        'ig.env': {}, 'ig.result': {}, 'talos.aircraft': {}, 'talos.control': {}, 'local.contacts': {},
    });
    // The weather and the time to begin with come from there too.
    assert.deepEqual([fleet.weather.precipitation, fleet.weather.windKt, fleet.weather.seaState], ['rain', 10, 4]);
    assert.ok(Math.abs(fleet.dayTime.unixSeconds - Date.parse('2026-06-21T10:00:30Z') / 1000) < 31);
    assert.equal(heard['my.detonations'].events[0][1], 'munitionDetonation');
    await stop();
});

test('twins cannot share a bus', async () => {
    const folder = mkdtempSync(join(tmpdir(), 'talos-')), file = join(folder, 'twins.yaml');
    writeFileSync(file, readFileSync(join(root, 'config/talos.yaml'), 'utf8').replace('aircraftBus: talos.aircraft', 'aircraftBus: ig.result'));
    try {
        await assert.rejects(startSen(relative(root, file)), /aircraftBus and entityBus have to be different/);
    } finally {
        rmSync(folder, { recursive: true });
    }
});
