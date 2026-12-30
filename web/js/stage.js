// Lets Cesium draw what is built with three.js: aircraft, trails, smoke, shots. They stand in the same picture as the ground, so mountains hide them.
import { Cesium } from './cesium.js';

const { BlendingState, BoundingSphere, Buffer, BufferUsage, Color, ComponentDatatype, DrawCommand, IndexDatatype, Matrix4, Pass, PrimitiveType, RenderState, ShaderProgram, VertexArray } = Cesium;
const OUTSIDE = -1; // Cesium's Intersect.OUTSIDE
const PLACES = { position: 0, normal: 1, color: 2, size: 3, wire: 4, lane: 5 };

const VERTEX = `
in vec3 position;
#ifdef LIT
in vec3 normal;
out vec3 v_normal;
#endif
#ifdef COLOURS
in vec4 color;
out vec4 v_colour;
#endif
#ifdef DOTS
in float size;
#endif
#ifdef WIRE
in vec3 normal;
in vec4 wire;
uniform vec3 u_offset;
uniform float u_size;
out vec3 v_normal;
out vec3 v_eye;
out vec3 v_edge;
flat out float v_strong;
out float v_long;
out float v_deep;
#endif
#ifdef PLUME
in vec3 normal;
uniform float u_size;
out vec3 v_normal;
out vec3 v_eye;
out float v_long;
#endif
#ifdef TRAIL
in vec2 lane;
out vec2 v_lane;
#endif
void main() {
    gl_Position = czm_modelViewProjection * vec4(position, 1.0);
#ifdef LIT
    v_normal = mat3(czm_model) * normal;
#endif
#ifdef WIRE
    vec4 there = czm_modelView * vec4(position, 1.0);
    v_normal = mat3(czm_modelView) * normal;
    v_eye = -there.xyz;
    v_edge = wire.xyz;
    v_strong = wire.w;
    v_long = (position.z + u_offset.z) / u_size;
    // How far behind the middle of the whole, in lengths of it.
    v_deep = ((czm_modelView * vec4(-u_offset, 1.0)).z - there.z) / (u_size * length(czm_modelView[0].xyz));
#endif
#ifdef PLUME
    v_normal = mat3(czm_modelView) * normal;
    v_eye = -(czm_modelView * vec4(position, 1.0)).xyz;
    v_long = position.z / u_size;
#endif
#ifdef TRAIL
    v_lane = lane;
#endif
#ifdef COLOURS
    v_colour = color;
#endif
#ifdef DOTS
    // At least a few pixels wide, so that they show from far away.
    gl_PointSize = max(4.0, size * 0.5 * czm_viewport.w * czm_projection[1][1] / gl_Position.w);
#endif
}`;

// The sun stands in the north-west at any time of day. All light in linear colours, as three.js has them.
const FRAGMENT = `
uniform vec4 u_colour;
uniform float u_heat;
#ifdef LIT
in vec3 v_normal;
uniform vec3 u_up;
uniform vec3 u_sun;
#endif
#ifdef COLOURS
in vec4 v_colour;
#endif
#ifdef WIRE
in vec3 v_normal;
in vec3 v_eye;
in vec3 v_edge;
flat in float v_strong;
in float v_long;
in float v_deep;
uniform float u_time;
// Lines of light with a soft glow, a thin skin that shines at its rim, and a pulse that runs from the nose to the tail.
vec4 hologram(vec3 colour) {
    vec3 slope = max(fwidth(v_edge), vec3(1e-6)), away = v_edge / slope / czm_pixelRatio; // px to each edge
    vec3 strong = mod(floor(v_strong / vec3(1.0, 3.0, 9.0) + 0.01), 3.0) * vec3(0.5);
    strong *= mix(vec3(0.8), vec3(1.0), step(0.75, strong)) * smoothstep(0.7, 5.0, 1.0 / slope); // the faint ones are less than half as strong, and where the net gets too dense it fades
    vec3 thin = (1.0 - smoothstep(0.35, 1.25, away)) * strong, soft = exp(-away * 0.55) * strong;
    float line = max(thin.x, max(thin.y, thin.z)), glow = max(soft.x, max(soft.y, soft.z));
    float rim = 1.0 - abs(dot(normalize(v_normal), normalize(v_eye)));
    float near = clamp(0.75 - 0.9 * v_deep, 0.3, 1.0), pulse = u_time < 0.0 ? 0.0 : exp(-abs(v_long - (fract(u_time / 4.0) * 2.4 - 1.2)) * 28.0);
    float scan = 0.88 + 0.12 * sin(gl_FragCoord.y / czm_pixelRatio * 2.1);
    float alpha = (0.9 * line + 0.3 * glow) * near + (0.08 + 0.55 * rim * rim * rim) * scan + pulse * (0.22 + 0.5 * line);
    return vec4(mix(colour, vec3(1.0), 0.45 * line * near + 0.5 * pulse), min(alpha, 1.0));
}
#endif
#ifdef PLUME
in vec3 v_normal;
in vec3 v_eye;
in float v_long;
uniform float u_time;
uniform float u_core;
// An afterburner of light: a white core in a glow of its colour, with bright knots that stand behind the nozzle and rings that run away from it.
vec4 plume(vec3 colour) {
    float thick = abs(dot(normalize(v_normal), normalize(v_eye))), fade = pow(clamp(1.0 - v_long, 0.0, 1.0), 1.4);
    float knots = pow(0.5 + 0.5 * cos(v_long * 31.4), 3.0), rings = pow(0.5 + 0.5 * cos((v_long * 9.0 - max(u_time, 0.0) * 2.5) * 6.2832), 10.0);
    float alpha = u_core > 0.5 ? fade * sqrt(thick) * (0.7 + 0.3 * knots) : fade * (0.18 + 0.4 * thick * thick + 0.6 * rings);
    return vec4(mix(colour, vec3(1.0), u_core > 0.5 ? 0.55 + 0.45 * knots : 0.35 * rings), min(alpha, 1.0));
}
#endif
#ifdef TRAIL
in vec2 v_lane;
uniform float u_time;
// A way of light: two thin rails, eight rungs for each second of flight, and pulses that run back along it.
vec4 trail(vec4 colour) {
    vec2 slope = max(fwidth(v_lane), vec2(1e-6));
    float rail = (1.0 - abs(v_lane.x)) / slope.x / czm_pixelRatio, rung = abs(fract(v_lane.y * 8.0 + 0.5) - 0.5) / slope.y / 8.0 / czm_pixelRatio;
    float narrow = smoothstep(2.0, 8.0, 1.0 / slope.x); // from far away it is one line
    float lines = mix(0.8, max(1.0 - smoothstep(0.6, 1.8, rail), 0.45 * exp(-rail * 0.35)), narrow);
    lines = max(lines, 0.55 * narrow * (1.0 - smoothstep(0.5, 1.5, rung)) * smoothstep(6.0, 20.0, 0.125 / slope.y));
    float pulse = u_time < 0.0 ? 0.0 : pow(fract((v_lane.y + u_time * 6.0) / 6.0), 24.0);
    return vec4(mix(colour.rgb, vec3(1.0), (0.12 + 0.5 * pulse) * lines), colour.a * min(1.0, 0.1 + lines + 0.25 * pulse));
}
#endif
void main() {
    vec4 colour = u_colour;
#ifdef WIRE
    colour = hologram(colour.rgb);
#endif
#ifdef COLOURS
    colour *= v_colour;
#endif
#ifdef PLUME
    colour = plume(colour.rgb);
#endif
#ifdef TRAIL
    colour = trail(colour);
#endif
#ifdef DOTS
    colour.a *= 1.0 - smoothstep(0.06, 0.5, length(gl_PointCoord - 0.5));
#endif
#ifdef LIT
    vec3 n = normalize(gl_FrontFacing ? v_normal : -v_normal);
    vec3 sky = mix(vec3(0.11, 0.13, 0.093), vec3(0.79, 0.87, 0.94), 0.5 + 0.5 * dot(n, u_up));
    float shape = 0.62 + 0.38 * abs(dot(n, u_sun));
    colour.rgb *= 0.7 * (sky + max(0.0, dot(n, u_sun)) * vec3(1.0, 0.89, 0.72));
#endif
#ifdef LIT
    colour.rgb = mix(colour.rgb, vec3(0.36 * shape), u_heat); // in infrared all that is warm shines, whatever its colour
#else
    colour.rgb = mix(colour.rgb, vec3(1.0), 0.8 * u_heat);
#endif
    out_FragColor = vec4(pow(colour.rgb, vec3(1.0 / 2.2)), colour.a);
}`;

export class Stage {
    up = { x: 0, y: 0, z: 1 };  // where the light comes from: towards the sky, and towards the sun
    sun = { x: 0, y: 0, z: 1 };
    heat = 0;                   // 1 draws an infrared picture
    time = -1;                  // s, for the pulse that runs over holograms, or -1 for none
    #root;
    #frame = null;
    #commands = new WeakMap(); // of an object of three.js, for each material that it had
    #arrays = new Map();       // of a geometry: { array, buffers: { name: { buffer, version } } }

    constructor(root) {
        this.#root = root;
    }

    // The earth.js frame that everything is placed in.
    set frame(frame) {
        this.#frame = Matrix4.fromArray(frame.matrix.elements);
    }

    // Cesium asks for this in each picture.
    update(state) {
        if (!this.#frame || !state.passes.render) return;
        this.#root.updateMatrixWorld();
        this.#root.traverseVisible(object => { if (object.geometry) this.#show(object, state); });
    }

    isDestroyed() { return false; }

    #show(object, { context, commandList, cullingVolume }) {
        const { geometry, material } = object, { index, drawRange, attributes } = geometry;
        const count = Math.min(drawRange.count, (index ?? attributes.position)?.count ?? 0);
        if (!count) return;
        Matrix4.multiplyTransformation(this.#frame, Matrix4.fromArray(object.matrixWorld.elements, 0, scratch), place);
        if (object.frustumCulled) {
            // What is out of sight costs nothing.
            if (!geometry.boundingSphere) geometry.computeBoundingSphere();
            const { center, radius } = geometry.boundingSphere;
            Matrix4.multiplyByPoint(place, center, sphere.center);
            sphere.radius = radius * object.matrixWorld.getMaxScaleOnAxis();
            if (cullingVolume.computeVisibility(sphere) === OUTSIDE) return;
        }
        let known = this.#commands.get(object);
        if (!known) this.#commands.set(object, (known = new WeakMap()));
        let command = known.get(material);
        if (!command) known.set(material, (command = this.#command(object, context)));
        const array = this.#array(geometry, context);
        if (command.vertexArray !== array) command.vertexArray = array;
        if (command.count !== count) command.count = count;
        Matrix4.clone(place, command.modelMatrix);
        // Cesium sorts what is transparent by its distance. Trails and the like reach from here to there.
        Matrix4.getTranslation(command.modelMatrix, command.boundingVolume.center);
        command.boundingVolume.radius = object.frustumCulled ? 30 * object.matrixWorld.getMaxScaleOnAxis() : 2e6;
        commandList.push(command);
    }

    #command(object, context) {
        const { material } = object, { transparent, vertexColors, isMeshLambertMaterial: lit, isPointsMaterial: dots, userData: { wire, plume, trail } } = material;
        const defines = `${lit ? '#define LIT\n' : ''}${vertexColors ? '#define COLOURS\n' : ''}${dots ? '#define DOTS\n' : ''}${wire ? '#define WIRE\n' : ''}${plume ? '#define PLUME\n' : ''}${trail ? '#define TRAIL\n' : ''}`;
        const colour = new Color();
        const u_colour = () => { const { color: { r, g, b }, opacity } = material; return Object.assign(colour, { red: r, green: g, blue: b, alpha: opacity }); };
        const uniformMap = { u_colour, u_up: () => this.up, u_sun: () => this.sun, u_heat: () => this.heat };
        if (wire) Object.assign(uniformMap, { u_offset: () => object.position, u_size: () => wire.length, u_time: () => this.time });
        if (plume) Object.assign(uniformMap, { u_size: () => plume.length, u_core: () => (plume.core ? 1 : 0), u_time: () => this.time });
        if (trail) uniformMap.u_time = () => this.time;
        return new DrawCommand({
            owner: this, cull: false, modelMatrix: new Matrix4(), boundingVolume: new BoundingSphere(), uniformMap,
            primitiveType: object.isPoints ? PrimitiveType.POINTS : object.isLineSegments ? PrimitiveType.LINES : object.isLine ? PrimitiveType.LINE_STRIP : PrimitiveType.TRIANGLES,
            shaderProgram: ShaderProgram.fromCache({ context, vertexShaderSource: defines + VERTEX, fragmentShaderSource: defines + FRAGMENT, attributeLocations: PLACES }),
            renderState: RenderState.fromCache({ depthTest: { enabled: true }, depthMask: material.depthWrite && !transparent, blending: transparent ? BlendingState.ALPHA_BLEND : undefined }),
            pass: transparent ? Pass.TRANSLUCENT : Pass.OPAQUE,
        });
    }

    #array(geometry, context) {
        let known = this.#arrays.get(geometry);
        if (!known) {
            const buffers = {}, { index } = geometry;
            const attributes = Object.keys(PLACES).filter(name => geometry.attributes[name]).map(name => {
                const { array, itemSize, usage, version } = geometry.attributes[name];
                const buffer = Buffer.createVertexBuffer({ context, typedArray: array, usage: usage === 35048 ? BufferUsage.DYNAMIC_DRAW : BufferUsage.STATIC_DRAW });
                buffers[name] = { buffer, version };
                return { index: PLACES[name], vertexBuffer: buffer, componentsPerAttribute: itemSize, componentDatatype: ComponentDatatype.FLOAT };
            });
            const indexBuffer = index && Buffer.createIndexBuffer({
                context, typedArray: index.array, usage: BufferUsage.STATIC_DRAW, indexDatatype: index.array.BYTES_PER_ELEMENT === 4 ? IndexDatatype.UNSIGNED_INT : IndexDatatype.UNSIGNED_SHORT,
            });
            known = { array: new VertexArray({ context, attributes, indexBuffer: indexBuffer ?? undefined }), buffers };
            this.#arrays.set(geometry, known);
            geometry.addEventListener('dispose', () => {
                this.#arrays.get(geometry)?.array.destroy();
                this.#arrays.delete(geometry);
            });
        }
        for (const [name, was] of Object.entries(known.buffers)) {
            const { array, itemSize, version } = geometry.attributes[name];
            if (version === was.version) continue;
            was.version = version;
            // Only as many corners as are in use, where the geometry says so.
            was.buffer.copyFromArrayView(geometry.userData.used === undefined ? array : array.subarray(0, geometry.userData.used * itemSize));
        }
        return known.array;
    }
}

const scratch = new Matrix4(), place = new Matrix4(), sphere = new BoundingSphere();
