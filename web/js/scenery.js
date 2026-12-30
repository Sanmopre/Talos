// The buildings and the lights that Iris shows: which building is where and how it stands, and how bright the lights of a group or an area are.
// All of it lives in Iris (iris.BuildingManager and iris.IrisControl), so every page sees the same, and it is as new once Iris starts again.
import { distanceBetween } from './fleet.js';

export const STATES = { intact: 'Intact', damaged: 'Damaged', collapsed: 'Collapsed' };
export const LEVELS = { '0.0': 'Off', 0.1: 'Very dim', 0.4: 'Dim', '1.0': 'On' }; // with a point, or 0 and 1 would come first
// Lights that go together, wherever they are: the paths of Iris that belong to each.
export const EVERYWHERE = { city: { title: 'City lights', groups: ['city', 'district'] }, airports: { title: 'Airport lights', groups: ['airport'] }, warning: { title: 'Warning lights', groups: ['obstruction'] } };
const SINCE = 4; // the minor version of the interface of Iris that brought all this
const PATIENCE = 6000; // ms for an answer
const TOGETHER = 700; // ms in which buildings are hit by the same explosion
const NEAR = 3000; // m from the middle of an airport that still belong to it, at least
const done = message => ({ accepted: true, message }), refused = message => ({ accepted: false, message });

// "1_residential" and "4_3_publicServices" as Iris has them from the cadastre
export const useText = use => use.replace(/^[\d_]+/, '').replace(/([a-z])([A-Z])/g, '$1 $2').replaceAll('_', ' ').toLowerCase().trim();
export const buildingText = b => b.name || (useText(b.use) ? `Building, ${useText(b.use)}` : 'Building');

// "31 m high, 9 floors, built in 1926"
export function factsText({ height, levels, yearBuilt, state }) {
    return [`${Math.round(height)} m high`, levels > 0 && `${levels} ${levels === 1 ? 'floor' : 'floors'}`, yearBuilt > 0 && `built in ${yearBuilt}`, state !== 'intact' && state].filter(Boolean).join(', ');
}

// What a part of the lights of an airport is called: "09-27/papi" is "Runway 09/27, papi".
export function partText(path) {
    const [first, ...rest] = path.split('/'), runway = /^\d\d[LRC]?-\d\d[LRC]?$/.test(first) ? `Runway ${first.replace('-', '/')}` : first.replaceAll('_', ' ').replace(/^./, c => c.toUpperCase());
    return [runway, ...rest.map(part => (part === 'papi' ? 'PAPI' : part.replaceAll('_', ' ')))].join(', ');
}

export class Scenery extends EventTarget {
    buildings = null; // { buildingCount, changedBuildings: [{ ref, state }], detonationDamage }, or null without an Iris that knows them
    #sen;
    #control = null;  // the name and the values of iris.IrisControl
    #manager = '';
    #airportManager = '';
    #airports = new Map(); // the code in a group of lights to { code, name, lat, lon, reach }, or null while it is not known
    #known = new Map();    // the buildings that were asked for, by ref
    #hit = new Map();      // what happened to buildings just now: ref to state

    // Sends 'changed', and 'buildings' with { text, level, at } when some of them were hit or repaired.
    constructor(sen) {
        super();
        this.#sen = sen;
    }

    async watch(irisBus) {
        await this.#sen.watch('buildings', `SELECT iris.BuildingManager FROM ${irisBus}`, {
            added: (name, values) => { this.#manager = name; this.#known.clear(); this.buildings = values; this.#tell(); },
            changed: (_, values) => { Object.assign(this.buildings ?? {}, values); this.#tell(); },
            removed: () => { this.#manager = ''; this.buildings = null; this.#tell(); },
            event: (_, event, [ref, state]) => {
                if (event !== 'buildingChanged') return;
                if (!this.#hit.size) setTimeout(() => this.#report(), TOGETHER);
                this.#hit.set(ref, state);
            },
        });
        await this.#sen.watch('irisAirports', `SELECT ig_interface.AirportManager FROM ${irisBus}`, {
            properties: ['airportCount'], events: false,
            added: name => { this.#airportManager = name; this.#findAirports(); },
            removed: () => { this.#airportManager = ''; },
        });
    }

    // What the IrisControl says, or null once it is gone.
    control(name, values) {
        this.#control = values && { name, ...this.#control, ...values };
        if (!values) this.#airports.clear();
        this.#findAirports();
        this.#tell();
    }

    // ---- lights ----

    get canLight() {
        const [major, minor] = (this.#control?.interfaceVersion ?? '').split('.').map(Number);
        return major === 1 && minor >= SINCE;
    }

    // The areas with a brightness of their own: { name, latitude, longitude, radius (m), level }
    get areas() { return this.canLight ? this.#control.lightAreas ?? [] : []; }
    get levels() { return this.canLight ? this.#control.lightGroupLevels ?? [] : []; }
    get groups() { return this.canLight ? this.#control.lightGroups ?? [] : []; }
    // Whether everything shines as usual.
    get allLit() { return !this.areas.length && this.levels.every(({ level }) => level === 1); }

    // The brightness of a group, 0 to 1: the longest path that was set and that it is under counts.
    level(group) {
        const over = this.levels.filter(l => l.group === group || group.startsWith(`${l.group}/`)).sort((a, b) => b.group.length - a.group.length);
        return over[0]?.level ?? 1;
    }

    // Also those below it that were set on their own, or they would stay as they are.
    async setLights(group, level) {
        for (const path of [group, ...this.levels.map(l => l.group).filter(g => g.startsWith(`${group}/`))]) {
            const reply = await this.#light('setLightGroup', path, level);
            if (!reply.accepted) return reply;
        }
        return done(level === 0 ? 'the lights are off' : level === 1 ? 'the lights are on' : 'the lights are dim');
    }

    async setEverywhere(id, level) {
        const replies = [];
        for (const group of EVERYWHERE[id].groups) replies.push(await this.setLights(group, level));
        return replies.find(r => !r.accepted) ?? replies[0];
    }

    // Around a place. One area that is there already around the same place is changed.
    async setArea({ lat, lon }, radius, level) {
        const same = this.areas.find(a => distanceBetween({ lat: a.latitude, lon: a.longitude }, { lat, lon }) < 1);
        let n = 1;
        while (this.areas.some(a => a.name === `talos_${n}`)) ++n;
        const reply = await this.#light('setLightArea', { name: same?.name ?? `talos_${n}`, latitude: lat, longitude: lon, radius, level });
        return reply.accepted ? done(level === 0 ? 'a blackout' : 'the lights have changed') : reply;
    }

    areasAt(place) {
        return this.areas.filter(a => distanceBetween({ lat: a.latitude, lon: a.longitude }, place) <= a.radius);
    }

    removeArea(name) { return this.#light('removeLightArea', name); }

    // All lights as they usually are.
    async resetLights() {
        for (const { name } of [...this.areas]) await this.removeArea(name);
        const reply = await this.#light('resetLightGroups');
        return reply.accepted ? done('all lights are on again') : reply;
    }

    // The airports whose lights Iris has loaded, as far as it told their names: { code, group, name, lat, lon, reach, parts: [{ group, title }] }
    get airports() {
        const all = new Map();
        for (const group of this.groups) {
            const [kind, code, ...rest] = group.split('/');
            if (kind !== 'airport' || !code) continue;
            if (!all.has(code)) all.set(code, { code, group: `airport/${code}`, name: code, ...this.#airports.get(code), parts: new Map() });
            // Its runways and the like, and what guides aircraft down to each.
            const { parts } = all.get(code);
            for (const part of [rest[0], ...(rest[1] === 'papi' ? [`${rest[0]}/papi`] : [])]) if (part) parts.set(part, { group: `airport/${code}/${part}`, title: partText(part) });
        }
        return [...all.values()].map(a => ({ ...a, parts: [...a.parts.values()] }));
    }

    airportAt(place) {
        const away = a => distanceBetween(a, place);
        return this.airports.filter(a => a.lat !== undefined && away(a) <= a.reach).sort((a, b) => away(a) - away(b))[0] ?? null;
    }

    async #light(method, ...args) {
        if (!this.canLight) return refused(this.#control ? 'this Iris cannot switch lights yet' : 'Iris is not here');
        return this.#ask('iris', this.#control.name, method, ...args);
    }

    #findAirports() {
        if (!this.#airportManager) return;
        for (const code of new Set(this.groups.filter(g => g.startsWith('airport/')).map(g => g.split('/')[1]))) {
            if (!code || this.#airports.has(code)) continue;
            this.#airports.set(code, null);
            this.#sen.invoke('irisAirports', this.#airportManager, 'getAirport', code).then(a => {
                if (!a) return;
                this.#airports.set(code, { name: a.name, lat: a.position.lat, lon: a.position.lon, reach: Math.max(NEAR, ...a.runways.map(r => 0.8 * r.length)) });
                this.#tell();
            }).catch(() => this.#airports.delete(code)); // to be asked again with the next news
        }
    }

    // ---- buildings ----

    get canBuild() { return Boolean(this.buildings?.buildingCount); }
    // Those that do not stand as they were built: { ref, state }
    get changed() { return this.buildings?.changedBuildings ?? []; }

    // The building that covers a place, or that is the first thing on the line from `eye` to `beyond`: places with an `alt` in metres. Null if there is none.
    async buildingAt({ lat, lon }, eye = null, beyond = null) {
        if (!this.canBuild) return null;
        const point = p => ({ lat: p.lat, lon: p.lon, alt: p.alt ?? 0 });
        const seen = eye && beyond && await this.#building('getBuildingOnLine', point(eye), point(beyond));
        return seen || this.#building('getBuildingAt', point({ lat, lon }));
    }

    async building(ref) { return this.#known.get(ref) ?? this.#building('getBuilding', ref); }

    async setBuilding(ref, state) {
        const reply = await this.#build('setBuildingState', ref, state);
        return reply.accepted ? done(STATES[state].toLowerCase()) : reply;
    }

    async resetBuildings() {
        const reply = await this.#build('resetBuildings');
        return reply.accepted ? done('all buildings are intact again') : reply;
    }

    // Whether explosions damage the buildings that they reach.
    async setDamage(on) {
        if (!this.#manager) return refused('Iris is not here');
        try {
            await this.#sen.call('setProperty', { interestName: 'buildings', objectName: this.#manager, propertyName: 'detonationDamage', value: JSON.stringify(on) });
            return done('');
        } catch (error) {
            return refused(error.message);
        }
    }

    async #building(method, ...args) {
        const b = await inTime(this.#sen.invoke('buildings', this.#manager, method, ...args)).catch(() => null);
        if (b) this.#known.set(b.ref, b);
        return b ?? null;
    }

    async #build(method, ...args) {
        return this.#manager ? this.#ask('buildings', this.#manager, method, ...args) : refused('Iris is not here');
    }

    // Iris answers with what is wrong, or nothing.
    async #ask(...call) {
        try {
            const wrong = await inTime(this.#sen.invoke(...call));
            return wrong ? refused(wrong) : done('');
        } catch (error) {
            return refused(error.message);
        }
    }

    // Puts what one explosion did to several buildings in one sentence.
    async #report() {
        const hit = [...this.#hit];
        this.#hit.clear();
        for (const state of ['collapsed', 'damaged', 'intact']) {
            const refs = hit.filter(([, s]) => s === state).map(([ref]) => ref);
            if (!refs.length) continue;
            const b = await this.building(refs[0]), one = b?.name || 'A building';
            const how = { collapsed: 'collapsed', damaged: 'damaged', intact: 'intact again' }[state];
            const text = refs.length > 1 ? `${refs.length} buildings ${state === 'collapsed' ? 'have' : 'are'} ${how}` : `${one} ${state === 'collapsed' ? 'has' : 'is'} ${how}`;
            const detail = { text, level: state === 'intact' ? 'info' : 'notice', at: b && { ...b.position } };
            this.dispatchEvent(new CustomEvent('buildings', { detail }));
        }
    }

    #tell() { this.dispatchEvent(new CustomEvent('changed')); }
}

function inTime(answer) {
    let timer;
    return Promise.race([answer, new Promise((_, reject) => { timer = setTimeout(() => reject(new Error('Iris does not answer')), PATIENCE); })]).finally(() => clearTimeout(timer));
}
