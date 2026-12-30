// The fleet as the web page, the scenarios, the tests and the commander see it.
import { Sen } from './sen.js';

const KEEP = 4; // positions kept for each aircraft, to draw smoothly between them

export class Fleet extends EventTarget {
    aircraft = new Map();
    contacts = new Map(); // platforms of other programs: { name, kind, team, source, entityType, marking, instruments, ... }
    surface = new Map();  // our ships and ground vehicles: { name, kind, model, team, instruments, duty, gauges, troubles, ... }
    ships = new Map();    // civilian ships, simulated or heard by an AIS receiver: what each says about itself (talos.AisData), by name. They are contacts too
    sea = null;           // what surfaceManager says: { models, traffic, aisArea, aisStatus, aisFeed }, or null without one
    models = [];
    weather = { windFromDeg: 0, windKt: 0, turbulence: 0, clouds: [], precipitation: 'none', precipitationMmH: 0, visibilityKm: 0, fogTopFt: 0, fogVisibilityM: 300, seaState: 3 };
    #dayTime = { unixSeconds: Date.now() / 1000, frozen: false, since: Date.now() };
    terrain = { connected: false, places: 0, questions: 0 }; // what is known of the ground from Iris
    flares = new Map();  // burning ones by name: { lat, lon, alt, velocity (m/s: north, east, down), time }
    shots = new Map();   // missiles and bullets in the air, by name: the same as a flare, and missile (whether it is one)
    conversation = [];
    online = false;    // whether a commander is there
    commander = '';
    cameras = new Map();  // for Iris, by name, and the sensors that they see through. Only after watchCameras()
    sensors = new Map();
    feedback = new Map(); // what Iris makes of each camera (iris.ViewFeedback), by the name of the camera
    videos = { port: 0, sources: [] }; // what videoManager can show of Iris: see docs/bus.md. Also after watchCameras()
    iris = null;          // the iris.IrisControl of the Iris that is there, or null
    connected = false;
    // What recordingManager does. state: idle, recording or playing; path: the recording; recordings: the ones in the folder
    recorder = { state: 'idle', path: '', seconds: 0, length: 0, recordings: [] };
    buses = null;      // of the fleet manager: { aircraftBus, contactBus, entityBus, effectBus, detonationBus, platformBus, recordingBus }
    clock = Infinity;  // our clock minus the one of the simulation, ms
    lag = 130;         // ms that the page draws behind, so that there is always a next position

    #cameraBus;
    #latest = NaN;     // time of the simulation in the last message about an aircraft, ms

    // page: where TALOS serves its web page, if not at /talos/ next to `url`. The names of the buses come from there.
    constructor(url, { rateHz = 15, page = new URL('/talos/', url.replace(/^ws/, 'http')) } = {}) {
        super();
        this.page = page;
        this.sen = new Sen(url);
        this.rateHz = rateHz;
    }

    async connect() {
        this.sen.onClose = () => {
            this.connected = false;
            this.#tell('disconnected');
        };
        const { fleetBus, commandBus, cameraBus } = await this.#findBuses();
        this.#cameraBus = cameraBus;
        await this.sen.open();
        const control = {
            added: (name, values) => this.#control(name, values),
            changed: (name, values) => this.#control(name, values),
            event: (name, event, args) => this.#tell(event, event === 'news' ? { name: 'Fleet', text: args[0] } : args),
        };
        await this.sen.watch('fleet', `SELECT talos.FleetManager FROM ${fleetBus}`, control);
        await this.sen.watch('command', `SELECT talos.CommandPost FROM ${commandBus}`, control);
        try {
            await this.until(() => this.buses, 10);
        } catch {
            this.close();
            throw new Error(`there is no fleetManager on ${fleetBus}`);
        }
        const { aircraftBus, contactBus, effectBus, detonationBus, recordingBus } = this.buses;
        await this.sen.watch('recordings', `SELECT talos.RecordingManager FROM ${recordingBus}`, {
            added: (name, values) => this.#recorder(values),
            changed: (name, values) => this.#recorder(values),
            event: (name, event, [text]) => this.#tell('news', { name: 'Recording', text }),
        });
        await this.sen.watch('aircraft', `SELECT talos.SmartAircraft FROM ${aircraftBus}`, {
            rateHz: this.rateHz,
            added: (name, values) => {
                this.aircraft.set(name, { name, samples: [], trail: [], ...values });
                this.#tell('added', name);
            },
            removed: name => {
                this.aircraft.delete(name);
                this.#tell('removed', name);
            },
            changed: (name, values, time) => this.#moved(name, values, time),
            event: (name, event, [text]) => this.#tell('news', { name, text }),
        });
        await this.sen.watch('contacts', `SELECT talos.Contact FROM ${contactBus}`, {
            rateHz: this.rateHz, events: false,
            added: (name, { track, ...values }) => {
                this.contacts.set(name, { name, samples: [], trail: [], parts: [], ...values, instruments: track });
                this.#tell('contactAdded', name);
            },
            removed: name => {
                this.contacts.delete(name);
                this.#tell('contactRemoved', name);
            },
            changed: (name, { track, ...values }, time) => {
                const contact = this.contacts.get(name);
                if (!contact) return;
                Object.assign(contact, values);
                if (values.team) this.#tell('contactChanged', name);
                if (track) this.#sample(contact, track, time);
            },
        });
        await this.sen.watch('flares', `SELECT rpr.Expendables FROM ${effectBus}`, {
            properties: ['spatial'], events: false, rateHz: this.rateHz,
            added: (name, values) => { if (values.spatial) this.flares.set(name, flareFrom(values.spatial.value)); },
            removed: name => this.flares.delete(name),
            // The last change of a flare can come after its removal.
            changed: (name, values) => { if (values.spatial && this.flares.has(name)) this.flares.set(name, flareFrom(values.spatial.value)); },
        });
        await this.sen.watch('shots', `SELECT rpr.Munition FROM ${effectBus}`, {
            properties: ['spatial', 'entityType'], events: false, rateHz: this.rateHz,
            added: (name, { spatial, entityType }) => { if (spatial) this.shots.set(name, { ...flareFrom(spatial.value), time: this.#shownAt(this.#latest), missile: entityType?.category === 1 }); },
            removed: name => this.shots.delete(name),
            changed: (name, { spatial }, time) => { if (spatial && this.shots.has(name)) Object.assign(this.shots.get(name), flareFrom(spatial.value), { time: this.#shownAt(time) }); },
        });
        // fleetManager tells about the explosions of the live fleet. Those of a recording are only here.
        await this.sen.watch('detonations', `SELECT base.MunitionEventSource FROM ${detonationBus}`, {
            properties: false,
            event: (name, event, [, location, result]) => {
                if (event !== 'munitionDetonation' || this.recorder.state !== 'playing') return;
                const { lat, lon, alt } = placeOf(location);
                const size = /small/i.test(result) ? 'small' : /medium/i.test(result) ? 'medium' : 'large';
                this.#tell('detonated', [lat, lon, alt / 0.3048, size, '']);
            },
        });
        // The first shot of a burst, and each missile, of whoever is on the bus.
        await this.sen.watch('fire', `SELECT rpr.Aircraft FROM ${this.buses.entityBus}`, {
            properties: false,
            event: (name, event, args) => {
                if (event !== 'weaponFire') return;
                const [, , , location, from, , , missile, , , , target] = args;
                this.#tell('fired', { from: from || name, target, missile, at: placeOf(location) });
            },
        });
        await this.#watchSurface(fleetBus);
        this.connected = true;
        this.#tell('connected');
        return this;
    }

    close() {
        this.sen.close();
    }

    // An aircraft, a ship or vehicle, or a contact.
    find(name) {
        return this.aircraft.get(name) ?? this.surface.get(name) ?? this.contacts.get(name);
    }

    // surfaceManager is on the bus of fleetManager. A TALOS without one has no ships and vehicles.
    async #watchSurface(fleetBus) {
        let bus = null;
        const manager = (_, values) => {
            this.sea = { ...this.sea, ...values };
            if (values.surfaceBus && !bus) this.#watchUnits(bus = values.surfaceBus).catch(error => console.error('Ships and vehicles are missing.', error));
            this.#tell('sea');
        };
        await this.sen.watch('surfaceManager', `SELECT talos.SurfaceManager FROM ${fleetBus}`, {
            added: manager, changed: manager,
            event: (name, event, [text]) => this.#tell('news', { name: 'Ships and vehicles', text }),
        });
    }

    async #watchUnits(bus) {
        const taken = (unit, { track, ...values }, time) => {
            Object.assign(unit, values);
            if (!track) return;
            unit.parts = [{ part: 'primaryTurretNumber1', metric: 'azimuth', value: track.turretDeg * RAD }, { part: 'primaryGunNumber1', metric: 'elevation', value: track.gunDeg * RAD }];
            if (time === undefined) unit.instruments = track;
            else this.#sample(unit, track, time);
        };
        await this.sen.watch('surface', `SELECT talos.SurfaceUnit FROM ${bus}`, {
            rateHz: this.rateHz,
            added: (name, values) => {
                const unit = { name, samples: [], trail: [], kind: values.model.kind === 'ship' ? 'surfaceVessel' : 'groundVehicle', source: 'TALOS' };
                taken(unit, values);
                this.surface.set(name, unit);
                this.#tell('surfaceAdded', name);
            },
            removed: name => { this.surface.delete(name); this.#tell('surfaceRemoved', name); },
            changed: (name, values, time) => {
                const unit = this.surface.get(name);
                if (unit) taken(unit, values, time);
                if (unit && values.troubles) this.#tell('surfaceTroubles', name);
            },
            event: (name, event, [text]) => this.#tell('news', { name, text }),
        });
        await this.sen.watch('ships', `SELECT talos.AisShip FROM ${bus}`, {
            events: false,
            added: (name, { data }) => { this.ships.set(name, data); this.#tell('shipChanged', name); },
            changed: (name, { data }) => { if (data && this.ships.has(name)) this.ships.set(name, data); },
            removed: name => this.ships.delete(name),
        });
    }

    // Commands to one ship or vehicle: steer, followRoute, follow, ... Answers { accepted, message }.
    orderUnit(name, method, ...args) {
        return this.sen.invoke('surface', name, method, ...args);
    }

    // Commands to surfaceManager: spawn, remove, setTraffic, setAisArea.
    askSea(method, ...args) {
        return this.sen.invoke('surfaceManager', 'surfaceManager', method, ...args);
    }

    // start: { name, model, latitudeDeg, longitudeDeg, headingDeg, speedKt, team }
    spawnUnit(start) {
        return this.askSea('spawn', { headingDeg: 0, speedKt: 0, team: 'neutral', ...start });
    }

    // The contacts that are not commanded from here. The aircraft of another fleet are, so they are among the aircraft already.
    get others() {
        return [...this.contacts.values()].filter(c => !this.aircraft.has(c.name));
    }

    // Of these the ones that nobody here simulates or shows: neither our ships and vehicles nor civilian ships.
    get strangers() {
        return this.others.filter(c => !this.surface.has(c.name) && !this.ships.has(c.name));
    }

    // Commands to one aircraft: flyHeading, setAltitude, flyRoute, ... Answers { accepted, message }.
    order(name, method, ...args) {
        return this.sen.invoke('aircraft', name, method, ...args);
    }

    // start: { name, model, latitudeDeg, longitudeDeg, altitudeFt, headingDeg, speedKt, team }
    spawn(start) {
        return this.sen.invoke('fleet', 'fleetManager', 'spawn', { altitudeFt: 10000, headingDeg: 0, speedKt: 0, team: 'neutral', ...start });
    }

    // start: { name, model, airport, runway ('' for the best one in this wind), onFinal, team }. It may come a moment after the answer.
    spawnAtAirport(start) {
        return this.sen.invoke('fleet', 'fleetManager', 'spawnAtAirport', { runway: '', onFinal: false, team: 'neutral', ...start });
    }

    // The nearest first: [{ code, name, latitudeDeg, longitudeDeg, elevationFt, distanceKm, runways: [{ name, headingDeg, lengthM, paved }] }]
    findAirports({ lat, lon }, rangeKm = 200, runwayM = 0) {
        return this.sen.invoke('fleet', 'fleetManager', 'findAirports', lat, lon, rangeKm, runwayM);
    }

    remove(name) {
        return this.sen.invoke('fleet', 'fleetManager', 'remove', name);
    }

    // An explosion that harms nobody. size: small, medium or large
    detonate(latitudeDeg, longitudeDeg, altitudeFt, size = 'medium') {
        return this.sen.invoke('fleet', 'fleetManager', 'detonate', latitudeDeg, longitudeDeg, altitudeFt, size);
    }

    // Changes only what is given.
    setWeather(change) {
        return this.sen.invoke('fleet', 'fleetManager', 'setWeather', { ...this.weather, ...change });
    }

    // The date and time in the simulation, now: { unixSeconds, frozen }
    get dayTime() {
        const { unixSeconds, frozen, since } = this.#dayTime;
        return { unixSeconds: frozen ? unixSeconds : unixSeconds + (Date.now() - since) / 1000, frozen };
    }

    setTime({ unixSeconds = this.dayTime.unixSeconds, frozen = this.dayTime.frozen }) {
        return this.sen.invoke('fleet', 'fleetManager', 'setTime', { unixSeconds, frozen });
    }

    // Follows the cameras for Iris, and what Iris says about them. Tells `cameras`, `iris`, `videos` and `feedback` (name).
    async watchCameras() {
        let irisBus;
        const manager = (_, values) => {
            irisBus ??= values.irisBus;
            for (const key of ['cameras', 'sensors']) if (values[key]) this[key] = new Map(values[key].map(item => [item.name, item]));
            this.#tell('cameras');
        };
        await this.sen.watch('cameras', `SELECT talos.CameraManager FROM ${this.#cameraBus}`, { added: manager, changed: manager, events: false });
        await this.until(() => irisBus, 10);
        await this.sen.watch('iris', `SELECT iris.IrisControl FROM ${irisBus}`, {
            properties: ['interfaceVersion', 'availableCameras', 'availableEntities'], events: false,
            added: (_, values) => { this.iris = values; this.#tell('iris'); },
            changed: (_, values) => { Object.assign(this.iris ?? {}, values); this.#tell('iris'); },
            removed: () => { this.iris = null; this.#tell('iris'); },
        });
        const video = (_, values) => {
            for (const key of ['port', 'sources']) if (key in values) this.videos[key] = values[key];
            this.#tell('videos');
        };
        await this.sen.watch('videos', `SELECT talos.VideoManager FROM ${this.#cameraBus}`, { added: video, changed: video, events: false });
        const views = new Map(); // name of the feedback to the one of its camera
        await this.sen.watch('feedback', `SELECT iris.ViewFeedback FROM ${irisBus}`, {
            events: false, rateHz: 5,
            added: (name, values) => { views.set(name, values.view); this.feedback.set(values.view, values); this.#tell('feedback', values.view); },
            changed: (name, values) => {
                const view = views.get(name);
                if (view === undefined) return;
                Object.assign(this.feedback.get(view), values);
                this.#tell('feedback', view);
            },
            removed: name => { const view = views.get(name); views.delete(name); this.feedback.delete(view); this.#tell('feedback', view); },
        });
    }

    // camera and sensor: talos.Camera and talos.Sensor, with all their fields. See talos/stl/talos/cameras.stl.
    setCamera(camera) {
        return this.sen.invoke('cameras', 'cameraManager', 'setCamera', camera);
    }

    removeCamera(name) {
        return this.sen.invoke('cameras', 'cameraManager', 'removeCamera', name);
    }

    setSensor(sensor) {
        return this.sen.invoke('cameras', 'cameraManager', 'setSensor', sensor);
    }

    removeSensor(name) {
        return this.sen.invoke('cameras', 'cameraManager', 'removeSensor', name);
    }

    // Holds the stick of a gimbal, x to the right and y up, from -1 to 1. Centres itself after a second.
    steer(name, x, y) {
        return this.sen.invoke('cameras', 'cameraManager', 'steer', name, x, y);
    }

    // Records everything on the bus, until stopRecorder().
    record() {
        return this.sen.invoke('recordings', 'recordingManager', 'record');
    }

    // path: the folder of any sen recording, on the computer of TALOS
    play(path) {
        return this.sen.invoke('recordings', 'recordingManager', 'play', path);
    }

    // Ends recording or playing.
    stopRecorder() {
        return this.sen.invoke('recordings', 'recordingManager', 'stop');
    }

    giveOrder(text) {
        return this.sen.invoke('command', 'commandManager', 'giveOrder', text);
    }

    // An order that is carried out without the commander: only puts it in the conversation. Answers its number, like giveOrder().
    noteOrder(text) {
        return this.sen.invoke('command', 'commandManager', 'noteOrder', text);
    }

    // What a pilot says about an order.
    radio(order, from, text, finished) {
        return this.sen.invoke('command', 'commandManager', 'radio', order, from, text, finished);
    }

    answer(order, text, finished) {
        return this.sen.invoke('command', 'commandManager', 'answer', order, text, finished);
    }

    // Asks the page where an order was given to do something, such as "show viper1". Resolves to what it says about it.
    askPage(order, request, seconds = 8) {
        return new Promise((resolve, reject) => {
            const end = (act, value) => { clearTimeout(timer); this.removeEventListener('pageAnswered', heard); act(value); };
            const heard = ({ detail: [number, text] }) => { if (number === order) end(resolve, text); };
            const timer = setTimeout(() => end(reject, new Error('no page answers')), seconds * 1000);
            this.addEventListener('pageAnswered', heard);
            this.sen.invoke('command', 'commandManager', 'askPage', order, request).catch(error => end(reject, error));
        });
    }

    answerPage(order, text) {
        return this.sen.invoke('command', 'commandManager', 'answerPage', order, text);
    }

    report(commander) {
        return this.sen.invoke('command', 'commandManager', 'report', commander);
    }

    // Resolves once every aircraft has been heard of again: then nothing is missing that happened before this call. That takes up to 1 / rateHz s,
    // and never more than `seconds`, as nobody moves in a recording that stands still.
    async fresh(seconds = 1.5) {
        const last = new Map([...this.aircraft].map(([name, { samples }]) => [name, samples.at(-1)]));
        await this.until(() => [...last].every(([name, sample]) => !this.aircraft.has(name) || this.aircraft.get(name).samples.at(-1) !== sample), seconds).catch(() => {});
    }

    // Resolves once `test()` holds; looks again whenever something changes.
    until(test, seconds = 30) {
        return new Promise((resolve, reject) => {
            const end = Date.now() + seconds * 1000;
            const look = () => {
                if (test()) resolve();
                else if (Date.now() > end) reject(new Error('waited in vain'));
                else setTimeout(look, 50);
            };
            look();
        });
    }

    // The buses of the objects that everything starts with. Without a page they are the usual ones.
    async #findBuses() {
        let found = {};
        try {
            const answer = await fetch(new URL('buses.json', this.page), { cache: 'no-store' });
            if (answer.ok) found = await answer.json();
        } catch { /* no page */ }
        const { fleetBus = 'talos.control', commandBus = fleetBus, cameraBus = fleetBus } = found;
        return { fleetBus, commandBus, cameraBus };
    }

    #control(name, values) {
        if (name === 'fleetManager') {
            if (values.aircraftBus) {
                const { aircraftBus, contactBus, entityBus, effectBus, detonationBus, platformBus, recordingBus } = values;
                this.buses = { aircraftBus, contactBus, entityBus, effectBus, detonationBus, platformBus, recordingBus };
            }
            if (values.models) this.models = values.models;
            if (values.weather) this.weather = values.weather;
            if (values.dayTime) this.#dayTime = { ...values.dayTime, since: Date.now() };
            if (values.terrain) this.terrain = values.terrain;
        }
        if (name === 'commandManager') {
            for (const key of ['conversation', 'online', 'commander']) if (key in values) this[key] = values[key];
        }
        this.#tell('control');
    }

    #recorder(values) {
        const before = this.recorder.state;
        Object.assign(this.recorder, values);
        if (this.recorder.state !== before) this.#tell('recorder', this.recorder.state);
    }

    #moved(name, values, time) {
        const a = this.aircraft.get(name);
        if (!a) return;
        Object.assign(a, values);
        if (values.mission) this.#tell('mission', name);
        if (values.troubles) this.#tell('troubles', name);
        if (values.instruments) this.#sample(a, values.instruments, time);
    }

    #sample(a, instruments, time) {
        a.instruments = instruments;
        this.#latest = time;
        this.clock = Math.min(this.clock + 0.02, Date.now() - time);
        a.samples.push({ time, ...instruments });
        if (a.samples.length > KEEP) a.samples.shift();
        // What burns or leaks is seen before the smoke of a display.
        const has = (...which) => a.troubles?.some(t => which.includes(t.failure));
        const smoke = a.troubles?.some(t => t.burning) ? 'black' : has('fuelLeak') && instruments.fuelPercent > 0.1 ? 'fuel' : has('engineFire', 'engineFailure', 'wingDamage') ? 'grey' : instruments.smoke;
        if (smoke && smoke !== 'off') {
            a.smoke ??= [];
            const puff = { time, lat: instruments.latitudeDeg, lon: instruments.longitudeDeg, alt: instruments.altitudeFt * 0.3048, colour: smoke }, last = a.smoke.at(-1);
            // Close together, however far it flew since the last news of it, unless the smoke was off then.
            const on = last && a.smokedAt === a.samples.at(-2)?.time && time - last.time < 1500;
            const metres = on ? Math.hypot(distanceBetween(last, puff), puff.alt - last.alt) : Infinity;
            a.smokedAt = time;
            const apart = smoke === instruments.smoke ? 15 : 2; // what comes out of something broken begins narrow
            const between = on ? Math.min(100, Math.floor(metres / apart)) : 0;
            for (let i = 1; i < between; ++i) {
                const f = i / between, mix = k => last[k] + (puff[k] - last[k]) * f;
                a.smoke.push({ time: mix('time'), lat: mix('lat'), lon: mix('lon'), alt: mix('alt'), colour: puff.colour });
            }
            if (metres > 0.8 * apart) a.smoke.push(puff);
            if (a.smoke.length > 4000) a.smoke.splice(0, a.smoke.length - 4000);
        }
        const last = a.trail.at(-1);
        if (!last || time - last.time > 400) {
            const { latitudeDeg: lat, longitudeDeg: lon, altitudeFt, headingDeg: heading, pitchDeg: pitch, rollDeg: roll } = instruments;
            a.trail.push({ time, lat, lon, alt: altitudeFt * 0.3048, heading, pitch, roll });
            if (a.trail.length > 300) a.trail.shift();
        }
    }

    // When the page draws the aircraft as they were at `time`. Shots are so fast that they have to keep to the same moment.
    #shownAt(time) {
        const at = time + this.clock + this.lag;
        return Number.isFinite(at) ? at : Date.now();
    }

    #tell(type, detail) {
        this.dispatchEvent(new CustomEvent(type, { detail }));
    }
}

// Where an aircraft is at this very moment, for drawing. It lags a little, so that it always lies between two positions.
// `between` has the attitudes before and after, and how far it is from the one to the other.
export function poseOf(aircraft, { clock, lag }) {
    const s = aircraft.samples;
    if (!s.length) {
        const i = aircraft.instruments;
        return i && { lat: i.latitudeDeg, lon: i.longitudeDeg, alt: i.altitudeFt * 0.3048, heading: i.headingDeg, pitch: i.pitchDeg, roll: i.rollDeg };
    }
    const at = Date.now() - clock - lag;
    let i = s.length - 1;
    while (i > 0 && s[i].time > at) --i;
    const a = s[i], b = s[Math.min(i + 1, s.length - 1)];
    const f = b.time > a.time ? Math.min(1, Math.max(0, (at - a.time) / (b.time - a.time))) : 0;
    const mix = (x, y) => x + (y - x) * f;
    // Angles go the short way round.
    const turn = (x, y) => x + ((((y - x) % 360) + 540) % 360 - 180) * f;
    return {
        lat: mix(a.latitudeDeg, b.latitudeDeg), lon: mix(a.longitudeDeg, b.longitudeDeg), alt: mix(a.altitudeFt, b.altitudeFt) * 0.3048,
        ...straightUp(a, b, f, turn, mix), between: [a, b, f],
    };
}

// Near the vertical heading and roll jump by half a turn together; there, take the nearest attitude instead of mixing.
function straightUp(a, b, f, turn, mix) {
    const near = f < 0.5 ? a : b;
    if (Math.abs(a.pitchDeg) > 70 || Math.abs(b.pitchDeg) > 70)
        return { heading: near.headingDeg, pitch: near.pitchDeg, roll: near.rollDeg };
    return { heading: turn(a.headingDeg, b.headingDeg), pitch: mix(a.pitchDeg, b.pitchDeg), roll: turn(a.rollDeg, b.rollDeg) };
}

const EARTH = 6371000, RAD = Math.PI / 180;

// From metres along the axes of the earth, as on the entity bus, to a place on the map.
export function placeOf({ x, y, z }) {
    const a = 6378137, e2 = 6.69437999014e-3, p = Math.hypot(x, y);
    let lat = Math.atan2(z, p * (1 - e2)), alt = 0;
    for (let i = 0; i < 5; ++i) {
        const n = a / Math.sqrt(1 - e2 * Math.sin(lat) ** 2);
        alt = p / Math.cos(lat) - n;
        lat = Math.atan2(z, p * (1 - (e2 * n) / (n + alt)));
    }
    return { lat: lat / RAD, lon: Math.atan2(y, x) / RAD, alt };
}

function flareFrom({ worldLocation, velocityVector }) {
    const at = placeOf(worldLocation), p = at.lat * RAD, l = at.lon * RAD;
    const { xVelocity: x = 0, yVelocity: y = 0, zVelocity: z = 0 } = velocityVector ?? {};
    const out = x * Math.cos(l) + y * Math.sin(l);
    return {
        ...at, time: Date.now(),
        velocity: [z * Math.cos(p) - out * Math.sin(p), y * Math.cos(l) - x * Math.sin(l), -out * Math.cos(p) - z * Math.sin(p)],
    };
}

// The point at `distance` metres in direction `bearing` (degrees) from here.
export function pointFrom({ lat, lon }, bearing, distance) {
    const d = distance / EARTH, p = lat * RAD, b = bearing * RAD;
    const q = Math.asin(Math.sin(p) * Math.cos(d) + Math.cos(p) * Math.sin(d) * Math.cos(b));
    const l = lon * RAD + Math.atan2(Math.sin(b) * Math.sin(d) * Math.cos(p), Math.cos(d) - Math.sin(p) * Math.sin(q));
    return { lat: q / RAD, lon: ((l / RAD + 540) % 360) - 180 };
}

export function distanceBetween(a, b) {
    const p = a.lat * RAD, q = b.lat * RAD;
    const h = Math.sin((q - p) / 2) ** 2 + Math.cos(p) * Math.cos(q) * Math.sin(((b.lon - a.lon) * RAD) / 2) ** 2;
    return 2 * EARTH * Math.asin(Math.sqrt(h));
}

export function bearingTo(a, b) {
    const p = a.lat * RAD, q = b.lat * RAD, l = (b.lon - a.lon) * RAD;
    return (Math.atan2(Math.sin(l) * Math.cos(q), Math.cos(p) * Math.sin(q) - Math.sin(p) * Math.cos(q) * Math.cos(l)) / RAD + 360) % 360;
}
