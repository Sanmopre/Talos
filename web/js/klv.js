// What Iris says about each picture of its video: where the camera is and where it looks. It is KLV as drones send it (the UAS
// Datalink Local Set of MISB ST 0601), so this also reads it from other sources.
const KEY = [0x06, 0x0e, 0x2b, 0x34, 0x02, 0x0b, 0x01, 0x01, 0x0e, 0x01, 0x03, 0x01, 0x01, 0x00, 0x00, 0x00];

const text = bytes => new TextDecoder().decode(bytes);
const whole = bytes => bytes.reduce((n, b) => n * 256 + b, 0);
// Integers of any length that stand for a range: from low to high, or from -most to most.
const between = (low, high) => bytes => low + whole(bytes) / (256 ** bytes.length - 1) * (high - low);
const around = most => bytes => {
    const all = 256 ** bytes.length, n = whole(bytes), value = n >= all / 2 ? n - all : n;
    return value === -all / 2 ? null : value / (all / 2 - 1) * most; // the lowest one means that it is out of range
};

const ITEMS = {
    2: ['time', bytes => whole(bytes) / 1000], // ms since 1970
    5: ['platformHeading', between(0, 360)],
    6: ['platformPitch', around(20)],
    7: ['platformRoll', around(50)],
    10: ['platform', text],
    11: ['sensor', text],
    13: ['latitude', around(90)],
    14: ['longitude', around(180)],
    16: ['horizontalFov', between(0, 180)],
    17: ['verticalFov', between(0, 180)],
    18: ['relativeAzimuth', between(0, 360)],
    19: ['relativeElevation', around(180)],
    20: ['relativeRoll', between(0, 360)],
    21: ['slantRange', between(0, 5000000)],
    22: ['targetWidth', between(0, 10000)],
    23: ['centerLatitude', around(90)],
    24: ['centerLongitude', around(180)],
    59: ['callSign', text],
    75: ['height', between(-900, 19000)], // above the ellipsoid, as the next one
    78: ['centerHeight', between(-900, 19000)],
    82: ['cornerLatitude1', around(90)], // upper left, then clockwise
    83: ['cornerLongitude1', around(180)],
    84: ['cornerLatitude2', around(90)],
    85: ['cornerLongitude2', around(180)],
    86: ['cornerLatitude3', around(90)],
    87: ['cornerLongitude3', around(180)],
    88: ['cornerLatitude4', around(90)],
    89: ['cornerLongitude4', around(180)],
    90: ['platformPitch', around(90)],
    91: ['platformRoll', around(90)],
};

// The values of one packet by their names, with the true `heading` and `pitch` of the line of sight. Null if it is damaged or something else.
export function readKlv(bytes) {
    if (bytes.length < 21 || KEY.some((b, i) => bytes[i] !== b)) return null;
    let at = 16;
    const length = () => {
        const first = bytes[at++];
        if (first < 128) return first;
        const n = first & 127;
        at += n;
        return whole(bytes.subarray(at - n, at));
    };
    const end = length() + at;
    if (end > bytes.length || bytes[end - 4] !== 1 || bytes[end - 3] !== 2) return null;
    let sum = 0;
    for (let i = 0; i < end - 2; ++i) sum += i % 2 ? bytes[i] : bytes[i] * 256;
    if ((sum & 0xffff) !== whole(bytes.subarray(end - 2, end))) return null;
    const values = {};
    while (at < end) {
        let tag = bytes[at++];
        if (tag > 127) tag = (tag & 127) * 128 + bytes[at++]; // two bytes are as many as there are
        const n = length();
        if (at + n > end) return null;
        const value = ITEMS[tag]?.[1](bytes.subarray(at, at + n));
        if (value !== undefined && value !== null) values[ITEMS[tag][0]] = value;
        at += n;
    }
    return Object.assign(values, lineOfSight(values));
}

// The angles of the camera are given from its aircraft, whose nose and wings may point anywhere.
function lineOfSight({ platformHeading: heading, platformPitch: pitch, platformRoll: roll, relativeAzimuth: azimuth, relativeElevation: elevation }) {
    if ([heading, pitch, roll, azimuth, elevation].some(v => v === undefined)) return {};
    const [h, p, r, a, e] = [heading, pitch, roll, azimuth, elevation].map(v => v * Math.PI / 180), { sin, cos } = Math;
    // Ahead, to the right and down, turned by roll, pitch and heading into north, east and down.
    const [x, y, z] = [cos(e) * cos(a), cos(e) * sin(a), -sin(e)];
    const right = y * cos(r) - z * sin(r), low = y * sin(r) + z * cos(r);
    const ahead = x * cos(p) + low * sin(p), down = low * cos(p) - x * sin(p);
    const north = ahead * cos(h) - right * sin(h), east = ahead * sin(h) + right * cos(h);
    return { heading: (Math.atan2(east, north) * 180 / Math.PI + 360) % 360, pitch: -Math.asin(Math.max(-1, Math.min(1, down))) * 180 / Math.PI };
}

const place = (latitude, longitude) => `${Math.abs(latitude).toFixed(4)}° ${latitude < 0 ? 'S' : 'N'} ${Math.abs(longitude).toFixed(4)}° ${longitude < 0 ? 'W' : 'E'}`;
const distance = m => m < 1000 ? `${Math.round(m)} m` : `${(m / 1000).toFixed(1)} km`;

// The same in words: [where it looks, where it is, what it sees].
export function describeKlv(v) {
    const said = [];
    if (v.heading !== undefined) {
        const up = Math.round(v.pitch);
        said.push(`Looks ${String(Math.round(v.heading) % 360).padStart(3, '0')}°, ${up ? `${Math.abs(up)}° ${up < 0 ? 'down' : 'up'}` : 'level'}${v.horizontalFov ? `, ${v.horizontalFov.toFixed(v.horizontalFov < 10 ? 1 : 0)}° wide` : ''}`);
    }
    if (v.latitude !== undefined && v.longitude !== undefined) said.push(`From ${place(v.latitude, v.longitude)}${v.height === undefined ? '' : `, ${Math.round(v.height)} m`}`);
    if (v.centerLatitude !== undefined && v.centerLongitude !== undefined) said.push(`At ${place(v.centerLatitude, v.centerLongitude)}${v.slantRange === undefined ? '' : `, ${distance(v.slantRange)} away`}`);
    return said;
}
