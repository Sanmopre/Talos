// What can be done at a place on the ground, for the menu that opens with a right click there. The same form as orders.js:
// { name of a combo box: { a heading in it, or '': { id: { title, show(app, box, spot), off } } } }. show() fills `box` with what the order still
// needs; the event `ordered` with [{ accepted, message }], which form() sends, ends it.
//
// To add something here, write a function (app, spot) that returns such combo boxes and put it into OFFERS. Leave out what cannot be used now, so that
// the menu stays short.
import { form, options } from './forms.js';
import { LEVELS, STATES, buildingText, factsText } from './scenery.js';

const SIZES = { small: 'Small', medium: 'Medium', large: 'Large' };
const RADII = { 200: '200 m', 500: '500 m', 1000: '1 km', 2000: '2 km', 5000: '5 km', 20000: '20 km' };

const brightness = now => `<label>Brightness <select name="level">${options(LEVELS).replace(now > 0 ? 'value="0.0"' : 'value="1.0"', '$& selected')}</select></label>`;

function buildings(app, { building: b }) {
    const others = b?.availableStates.filter(state => state !== b.state) ?? [];
    if (!others.length) return {};
    return {
        Building: {
            '': Object.fromEntries(others.map(state => [state, {
                title: STATES[state],
                show: (_, box) => { form(box, `<button>${{ intact: 'Repair it', damaged: 'Damage it', collapsed: 'Bring it down' }[state]}</button>`, async () => [await app.fleet.scenery.setBuilding(b.ref, state)]); },
            }])),
        },
    };
}

function lights(app, spot) {
    const { scenery } = app.fleet;
    if (!scenery?.canLight) return {};
    const areas = scenery.areasAt(spot), airport = scenery.airportAt(spot);
    const switched = (title, group) => ({
        title, show: (_, box) => { form(box, `${brightness(scenery.level(group))}<button>Set the lights</button>`, async f => [await scenery.setLights(group, Number(f.level.value))]); },
    });
    return {
        Lights: {
            '': {
                area: {
                    title: 'City around here',
                    show: (_, box) => {
                        form(box, `<label>Within <select name="radius">${options(RADII).replace('value="1000"', '$& selected')}</select></label>${brightness(1)}<button>Set the lights</button>`,
                            async f => [await scenery.setArea(spot, Number(f.radius.value), Number(f.level.value))]);
                    },
                },
                ...(areas.length && {
                    back: {
                        title: 'Back to normal here',
                        show: (_, box) => { form(box, '<button>Switch them on again</button>', async () => { const replies = []; for (const { name } of areas) replies.push(await scenery.removeArea(name)); return replies; }); },
                    },
                }),
            },
            ...(airport && { [airport.name]: { airport: switched('Whole airport', airport.group), ...Object.fromEntries(airport.parts.map(({ group, title }) => [group, switched(title, group)])) } }),
        },
    };
}

const explosions = () => ({
    Explosion: {
        '': Object.fromEntries(Object.entries(SIZES).map(([size, title]) => [size, {
            title,
            show: (app, box, at) => {
                form(box, '<p class="note">It harms no aircraft.</p><button>Set it off</button>', async () => [await app.fleet.detonate(at.lat, at.lon, app.world.heightAt(at) / 0.3048, size)]);
            },
        }])),
    },
});

const OFFERS = [buildings, lights, explosions];

// spot: { lat, lon }, and { eye, beyond }, the line on which the mouse points, if the view shows more than the bare ground. Whoever finds out more
// about it may set its `name` and `about`, lines of text for the top of the menu, and call `changed`.
export function groundOrders(app, spot, changed) {
    app.fleet.scenery?.buildingAt(spot, spot.eye, spot.beyond).then(building => {
        if (!building) return;
        const only = building.availableStates.length < 2 && 'There is no damaged version of it';
        Object.assign(spot, { building, name: buildingText(building), about: [factsText(building), only].filter(Boolean).join('\n') });
        changed();
    });
    return { orders: () => Object.assign({}, ...OFFERS.map(offer => offer(app, spot))) };
}
