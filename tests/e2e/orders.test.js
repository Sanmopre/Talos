// Another program gives orders to our aircraft with NETN-ETR, and hears what becomes of them. Only sen connects the two.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { sleep, startSen, startTogether, talkTo } from './harness.js';

let sen, allies, fleet, ally;
const heard = []; // what TALOS says: [event, ...arguments], with ids in hexadecimal numbers

const hex = v => (Array.isArray(v) && v.length === 16 && v.every(b => Number.isInteger(b)) ? v.map(b => b.toString(16).padStart(2, '0')).join('') : v);
const setUp = async () => {
    [sen, allies] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/ally.yaml')]);
    fleet = await sen.connect();
    ally = await talkTo(allies);
    await ally.watch('ally', 'SELECT guests.Ally FROM local.guests');
    const here = new Set();
    await ally.watch('platforms', 'SELECT rpr.Platform FROM ig.result', { properties: ['callsign'], events: false, added: name => here.add(name) });
    await ally.watch('participants', 'SELECT federation.Participant FROM ig.netn', { added: name => here.add(name), event: (name, event, args) => { if (name === 'talos') heard.push([event, ...args.map(hex)]); } });
    await fleet.until(() => fleet.contacts.get('eagle')?.federate === 'ally' && here.has('talos') && ['viper1', 'viper2', 'mustang', 'herky', 'airbus'].every(n => here.has(n)));
};
const tearDown = async () => {
    fleet?.close();
    ally?.close();
    await Promise.all([sen?.stop(), allies?.stop()]);
    heard.length = 0;
};
before(() => startTogether(setUp, tearDown));
after(tearDown);

const give = (kind, taskee, more = {}) => ally.invoke('ally', 'ally', 'give', {
    kind, taskee, whom: '', value: 0, type: 1, points: [], seconds: 0, interval: 0, concurrent: false, when: '00000000000000.000', ...more,
});
const cancel = (taskee, id = '') => ally.invoke('ally', 'ally', 'cancel', taskee, id);
// What was said about an order, in turn: accepted, executing...
const reports = id => heard.filter(([event, , , , , task]) => event === 'taskStatusReport' && task === id).map(([, , , , , , status, , comment]) => [status, comment]);
const said = id => reports(id).map(([status]) => status.toLowerCase());
const until = async (id, status, seconds = 60) => {
    try {
        await fleet.until(() => said(id).at(-1) === status, seconds);
    } catch {
        assert.fail(`waited in vain for ${status}: ${JSON.stringify(reports(id))}`);
    }
};
const now = name => fleet.aircraft.get(name);
const near = (a, b, most) => assert.ok(Math.abs(a - b) <= most, `${a} instead of ${b}`);
const place = (name, north, east, altitudeM) => {
    const { latitudeDeg, longitudeDeg, altitudeFt } = now(name).instruments;
    return { latitudeDeg: latitudeDeg + north / 111.2, longitudeDeg: longitudeDeg + east / 75.7, altitudeM: altitudeM ?? altitudeFt * 0.3048 };
};

test('orders are flown, and reported from the beginning to the end', async () => {
    const orders = await Promise.all([
        give('TurnToHeading', 'viper1', { value: Math.PI }), give('SetOrderedAltitude', 'viper1', { value: 6400, concurrent: true }),
        give('SetOrderedSpeed', 'viper2', { value: 210 }), give('MoveToLocation', 'mustang', { points: [place('mustang', -4, 0)] }),
        give('Observe', 'herky', { points: [place('herky', -5, -5)], value: 5000 }), give('Wait', 'airbus', { seconds: 8 }),
    ]);
    await Promise.all(orders.slice(0, 4).map(id => until(id, 'completed', 90)));
    await until(orders[5], 'completed');
    for (const i of [0, 1, 2, 3, 5]) assert.deepEqual(said(orders[i]), ['accepted', 'executing', 'completed']);
    assert.deepEqual(said(orders[4]), ['accepted', 'executing']);
    assert.match(now('herky').mission.task, /waypoint \d+ of 14/);
    near(now('viper1').instruments.headingDeg, 180, 4);
    near(now('viper1').instruments.altitudeFt, 6400 / 0.3048, 200);
    // The speed through the air was meant, not what the instrument shows.
    assert.ok(now('viper2').instruments.speedKt < 210 / 0.5144 * 0.85);
});

test('one order after the other, later, and called off', async () => {
    const at = new Date((fleet.dayTime.unixSeconds + 12) * 1000).toISOString().replace(/[-T:Z]/g, '').replace(/^(\d{14})\.(\d{3}).*$/, '$1.$2');
    const began = Date.now();
    const first = await give('Move', 'viper1', { value: 0, seconds: 6 }), second = await give('Move', 'viper1', { value: 1, seconds: 600 });
    const later = await give('SetOrderedAltitude', 'viper2', { value: 6000, when: at });
    await until(first, 'executing', 5);
    await until(second, 'accepted', 5);
    await until(later, 'accepted', 5);
    await until(first, 'completed', 15);
    await until(second, 'executing', 5);
    await until(later, 'executing', 15);
    assert.ok(Date.now() - began > 10000, 'it began too early');
    await cancel('viper1', second);
    await until(second, 'cancelled', 5);
    await cancel('viper2');
    await until(later, 'cancelled', 5);
    // An order from the page takes over.
    const third = await give('Patrol', 'viper1', { points: [place('viper1', 20, 0), place('viper1', 20, 20)], type: 2 });
    await until(third, 'executing', 5);
    assert.ok((await fleet.order('viper1', 'flyHeading', 90, 'shortest')).accepted);
    await until(third, 'cancelled', 5);
    assert.match(reports(third).at(-1)[1], /somebody else/);
});

test('it follows, goes to and fires at others', async () => {
    const follow = await give('FollowEntity', 'viper1', { whom: 'viper2', seconds: 10 }), to = await give('MoveToEntity', 'viper2', { whom: 'eagle' });
    const fire = await give('FireAtEntity', 'mustang', { whom: 'eagle' });
    await until(fire, 'completed', 10);
    await fleet.until(() => [...fleet.shots.values()].some(s => s.missile), 10);
    await until(follow, 'completed', 20);
    await until(to, 'executing', 5);
    assert.equal(now('viper2').mission.leader, 'eagle');
    await cancel('viper2');
});

test('what cannot be done is refused, with a reason', async () => {
    for (const [kind, more, why] of [
        ['EstablishCheckPoint', { points: [place('airbus', 0, 0)] }, /cannot do that/], ['FollowEntity', { whom: 'nobody' }, /nobody here/],
        ['FollowEntity', { whom: 'airbus' }, /itself/], ['Patrol', { points: [place('airbus', 1, 1)] }, /two points/],
        ['SetOrderedAltitude', { value: 90000 }, /./], ['TurnToHeading', { value: 1, when: 'tomorrow' }, /not a date/],
    ]) {
        const id = await give(kind, 'airbus', more);
        await until(id, 'refused', 5);
        assert.match(reports(id).at(-1)[1], why);
    }
    // Nobody answers for those of others.
    const id = await give('TurnToHeading', 'eagle', { value: 1 });
    await sleep(1);
    assert.deepEqual(reports(id), []);
});

test('it says what it can do, where it is, and that it is broken or gone', async () => {
    await ally.invoke('ally', 'ally', 'askCapabilities', 'viper1');
    await fleet.until(() => heard.some(([event]) => event === 'capabilitiesSupported'), 5);
    const names = heard.find(([event]) => event === 'capabilitiesSupported').at(-1);
    for (const name of ['MoveToLocation', 'FireAtEntity', 'TaskStatusReport']) assert.ok(names.includes(name), name);
    await fleet.until(() => new Set(heard.filter(([event]) => event === 'positionStatusReport').map(args => args[5])).size >= 5, 15);
    const order = await give('Move', 'viper1', { value: 0, seconds: 600 });
    await until(order, 'executing', 5);
    assert.ok((await fleet.order('viper1', 'fail', 'engineFire', 0)).accepted);
    await fleet.until(() => heard.some(([event]) => event === 'damageStatusReport'), 30);
    assert.ok((await fleet.remove('viper1')).accepted);
    await until(order, 'error', 5);
    assert.match(reports(order).at(-1)[1], /gone/);
});
