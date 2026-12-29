// Lighter versions of the 3D models for aircraft that are small in the window. No corner moves so far that one could see it.
import { BufferAttribute, BufferGeometry } from '../vendor/three.js';

const FINENESS = [280, 160, 110]; // cells along the length of a model. The last does for aircraft far away in a window that is 1080 pixels high
const UNSEEN = 0.5; // of a pixel, that something may be off

// Gives each piece of a model `versions` to draw, from the exact one to the coarsest, and all of them a `whole`: the same for everything solid
// in one, with its parts at rest. A version is { geometry, error }, with how far a corner is off at most, m. `reach`: how far a moving part
// goes from its hinge, m. The exact versions are there at once, the others as soon as the page has time for them.
export async function addVersions(pieces, time = () => new Promise(resolve => { setTimeout(resolve); })) {
    const solid = pieces.filter(p => !p.disc), length = lengthOf(solid);
    pieces.whole = [];
    for (const piece of pieces) {
        piece.versions = [{ geometry: shared(piece.geometry), error: 0 }];
        piece.reach = piece.axis ? reachOf(piece.geometry, piece.axis) : 0;
    }
    for (const n of FINENESS) {
        await time();
        for (const piece of solid) piece.versions.push(coarser([piece], length / n));
        await time();
        pieces.whole.push(coarser(solid, length / n));
    }
}

// Whether nobody can see that something is off by so many metres, with so many pixels for each metre.
export const unseen = (metres, pixels) => metres * pixels <= UNSEEN;

// The coarsest version that looks the same, or nothing.
export const versionFor = (versions, pixels) => versions.findLast(v => unseen(v.error, pixels));

function lengthOf(pieces) {
    let low = Infinity, high = -Infinity;
    for (const { geometry, pivot } of pieces) {
        const { array } = geometry.attributes.position;
        for (let i = 2; i < array.length; i += 3) [low, high] = [Math.min(low, array[i] + pivot.z), Math.max(high, array[i] + pivot.z)];
    }
    return high - low;
}

function reachOf(geometry, { x, y, z }) {
    const { array } = geometry.attributes.position;
    let most = 0;
    for (let i = 0; i < array.length; i += 3) {
        const [a, b, c] = array.subarray(i, i + 3), along = a * x + b * y + c * z;
        most = Math.max(most, a * a + b * b + c * c - along * along);
    }
    return Math.sqrt(most);
}

function geometryOf(positions, normals, index) {
    const geometry = new BufferGeometry();
    geometry.setAttribute('position', new BufferAttribute(new Float32Array(positions), 3));
    geometry.setAttribute('normal', new BufferAttribute(new Float32Array(normals), 3));
    geometry.setIndex(new BufferAttribute(positions.length / 3 > 65535 ? new Uint32Array(index) : new Uint16Array(index), 1));
    return geometry;
}

// The same picture, but corners that several triangles share are only worked out once.
export function shared({ attributes: { position: { array: p }, normal: { array: n } } }) {
    const known = new Map(), positions = [], normals = [], index = [];
    for (let i = 0; i < p.length; i += 3) {
        const key = `${p[i]} ${p[i + 1]} ${p[i + 2]} ${n[i]} ${n[i + 1]} ${n[i + 2]}`;
        let at = known.get(key);
        if (at === undefined) {
            known.set(key, (at = known.size));
            positions.push(p[i], p[i + 1], p[i + 2]);
            normals.push(n[i], n[i + 1], n[i + 2]);
        }
        index.push(at);
    }
    return geometryOf(positions, normals, index);
}

// All corners in a cell of this size, m, become one in their middle. Of a single piece the corners stay relative to its pivot.
function coarser(pieces, cell) {
    const cells = new Map(), corners = new Map(), of = [], alone = pieces.length === 1; // the keys are numbers, as text would take three times as long
    for (const { geometry: { attributes: { position: { array: p }, normal: { array: n } } }, pivot } of pieces) {
        const [px, py, pz] = alone ? [0, 0, 0] : pivot.toArray();
        for (let i = 0; i < p.length; i += 3) {
            const x = p[i] + px, y = p[i + 1] + py, z = p[i + 2] + pz, key = ((Math.round(x / cell) + 4096) * 8192 + Math.round(y / cell) + 4096) * 8192 + Math.round(z / cell) + 4096;
            let there = cells.get(key);
            if (!there) cells.set(key, (there = { id: cells.size, x: 0, y: 0, z: 0, count: 0 }));
            there.x += x; there.y += y; there.z += z; ++there.count;
            // An edge stays an edge: faces that look elsewhere keep corners of their own there.
            const side = there.id * 125 + (Math.round(n[i] * 1.5) + 2) * 25 + (Math.round(n[i + 1] * 1.5) + 2) * 5 + Math.round(n[i + 2] * 1.5) + 2;
            let corner = corners.get(side);
            if (!corner) corners.set(side, (corner = { id: corners.size, there, x: 0, y: 0, z: 0 }));
            corner.x += n[i]; corner.y += n[i + 1]; corner.z += n[i + 2];
            of.push(corner, x, y, z);
        }
    }
    let error = 0;
    for (const c of cells.values()) { c.x /= c.count; c.y /= c.count; c.z /= c.count; }
    for (let i = 0; i < of.length; i += 4) { const { there } = of[i]; error = Math.max(error, Math.hypot(there.x - of[i + 1], there.y - of[i + 2], there.z - of[i + 3])); }
    const seen = new Set(), index = [], positions = [], normals = [];
    for (let i = 0; i < of.length; i += 12) {
        const face = [of[i], of[i + 4], of[i + 8]], [a, b, c] = face.map(f => f.there.id).sort((k, l) => k - l), key = (a * 131072 + b) * 131072 + c;
        // Without a surface, or there already: both sides of a face look the same.
        if (a === b || b === c || seen.has(key)) continue;
        seen.add(key);
        index.push(face[0].id, face[1].id, face[2].id);
    }
    for (const { there, x, y, z } of corners.values()) {
        const size = Math.hypot(x, y, z) || 1;
        positions.push(there.x, there.y, there.z);
        normals.push(x / size, y / size, z / size);
    }
    return { geometry: geometryOf(positions, normals, index), error };
}
