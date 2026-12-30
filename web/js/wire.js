// The 3D models as lines of light: each corner of a triangle learns how far it is from the edges, and which of them are to be seen.
// The shader in stage.js draws them, so that they are equally thin from near and far.
import { BufferAttribute, BufferGeometry } from '../vendor/three.js';

const FLAT = Math.cos((3 * Math.PI) / 180), BENT = Math.cos((24 * Math.PI) / 180); // between them an edge is there, but faint
const ready = new WeakMap();

// The same triangles with an attribute `wire`: 1 at the corner opposite of each of the three edges, and how strong these are, 0 to 2 each,
// as one number to the base of 3. Made once for each geometry, and gone with it.
export function wiredOf(geometry) {
    let wired = ready.get(geometry);
    if (!wired) {
        ready.set(geometry, (wired = wire(geometry)));
        geometry.addEventListener('dispose', () => { wired.dispose(); ready.delete(geometry); });
    }
    return wired;
}

export function wire({ index, attributes: { position: { array: p }, normal: { array: n } } }) {
    const places = new Map(), corners = index?.array ?? Array.from({ length: p.length / 3 }, (_, i) => i), id = new Uint32Array(p.length / 3);
    for (let i = 0; i < id.length; ++i) {
        const key = `${Math.round(p[3 * i] * 500)},${Math.round(p[3 * i + 1] * 500)},${Math.round(p[3 * i + 2] * 500)}`;
        if (!places.has(key)) places.set(key, places.size);
        id[i] = places.get(key);
    }
    const edges = new Map(), seen = new Set(), faces = [], many = places.size;
    for (let i = 0; i < corners.length; i += 3) {
        const face = [corners[i], corners[i + 1], corners[i + 2]], ids = face.map(c => id[c]), key = [...ids].sort((a, b) => a - b).join();
        // Some files have a face for each side, which would shine twice.
        if (seen.has(key) || ids[0] === ids[1] || ids[1] === ids[2] || ids[2] === ids[0]) continue;
        const way = across(p, face);
        if (!way) continue;
        seen.add(key);
        const mine = [0, 1, 2].map(k => {
            const [a, b] = [ids[(k + 1) % 3], ids[(k + 2) % 3]], name = Math.min(a, b) * many + Math.max(a, b);
            let edge = edges.get(name);
            if (!edge) edges.set(name, (edge = { first: way, count: 0, same: 1 }));
            ++edge.count;
            edge.same = Math.min(edge.same, Math.abs(way[0] * edge.first[0] + way[1] * edge.first[1] + way[2] * edge.first[2]));
            return edge;
        });
        faces.push({ face, mine });
    }
    const places3 = new Float32Array(faces.length * 9), normals = new Float32Array(faces.length * 9), wires = new Float32Array(faces.length * 12);
    faces.forEach(({ face, mine }, f) => {
        const strong = mine.reduce((sum, { count, same }, k) => sum + (count < 2 || same < BENT ? 2 : same < FLAT ? 1 : 0) * 3 ** k, 0);
        face.forEach((c, k) => {
            for (let a = 0; a < 3; ++a) {
                places3[9 * f + 3 * k + a] = p[3 * c + a];
                normals[9 * f + 3 * k + a] = n[3 * c + a];
            }
            wires[12 * f + 4 * k + k] = 1;
            wires[12 * f + 4 * k + 3] = strong;
        });
    });
    const wired = new BufferGeometry();
    for (const [name, array, size] of [['position', places3, 3], ['normal', normals, 3], ['wire', wires, 4]]) wired.setAttribute(name, new BufferAttribute(array, size));
    return wired;
}

// The way a triangle looks, or nothing if it has no surface.
function across(p, [a, b, c]) {
    const u = [0, 1, 2].map(i => p[3 * b + i] - p[3 * a + i]), w = [0, 1, 2].map(i => p[3 * c + i] - p[3 * a + i]);
    const n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]], size = Math.hypot(...n);
    return size > 1e-9 ? n.map(v => v / size) : null;
}
