// The aircraft as the page shows them: the 3D models of Tacview in one plain colour, that of their force, with propellers, landing gear and flames added.
// Metres; x to the right wing, y up, z to the tail.
import { BufferAttribute, BufferGeometry, ConeGeometry, CylinderGeometry, DoubleSide, Group, Matrix4, Mesh, MeshBasicMaterial, MeshLambertMaterial, Vector3 } from '../vendor/three.js';
import { unseen, versionFor } from './lod.js';
import { piecesOf } from './model.js';
import { SHAPES } from './shapes.js';
import { wiredOf } from './wire.js';

// By the force identifier: friendly, opposing, and all others.
const TEAM = { blue: 0x3f8fe8, red: 0xe5533f, neutral: 0xe0b64a };

// Without a team it is white, such as a missile. The model is there as soon as its file has been read; until then the group is empty.
export function buildPlane(id, team) {
    const s = SHAPES[id] ?? SHAPES.f16, k = s.scale;
    const plane = new Group(), moving = {}, own = [];
    const color = TEAM[team] ?? 0xffffff;
    const looks = {
        body: new MeshLambertMaterial({ color, side: DoubleSide }),
        disc: new MeshBasicMaterial({ color, transparent: true, opacity: 0.22, depthWrite: false, side: DoubleSide }),
        flame: new MeshBasicMaterial({ color: 0xffb25a, transparent: true, opacity: 0.75 }),
        fire: new MeshBasicMaterial({ color: 0xff7a1e, transparent: true, opacity: 0.8, depthWrite: false }),
        wire: new MeshBasicMaterial({ color, transparent: true, depthWrite: false }),
    };
    looks.wire.userData.wire = { length: (s.tail - s.nose) * k };
    // Afterburners of the hologram.
    for (const core of [false, true]) {
        const look = looks[core ? 'core' : 'glow'] = new MeshBasicMaterial({ color, transparent: true, depthWrite: false });
        look.userData.plume = { core, length: 1 };
    }
    let gone = false, model = null, wired = false;
    const added = []; // { mesh, geometry } of what is solid and not in the model
    const dress = (mesh, geometry) => { mesh.geometry = wired ? wiredOf(geometry) : geometry; mesh.material = wired ? looks.wire : looks.body; };
    const surfaces = []; // { mesh, piece, angle }
    const whole = new Mesh(new BufferGeometry(), looks.body); // the solid pieces in one, for when it is small in the window
    whole.visible = false;
    plane.add(whole);
    piecesOf(SHAPES[id] ? id : 'f16').then(pieces => {
        if (gone) return;
        model = pieces;
        for (const piece of pieces) {
            const { disc, move = [], pivot, axis, turn, versions } = piece, surface = { mesh: new Mesh(versions[0].geometry, disc ? looks.disc : looks.body), piece, angle: 0 }, { mesh } = surface;
            surfaces.push(surface);
            mesh.position.copy(pivot);
            plane.add(mesh);
            // One surface can do the work of two, as on the F-16.
            const angles = move.map(() => 0);
            move.forEach((name, i) => (moving[name] ??= []).push(value => {
                angles[i] = value;
                surface.angle = turn * angles.reduce((a, b) => a + b);
                mesh.quaternion.setFromAxisAngle(axis, surface.angle);
            }));
        }
    }, error => console.error(`The 3D model of ${id} is missing.`, error));

    const add = (geometry, material, x = 0, y = 0, z = 0, to = plane) => {
        const mesh = new Mesh(geometry, material);
        mesh.position.set(x, y, z);
        to.add(mesh);
        own.push(geometry);
        if (material === looks.body) added.push({ mesh, geometry });
        return mesh;
    };
    const lying = geometry => geometry.rotateX(-Math.PI / 2); // from along y to along -z
    const both = list => (list ?? []).flatMap(([x, ...rest]) => (x ? [[-x, ...rest], [x, ...rest]] : [[x, ...rest]])).map(p => p.map(v => v * k));

    const leg = (name, [x, y, z, down, wheel]) => {
        const strut = add(new CylinderGeometry(wheel * 0.2, wheel * 0.2, down, 6).translate(0, -down / 2, 0), looks.body, x, y, z);
        add(new CylinderGeometry(wheel, wheel, wheel * 0.6, 14).rotateZ(Math.PI / 2), looks.body, 0, wheel - down, 0, strut);
        strut.visible = false;
        moving[name] = [value => { strut.visible = value > 0.02; strut.scale.y = Math.max(0.05, value); }];
    };
    if (s.gear) {
        const [left, right] = both([s.gear.main]), [nose] = both([s.gear.nose]);
        leg('landingGearLeftMain', left);
        leg('landingGearRightMain', right);
        leg('landingGearNose', nose);
    }

    const flames = both(s.jets).map(([x, y, z, r]) => {
        const flame = add(lying(new ConeGeometry(r * 0.75, r * 8, 12)).rotateY(Math.PI), looks.flame, x, y, z + r * 4);
        const plume = new Group();
        plume.position.set(x, y, z);
        for (const [look, wide, long] of [[looks.glow, 1.05, 20], [looks.core, 0.55, 13]]) {
            const mesh = add(jetOf(wide), look, 0, 0, 0, plume);
            mesh.scale.set(r, r, r * long);
        }
        plane.add(plume);
        flame.visible = plume.visible = false;
        return { flame, plume };
    });
    let burning = false;
    const light = () => { for (const { flame, plume } of flames) { flame.visible = burning && !wired; plume.visible = burning && wired; } };

    // Spinning propellers: blades to be seen when slow, a disc when fast.
    const order = both(s.props).sort((a, b) => a[0] - b[0]).map(([x, y, z, r]) => {
        const prop = new Group();
        prop.position.set(x, y, z);
        const blades = Array.from({ length: s.blades }, (_, i) => slab([[0, 0], [r * 0.12, r * 0.4], [r * 0.08, r], [-r * 0.08, r]].map(([a, b]) => new Vector3(a, b, 0)), 0.04).applyMatrix4(new Matrix4().makeRotationZ((2 * Math.PI * i) / s.blades)));
        add(joined(blades), looks.body, 0, 0, 0, prop);
        add(new CylinderGeometry(r, r, 0.02, 24).rotateX(Math.PI / 2), looks.disc, 0, 0, 0, prop);
        plane.add(prop);
        return prop;
    });

    // A fire for each engine, in the order that the flight model has them: from the left to the right.
    const fires = both(s.engines ?? s.props ?? s.jets).sort((a, b) => a[0] - b[0]).map(([x, y, z, r]) => {
        const size = Math.min(1.3, r * 1.4), fire = new Group();
        fire.position.set(x, y, z + (s.props ? 1.2 * size : 0));
        for (const [thick, long] of [[0.8, 9], [0.45, 5]])
            add(lying(new ConeGeometry(size * thick, size * long, 10)).rotateY(Math.PI).translate(0, 0, size * long * 0.45), thick > 0.5 ? looks.fire : looks.flame, 0, 0, 0, fire);
        fire.name = 'fire';
        fire.visible = false;
        plane.add(fire);
        return fire;
    });

    if (s.hook) {
        const hook = new Group();
        hook.position.set(0, s.hook[0], s.hook[1]);
        add(lying(new CylinderGeometry(0.05, 0.05, 2, 6)), looks.body, 0, 0, 1, hook);
        plane.add(hook);
        moving.tailHook = [value => { hook.rotation.x = value * 0.6; }];
    }

    return {
        group: plane,
        length: (s.tail - s.nose) * k,
        span: s.span * k,
        nose: s.nose * k,
        tail: s.tail * k,
        // parts: list of { part, metric, value } as the aircraft publishes it. troubles: what is broken, the same way
        update(parts, afterburner, seconds, troubles = []) {
            for (const { part, metric, value } of parts) {
                if (metric === 'rotationRate') {
                    const prop = order[Number(part.at(-1)) - 1];
                    if (prop) prop.rotation.z -= value * seconds;
                } else for (const move of moving[part] ?? []) move(value);
            }
            fires.forEach((fire, i) => {
                fire.visible = troubles.some(t => t.burning && t.engine === i + 1);
                fire.scale.set(0.8 + 0.4 * Math.random(), 0.8 + 0.4 * Math.random(), 0.7 + 0.6 * Math.random());
            });
            burning = afterburner;
            light();
            for (const { flame, plume } of flames) {
                flame.scale.z = 0.85 + 0.3 * Math.random();
                plume.scale.z = 0.95 + 0.1 * Math.random();
            }
        },
        // As a hologram of lines, or solid.
        hologram(on) {
            if (on === wired) return;
            wired = on;
            for (const { mesh, geometry } of added) dress(mesh, geometry);
            light();
        },
        // Draws no more of the model than can be seen, with so many pixels of the picture for each of its metres.
        detail(pixels) {
            if (!model) return;
            // A part that has moved belongs into the whole only while nobody can see that it has.
            const still = surfaces.every(({ piece, angle }) => !piece.reach || unseen(2 * piece.reach * Math.abs(Math.sin(angle / 2)), pixels));
            const one = still && versionFor(model.whole, pixels);
            whole.visible = Boolean(one);
            if (one) dress(whole, one.geometry);
            for (const { mesh, piece } of surfaces) {
                mesh.visible = Boolean(piece.disc) || !one;
                if (!mesh.visible) continue;
                const { geometry } = versionFor(piece.versions, pixels);
                if (piece.disc) mesh.geometry = geometry;
                else dress(mesh, geometry);
            }
        },
        // The pieces of the model stay, for the next aircraft of its kind.
        dispose() {
            gone = true;
            for (const geometry of own) geometry.dispose();
            for (const look of Object.values(looks)) look.dispose();
        },
    };
}

// The shape that comes closest to the category of a DIS type for the air: fighters, bombers, transports, trainers, helicopters, civil ones.
const LIKE = {
    1: 'f16', 2: 'a4', 3: 'b737', 4: 'c130', 5: 'c130', 40: 't38', 84: 'c172', 85: 'c172', 86: 'a320', 87: 'a320',
    20: 'helicopter', 21: 'helicopter', 22: 'helicopter', 23: 'helicopter', 24: 'helicopter', 25: 'helicopter',
};
const OTHERS = { groundVehicle: 'tank', amphibiousVehicle: 'amphibious', surfaceVessel: 'ship', submersibleVessel: 'submarine' };

// A platform of another program: { kind, team, entityType }.
export function buildContact({ kind, team, entityType }) {
    return buildPlane(OTHERS[kind] ?? LIKE[entityType.split('.')[3]] ?? 'f16', team);
}

// The skin of a jet from z 0 to 1, open at the front, that gets thinner and swells a little between its knots.
function jetOf(wide) {
    const geometry = new CylinderGeometry(1, 1, 1, 20, 40, true).rotateX(-Math.PI / 2).translate(0, 0, 0.5), { array } = geometry.attributes.position;
    for (let i = 0; i < array.length; i += 3) {
        const z = array[i + 2], r = wide * (1 - Math.min(1, z)) ** 0.7 * (1 - 0.14 * Math.cos(z * 31.4));
        array[i] *= r;
        array[i + 1] *= r;
    }
    geometry.computeVertexNormals();
    return geometry;
}

// Several shapes without an index in one.
function joined(list) {
    const geometry = new BufferGeometry();
    for (const name of ['position', 'normal']) geometry.setAttribute(name, new BufferAttribute(new Float32Array(list.flatMap(g => [...g.attributes[name].array])), 3));
    return geometry;
}

// A plate with these four corners and some thickness.
function slab([a, b, c, d], thickness) {
    const n = b.clone().sub(a).cross(d.clone().sub(a)).normalize().multiplyScalar(thickness / 2);
    const p = [a, b, c, d].flatMap(v => [v.clone().add(n), v.clone().sub(n)]);
    const quad = (i, j, k, l) => [i, j, k, i, k, l];
    const faces = [quad(0, 2, 4, 6), quad(7, 5, 3, 1), quad(0, 1, 3, 2), quad(2, 3, 5, 4), quad(4, 5, 7, 6), quad(6, 7, 1, 0)].flat();
    const geometry = new BufferGeometry();
    geometry.setAttribute('position', new BufferAttribute(new Float32Array(faces.flatMap(i => p[i].toArray())), 3));
    geometry.computeVertexNormals();
    return geometry;
}
