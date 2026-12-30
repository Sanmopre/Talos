// The sound of the radio between programs.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { fromBase64, fromMuLaw, slower, toBase64, toMuLaw } from '../../web/js/net.js';

test('sound survives the radio', () => {
    const sound = Float32Array.from({ length: 20000 }, (_, i) => 0.7 * Math.sin(i / 5));
    const back = fromMuLaw(fromBase64(toBase64(toMuLaw(sound))));
    assert.equal(back.length, sound.length);
    assert.ok(sound.every((s, i) => Math.abs(s - back[i]) < 0.02));
    // The values that everybody who speaks G.711 has
    assert.deepEqual([...toMuLaw([0, 1, -1, 5])], [0xff, 0x80, 0x00, 0x80]);
});

test('fewer samples a second', () => {
    assert.deepEqual([...slower(Float32Array.from([1, 3, 5, 7, 9, 11]), 16000)], [2, 6, 10]);
    assert.equal(slower(new Float32Array(24000), 24000).length, 8000);
    const same = new Float32Array(8);
    assert.equal(slower(same, 8000), same);
});
