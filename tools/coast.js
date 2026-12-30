// Makes models/coast.txt, by which ships know where the land is, from Natural Earth (public domain) as npm's world-atlas packs it:
//   npm pack world-atlas@2.0.2 && tar xzf world-atlas-2.0.2.tgz && node tools/coast.js package/land-10m.json
import { readFileSync, writeFileSync } from 'node:fs';

const UNIT = 1000;        // steps in a degree: about 100 m
const TOLERANCE = 0.0025; // degrees that the line may be off
const SMALLEST = 0.01;    // degrees: islands below that are left out

const { arcs, transform: { scale, translate }, objects } = JSON.parse(readFileSync(process.argv[2], 'utf8'));
const lines = arcs.map(arc => {
    let x = 0, y = 0;
    return arc.map(([dx, dy]) => [(x += dx) * scale[0] + translate[0], (y += dy) * scale[1] + translate[1]]);
});
const ringOf = ids => ids.flatMap((id, i) => (id < 0 ? [...lines[~id]].reverse() : lines[id]).slice(i ? 1 : 0));

// Leaves out the points that a straight line does without (Douglas and Peucker).
function simpler(points) {
    const keep = new Uint8Array(points.length), open = [[0, points.length - 1]];
    keep[0] = keep[points.length - 1] = 1;
    while (open.length) {
        const [a, b] = open.pop(), [ax, ay] = points[a], [bx, by] = points[b], long = Math.hypot(bx - ax, by - ay);
        let most = 0, which = 0;
        for (let i = a + 1; i < b; ++i) {
            const [x, y] = points[i];
            const off = long > 1e-9 ? Math.abs((bx - ax) * (ay - y) - (ax - x) * (by - ay)) / long : Math.hypot(x - ax, y - ay);
            if (off > most) [most, which] = [off, i];
        }
        if (most <= TOLERANCE) continue;
        keep[which] = 1;
        open.push([a, which], [which, b]);
    }
    return points.filter((_, i) => keep[i]);
}

const rings = objects.land.geometries.flatMap(g => (g.type === 'Polygon' ? [g.arcs] : g.arcs)).flat().map(ringOf);
const out = ['# The coasts of the world, from the public domain data of Natural Earth (1:10 million). Made by tools/coast.js',
    `# One line for each: 1/${UNIT} degree, longitude and latitude in turn, each as the difference to the one before.`];
let count = 0;
for (const ring of rings) {
    const xs = ring.map(p => p[0]), ys = ring.map(p => p[1]), span = list => list.reduce((m, v) => Math.max(m, v), -999) - list.reduce((m, v) => Math.min(m, v), 999);
    if (Math.max(span(xs), span(ys)) < SMALLEST) continue;
    let x = 0, y = 0;
    const steps = [];
    for (const [lon, lat] of simpler(ring)) {
        const [a, b] = [Math.round(lon * UNIT), Math.round(lat * UNIT)];
        if (steps.length && a === x && b === y) continue;
        steps.push(a - x, b - y);
        [x, y] = [a, b];
    }
    if (steps.length < 8) continue;
    count += steps.length / 2;
    out.push(steps.join(' '));
}
writeFileSync(new URL('../models/coast.txt', import.meta.url), `${out.join('\n')}\n`);
console.log(`${out.length - 2} coasts with ${count} points`);
