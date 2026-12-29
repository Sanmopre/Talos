// Makes these files from the open data of OurAirports:
//   web/data/navigation.json.gz  what the chart shows: airports with their runways and frequencies, and radio beacons
//   web/data/runways.txt         where pilots take off and land when Iris is not there to ask
//   node tools/navdata.js           downloads the newest
//   node tools/navdata.js <folder>  takes the four .csv files that are there
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { gzipSync } from 'node:zlib';

const FROM = 'https://raw.githubusercontent.com/davidmegginson/ourairports-data/main';
const SIZES = { large_airport: 3, medium_airport: 2, small_airport: 1 };
const TALK = { TWR: 'TWR', GND: 'GND', APP: 'APP', ATIS: 'ATIS', 'A/D': 'APP', AFIS: 'AFIS', INFO: 'INFO', CTAF: 'CTAF' };

async function read(name) {
    const file = `${name}.csv`;
    if (process.argv[2]) return rows(readFileSync(join(process.argv[2], file), 'utf8'));
    const answer = await fetch(`${FROM}/${file}`);
    if (!answer.ok) throw new Error(`${file}: ${answer.status}`);
    return rows(await answer.text());
}

// The lines of a CSV file as objects.
function rows(text) {
    const all = [[]];
    for (const [, quoted, plain, end] of text.matchAll(/(?:"((?:[^"]|"")*)"|([^",\r\n]*))(,|\r?\n|$)/g)) {
        all.at(-1).push(quoted?.replaceAll('""', '"') ?? plain);
        if (end !== ',') all.push([]);
    }
    const [head, ...rest] = all.filter(line => line.length > 1);
    return rest.map(line => Object.fromEntries(head.map((key, i) => [key, line[i]])));
}

const number = (text, digits = 0) => (text === '' || !Number.isFinite(Number(text)) ? null : Number(Number(text).toFixed(digits)));
const place = (lat, lon) => (lat === '' || lon === '' ? [] : [number(lat, 5), number(lon, 5)]);
const by = (list, key) => Map.groupBy(list, one => one[key]);

const [airports, runways, talks, beacons] = await Promise.all(['airports', 'runways', 'airport-frequencies', 'navaids'].map(read));
const runwaysOf = by(runways.filter(r => r.closed !== '1' && Number(r.length_ft) > 0 && !/^H/.test(r.le_ident)), 'airport_ident');
const talksOf = by(talks.filter(t => TALK[t.type]), 'airport_ident');

const codeOf = a => a.icao_code || a.gps_code || a.ident;
// Of the small ones only those with a code of ICAO: the rest are meadows and private strips.
const chosen = airports.filter(a => SIZES[a.type] && (SIZES[a.type] > 1 || /^[A-Z]{4}$/.test(a.icao_code)));

const data = {
    // [code, name, latitude, longitude, height in ft, 1 to 3 for its size, runways, frequencies]
    airports: chosen.map(a => [
        codeOf(a), a.name, ...place(a.latitude_deg, a.longitude_deg), number(a.elevation_ft), SIZES[a.type],
        // [name, length in ft, width in ft, latitude and longitude of the one end, and of the other]. The ends only of the larger airports
        (runwaysOf.get(a.ident) ?? []).map(r => {
            const one = place(r.le_latitude_deg, r.le_longitude_deg), other = place(r.he_latitude_deg, r.he_longitude_deg);
            return [[r.le_ident, r.he_ident].filter(Boolean).join('/'), number(r.length_ft), number(r.width_ft), ...(SIZES[a.type] > 1 && one.length && other.length ? [...one, ...other] : [])];
        }),
        // [who, MHz], one of each
        [...by(talksOf.get(a.ident) ?? [], 'type').values()].map(([t]) => [TALK[t.type], number(t.frequency_mhz, 3)]),
    ]),
    // [code, name, type, kHz, latitude, longitude, height in ft]
    beacons: beacons.map(b => [b.ident, b.name, b.type, number(b.frequency_khz), ...place(b.latitude_deg, b.longitude_deg), number(b.elevation_ft)]),
};
const packed = gzipSync(JSON.stringify(data), { level: 9 });
writeFileSync(new URL('../web/data/navigation.json.gz', import.meta.url), packed);

// A line for each airport: its code, that of IATA, its name, and the words that people may call it by; then a line for each of its runways whose both ends are known: its two names, latitude,
// longitude and height in ft of the one end, then of the other, width in ft, how many ft of either end are not for landing, 1 if it is paved.
// Read by flight/src/airports.cpp.
const end = (r, side, height) => [r[`${side}_latitude_deg`], r[`${side}_longitude_deg`]].map(at => number(at, 6)).concat(number(r[`${side}_elevation_ft`]) ?? height);
const plain = text => text.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase().split(/[^a-z0-9]+/).filter(Boolean);
const lines = ['# Airports and their runways, from the public domain data of OurAirports. Made by tools/navdata.js'];
const taken = new Set();
for (const a of chosen) {
    const strips = (runwaysOf.get(a.ident) ?? []).filter(r => r.le_ident && r.he_ident && Number(r.length_ft) >= 700
        && ['le_latitude_deg', 'le_longitude_deg', 'he_latitude_deg', 'he_longitude_deg'].every(key => r[key] !== '' && Number.isFinite(Number(r[key]))));
    if (!strips.length || taken.has(codeOf(a))) continue;
    taken.add(codeOf(a));
    lines.push(['A', codeOf(a), a.iata_code, a.name.replaceAll('|', ' '), [...new Set(plain(`${a.municipality} ${a.name} ${a.keywords}`))].join(' ')].join('|'));
    const height = number(a.elevation_ft) ?? 0;
    for (const r of strips) {
        const paved = /asp|con|bit|pem|tar|pav/i.test(r.surface) && !/unpav/i.test(r.surface);
        lines.push(['R', r.le_ident, r.he_ident, ...end(r, 'le', height), ...end(r, 'he', height), number(r.width_ft) || 98,
            number(r.le_displaced_threshold_ft) ?? 0, number(r.he_displaced_threshold_ft) ?? 0, paved ? 1 : 0].join('|'));
    }
}
const runwayText = `${lines.join('\n')}\n`;
writeFileSync(new URL('../web/data/runways.txt', import.meta.url), runwayText);
console.log(`${taken.size} airports with runways, ${Math.round(runwayText.length / 1024)} KB`);
console.log(`${data.airports.length} airports, ${data.beacons.length} beacons, ${Math.round(packed.length / 1024)} KB`);
