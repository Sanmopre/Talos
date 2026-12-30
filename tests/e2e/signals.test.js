// Transponders (IFF) and radios between TALOS and another program (tests/guests), over the network.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { sleep, startSen, startTogether, talkTo, withoutGuests } from './harness.js';

const skip = withoutGuests && 'the guests are not in a release';
const SECRET = 1764, OTHER = 3051; // blueCode and redCode of config/talos.yaml
let sen, fleet, guests, there;
const transponders = new Map(), radios = new Map(); // of the fleet, as the other program sees them
const signals = [], heard = [];

const keep = map => ({
    added: (name, values) => map.set(name, values),
    changed: (name, values) => Object.assign(map.get(name) ?? {}, values),
    removed: name => map.delete(name),
});
const invoke = (method, ...args) => there.invoke('host', 'host', method, ...args);
const order = (name, ...rest) => fleet.order(name, ...rest);
const contact = name => fleet.contacts.get(name);

async function setUp() {
    [sen, guests] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/guests.yaml')]);
    [fleet, there] = await Promise.all([sen.connect(), talkTo(guests)]);
    await there.watch('host', 'SELECT guests.GuestHost FROM local.guests');
    await there.watch('iff', 'SELECT rpr.NatoIFFTransponder FROM ig.result', keep(transponders));
    await there.watch('radios', 'SELECT rpr.RadioTransmitter FROM ig.result', { ...keep(radios), event: (name, event, [audio]) => signals.push({ name, event, audio }) });
    fleet.addEventListener('radioHeard', ({ detail }) => heard.push(detail));
    await fleet.until(() => fleet.aircraft.size === 5 && fleet.contacts.size === 6 && transponders.size === 5 && radios.size === 6, 30);
}
async function tearDown() {
    fleet?.close();
    there?.close();
    await Promise.all([sen?.stop(), guests?.stop()]);
    transponders.clear();
    radios.clear();
}
before(() => !skip && startTogether(setUp, tearDown));
after(tearDown);

test('others get a transponder for each aircraft, with what its team has', { skip }, async () => {
    for (const [name, a] of fleet.aircraft) {
        const t = transponders.get(`${name}_iff`), blue = a.team === 'blue', military = a.team !== 'neutral';
        assert.equal(t.hostObjectIdentifier, name);
        assert.equal(t.systemType, military ? 'markTransponder' : 'modeSTransponder');
        assert.deepEqual([t.systemIsOn, t.systemMode, t.mode3AIsOn, t.mode4IsOn, t.modeSIsOn], [true, 'normal', true, military, !military]);
        if (military) assert.equal(t.mode4PseudoCrypto, blue ? SECRET : OTHER);
        assert.equal(parseInt(a.transponder.squawk, 8), t.mode3ACode, 'the four digits are a number in base 8');
        assert.ok(Math.abs(t.mode5CAltitude * 100 - a.instruments.altitudeFt) < 300);
    }
    assert.equal(new Set([...transponders.values()].map(t => t.mode3ACode)).size, 5, 'everybody has another code');
});

test('codes, ident and standby', { skip }, async () => {
    const t = transponders.get('viper1_iff');
    assert.deepEqual(await order('viper1', 'squawk', 421), { accepted: true, message: 'squawking 0421' });
    await fleet.until(() => t.mode3ACode === 0o421 && fleet.aircraft.get('viper1').transponder.squawk === 421, 5);
    for (const wrong of [4580, 9000, 10000, 77777]) assert.equal((await order('viper1', 'squawk', wrong)).accepted, false);
    assert.ok((await order('viper1', 'ident')).accepted);
    await fleet.until(() => t.identSquawkFlashOn, 5);
    assert.ok((await order('viper1', 'setTransponder', 'standby')).accepted);
    await fleet.until(() => t.systemMode === 'standby' && !t.mode3AIsOn && !t.mode4IsOn && !t.identSquawkFlashOn, 5);
    assert.equal((await order('viper1', 'ident')).accepted, false);
    assert.ok((await order('viper1', 'setTransponder', 'off')).accepted);
    await fleet.until(() => !t.systemIsOn, 5);
    assert.ok((await order('viper1', 'setTransponder', 'on')).accepted);
    await fleet.until(() => t.systemIsOn && t.mode3AIsOn && t.mode3ACode === 0o421, 5);
});

test('a pilot in trouble squawks 7700, and the old code when all is well', { skip }, async () => {
    const t = transponders.get('viper1_iff');
    assert.ok((await order('viper1', 'fail', 'engineFire', 0)).accepted);
    await fleet.until(() => t.mode3ACode === 0o7700 && t.emergencyOn && t.systemMode === 'emergency', 5);
    assert.ok((await order('viper1', 'repair')).accepted);
    await fleet.until(() => t.mode3ACode === 0o421 && !t.emergencyOn, 5);
});

test('contacts are known by their transponder', { skip }, async () => {
    assert.equal(contact('rafale').transponder.fitted, false);
    assert.equal(contact('rafale').team, 'red', 'as its program tells it');
    await invoke('answer', 'rafale', 0o4521, SECRET);
    await invoke('answer', 'dron', 0o1200, 99);
    await fleet.until(() => contact('rafale').transponder.fitted && contact('dron').transponder.fitted, 5);
    assert.deepEqual(contact('rafale').transponder, { fitted: true, mode: 'on', squawk: 4521, altitudeFt: 21000, ident: false, emergency: false, identity: 'friendly' });
    assert.equal(contact('dron').transponder.identity, 'unknown');
    assert.equal(contact('leopard').transponder.fitted, false);

    assert.ok((await fleet.setTeamsByTransponder(true)).accepted);
    await fleet.until(() => fleet.teamsByTransponder && contact('rafale').team === 'blue' && contact('dron').team === 'neutral' && contact('fragata').team === 'neutral', 5);
    await invoke('answer', 'rafale', 0o7700, OTHER);
    await fleet.until(() => contact('rafale').team === 'neutral' && contact('rafale').transponder.emergency, 5);
    assert.ok((await fleet.setTeamsByTransponder(false)).accepted);
    await fleet.until(() => contact('rafale').team === 'red', 5);
});

test('what a pilot says goes out as sound, in real time', { skip }, async () => {
    const radio = radios.get('viper1_radio');
    assert.deepEqual([radio.hostObjectIdentifier, Number(radio.frequency), radio.transmitterOperationalStatus], ['viper1', 251e6, 'onButNotTransmitting']);
    assert.ok(Math.hypot(...Object.values(radio.worldLocation)) > 6.3e6, 'it is where the aircraft is');
    signals.length = 0;
    const sound = Buffer.from(Array.from({ length: 8000 }, (_, i) => i % 251));
    const from = Date.now();
    assert.ok((await fleet.transmit('viper1', 'one', { sound: sound.subarray(0, 5000).toString('base64'), last: false })).accepted);
    assert.equal((await fleet.transmit('viper1', 'two', { sound: 'AAAA' })).accepted, false, 'one at a time');
    assert.ok((await fleet.transmit('viper1', 'one', { sound: sound.subarray(5000).toString('base64') })).accepted);
    assert.equal((await fleet.transmit('viper1', 'one', { sound: 'AAAA' })).accepted, false, 'another page wants to say the same');
    await fleet.until(() => radio.transmitterOperationalStatus === 'onAndTransmitting', 5);
    await fleet.until(() => radio.transmitterOperationalStatus === 'onButNotTransmitting', 5);
    assert.ok(Date.now() - from > 850, `a second took ${Date.now() - from} ms`);
    assert.ok(signals.every(s => s.name === 'viper1_radio' && s.event === 'encodedAudioRadioSignal' && s.audio.encodingType === 'encoding8BitMuLaw' && s.audio.sampleRate === 8000));
    // Signals are sent like the real ones: one can get lost on the way.
    const arrived = signals.map(s => Buffer.from(s.audio.data));
    assert.ok(Buffer.concat(arrived).length > 7200 && arrived.every(piece => sound.includes(piece)));
    assert.equal(signals[0].audio.dataLength, 8 * signals[0].audio.data.length);
    // Without sound others only see who speaks.
    assert.ok((await fleet.transmit('viper1', 'three', { seconds: 0.5 })).accepted);
    await fleet.until(() => radio.transmitterOperationalStatus === 'onAndTransmitting', 5);
    await fleet.until(() => radio.transmitterOperationalStatus === 'onButNotTransmitting', 5);
    for (const wrong of [['nobody', 'a', { seconds: 1 }], ['viper1', '', { seconds: 1 }], ['viper1', 'b', { seconds: -1 }], ['viper1', 'c', { sound: 'a?b=' }], ['viper1', 'd', { sound: 'A'.repeat(120000) }]])
        assert.equal((await fleet.transmit(...wrong)).accepted, false);
});

test('another program is heard, if it is on our frequency', { skip }, async () => {
    await invoke('speak', 'rafale', 243, 0.5);
    await fleet.until(() => fleet.radioNet.stations.some(s => s.host === 'rafale' && s.speaking), 5);
    assert.deepEqual(fleet.radioNet.stations.map(s => [s.name, s.frequencyMHz, s.heard]), [['rafale_voice', 243, false]]);
    await fleet.until(() => !fleet.radioNet.stations[0].speaking, 5);
    assert.equal(heard.length, 0);

    assert.equal((await fleet.tune(1000)).accepted, false);
    assert.ok((await fleet.tune(243)).accepted);
    await fleet.until(() => fleet.radioNet.stations[0].heard && Number(radios.get('viper2_radio').frequency) === 243e6, 5);
    await invoke('speak', 'rafale', 243, 1);
    await fleet.until(() => heard.at(-1)?.last, 8);
    assert.ok(heard.every(h => h.station === 'rafale_voice'));
    const { sampleRate } = heard[0], bytes = Buffer.concat(heard.map(h => Buffer.from(h.sound, 'base64')));
    assert.equal(sampleRate, 16000);
    assert.ok(Math.abs(bytes.length / sampleRate - 1) < 0.2, `${bytes.length} samples`);
    // The tone goes through zero 880 times a second.
    let turns = 0;
    for (let i = 1; i < bytes.length; ++i) turns += (bytes[i] ^ bytes[i - 1]) >> 7;
    assert.ok(Math.abs(turns / (bytes.length / sampleRate) - 880) < 30, `${turns} turns in ${bytes.length} samples`);
    const loud = Math.max(...bytes.map(b => 127 - (b & 127)));
    assert.ok(loud > 100, 'and it is loud');
    assert.ok((await fleet.tune(251)).accepted);
});

test('who leaves takes both along, and names stay free for them', { skip }, async () => {
    assert.equal((await fleet.spawn({ name: 'viper1_iff', model: 'f16', latitudeDeg: 47, longitudeDeg: 12 })).accepted, false);
    await fleet.remove('mustang');
    await fleet.until(() => !transponders.has('mustang_iff') && !radios.has('mustang_radio'), 5);
    await sleep(0.2);
    assert.deepEqual([...radios.keys()].filter(name => !/^talos_[0-9a-f]{6}_radio$/.test(name)).sort(), ['airbus_radio', 'herky_radio', 'rafale_voice', 'viper1_radio', 'viper2_radio']);
});
