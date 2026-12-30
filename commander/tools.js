// What the commander can do: the same commands that the web page has, but for several aircraft at a time.
import { DISPLAYS, EXERCISES, FIGURES, FORMATIONS, SEARCHES, FAILURES, SMOKES, TACTICS, TEAM_TACTICS, kindOf, places, teamOrder, troublesOf } from '../web/js/catalog.js';
import { bearingTo, distanceBetween, pointFrom } from '../web/js/fleet.js';
import { BREAKDOWNS, breakdownsOf, dutyOf } from '../web/js/surface_orders.js';
import { CLOUDS, DAY_TIMES, PRECIPITATIONS, SKIES, dateText, skyOver, skyText, sunTime } from '../web/js/skies.js';

const text = description => ({ type: 'string', description });
const num = (description, minimum, maximum) => ({ type: 'number', description, minimum, maximum });
const one = (values, description) => ({ type: 'string', enum: values, description });
const list = (items, description) => ({ type: 'array', items, description, minItems: 1 });
const object = (properties, required = []) => ({ type: 'object', properties, required, additionalProperties: false });

const aircraft = list({ type: 'string' }, 'Names of the aircraft that get the command.');
const units = list({ type: 'string' }, 'Names of the ships and vehicles of ours that get the command.');
const side = one(['shortest', 'left', 'right'], 'Which way round to turn. The shortest way when left out.');
const point = {
    latitude: num('Degrees north.', -89, 89),
    longitude: num('Degrees east.', -180, 180),
    relative_to: text('Name of an aircraft or a contact. The point is then given by bearing_deg and distance_km from where it is now.'),
    bearing_deg: num('True bearing from there.', 0, 360),
    distance_km: num('Distance from there.', 0, 2000),
};
const altitude = num('Feet above the sea. Keeps the altitude when left out.', 500, 60000);
const airport = text('Its code, such as LEZL or SVQ, or its name. The nearest one that is long enough when left out.');
const runway = text('Such as 27 or 09L. The best one in this wind when left out.');
const speed = num('Knots of calibrated airspeed. Keeps the speed when left out.', 40, 900);

// What the page can do, see web/js/requests.js. The assistant there answers the same words when they are said to it.
const PAGE = [
    'show viper1', 'follow viper1', 'show the blue team', 'show everybody', 'go to the map', '2D map', 'take the tour', 'stop the tour', 'show the whole earth', 'select viper1 and viper2',
    'hologram of viper1', 'take it apart', 'close the hologram', 'camera on viper1', 'effects on', 'effects off', 'start the Huelva scenario', 'start the air show', 'stop the scenario', 'start recording', 'stop the recording',
];

export const TOOLS = [
    tool('look', 'Reads where every aircraft is now and what it is doing. The order already comes with this picture, so use it only after time has passed.', object({})),
    tool('fly', 'Changes heading, altitude or speed, any or all of them. A heading ends the current task; altitude and speed alone do not.',
        object({ aircraft, heading_deg: num('True heading.', 0, 360), side, altitude_ft: altitude, speed_kt: speed }, ['aircraft'])),
    tool('hard_turn', 'Turns to a heading as tightly as asked.',
        object({ aircraft, heading_deg: num('True heading.', 0, 360), side, load_g: num('Load factor. The most the model takes when left out.', 1.2, 9) }, ['aircraft', 'heading_deg'])),
    tool('fly_route', 'Flies along points one after the other, then circles over the last one, or starts again with repeat.',
        object({ aircraft, points: list(object({ ...point, altitude_ft: altitude, speed_kt: speed }), 'The points in order.'), repeat: { type: 'boolean' } }, ['aircraft', 'points'])),
    tool('orbit', 'Circles over a point. Several aircraft sent to the same point get altitudes 1000 ft apart.',
        object({ aircraft, ...point, radius_km: num('8 when left out.', 1, 100), anticlockwise: { type: 'boolean' } }, ['aircraft'])),
    tool('form_up', 'Makes aircraft join a leader in a formation. Ordered again with another shape, they change places. They stay with a leader who flies a loop, barrel roll, wingover, lazy eight or chandelle. The leader keeps its task; order it separately where to go. It can be a contact; over one that is too slow, such as a vehicle or a ship, they circle.',
        object({ leader: text('Name of the leader, an aircraft or a contact.'), followers: aircraft, shape: one(Object.keys(FORMATIONS), 'Vic when left out.'), spacing_m: num('60 when left out. Use 150 or more for airliners and transports.', 15, 2000), flights_of_four: { type: 'boolean', description: 'For eight or more: every four fly a finger four, and the flights make the shape.' } }, ['leader', 'followers'])),
    tool('take_off', 'Takes off from the runway that the aircraft stands on and climbs straight ahead. Orders that come before it is up are carried out after that. Has to be the first order for an aircraft that is on_ground.',
        object({ aircraft, altitude_ft: num('Where to climb to. 3000 ft above the runway when left out.', 500, 60000) }, ['aircraft'])),
    tool('land', 'Flies to an airport, lands and stops on the runway. Several aircraft land one after the other. It can take off again from there.',
        object({ aircraft, airport, runway, touch_and_go: { type: 'boolean', description: 'Take off again without stopping.' } }, ['aircraft'])),
    tool('find_airports', 'Lists the airports around a point with their runways, the nearest first.',
        object({ ...point, range_km: num('200 when left out.', 1, 2000), runway_m: num('Only those with a runway of this length.', 0, 6000) })),
    tool('fly_figure', 'Flies aerobatic figures one after the other, then goes on straight and level. Only for models marked aerobatic; each refuses what its model does not come out of well.',
        object({ aircraft, figures: { ...list(one(Object.keys(FIGURES)), 'Up to 12.'), maxItems: 12 }, side: one(['left', 'right'], 'Where to roll, for figures that roll.') }, ['aircraft', 'figures'])),
    tool('fly_exercise', 'Flies something that test pilots do: a zoom climb, an emergency descent, very slow flight, a supersonic dash, weightless parabolas, a low pass, a glide or a pass at high angle of attack.',
        object({ aircraft, exercise: one(Object.keys(EXERCISES)) }, ['aircraft', 'exercise'])),
    tool('best_climb', 'Climbs as fast as the model can.', object({ aircraft, altitude_ft: altitude }, ['aircraft', 'altitude_ft'])),
    tool('hold', 'Waits on a racetrack over a point, as air traffic control would ask for. Several aircraft get altitudes 1000 ft apart.',
        object({ aircraft, ...point, inbound_deg: num('True course of the leg towards the point.', 0, 360), leg_km: num('8 when left out.', 1, 200), side: one(['right', 'left'], 'Which way to turn. Right when left out.') }, ['aircraft', 'inbound_deg'])),
    tool('search_area', 'Looks over an area line by line. Several aircraft fly the same lines, so give each its own area.',
        object({ aircraft, ...point, pattern: one(Object.keys(SEARCHES)), size_km: num('How wide the area is.', 2, 300), spacing_km: num('From one line to the next.', 0.2, 100), heading_deg: num('Of the first line. 0 when left out.', 0, 360) }, ['aircraft', 'pattern', 'size_km', 'spacing_km'])),
    tool('arrive_at', 'Is over a point at a given moment: neither early nor late.', object({ aircraft, ...point, in_seconds: num('From now.', 10, 7200) }, ['aircraft', 'in_seconds'])),
    tool('fly_line', 'Follows a smooth line through points in space, each with its altitude, as well as the model can.',
        object({ aircraft, points: list(object({ ...point, altitude_ft: altitude }, ['altitude_ft']), 'The points in order, two or more.') }, ['aircraft', 'points'])),
    tool('use_tactic', `One particular way to fly against one rival, or to meet it: ${Object.keys(TACTICS).join(', ')}. All of it is flying, nobody fires. intercept ends behind the rival; identify comes up beside it, rocks the wings and leads it away.`,
        object({ aircraft, tactic: one(Object.keys(TACTICS)), rival: text('Name of an aircraft or a contact.') }, ['aircraft', 'tactic', 'rival'])),
    tool('team_tactic', `Several aircraft do something together, the first one leads. ${needsOf(TEAM_TACTICS)}`, together(TEAM_TACTICS)),
    tool('display', `A display team flies something for the public, the first one leads. ${needsOf(DISPLAYS)}`, together(DISPLAYS)),
    tool('tow_glider', 'A light aircraft tows a glider, which appears on a rope behind it once it flies slowly and straight. let_go drops the rope, from either end; the glider then glides down on its own.', object({ aircraft, let_go: { type: 'boolean' } }, ['aircraft'])),
    tool('smoke', 'Makes smoke for a display, in a colour, or stops it.', object({ aircraft, colour: one(Object.keys(SMOKES)) }, ['aircraft', 'colour'])),
    tool('chase', 'Gets behind another aircraft or a contact and stays there, whatever it does. Circles over what is too slow for that, such as a vehicle or a ship.',
        object({ aircraft, target: text('Name of the aircraft or contact to follow.'), distance_m: num('300 when left out.', 100, 5000) }, ['aircraft', 'target'])),
    tool('evade', 'Shakes off these rivals whenever they come up from behind.', object({ aircraft, rivals: list({ type: 'string' }, 'Names of aircraft or contacts.') }, ['aircraft', 'rivals'])),
    tool('mock_fight', 'A contest of flying, in which nobody fires: each aircraft tries to get behind one of the rivals and shakes off those behind it. For a fight between two sides call it once for each side. Rivals can be contacts, which are not yours to command; vehicles and ships get low passes.',
        object({ aircraft, rivals: list({ type: 'string' }, 'Names of aircraft or contacts.') }, ['aircraft', 'rivals'])),
    tool('drop_flares', 'Drops burning flares, four a second. They are only for show.', object({ aircraft, count: num('6 when left out.', 1, 20) }, ['aircraft'])),
    tool('fire_missile', 'Fires one missile, as in a video game, from each aircraft at a target. It follows the target and explodes there, only for show: nobody is harmed and the target flies on.',
        object({ aircraft, target: text('Name of an aircraft or a contact.') }, ['aircraft', 'target'])),
    tool('fire_bullets', 'Fires bullets straight ahead, ten a second. Only for show, nobody is harmed.', object({ aircraft, count: num('20 when left out.', 1, 50) }, ['aircraft'])),
    tool('break_something', `Lets something fail on aircraft, to see how their pilots cope: ${Object.entries(FAILURES).map(([id, { note }]) => `${id}: ${note}`).join(' ')} Only when the order asks for a failure.`,
        object({ aircraft, failure: one(Object.keys(FAILURES)), engine: num('Which engine, from 1, for failures of engines. The first one that runs when left out.', 1, 4) }, ['aircraft', 'failure'])),
    tool('repair', 'Makes everything on aircraft work again.', object({ aircraft }, ['aircraft'])),
    tool('level_off', 'Ends the task and flies straight and level.', object({ aircraft }, ['aircraft'])),
    tool('add_aircraft', 'Puts a new aircraft in the air, already flying, or with an airport on its runway, or about to land there.',
        object({ name: text('Unique, letters, digits and _, starting with a letter.'), model: text('One of the model ids in the picture.'), ...point, altitude_ft: altitude, heading_deg: num('True heading. 0 when left out.', 0, 360), airport: text('Its code or its name. Then no point, altitude or heading is needed.'), runway, about_to_land: { type: 'boolean', description: 'In the air before the runway rather than standing on it.' }, team: one(['neutral', 'blue', 'red'], 'neutral when left out.') }, ['name', 'model'])),
    tool('remove_aircraft', 'Takes aircraft out of the simulation. Only when the order asks for it.', object({ aircraft }, ['aircraft'])),
    tool('add_unit', 'Puts a new ship on the water or a new ground vehicle on land.',
        object({ name: text('Unique, letters, digits and _, starting with a letter.'), model: text('One of the models of ships and vehicles in the picture.'), ...point, heading_deg: num('True heading. 0 when left out.', 0, 360), speed_kt: num('Of a ship that is under way already. 0 when left out.', 0, 60), team: one(['neutral', 'blue', 'red']) }, ['name', 'model'])),
    tool('move_unit', 'Moves ships and vehicles of ours: to a heading or a new speed, along points, to a place where they stay, behind another one, or to a stop. anchor is for ships. Several ones that go to the same place or follow the same leader get places of their own.',
        object({
            units, how: one(['steer', 'speed', 'route', 'go_to', 'follow', 'stop', 'anchor']), heading_deg: num('For steer.', 0, 360), speed_kt: num('For steer and speed. 1 kt is 1.85 km/h.', 0, 60),
            points: list(object(point), 'For route.'), repeat: { type: 'boolean', description: 'For route: again and again.' }, ...point, leader: text('For follow: a ship or vehicle, also a contact.'), distance_m: num('For follow. 600 for ships and 40 for vehicles when left out.', 10, 20000),
        }, ['units', 'how'])),
    tool('equip_unit', 'Everything else on board of ships and vehicles of ours: turn the turret to a bearing or towards somebody, which is only there to be seen and does not fire, put it to the front, lights, hatch, AIS, a failure, or a repair. A failure only when the order asks for it.',
        object({
            units, what: one(['aim', 'stow', 'lights', 'blackout', 'no_lights', 'open_hatch', 'close_hatch', 'ais_on', 'ais_off', 'fail', 'repair']), bearing_deg: num('For aim: true bearing.', 0, 360), towards: text('For aim, instead of a bearing: the name of anybody.'),
            failure: one(Object.keys(BREAKDOWNS), 'For fail.'),
        }, ['units', 'what'])),
    tool('remove_unit', 'Takes ships and vehicles of ours out of the simulation. Only when the order asks for it.', object({ units }, ['units'])),
    tool('ship_traffic', 'Lets simulated civilian ships sail around a point. 0 takes them away.', object({ ...point, ships: num('', 0, 150), radius_km: num('40 when left out.', 1, 500) }, ['ships'])),
    tool('set_weather', 'Changes the weather for everyone. Only what is given changes. The aircraft feel wind and turbulence; the rest is only seen, in the image generator Iris. A kind of weather comes first, and the other values change it.',
        object({
            kind: one(Object.keys(SKIES), 'Sets clouds, rain, snow, hail, visibility and fog together; storm also wind and turbulence.'),
            wind_from_deg: num('Where the wind comes from.', 0, 360), wind_kt: num('', 0, 150), turbulence: num('0 calm, 1 light, 3 moderate, 5 severe, 7 extreme.', 0, 7),
            clouds: { ...list(object({ kind: one(Object.keys(CLOUDS)), cover_percent: num('25 few, 50 scattered, 75 broken, 100 overcast.', 0, 100), base_ft: num('', 0, 60000), top_ft: num('Above the base.', 0, 60000) }, ['kind', 'cover_percent', 'base_ft', 'top_ft']), 'All layers of clouds, an empty list for none. At most three, one of them cirrus.'), minItems: 0, maxItems: 3 },
            precipitation: one(Object.keys(PRECIPITATIONS)), precipitation_mm_h: num('2 light, 8 heavy.', 0, 100),
            visibility_km: num('0 for clear air.', 0, 100), fog_top_ft: num('Above the sea, so it has to be higher than the ground. 0 for no fog.', 0, 20000), fog_visibility_m: num('', 10, 10000),
            sea_state: num('Douglas scale from 0 calm to 9; -1 for the one that goes with the wind.', -1, 9),
        })),
    tool('set_time', 'Sets the date and time of the simulation, which place the sun, moon and stars in the image generator Iris. Give a time of day by the sun at a point, or a date and time.',
        object({ sun: one(Object.keys(DAY_TIMES), 'By the sun, at the point, on the day that it is there.'), ...point, utc: text('Date and time in UTC, such as 2026-06-21T20:30:00Z.'), frozen: { type: 'boolean', description: 'Whether the time stands still.' } })),
    tool('use_page', `Asks the page of the person to do one thing, in English words. It takes: ${PAGE.map(p => `"${p}"`).join(', ')}. Answers what the page says about it.`,
        object({ request: text('One of those, with the names that are meant.') }, ['request'])),
    tool('wait', 'Lets time pass before the next step of an order, then gives the new picture. Ends early when a new order comes in.', object({ seconds: num('', 1, 120) }, ['seconds'])),
];

function needsOf(tactics) {
    return Object.entries(tactics).map(([id, { needs, from }]) => `${id} takes ${from} or more${needs.length ? ` and needs ${needs.join(', ')}` : ''}.`).join(' ');
}

function together(tactics) {
    return object({
        aircraft, what: one(Object.keys(tactics)), rivals: list({ type: 'string' }, 'Names of aircraft or contacts.'), charge: text('Whom to escort.'), ...point,
        heading_deg: num('Where the threat is, or which way to fly.', 0, 360), size_km: num('How large it is. 20 when left out.', 0.5, 200), text: text('What to write in the sky, up to 16 letters and digits.'),
    }, ['aircraft', 'what']);
}

function tool(name, description, input_schema) {
    return { name, description, input_schema };
}

// Small models write "270" for 270, and one name where a list is wanted. What is clear is put right; the rest is for wrong().
export function tidy(schema, value) {
    if (typeof value === 'number' && schema.type === 'string') return String(value); // a runway
    if (typeof value === 'string' && schema.type !== 'string') {
        if (schema.type === 'number' && value.trim() !== '' && Number.isFinite(Number(value))) return Number(value);
        if (schema.type === 'boolean' && /^(true|false)$/i.test(value)) return /true/i.test(value);
        if (schema.type === 'array' || schema.type === 'object') {
            try {
                const parsed = JSON.parse(value);
                if (parsed && typeof parsed === 'object') return tidy(schema, parsed);
            } catch { /* not JSON */ }
        }
    }
    if (schema.type === 'array') {
        if (value === null || value === undefined) return value;
        return (Array.isArray(value) ? value : [value]).map(item => tidy(schema.items, item));
    }
    if (schema.type === 'object' && value && typeof value === 'object' && !Array.isArray(value)) {
        return Object.fromEntries(Object.entries(value).filter(([key, item]) => item !== null || schema.required.includes(key))
            .map(([key, item]) => [key, schema.properties[key] ? tidy(schema.properties[key], item) : item]));
    }
    return value;
}

// Returns what is wrong with a value, or nothing. Covers the part of JSON Schema that is used above.
export function wrong(schema, value, where = 'input') {
    const type = Array.isArray(value) ? 'array' : value === null ? 'null' : typeof value;
    if (type !== schema.type) return `${where} must be of type ${schema.type}`;
    if (schema.enum && !schema.enum.includes(value)) return `${where} must be one of ${schema.enum.join(', ')}`;
    if (type === 'number' && !(value >= (schema.minimum ?? -Infinity) && value <= (schema.maximum ?? Infinity))) return `${where} must be from ${schema.minimum} to ${schema.maximum}`;
    if (type === 'array') {
        if (value.length < (schema.minItems ?? 0)) return `${where} is empty`;
        if (value.length > (schema.maxItems ?? Infinity)) return `${where} has more than ${schema.maxItems} entries`;
        for (const [i, item] of value.entries()) {
            const problem = wrong(schema.items, item, `${where}[${i}]`);
            if (problem) return problem;
        }
    }
    if (type === 'object') {
        for (const key of schema.required) if (!(key in value)) return `${where} lacks ${key}`;
        for (const [key, item] of Object.entries(value)) {
            if (!schema.properties[key]) return `${where} has an unknown field ${key}`;
            const problem = wrong(schema.properties[key], item, key);
            if (problem) return problem;
        }
    }
}

const MOST_CONTACTS = 100, MOST_SHIPS = 10;
const near = (value, digits = 0) => Number(value.toFixed(digits));

// What a call of set_weather changes, in the words of the bus.
function weatherOf(input) {
    const change = {
        windFromDeg: input.wind_from_deg, windKt: input.wind_kt, turbulence: input.turbulence, precipitation: input.precipitation, precipitationMmH: input.precipitation_mm_h,
        visibilityKm: input.visibility_km, fogTopFt: input.fog_top_ft, fogVisibilityM: input.fog_visibility_m, seaState: input.sea_state === undefined ? undefined : Math.round(input.sea_state),
        clouds: input.clouds?.map(c => ({ kind: c.kind, coverPercent: c.cover_percent, baseFt: c.base_ft, topFt: c.top_ft })),
    };
    return { ...(input.kind ? skyOver(input.kind) : {}), ...Object.fromEntries(Object.entries(change).filter(([, value]) => value !== undefined)) };
}

// The fleet as text, short enough to send with every order.
export function picture(fleet) {
    const { windFromDeg, windKt, turbulence } = fleet.weather, sky = skyText(fleet.weather);
    const lines = [...fleet.aircraft.values()].map(a => {
        const i = a.instruments, m = a.mission;
        return JSON.stringify({
            name: a.name, team: a.team, model: a.model.id, lat: near(i.latitudeDeg, 4), lon: near(i.longitudeDeg, 4), altitude_ft: near(i.altitudeFt),
            heading: near(i.headingDeg), speed_kt: near(i.speedKt), climb_fpm: near(i.verticalFpm), fuel_percent: near(i.fuelPercent),
            on_ground: m.onGround || undefined, runway: m.runway || undefined, broken: a.troubles?.length ? troublesOf(a) : undefined, task: m.phase ? `${m.task}, ${m.phase}` : m.task,
        });
    });
    return `Weather: wind from ${near(windFromDeg)} at ${near(windKt)} kt, turbulence ${turbulence}${sky && `, ${sky}`}\nTime: ${dateText(fleet.dayTime.unixSeconds)}${fleet.dayTime.frozen ? ', stands still' : ''}\nAircraft (${lines.length}):\n${lines.join('\n')}${surfaceText(fleet)}${contactsText(fleet)}`;
}

// Our ships and vehicles, and how many civilian ships there are.
function surfaceText({ surface, ships, sea }) {
    if (!sea?.models) return '';
    const lines = [...surface.values()].map(u => JSON.stringify({
        name: u.name, team: u.team, model: u.model.id, lat: near(u.instruments.latitudeDeg, 4), lon: near(u.instruments.longitudeDeg, 4), heading: near(u.instruments.headingDeg), speed_kt: near(u.instruments.speedKt, 1),
        fuel_percent: near(u.duty.fuelPercent), damage_percent: near(u.duty.damagePercent) || undefined, broken: u.troubles?.length ? breakdownsOf(u) : undefined, task: dutyOf(u),
    }));
    return [
        `\nModels of ships and vehicles: ${sea.models.map(m => `${m.id} (${m.name}, up to ${near(m.maxSpeedKt)} kt)`).join(', ')}`,
        lines.length && `Ships and vehicles of ours (${lines.length}):\n${lines.join('\n')}`, ships.size && `Civilian ships: ${ships.size}. The nearest are among the contacts.`,
    ].filter(Boolean).join('\n');
}

// The platforms of other programs. If there are very many, the ones closest to our aircraft.
function contactsText(fleet) {
    const strangers = fleet.others.filter(c => !fleet.surface?.has(c.name));
    if (!strangers.length) return '';
    const at = ({ instruments: i }) => ({ lat: i.latitudeDeg, lon: i.longitudeDeg });
    const ours = [...fleet.aircraft.values(), ...(fleet.surface?.values() ?? [])].map(at);
    // Of the civilian ships only a few, as there can be very many.
    let civil = 0;
    const closest = strangers.map(c => [Math.min(...ours.map(a => distanceBetween(a, at(c)))), c]).sort(([a], [b]) => a - b).filter(([, c]) => !fleet.ships?.has(c.name) || ++civil <= MOST_SHIPS).slice(0, MOST_CONTACTS);
    const lines = closest.map(([, c]) => {
        const i = c.instruments;
        return JSON.stringify({
            name: c.name, kind: kindOf(c), team: c.team, dis_type: c.entityType, marking: c.marking || undefined, lat: near(i.latitudeDeg, 4), lon: near(i.longitudeDeg, 4),
            altitude_ft: near(i.altitudeFt), heading: near(i.headingDeg), ground_speed_kt: near(i.speedKt),
        });
    });
    return `\nContacts of other programs (${lines.length} of ${strangers.length}):\n${lines.join('\n')}`;
}

export function modelsText(fleet) {
    return fleet.models.map(m => `${m.id}: ${m.name}, ${m.category}, ${near(m.minSpeedKt)} to ${near(m.maxSpeedKt)} kt, cruises at ${near(m.cruiseSpeedKt)} kt, ceiling ${near(m.ceilingFt)} ft, up to ${m.maxLoadG} g, ${m.aerobatic ? 'aerobatic' : 'not aerobatic'}`).join('\n');
}

export class Mistake extends Error {}

// Carries out one tool call. Returns text for the model; throws a Mistake when the call makes no sense.
// wait(seconds) resolves when the time is over, or earlier. What the pilots answer is added to `heard`: { name, accepted, message }.
// order: its number, by which the page knows that it is meant.
export async function carryOut(fleet, name, given, wait, heard = [], order = 0) {
    const schema = TOOLS.find(t => t.name === name)?.input_schema;
    if (!schema) throw new Mistake(`there is no tool ${name}`);
    const input = tidy(schema, given);
    const problem = wrong(schema, input);
    if (problem) throw new Mistake(problem);
    const known = names => {
        const missing = names.filter(n => !fleet.aircraft.has(n));
        if (missing.length) throw new Mistake(`there is no aircraft ${missing.join(', ')}; there are ${[...fleet.aircraft.keys()].join(', ') || 'none'}`);
        return names;
    };
    const knownUnits = names => {
        const missing = names.filter(n => !fleet.surface?.has(n));
        if (missing.length) throw new Mistake(`there is no ship or vehicle ${missing.join(', ')} of ours; there are ${[...fleet.surface?.keys() ?? []].join(', ') || 'none'}`);
        return names;
    };
    // For those who are followed or watched, which can be contacts too.
    const seen = names => {
        const missing = names.filter(n => !fleet.find(n));
        if (missing.length) throw new Mistake(`there is no aircraft or contact ${missing.join(', ')}`);
        return names;
    };
    const place = p => {
        if (p.relative_to !== undefined) {
            seen([p.relative_to]);
            if (p.bearing_deg === undefined || p.distance_km === undefined) throw new Mistake('relative_to needs bearing_deg and distance_km');
            const { latitudeDeg: lat, longitudeDeg: lon } = fleet.find(p.relative_to).instruments;
            return pointFrom({ lat, lon }, p.bearing_deg, p.distance_km * 1000);
        }
        if (p.latitude === undefined || p.longitude === undefined) throw new Mistake('a point needs latitude and longitude, or relative_to');
        return { lat: p.latitude, lon: p.longitude };
    };
    const answers = [];
    const tell = async (names, method, args) => {
        answers.push(...await Promise.all(names.map(async (n, i) => {
            const given = typeof args === 'function' ? args(n, i) : args, reply = await fleet.order(n, method, ...given);
            heard.push({ name: n, ...reply });
            // The next command may come before the news of this one.
            if (reply.accepted && ['setAltitude', 'climbBest'].includes(method)) Object.assign(fleet.aircraft.get(n)?.mission ?? {}, { targetAltitudeFt: given[0] });
            return `${n}: ${reply.accepted ? reply.message : `REFUSED, ${reply.message}`}`;
        })));
    };
    const who = input.aircraft ? known(input.aircraft) : [];
    const tellUnits = async (names, method, args) => {
        answers.push(...await Promise.all(names.map(async (n, i) => {
            const reply = await fleet.orderUnit(n, method, ...(typeof args === 'function' ? args(n, i) : args));
            heard.push({ name: n, ...reply });
            return `${n}: ${reply.accepted ? reply.message : `REFUSED, ${reply.message}`}`;
        })));
    };
    // Several aircraft over the same place: one above the other.
    const apart = async () => {
        if (who.length < 2) return;
        // Around the altitude that it is on its way to, not the one where it happens to be.
        const { mission, instruments } = fleet.aircraft.get(who[0]);
        const base = Math.round((mission.targetAltitudeFt ?? instruments.altitudeFt) / 1000) * 1000;
        await tell(who, 'setAltitude', (_, i) => [base + 1000 * i]);
    };

    switch (name) {
    case 'use_page': {
        const said = await fleet.askPage(order, input.request);
        if (said === 'not understood') throw new Mistake('the page did not understand that; use its own words');
        return said;
    }
    case 'look':
        return picture(fleet);
    case 'fly':
        if (input.heading_deg === undefined && input.altitude_ft === undefined && input.speed_kt === undefined) throw new Mistake('give a heading, an altitude or a speed');
        // The heading first: it begins a new task, which altitude and speed then belong to.
        if (input.heading_deg !== undefined) await tell(who, 'flyHeading', [input.heading_deg, input.side ?? 'shortest']);
        if (input.altitude_ft !== undefined) await tell(who, 'setAltitude', [input.altitude_ft]);
        if (input.speed_kt !== undefined) await tell(who, 'setSpeed', [input.speed_kt]);
        break;
    case 'hard_turn':
        await tell(who, 'hardTurn', n => [input.heading_deg, input.side ?? 'shortest', input.load_g ?? fleet.aircraft.get(n).model.maxLoadG]);
        break;
    case 'fly_route': {
        const route = input.points.map(p => ({ latitudeDeg: place(p).lat, longitudeDeg: place(p).lon, altitudeFt: p.altitude_ft ?? 0, speedKt: p.speed_kt ?? 0 }));
        await tell(who, 'flyRoute', [route, input.repeat ?? false]);
        break;
    }
    case 'orbit': {
        const at = place(input);
        await tell(who, 'orbit', [at.lat, at.lon, input.radius_km ?? 8, !input.anticlockwise]);
        await apart();
        break;
    }
    case 'form_up':
        seen([input.leader]);
        known(input.followers);
        for (const [n, ...place] of places(input.leader, input.followers.filter(n => n !== input.leader), input.shape ?? 'Vic', input.spacing_m ?? 60, input.flights_of_four))
            await tell([n], 'joinFormation', place);
        break;
    case 'take_off':
        await tell(who, 'takeOff', [input.altitude_ft ?? 0]);
        break;
    case 'land':
        await tell(who, 'land', [input.airport ?? '', input.runway ?? '', input.touch_and_go ?? false]);
        break;
    case 'find_airports': {
        const list = await fleet.findAirports(place(input), input.range_km ?? 200, input.runway_m ?? 0);
        return list.map(a => JSON.stringify({
            code: a.code, name: a.name, lat: near(a.latitudeDeg, 4), lon: near(a.longitudeDeg, 4), elevation_ft: a.elevationFt, distance_km: a.distanceKm,
            runways: a.runways.map(r => `${r.name}, ${r.lengthM} m${r.paved ? '' : ', not paved'}`),
        })).join('\n') || 'there is none';
    }
    case 'fly_figure':
        await tell(who, 'flyFigures', [input.figures, input.side ?? 'right']);
        break;
    case 'fly_exercise':
        await tell(who, 'flyExercise', [input.exercise]);
        break;
    case 'best_climb':
        await tell(who, 'climbBest', [input.altitude_ft]);
        break;
    case 'hold': {
        const at = place(input);
        await tell(who, 'holdOver', [at.lat, at.lon, input.inbound_deg, input.leg_km ?? 8, input.side ?? 'right']);
        await apart();
        break;
    }
    case 'search_area': {
        const at = place(input);
        await tell(who, 'searchArea', [input.pattern, at.lat, at.lon, input.heading_deg ?? 0, input.size_km, input.spacing_km]);
        break;
    }
    case 'arrive_at': {
        const at = place(input);
        await tell(who, 'arriveAt', [at.lat, at.lon, input.in_seconds]);
        break;
    }
    case 'fly_line':
        await tell(who, 'flyLine', [input.points.map(p => ({ latitudeDeg: place(p).lat, longitudeDeg: place(p).lon, altitudeFt: p.altitude_ft, speedKt: 0 }))]);
        break;
    case 'use_tactic':
        seen([input.rival]);
        await tell(who, 'useTactic', [input.tactic, input.rival]);
        break;
    case 'team_tactic':
    case 'display': {
        const { needs, from } = { ...TEAM_TACTICS, ...DISPLAYS }[input.what];
        if (who.length < from) throw new Mistake(`${input.what} takes ${from} aircraft or more`);
        if (needs.includes('rivals') && ['patrol', 'sweep', 'escort', 'weave', 'lufbery', 'split', 'wingman'].indexOf(input.what) < 0 && !input.rivals) throw new Mistake(`${input.what} needs rivals`);
        for (const need of ['charge', 'text']) if (needs.includes(need) && !input[need]) throw new Mistake(`${input.what} needs ${need}`);
        const order = teamOrder(input.what, who, {
            rivals: input.rivals ? seen(input.rivals) : [], charge: input.charge ? seen([input.charge])[0] : '', text: input.text,
            point: needs.includes('point') ? place(input) : null, headingDeg: input.heading_deg ?? fleet.aircraft.get(who[0]).instruments.headingDeg, sizeKm: input.size_km,
        });
        await tell(who, 'flyTogether', [order]);
        break;
    }
    case 'tow_glider':
        await tell(who, input.let_go ? 'releaseRope' : 'towGlider', []);
        break;
    case 'smoke':
        await tell(who, 'setSmoke', [input.colour]);
        break;
    case 'chase':
        seen([input.target]);
        await tell(who, 'chase', [input.target, input.distance_m ?? 300]);
        break;
    case 'evade':
        await tell(who, 'evade', [seen(input.rivals)]);
        break;
    case 'mock_fight':
        await tell(who, 'mockFight', [seen(input.rivals)]);
        break;
    case 'drop_flares':
        await tell(who, 'dropFlares', [Math.round(input.count ?? 6)]);
        break;
    case 'fire_missile':
        seen([input.target]);
        await tell(who.filter(n => n !== input.target), 'fireMissile', [input.target]);
        break;
    case 'fire_bullets':
        await tell(who, 'fireBullets', [Math.round(input.count ?? 20)]);
        break;
    case 'break_something':
        await tell(who, 'fail', [input.failure, Math.round(input.engine ?? 0)]);
        break;
    case 'repair':
        await tell(who, 'repair', []);
        break;
    case 'level_off':
        await tell(who, 'levelOff', []);
        break;
    case 'add_aircraft': {
        const model = fleet.models.find(m => m.id === input.model);
        if (!model) throw new Mistake(`there is no model ${input.model}; there are ${fleet.models.map(m => m.id).join(', ')}`);
        const at = input.airport ? null : place(input);
        const reply = input.airport ? await fleet.spawnAtAirport({
            name: input.name, model: input.model, airport: input.airport, runway: input.runway ?? '', onFinal: input.about_to_land ?? false, team: input.team ?? 'neutral',
        }) : await fleet.spawn({
            name: input.name, model: input.model, latitudeDeg: at.lat, longitudeDeg: at.lon, altitudeFt: input.altitude_ft ?? model.cruiseAltitudeFt,
            headingDeg: input.heading_deg ?? 0, team: input.team ?? 'neutral',
        });
        if (!reply.accepted) throw new Mistake(reply.message);
        await fleet.until(() => fleet.aircraft.has(input.name), 5);
        return reply.message;
    }
    case 'remove_aircraft':
        for (const n of who) answers.push(`${n}: ${(await fleet.remove(n)).message}`);
        break;
    case 'add_unit': {
        const at = place(input), reply = await fleet.spawnUnit({ name: input.name, model: input.model, latitudeDeg: at.lat, longitudeDeg: at.lon, headingDeg: input.heading_deg ?? 0, speedKt: input.speed_kt ?? 0, team: input.team ?? 'neutral' });
        if (!reply.accepted) throw new Mistake(reply.message);
        await fleet.until(() => fleet.surface.has(input.name), 5);
        return reply.message;
    }
    case 'remove_unit':
        for (const n of knownUnits(input.units)) answers.push(`${n}: ${(await fleet.askSea('remove', n)).message}`);
        break;
    case 'ship_traffic': {
        const at = input.ships ? place(input) : { lat: 0, lon: 0 };
        return (await fleet.askSea('setTraffic', { latitudeDeg: at.lat, longitudeDeg: at.lon, radiusKm: input.radius_km ?? 40, ships: Math.round(input.ships) })).message;
    }
    case 'move_unit': {
        const names = knownUnits(input.units), length = n => fleet.surface.get(n).model.lengthM, needs = (value, what) => { if (value === undefined) throw new Mistake(`${input.how} needs ${what}`); return value; };
        switch (input.how) {
        case 'steer': await tellUnits(names, 'steer', [needs(input.heading_deg, 'heading_deg'), input.speed_kt ?? 0]); break;
        case 'speed': await tellUnits(names, 'setSpeed', [needs(input.speed_kt, 'speed_kt')]); break;
        case 'route': {
            const route = needs(input.points, 'points').map(place).map(p => ({ latitudeDeg: p.lat, longitudeDeg: p.lon }));
            await tellUnits(names, 'followRoute', [route, input.repeat ?? false]);
            break;
        }
        case 'go_to': {
            // Side by side, with room between them.
            const at = place(input), room = 3 * Math.max(...names.map(length));
            await tellUnits(names, 'holdPosition', (_, i) => { const p = pointFrom(at, 90, i * room); return [p.lat, p.lon]; });
            break;
        }
        case 'follow': {
            const leader = seen([needs(input.leader, 'leader')])[0], followers = names.filter(n => n !== leader);
            // Each one behind the one before it.
            await tellUnits(followers, 'follow', (n, i) => [i ? followers[i - 1] : leader, 0, input.distance_m ?? (fleet.surface.get(n).model.kind === 'ship' ? 600 : 40)]);
            break;
        }
        default: await tellUnits(names, input.how, []);
        }
        break;
    }
    case 'equip_unit': {
        const names = knownUnits(input.units), simple = {
            stow: ['stow'], lights: ['setLights', 'normal'], blackout: ['setLights', 'blackout'], no_lights: ['setLights', 'off'], open_hatch: ['openHatch', true], close_hatch: ['openHatch', false],
            ais_on: ['setAis', true], ais_off: ['setAis', false], repair: ['repair'],
        }[input.what];
        const at = n => { const { latitudeDeg: lat, longitudeDeg: lon } = fleet.find(n).instruments; return { lat, lon }; };
        if (simple) await tellUnits(names, simple[0], simple.slice(1));
        else if (input.what === 'fail') {
            if (!input.failure) throw new Mistake('fail needs failure');
            await tellUnits(names, 'fail', [input.failure, 0]);
        } else {
            if (input.towards) seen([input.towards]);
            else if (input.bearing_deg === undefined) throw new Mistake('aim needs bearing_deg or towards');
            await tellUnits(names, 'aim', n => [input.towards ? bearingTo(at(n), at(input.towards)) : input.bearing_deg, 0]);
        }
        break;
    }
    case 'set_weather':
        return (await fleet.setWeather(weatherOf(input))).message;
    case 'set_time': {
        const time = { frozen: input.frozen };
        if (input.sun) {
            // Without a point, where the first aircraft is.
            const first = fleet.aircraft.keys().next().value;
            const given = ['latitude', 'longitude', 'relative_to'].some(key => input[key] !== undefined);
            const seconds = sunTime(input.sun, fleet.dayTime.unixSeconds, place(given || !first ? input : { relative_to: first, bearing_deg: 0, distance_km: 0 }));
            if (seconds === null) return `The sun has no ${input.sun} there on that day.`;
            time.unixSeconds = seconds;
        } else if (input.utc) {
            time.unixSeconds = Date.parse(/(?:Z|[+-]\d\d:?\d\d)$/.test(input.utc) ? input.utc : `${input.utc}Z`) / 1000;
            if (!Number.isFinite(time.unixSeconds)) return 'utc has to be a date and time such as 2026-06-21T20:30:00Z.';
        }
        const reply = await fleet.setTime(time);
        return reply.accepted && time.unixSeconds !== undefined ? `It is ${dateText(time.unixSeconds)}.` : reply.message;
    }
    case 'wait':
        return `${await wait(input.seconds)}\n${picture(fleet)}`;
    }
    return answers.join('\n');
}
