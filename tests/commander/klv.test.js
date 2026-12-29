// What Iris says about each picture of its video (web/js/klv.js).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { describeKlv, readKlv } from '../../web/js/klv.js';
import { FROM_IRIS } from '../klv.js';

const near = (value, wanted, most) => assert.ok(Math.abs(value - wanted) <= most, `${value} instead of ${wanted}`);

test('a packet of Iris is understood', () => {
    const v = readKlv(FROM_IRIS);
    assert.equal(v.time, 1798561539123.456);
    assert.deepEqual([v.platform, v.callSign, v.sensor], ['f16c', 'viper1', 'IR']);
    near(v.latitude, 37.252, 1e-6);
    near(v.longitude, -6.934, 1e-6);
    near(v.height, 1050, 0.2);
    near(v.horizontalFov, 30, 0.01);
    near(v.slantRange, 2100, 0.01);
    near(v.centerLongitude, -6.9319, 1e-6);
});

test('the true angles have those of the aircraft in them', () => {
    const v = readKlv(FROM_IRIS); // banked by 70°, 5° up, and the camera looks 20° down to the right
    near(v.platformRoll, 70, 0.01);
    near(v.heading, 90, 0.05);
    near(v.pitch, -85, 0.01);
});

test('in words', () => {
    assert.deepEqual(describeKlv(readKlv(FROM_IRIS)), ['Looks 090°, 85° down, 30° wide', 'From 37.2520° N 6.9340° W, 1050 m', 'At 37.2521° N 6.9319° W, 2.1 km away']);
    assert.deepEqual(describeKlv({}), []);
});

test('what is damaged or something else is not', () => {
    for (const at of [3, 16, 40, FROM_IRIS.length - 1]) assert.equal(readKlv(FROM_IRIS.map((b, i) => i === at ? b ^ 1 : b)), null);
    for (let n = 0; n < FROM_IRIS.length; ++n) assert.equal(readKlv(FROM_IRIS.subarray(0, n)), null);
});
