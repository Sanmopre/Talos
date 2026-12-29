// What an image generator makes of the positions that arrive: a formation has to look as precise as it is flown.
// A program of its own (tests/guests/watcher.yaml) receives them over the network and dead reckons them the way Iris does.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { sleep, startSen, startTogether, talkTo, withoutGuests } from './harness.js';

const options = { skip: withoutGuests && 'the watcher is not in a release' };
let sen, watcher, fleet, there;
let sights = [];

const tearDown = async () => {
    fleet?.close();
    there?.close();
    await Promise.all([sen?.stop(), watcher?.stop()]);
};
before(() => options.skip || startTogether(async () => {
    [sen, watcher] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/watcher.yaml')]);
    fleet = await sen.connect();
    there = await talkTo(watcher);
    const see = (_, { sight }) => { if (sight?.frame) sights.push(sight); };
    await there.watch('watcher', 'SELECT guests.FormationWatcher FROM local.guests', { events: false, added: see, changed: see });
    const start = { model: 'f16', altitudeFt: 15000, headingDeg: 90, team: 'blue' };
    for (const [name, north] of [['lead', 0], ['wing', -18]])
        assert.ok((await fleet.spawn({ ...start, name, latitudeDeg: 46.5 + north / 111200, longitudeDeg: 11 - (north ? 18 / 76500 : 0) })).accepted);
    assert.ok((await fleet.order('wing', 'joinFormation', 'lead', 18, 18, 0)).accepted);
    await fleet.until(() => sights.length > 0 && fleet.aircraft.get('wing')?.mission.phase === 'in position', 30);
}, tearDown));
after(tearDown);

const at = (list, part) => list.toSorted((a, b) => a - b)[Math.floor(part * (list.length - 1))];
async function look(seconds, t) {
    sights = [];
    await sleep(seconds);
    const off = sights.map(s => s.offM), late = sights.map(s => s.lateM);
    // How much the picture of the leader jerks from one frame to the next.
    const jerk = sights.slice(1).filter((s, i) => s.frame === sights[i].frame + 1).map((s, i) => Math.abs(s.lateM - late[i]));
    const seen = { frames: sights.length, middle: at(off, 0.5), most: at(off, 0.95), worst: at(off, 1), jerk: at(jerk, 0.95) };
    seen.apart = [0, 0.5, 1].map(p => at(sights.map(s => s.apartM), p));
    t.diagnostic(JSON.stringify(seen));
    assert.ok(sights.length > 20 * seconds, `${sights.length} frames`);
    return seen;
}
// Usually it is a few centimetres. But the positions arrive one after the other, and a frame that begins in between shows one aircraft a
// cycle behind (docs/bus.md). When positions were sent only now and then, the middle was about a metre.
const kMiddle = 0.4, kMost = 0.8; // m

// How far the wingman is from its place. A position can arrive that was sent after the frame began, and sen does not extrapolate back:
// for that one frame the watcher takes a wrong place for the real one. So the worst tenth does not count.
const astray = () => at(sights.map(s => Math.abs(s.apartM - Math.hypot(18, 18))), 0.9);

test('straight ahead the wingman stands still next to its leader', options, async t => {
    await sleep(15);
    const seen = await look(15, t);
    assert.ok(astray() < 3, 'the wingman is in its place');
    assert.ok(seen.middle < kMiddle && seen.most < kMost, JSON.stringify(seen));
});

test('in a turn as well', options, async t => {
    assert.ok((await fleet.order('lead', 'flyHeading', 270, 'right')).accepted);
    const seen = await look(25, t);
    assert.ok(astray() < 8, 'the wingman stays in its place');
    assert.ok(seen.middle < kMiddle && seen.most < kMost, JSON.stringify(seen));
});
