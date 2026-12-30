// Everything that a ship or a ground vehicle can be told to do, for the menu: the same form as orders.js. And what the menu for a place on the ground
// offers about them.
import { bearingTo } from './fleet.js';
import { fill, form, number, options, pointPicker } from './forms.js';

const LIGHTS = { normal: 'Lights on', blackout: 'Blackout lights', off: 'No lights' };
export const BREAKDOWNS = {
    engineFailure: { name: 'Engine failure', short: 'Engine failure', note: 'It stops for good. A ship with another shaft sails on with that one.' },
    engineFire: { name: 'Engine fire', short: 'Engine fire', note: 'The crew shuts the engine down and puts the fire out.' },
    fuelLeak: { name: 'Fuel leak', short: 'Fuel leak', note: 'The tanks run dry after some minutes.' },
    steeringStuck: { name: 'Stuck steering', short: 'Steering stuck', note: 'It goes round in circles. The crew slows down.' },
    powerLoss: { name: 'Loss of power', short: 'No electricity', note: 'Nothing electric works, neither lights nor turret. A ship starts its generators again after a while.' },
    flooding: { name: 'Hole in the hull', short: 'Taking in water', note: 'Water comes in, and the ship lists. The crew closes one hole, but not many.' },
    trackLost: { name: 'Lost track or flat tyre', short: 'Track or tyre lost', note: 'It pulls to one side, or cannot move at all.' },
    coolantLeak: { name: 'Coolant leak', short: 'Coolant leak', note: 'The engine gets too hot after a while.' },
    brakeFailure: { name: 'Brake failure', short: 'Brakes failed', note: 'It only stops by rolling out.' },
};
export const breakdownsOf = ({ troubles = [], model }) => troubles.map(({ failure, engine, burning }) => {
    const { short } = BREAKDOWNS[failure];
    return `${failure === 'engineFire' && !burning ? 'Engine burnt out' : short}${engine && model.engines > 1 ? `, ${engine}` : ''}`;
});

// Whoever is on land thinks in km/h.
const KMH = 1.852;
const slow = unit => unit.kind === 'groundVehicle';
export const speedOf = unit => (slow(unit) ? `${Math.round(unit.instruments.speedKt * KMH)} km/h` : `${Math.round(unit.instruments.speedKt)} kt`);
export const dutyOf = ({ duty }) => [!duty.phase ? duty.task : duty.phase.includes(duty.task) ? duty.phase : `${duty.task}: ${duty.phase}`, duty.leader && `with ${duty.leader}`, duty.avoiding && `avoiding ${duty.avoiding}`].filter(Boolean).join(', ');

export function unitOrders(app, name) {
    const unit = app.fleet.surface.get(name);
    if (!unit) return {};
    const { model } = unit, ship = model.kind === 'ship', unitOf = slow(unit) ? 'km/h' : 'kt', knots = v => (slow(unit) ? v / KMH : v);
    const order = async (method, ...args) => [await app.orderUnit(name, method, ...args)];
    const plain = (title, text, method, args = [], note = '') => ({ title, show: (_, box) => { form(box, `${note && `<p class="note">${note}</p>`}<button>${text}</button>`, () => order(method, ...args)); } });
    const speedField = (title, value) => `<label>${title}, ${unitOf} <input name="speed" type="number" min="0" max="${Math.ceil(slow(unit) ? model.maxSpeedKt * KMH : model.maxSpeedKt)}" ${value === undefined ? 'placeholder="keep"' : `value="${Math.round(value)}"`}></label>`;
    const steer = (_, box) => {
        form(box, `<div class="row"><label>Heading, ° <input name="heading" type="number" min="0" max="360" required value="${Math.round(unit.instruments.headingDeg)}"></label>${speedField('Speed')}</div><button>Go this way</button>`,
            e => order('steer', number(e.heading), knots(number(e.speed))));
    };
    const speed = (_, box) => {
        form(box, `<div class="row">${speedField('Speed', unit.duty.targetSpeedKt * (slow(unit) ? KMH : 1))}<button>Set speed</button></div>`, e => order('setSpeed', knots(number(e.speed))));
    };
    const route = (_, box) => {
        let points = [];
        form(box, `<p class="note">Click the points on the map, one after the other.</p><label class="check"><input name="repeat" type="checkbox"> Again and again</label><button>Follow the route</button>`,
            e => (points.length ? order('followRoute', points.map(p => ({ latitudeDeg: p.lat, longitudeDeg: p.lon })), e.repeat.checked) : (app.flash('Click at least one point on the map first.'), null)));
        app.place(`Click the route of ${name} on the map`, marked => { points = marked; });
    };
    const goTo = (_, box) => {
        const f = form(box, '<div class="row"><button type="button" data-pick>Mark the place</button><button disabled>Go there and stay</button></div>', () => order('holdPosition', to.at.lat, to.at.lon));
        const send = f.querySelector('button:not([data-pick])'), to = pointPicker(app, f.querySelector('[data-pick]'), `Click where ${name} shall go`, () => { send.disabled = false; });
        f.querySelector('[data-pick]').click();
    };
    const follow = (_, box) => {
        const far = ship ? 600 : 40;
        const f = form(box, `<label>Whom <select name="leader" required></select></label>
            <div class="row"><label>Behind, m <input name="behind" type="number" min="0" max="20000" value="${far}" required></label><label>To the right, m <input name="right" type="number" min="-20000" max="20000" value="0" required></label></div>
            <button>Follow</button>`, e => order('follow', e.leader.value, number(e.right), number(e.behind)));
        const renew = () => fill(f.elements.leader, [...app.fleet.surface.values()].filter(u => u.name !== name && u.kind === unit.kind).concat(app.fleet.strangers.filter(c => c.kind === unit.kind)), app);
        renew();
        return { renew };
    };
    const aim = (_, box) => {
        form(box, `<p class="note">It is only there to be seen, and stays on this bearing however the hull turns.</p>
            <div class="row"><label>Bearing, ° <input name="bearing" type="number" min="0" max="360" required value="${Math.round((unit.instruments.headingDeg + unit.instruments.turretDeg + 360) % 360)}"></label>
            <label>Up, ° <input name="up" type="number" min="-10" max="80" value="0"></label></div><button>Turn it</button>`, e => order('aim', number(e.bearing), number(e.up)));
    };
    const breakdown = id => ({ title: BREAKDOWNS[id].name, show: (_, box) => { form(box, `<p class="note">${BREAKDOWNS[id].note}</p><button>Break it</button>`, () => order('fail', id, 0)); } });
    const lights = Object.entries(LIGHTS).filter(([id]) => id !== 'blackout' || !ship).map(([id, title]) => [id, plain(title, title, 'setLights', [id])]);
    return {
        Go: { '': {
            steer: { title: 'Heading and speed', show: steer }, speed: { title: 'Speed', show: speed }, route: { title: 'Route', show: route }, goTo: { title: 'To a place', show: goTo },
            follow: { title: ship ? 'Follow a ship' : 'Follow in a column', show: follow }, stop: plain('Stop', 'Stop', 'stop'),
            ...(ship && { anchor: plain('Anchor', 'Let go the anchor', 'anchor', [], 'It stops first. Any order to go somewhere weighs the anchor again.') }),
        } },
        'On board': {
            ...(model.turret && { Turret: { aim: { title: 'Turn the turret', show: aim }, stow: plain('Turret to the front', 'Turn it to the front', 'stow') } }),
            Lights: Object.fromEntries(lights),
            ...((model.hatch || ship) && { Other: {
                ...(model.hatch && { hatch: unit.duty.hatchOpen ? plain('Close the hatch', 'Close it', 'openHatch', [false]) : plain('Open the hatch', 'Open it', 'openHatch', [true]) }),
                ...(ship && { ais: unit.duty.ais ? plain('Switch AIS off', 'Switch it off', 'setAis', [false], 'It does not tell the others any more who and where it is.') : plain('Switch AIS on', 'Switch it on', 'setAis', [true], 'It tells the others who and where it is.') }),
            } }),
        },
        Failures: { '': { ...Object.fromEntries(model.failures.map(id => [id, breakdown(id)])), repair: plain('Repair', 'Repair everything', 'repair', [], 'Everything works again.') } },
    };
}

const KINDS = { ship: 'Ships', vehicle: 'Vehicles' };
export const modelOptions = models => Object.entries(KINDS).map(([kind, title]) => `<optgroup label="${title}">${options(Object.fromEntries(models.filter(m => m.kind === kind).map(m => [m.id, m.name])))}</optgroup>`).join('');
export function freeName(fleet, id) {
    let n = 1;
    while (fleet.find(`${id}_${n}`)) ++n;
    return `${id}_${n}`;
}

// For the menu of a place on the ground.
export function surfaceHere(app, spot) {
    const { fleet } = app, unit = fleet.surface.get(app.unit);
    if (!fleet.sea?.models) return {};
    const add = model => ({ title: model.name, show: (_, box, at) => {
        form(box, `<div class="row"><label>Name <input name="name" required pattern="[A-Za-z][A-Za-z0-9_]*" value="${freeName(fleet, model.id)}"></label><label>Team <select name="team"><option>neutral</option><option>blue</option><option>red</option></select></label></div>
            <div class="row"><label>Heading, ° <input name="heading" type="number" min="0" max="360" value="0" required></label><button>Add</button></div>`,
        async e => [await app.addUnit({ name: e.name.value, model: model.id, team: e.team.value, headingDeg: number(e.heading), latitudeDeg: at.lat, longitudeDeg: at.lon })]);
    } });
    const to = unit && { lat: unit.instruments.latitudeDeg, lon: unit.instruments.longitudeDeg };
    return { 'Ships, vehicles': {
        ...(unit && { [app.unit]: {
            go: { title: `Send ${app.unit} here`, show: (_, box, at) => { form(box, '<button>Go there and stay</button>', async () => [await app.orderUnit(unit.name, 'holdPosition', at.lat, at.lon)]); } },
            ...(unit.model.turret && { aim: { title: 'Turn its turret here', show: (_, box, at) => { form(box, '<button>Turn it</button>', async () => [await app.orderUnit(unit.name, 'aim', bearingTo(to, at), 0)]); } } }),
        } }),
        ...Object.fromEntries(Object.entries(KINDS).map(([kind, title]) => [`Add: ${title.toLowerCase()}`, Object.fromEntries(fleet.sea.models.filter(m => m.kind === kind).map(m => [m.id, add(m)]))])),
    } };
}
