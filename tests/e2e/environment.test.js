// The weather and the time of day on the sen bus, as an image generator gets them: NETN-METOC and ig_interface.CelestialSphere.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { sleep, startSen } from './harness.js';

let sen, fleet;
const seen = new Map(); // name: { type, values }
const value = (name, property) => seen.get(name).values[property];
const secondsOf = time => (typeof time === 'string' ? Date.parse(/Z$|[+-]\d\d:\d\d$/.test(time) ? time : `${time.replace(' ', 'T')}Z`) / 1000 : time / 1e9);
const near = (a, b, most = 0.01) => assert.ok(Math.abs(a - b) <= most, `${a} instead of ${b}`);

before(async () => {
    sen = await startSen();
    fleet = await sen.connect();
    await fleet.sen.watch('environment', 'SELECT * FROM ig.env', {
        added: (name, values, type) => seen.set(name, { type, values: { ...values } }),
        changed: (name, values) => Object.assign(seen.get(name).values, values),
        removed: name => seen.delete(name),
    });
    await fleet.until(() => seen.size >= 9);
});
after(async () => {
    fleet?.close();
    await sen?.stop();
});

test('everything is there from the start, with the weather of the configuration', () => {
    assert.deepEqual(Object.fromEntries([...seen].map(([name, { type }]) => [name, type])), {
        talos_metoc: 'netn.Service', talos_weather: 'netn.Weather', talos_land: 'netn.LandSurface', talos_sea: 'netn.WaterSurface', talos_fog: 'netn.TroposphereLayer',
        talos_clouds_1: 'netn.TroposphereLayer', talos_clouds_2: 'netn.TroposphereLayer', talos_clouds_3: 'netn.TroposphereLayer',
        talos_time: 'ig_interface.CelestialSphere',
    });
    assert.deepEqual(value('talos_weather', 'serviceId'), value('talos_metoc', 'uniqueId'));
    assert.equal(value('talos_metoc', 'uniqueId').length, 16);
    assert.equal(new Set([...seen.values()].filter(o => o.values.uniqueId).map(o => o.values.uniqueId.join())).size, 8, 'every id is its own');
    assert.equal(value('talos_clouds_1', 'cloud').type, 'cumulus');
    assert.equal(value('talos_clouds_2', 'cloud').type, 'noCloud');
    assert.equal(value('talos_sea', 'seaState'), 'slight');
    assert.equal(value('talos_fog', 'haze').type, 'none');
    assert.equal(value('talos_weather', 'visibilityRange'), null);
    assert.deepEqual([value('talos_land', 'snow'), value('talos_land', 'moisture')], [null, null], 'the ground follows the weather');
});

test('the weather goes out in the units of the FOM', async () => {
    const reply = await fleet.setWeather({
        windFromDeg: 270, windKt: 20, precipitation: 'snow', precipitationMmH: 3, visibilityKm: 4, fogTopFt: 1000, fogVisibilityM: 200, seaState: -1,
        clouds: [{ kind: 'stratus', coverPercent: 100, baseFt: 3000, topFt: 5000 }, { kind: 'cirrus', coverPercent: 25, baseFt: 30000, topFt: 31000 }],
    });
    assert.ok(reply.accepted, reply.message);
    // Every object comes on its own, and what the fleet manager says about the weather too.
    await fleet.until(() => value('talos_weather', 'precipitation').type === 'snow' && value('talos_fog', 'haze').type === 'fog'
        && value('talos_clouds_2', 'cloud').type === 'cirrus' && value('talos_sea', 'seaState') !== 'slight' && fleet.weather.clouds.length === 2, 5);
    const wind = value('talos_weather', 'wind');
    near(wind.direction, 270);
    near(wind.horizontalSpeed, 10.289);
    near(value('talos_weather', 'precipitation').intensity, 3);
    near(value('talos_weather', 'visibilityRange'), 4000);
    assert.equal(value('talos_fog', 'haze').type, 'fog');
    near(value('talos_fog', 'visibilityRange'), 200);
    near(value('talos_fog', 'layer').thickness, 304.8, 0.1);
    near(value('talos_clouds_1', 'layer').base, 914.4, 0.1);
    near(value('talos_clouds_1', 'layer').thickness, 609.6, 0.1);
    assert.deepEqual([1, 2, 3].map(i => value(`talos_clouds_${i}`, 'cloud').type), ['stratus', 'cirrus', 'noCloud']);
    assert.equal(value('talos_sea', 'seaState'), 'rough', '20 kt, force 5');
    // Only the wind changes, and the rest stays.
    await fleet.setWeather({ windKt: 0 });
    await fleet.until(() => value('talos_weather', 'wind').horizontalSpeed === 0 && fleet.weather.windKt === 0, 5);
    assert.equal(value('talos_weather', 'precipitation').type, 'snow');
});

test('snow and water on the ground', async () => {
    assert.ok((await fleet.setWeather({ snowDepthCm: 12, ground: 'puddles' })).accepted);
    await fleet.until(() => value('talos_land', 'snow') && value('talos_land', 'moisture') && fleet.weather.ground === 'puddles', 5);
    near(value('talos_land', 'snow').snowDepth ?? value('talos_land', 'snow').depth, 0.12, 0.001);
    assert.equal(value('talos_land', 'moisture'), 'flooded');
    await fleet.setWeather({ snowDepthCm: -1, ground: 'followsWeather' });
    await fleet.until(() => value('talos_land', 'snow') === null && value('talos_land', 'moisture') === null, 5);
});

test('a place has a weather of its own', async () => {
    const storm = { name: 'Storm', latitudeDeg: 47.2, longitudeDeg: 11.3, radiusKm: 20, weather: { windFromDeg: 180, windKt: 45, turbulence: 5, precipitation: 'rain', precipitationMmH: 15, snowDepthCm: 3, clouds: [{ kind: 'cumulus', coverPercent: 95, baseFt: 3000, topFt: 30000 }] } };
    const places = () => [...seen].filter(([name]) => name.startsWith('talos_place_')), of = (type, test = () => true) => places().map(([, o]) => o).filter(o => o.type === type && test(o.values));
    const reply = await fleet.setLocalWeather(storm);
    assert.ok(reply.accepted, reply.message);
    await fleet.until(() => places().length === 5 && fleet.localWeather.length === 1, 5);
    for (const [name, { values }] of places()) {
        const where = JSON.stringify(values.geoReference);
        assert.match(where, /GeodeticCircle/, name);
        assert.match(where, /47\.2/);
        assert.match(where, /20000/);
        assert.ok(JSON.stringify(values).includes('Storm'), JSON.stringify(values));
    }
    const [land] = of('netn.LandSurface');
    near(land.values.wind.horizontalSpeed, 23.15);
    assert.equal(land.values.precipitation.type, 'rain');
    assert.deepEqual(of('netn.TroposphereLayer', v => v.cloud?.type === 'cumulus').length, 1);
    assert.ok(value('talos_weather', 'wind').horizontalSpeed < 20, 'the rest of the world keeps its own');

    // Another weather there changes the same objects; another place makes new ones.
    const names = places().map(([name]) => name).sort();
    await fleet.setLocalWeather({ ...storm, weather: { ...storm.weather, precipitation: 'hail' } });
    await fleet.until(() => of('netn.LandSurface', v => v.precipitation.type === 'hail').length === 1, 5);
    assert.deepEqual(places().map(([name]) => name).sort(), names);
    await fleet.setLocalWeather({ ...storm, radiusKm: 30 });
    await fleet.until(() => places().length === 5 && !places().some(([name]) => names.includes(name)), 5);
    assert.equal(fleet.localWeather.length, 1);

    for (const [change, why] of [[{ name: '' }, /name/], [{ radiusKm: 0 }, /300 km/], [{ radiusKm: 1000 }, /300 km/], [{ latitudeDeg: 95 }, /position/], [{ weather: { snowDepthCm: 80 } }, /snow/]]) {
        const refused = await fleet.setLocalWeather({ ...storm, ...change });
        assert.equal(refused.accepted, false, JSON.stringify(change));
        assert.match(refused.message, why);
    }
    for (let i = 2; i <= 8; ++i) assert.ok((await fleet.setLocalWeather({ ...storm, name: `Storm ${i}` })).accepted);
    assert.match((await fleet.setLocalWeather({ ...storm, name: 'Storm 9' })).message, /8 places/);

    for (const { name } of [...fleet.localWeather]) assert.ok((await fleet.removeLocalWeather(name)).accepted);
    await fleet.until(() => places().length === 0 && fleet.localWeather.length === 0, 5);
    assert.equal((await fleet.removeLocalWeather('Storm')).accepted, false);
});

test('weather that cannot be is refused', async () => {
    const cloud = { kind: 'stratus', coverPercent: 50, baseFt: 3000, topFt: 5000 };
    for (const [change, why] of [
        [{ clouds: [{ ...cloud, topFt: 2000 }] }, /higher top/], [{ clouds: [{ ...cloud, coverPercent: 120 }] }, /percent/], [{ clouds: [cloud, cloud, cloud, cloud] }, /three layers/],
        [{ clouds: [{ ...cloud, kind: 'cirrus' }, { ...cloud, kind: 'cirrus' }] }, /cirrus/], [{ precipitationMmH: 500 }, /mm/], [{ visibilityKm: 0.01 }, /visibility/],
        [{ fogTopFt: -5 }, /fog/], [{ fogVisibilityM: 0 }, /fog/], [{ seaState: 12 }, /sea/],
    ]) {
        const reply = await fleet.setWeather(change);
        assert.equal(reply.accepted, false, JSON.stringify(change));
        assert.match(reply.message, why);
    }
});

test('the time runs, stands still and can be set', async () => {
    const told = () => secondsOf(value('talos_time', 'currentTime'));
    near(told(), Date.now() / 1000, 5);
    const evening = Date.parse('2026-06-21T19:55:00Z') / 1000;
    assert.ok((await fleet.setTime({ unixSeconds: evening, frozen: true })).accepted);
    await fleet.until(() => value('talos_time', 'frozen'), 5);
    near(told(), evening);
    await sleep(1.5);
    near(told(), evening);
    near(fleet.dayTime.unixSeconds, evening);
    assert.ok((await fleet.setTime({ frozen: false })).accepted);
    await sleep(3.2);
    near(told(), evening + 3, 1.3);
    near(fleet.dayTime.unixSeconds, evening + 3.2, 1);
    assert.equal((await fleet.setTime({ unixSeconds: 1e12 })).accepted, false);
    assert.equal((await fleet.setTime({ unixSeconds: -1e10 })).accepted, false);
});
