// Makes simple 3D models of our ships and vehicles for Iris, which has none of its own and shows cubes without them. They are the shapes of the web page,
// with a turret, a gun and a radar that move.
//   node tools/iris-models.js <the modelsPath of Iris>
// It also prints the lines for entity_mappings.yaml of Iris.
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildSurface } from '../web/js/surface_shapes.js';

const [out] = process.argv.slice(2), models = join(dirname(fileURLToPath(import.meta.url)), '..', 'models');
if (!out) throw new Error('where to? node tools/iris-models.js <folder>');

const COLOURS = {
    frigate: [0.45, 0.5, 0.55], patrol: [0.55, 0.6, 0.65], container: [0.25, 0.3, 0.42], cargo: [0.45, 0.2, 0.15], tanker: [0.4, 0.15, 0.1], ferry: [0.75, 0.78, 0.8], fishing: [0.2, 0.35, 0.55],
    tug: [0.7, 0.3, 0.1], yacht: [0.85, 0.85, 0.85], tank: [0.35, 0.36, 0.22], carrier: [0.3, 0.34, 0.2], truck: [0.36, 0.36, 0.24], offroad: [0.5, 0.45, 0.32], car: [0.5, 0.08, 0.08],
};
const PARTS = {
    turret: '{ part: PrimaryTurretNumber1, metric: Azimuth, node: turret, frame: model, axis: [0, 1, 0], scale: -1.0 }',
    gun: '{ part: PrimaryGunNumber1, metric: Elevation, node: gun, frame: parent, axis: [1, 0, 0] }',
    radar: '{ part: PrimaryRadar1, metric: Azimuth, node: radar, frame: model, axis: [0, 1, 0], scale: -1.0 }',
};

// A binary glTF file with everything of a group of three.js, and the names of its nodes.
function glb(top, colour) {
    const chunks = [], bufferViews = [], accessors = [], meshes = [], nodes = [];
    let length = 0;
    const put = (array, box) => {
        const bytes = Buffer.from(new Float32Array(array).buffer);
        chunks.push(bytes);
        bufferViews.push({ buffer: 0, byteOffset: length, byteLength: bytes.length, target: 34962 });
        length += bytes.length;
        return accessors.push({ bufferView: bufferViews.length - 1, componentType: 5126, count: array.length / 3, type: 'VEC3', ...box }) - 1;
    };
    const walk = (object, name) => {
        const children = object.children.map((child, i) => walk(child, object.geometry ? 'gun' : i === 0 ? 'body' : child.children.length ? 'turret' : 'radar'));
        const node = { name, translation: object.position.toArray(), scale: object.scale.toArray(), ...(children.length && { children }) };
        if (object.geometry) {
            const [points, normals, shades] = ['position', 'normal', 'color'].map(key => Array.from(object.geometry.attributes[key].array));
            const edge = pick => [0, 1, 2].map(k => points.filter((_, i) => i % 3 === k).reduce((a, b) => pick(a, b)));
            node.mesh = meshes.push({ primitives: [{ material: 0, attributes: {
                POSITION: put(points, { min: edge(Math.min), max: edge(Math.max) }), NORMAL: put(normals), COLOR_0: put(shades.map(s => Math.min(1, s))),
            } }] }) - 1;
        }
        return nodes.push(node) - 1;
    };
    const scene = [{ nodes: [walk(top, 'model')] }];
    let json = Buffer.from(JSON.stringify({
        asset: { version: '2.0', generator: 'TALOS' }, scene: 0, scenes: scene, nodes, meshes, accessors, bufferViews, buffers: [{ byteLength: length }],
        materials: [{ doubleSided: true, pbrMetallicRoughness: { baseColorFactor: [...colour, 1], metallicFactor: 0.1, roughnessFactor: 0.7 } }],
    }));
    json = Buffer.concat([json, Buffer.alloc((4 - (json.length % 4)) % 4, ' ')]);
    const word = value => { const b = Buffer.alloc(4); b.writeUInt32LE(value); return b; };
    const file = Buffer.concat([Buffer.from('glTF'), word(2), word(28 + json.length + length), word(json.length), Buffer.from('JSON'), json, word(length), Buffer.from('BIN\0'), ...chunks]);
    return { file, names: nodes.map(n => n.name) };
}

console.log('entityMappings:');
for (const folder of ['vessels', 'vehicles']) {
    for (const name of readdirSync(join(models, folder))) {
        const text = readFileSync(join(models, folder, name), 'utf8'), id = `talos_${name.replace('.xml', '')}`, shape = text.match(/shape="(\w+)"/)[1];
        const { file, names } = glb(buildSurface(shape, {}).group.children[0], COLOURS[shape]), parts = Object.keys(PARTS).filter(part => names.includes(part));
        mkdirSync(join(out, id), { recursive: true });
        writeFileSync(join(out, id, `${id}.glb`), file);
        writeFileSync(join(out, id, 'model.yaml'), [
            'irisModel: 1', `description: "A simple ${shape}, made by TALOS"`, `file: ${id}.glb`, 'transform:', '  forward: -Z', '  up: +Y',
            ...(parts.length ? ['articulations:', ...parts.map(part => `  - ${PARTS[part]}`)] : []), '',
        ].join('\n'));
        console.log(`  - disCodeList: ["${text.match(/ dis="([\d.]+)"/)[1].replaceAll('.', ':')}"]\n    model: ${id}`);
    }
}
