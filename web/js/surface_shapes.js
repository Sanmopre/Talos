// Ships and ground vehicles as the page shows them: simple shapes made here, in the colour of their force, with a turret that turns.
// Metres; x to the right, y up from the water or the ground, z to the stern.
import { BufferAttribute, BufferGeometry, DoubleSide, Group, Mesh, MeshLambertMaterial } from '../vendor/three.js';

const TEAM = { blue: 0x3f8fe8, red: 0xe5533f, neutral: 0xe0b64a };
const CIVIL = 0xd8dde0; // civilian ships are paler, so that ours stand out

// Collects flat faces. `shade` makes some parts lighter or darker than the rest.
class Builder {
    points = [];
    shades = [];

    face(corners, shade) {
        for (let i = 2; i < corners.length; ++i) {
            this.points.push(...corners[0], ...corners[i - 1], ...corners[i]);
            this.shades.push(shade, shade, shade);
        }
    }

    // Between two outlines with as many points: [[x, y, z], ...], and closes both ends.
    loft(a, b, shade = 1, top = shade) {
        a.forEach((p, i) => this.face([p, a[(i + 1) % a.length], b[(i + 1) % b.length], b[i]], shade));
        this.face([...a].reverse(), shade);
        this.face(b, top);
    }

    // Stands at y, w wide, h high and l long, with its middle at x and z. narrow: how much smaller the top is.
    box(x, y, z, w, h, l, shade = 1, narrow = 0) {
        const at = (y, k) => [[-w, -l], [w, -l], [w, l], [-w, l]].map(([a, b]) => [x + (a / 2) * k, y, z + (b / 2) * k]);
        this.loft(at(y, 1), at(y + h, 1 - narrow), shade);
        return this;
    }

    // A round post, or with `along` a wheel ('x') or a gun ('z') of this length.
    round(x, y, z, r, length, along = 'y', shade = 1, sides = 12) {
        const ring = t => Array.from({ length: sides }, (_, i) => {
            const u = r * Math.cos((2 * Math.PI * i) / sides), v = r * Math.sin((2 * Math.PI * i) / sides);
            return along === 'y' ? [x + u, y + t, z + v] : along === 'x' ? [x + t, y + u, z + v] : [x + u, y + v, z + t];
        });
        this.loft(ring(along === 'x' ? -length / 2 : 0), ring(along === 'x' ? length / 2 : length), shade);
        return this;
    }

    geometry() {
        const geometry = new BufferGeometry();
        geometry.setAttribute('position', new BufferAttribute(new Float32Array(this.points), 3));
        geometry.setAttribute('color', new BufferAttribute(new Float32Array(this.shades.flatMap(s => [s, s, s])), 3));
        geometry.computeVertexNormals();
        return geometry;
    }
}

// A hull l long and b wide, from `deep` below the water to `high` above it. The bow flares out and is a little higher; full: how far aft it is pointed.
function hull(build, l, b, deep, high, { full = 0.28, stern = 0.85, shade = 0.75, deck = 0.9 } = {}) {
    const half = [[0, -0.5], [0.45, -0.5 + full * 0.4], [0.85, -0.5 + full * 0.75], [1, -0.5 + full * 1.2], [1, 0.3], [stern, 0.5]];
    const line = (y, wide, long, sheer) => [...half, ...half.slice(1).reverse().map(([x, z]) => [-x, z])].map(([x, z]) => [(x * b * wide) / 2, y + (z < -0.2 ? sheer * high * ((-0.2 - z) / 0.3) : 0), z * l * long]);
    build.loft(line(-deep, 0.55, 0.86, 0), line(0, 0.93, 0.94, 0), 0.45);
    build.loft(line(0, 0.93, 0.94, 0), line(high, 1, 1, 0.3), shade, deck);
}

const SHIPS = {
    frigate(m, l, b) {
        const h = 6.5;
        hull(m, l, b, 4.5, h, { full: 0.42, shade: 0.85 });
        m.box(0, h, -l * 0.12, b * 0.92, 5, l * 0.2, 1, 0.1).box(0, h + 5, -l * 0.13, b * 0.7, 7, l * 0.1, 0.95, 0.25).box(0, h + 12, -l * 0.13, b * 0.3, 8, 5, 0.9, 0.5);
        m.box(0, h, l * 0.1, b * 0.6, 7, l * 0.1, 0.9, 0.25).box(0, h, l * 0.24, b * 0.85, 6, l * 0.14, 1, 0.08); // funnel and hangar
        m.round(0, h + 7, l * 0.02, 0.6, 14, 'y', 0.8, 6);
        return { gun: [0, h, -l * 0.33, 2.4, 6.5], radar: [0, h + 21, l * 0.02, 5] };
    },
    patrol(m, l, b) {
        const h = 4;
        hull(m, l, b, 3, h, { full: 0.4, shade: 0.85 });
        m.box(0, h, -l * 0.04, b * 0.8, 4, l * 0.26, 1, 0.08).box(0, h + 4, -l * 0.08, b * 0.7, 3, l * 0.12, 0.95, 0.12).box(0, h + 4, l * 0.06, b * 0.35, 4, 4, 0.8, 0.2);
        m.round(0, h + 7, -l * 0.06, 0.35, 8, 'y', 0.8, 6);
        return { gun: [0, h, -l * 0.3, 1.6, 4], radar: [0, h + 13, -l * 0.06, 3] };
    },
    container(m, l, b) {
        const h = 9;
        hull(m, l, b, 8, h, { full: 0.25, shade: 0.6 });
        for (let i = 0; i < 9; ++i) {
            const z = -l * 0.36 + i * l * 0.082;
            if (i === 7) m.box(0, h, z, b * 0.9, 28, l * 0.045, 1.05); // the bridge
            else for (let k = 0; k < 4; ++k) m.box(-b * 0.36 + k * b * 0.24, h, z, b * 0.235, 9 + 2.6 * ((i * 7 + k * 5) % 5), l * 0.07, 0.62 + 0.12 * ((i * 3 + k) % 4));
        }
        m.box(0, h, l * 0.36, b * 0.3, 20, l * 0.03, 0.8);
        return { radar: [0, h + 30, -l * 0.36 + 7 * l * 0.082, 5] };
    },
    cargo(m, l, b) {
        const h = 3.8;
        hull(m, l, b, 6, h, { full: 0.26, shade: 0.6 });
        m.box(0, h, -l * 0.08, b * 0.75, 2, l * 0.5, 0.8).box(0, h, l * 0.38, b * 0.85, 12, l * 0.11, 1.05).box(0, h + 12, l * 0.4, b * 0.25, 5, l * 0.04, 0.7);
        for (const z of [-0.2, 0.06]) m.round(b * 0.25, h, l * z, 0.8, 13, 'y', 0.95, 8).round(b * 0.25, h + 11, l * z, 0.5, l * 0.18, 'z', 0.95, 6);
        return { radar: [0, h + 14, l * 0.36, 3] };
    },
    tanker(m, l, b) {
        const h = 7;
        hull(m, l, b, 14, h, { full: 0.18, shade: 0.5, deck: 0.7 });
        m.box(0, h, -l * 0.06, 2.5, 1.8, l * 0.66, 0.95).box(0, h, -l * 0.02, b * 0.8, 1.6, 4, 0.95);
        m.box(0, h, l * 0.4, b * 0.75, 20, l * 0.07, 1.05).box(0, h + 17, l * 0.385, b, 3, 5, 1.05).box(0, h, l * 0.46, b * 0.25, 22, l * 0.03, 0.7);
        for (const x of [-1, 1]) m.round(x * 4, h, -l * 0.02, 0.8, 14, 'y', 0.9, 8);
        return { radar: [0, h + 24, l * 0.38, 5] };
    },
    ferry(m, l, b) {
        const h = 8;
        hull(m, l, b, 6, h, { full: 0.32, stern: 1, shade: 0.7 });
        m.box(0, h, l * 0.04, b * 0.97, 9, l * 0.8, 1.05, 0.02).box(0, h + 9, l * 0.02, b * 0.85, 6, l * 0.66, 1, 0.04).box(0, h + 15, -l * 0.26, b, 3, l * 0.07, 1.05);
        m.box(0, h + 15, l * 0.2, b * 0.3, 9, l * 0.08, 0.75, 0.2);
        return { radar: [0, h + 21, -l * 0.25, 4] };
    },
    fishing(m, l, b) {
        const h = 1.7;
        hull(m, l, b, 2.6, h, { full: 0.45, shade: 0.7 });
        m.box(0, h, -l * 0.08, b * 0.65, 4.6, l * 0.24, 1.05, 0.06).round(0, h + 4, -l * 0.02, 0.16, 6, 'y', 0.8, 6);
        for (const x of [-1, 1]) m.round(x * b * 0.3, h, l * 0.4, 0.18, 5, 'y', 0.8, 6);
        m.box(0, h + 5, l * 0.4, b * 0.66, 0.35, 0.35, 0.8);
        return { radar: [0, h + 8, -l * 0.02, 1.4] };
    },
    tug(m, l, b) {
        const h = 2;
        hull(m, l, b, 3.4, h, { full: 0.5, shade: 0.55 });
        m.box(0, h, -l * 0.08, b * 0.62, 3.4, l * 0.36, 1.05).box(0, h + 3.4, -l * 0.13, b * 0.5, 3, l * 0.16, 1.05, 0.12);
        for (const x of [-1, 1]) m.round(x * b * 0.22, h + 3.4, l * 0.06, 0.6, 4, 'y', 0.7, 8);
        m.round(0, h + 6, -l * 0.12, 0.15, 6, 'y', 0.8, 6);
        return { radar: [0, h + 9, -l * 0.12, 1.6] };
    },
    yacht(m, l, b) {
        const h = 1.2;
        hull(m, l, b, 0.7, h, { full: 0.6, shade: 1.05 });
        m.box(0, -2.2, 0, 0.25, 1.6, l * 0.16, 0.5).box(0, h, 0, b * 0.5, 0.5, l * 0.35, 0.95, 0.15).round(0, h, -l * 0.08, 0.1, l * 1.35, 'y', 0.8, 6);
        const top = [0, h + l * 1.3, -l * 0.07];
        m.face([top, [0.5, h + 1.1, l * 0.4], [0, h + 1.1, -l * 0.07]], 1.15);
        m.face([[0, h + l * 1.15, -l * 0.09], [-0.4, h + 0.4, -l * 0.1], [0, h + 0.4, -l * 0.48]], 1.1);
        return {};
    },
};

const VEHICLES = {
    tank(m, l, b) {
        for (const x of [-1, 1]) {
            m.box(x * (b / 2 - 0.33), 0.06, 0, 0.62, 0.95, l * 0.94, 0.45, 0.12).box(x * (b / 2 - 0.3), 0.95, 0.1, 0.6, 0.25, l * 0.96, 0.85);
            for (let i = 0; i < 7; ++i) m.round(x * (b / 2 - 0.02), 0.38, -l * 0.34 + (i * l * 0.68) / 6, 0.33, 0.06, 'x', 0.7);
        }
        const w = b / 2 - 0.62, front = -l / 2, back = l / 2;
        m.loft([[-w, 0.45, front + 0.5], [w, 0.45, front + 0.5], [w, 0.45, back], [-w, 0.45, back]], [[-w, 1.25, front + 1.6], [w, 1.25, front + 1.6], [w, 1.35, back], [-w, 1.35, back]], 0.9);
        return { gun: [0, 1.3, -0.3, 1.45, 4.9], tank: true };
    },
    carrier(m, l, b) {
        wheels(m, [-0.32, -0.12, 0.12, 0.32], l, b, 0.55);
        const w = b / 2;
        m.loft([[-w * 0.7, 0.55, -l / 2 + 0.6], [w * 0.7, 0.55, -l / 2 + 0.6], [w * 0.7, 0.55, l / 2 - 0.1], [-w * 0.7, 0.55, l / 2 - 0.1]], [[-w, 1.25, -l / 2], [w, 1.25, -l / 2], [w, 1.25, l / 2], [-w, 1.25, l / 2]], 0.8);
        m.loft([[-w, 1.25, -l / 2], [w, 1.25, -l / 2], [w, 1.25, l / 2], [-w, 1.25, l / 2]], [[-w * 0.68, 1.95, -l / 2 + 1.5], [w * 0.68, 1.95, -l / 2 + 1.5], [w * 0.68, 1.95, l / 2 - 0.3], [-w * 0.68, 1.95, l / 2 - 0.3]], 1);
        return { gun: [0, 1.95, -0.8, 0.55, 1.9] };
    },
    truck(m, l, b) {
        wheels(m, [-0.36, -0.22, 0.2, 0.34], l, b, 0.65);
        m.box(0, 0.8, 0, b * 0.5, 0.35, l * 0.96, 0.5).box(0, 0.75, -l * 0.42, b, 2.05, l * 0.15, 1, 0.08).box(0, 1.2, -l * 0.27, b * 0.9, 1.1, l * 0.12, 0.8);
        m.box(0, 1.25, l * 0.14, b, 0.15, l * 0.66, 0.7);
        for (const x of [-1, 1]) m.box(x * b * 0.48, 1.4, l * 0.14, 0.08, 0.7, l * 0.66, 0.9);
        m.box(0, 1.4, l * 0.14, b * 0.92, 1.4, l * 0.63, 0.75, 0.04);
        return {};
    },
    offroad(m, l, b) {
        wheels(m, [-0.36, 0.36], l, b, 0.46);
        m.box(0, 0.5, 0, b * 0.95, 0.6, l, 0.9).box(0, 1.1, l * 0.1, b * 0.9, 0.7, l * 0.62, 1, 0.12);
        return {};
    },
    car(m, l, b) {
        wheels(m, [-0.3, 0.3], l, b, 0.32);
        m.box(0, 0.25, 0, b, 0.55, l, 0.95, 0.03).box(0, 0.8, l * 0.04, b * 0.9, 0.62, l * 0.55, 0.75, 0.22);
        return {};
    },
};

function wheels(m, places, l, b, r) {
    for (const z of places) for (const x of [-1, 1]) m.round(x * (b / 2 - 0.16), r, z * l, r, 0.32, 'x', 0.35, 14);
}

const SIZES = {
    frigate: [146.7, 18.6], patrol: [68.7, 10.4], container: [294, 32.2], cargo: [119, 18], tanker: [274, 48], ferry: [172, 26.2], fishing: [27, 7.6], tug: [30, 11], yacht: [14.5, 4.4],
    tank: [7.93, 3.66], carrier: [7.65, 2.9], truck: [10.2, 2.44], offroad: [4.6, 2.16], car: [4.5, 1.82],
};
const made = new Map(); // shapes are shared by all who look alike

function shapeOf(shape) {
    if (!made.has(shape)) {
        const m = new Builder(), [l, b] = SIZES[shape], { gun, radar, tank } = (SHIPS[shape] ?? VEHICLES[shape])(m, l, b), its = { body: m.geometry(), l, b };
        if (gun) {
            const [x, y, z, r, long] = gun, turret = new Builder(), barrel = new Builder();
            if (tank) turret.box(0, 0, 0.5, r * 2, 0.8, r * 2.9, 1, 0.12);
            else turret.box(0, 0, 0, r * 1.7, r * 1.2, r * 2, 1, 0.25);
            barrel.round(0, 0, -long - r * 0.8, Math.max(0.07, long * 0.018), long, 'z', 0.8, 8);
            Object.assign(its, { turret: turret.geometry(), barrel: barrel.geometry(), gun: { at: [x, y, z], up: tank ? 0.45 : r * 0.6 } });
        }
        if (radar) Object.assign(its, { radar: new Builder().box(0, 0, 0, radar[3], radar[3] * 0.16, radar[3] * 0.08, 1.1).geometry(), mast: radar });
        made.set(shape, its);
    }
    return made.get(shape);
}

// The same as buildPlane() answers. length, beam: m, if they are known; civil: a civilian ship
export function buildSurface(shape, { team = 'neutral', length, beam, civil = false }) {
    const its = shapeOf(SIZES[shape] ? shape : 'cargo'), group = new Group(), sized = new Group();
    const look = new MeshLambertMaterial({ color: civil ? CIVIL : TEAM[team] ?? TEAM.neutral, side: DoubleSide, vertexColors: true });
    const wide = (beam || its.b) / its.b, long = (length || its.l) / its.l;
    sized.scale.set(wide, Math.min(wide, long), long);
    group.add(sized);
    const put = (geometry, at, to = sized) => {
        const mesh = new Mesh(geometry, look);
        mesh.position.set(...at);
        to.add(mesh);
        return mesh;
    };
    put(its.body, [0, 0, 0]);
    const turret = its.turret && put(its.turret, its.gun.at), barrel = turret && put(its.barrel, [0, its.gun.up, 0], turret), radar = its.radar && put(its.radar, its.mast.slice(0, 3));
    return {
        group,
        length: length || its.l,
        span: beam || its.b,
        nose: -(length || its.l) / 2,
        tail: (length || its.l) / 2,
        update(parts, _, seconds) {
            for (const { part, value } of parts) {
                if (part === 'primaryTurretNumber1' && turret) turret.rotation.y = -value;
                if (part === 'primaryGunNumber1' && barrel) barrel.rotation.x = value;
            }
            if (radar) radar.rotation.y -= 2.4 * seconds;
        },
        detail(pixels) { if (radar) radar.visible = pixels * its.mast[3] > 2; },
        dispose() { look.dispose(); },
    };
}
