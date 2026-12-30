// What can be done at a place on the ground, for the menu that opens with a right click there. The same form as orders.js:
// { name of a combo box: { a heading in it, or '': { id: { title, show(app, box, spot), off } } } }. show() fills `box` with what the order still
// needs; the event `ordered` with [{ accepted, message }], which form() sends, ends it.
//
// To add something here, write a function (app, spot) that returns such combo boxes and put it into OFFERS. Leave out what cannot be used now, so that
// the menu stays short.
import { form, number } from './forms.js';
import { PLACE_KM, SKIES, placeAt, placeName, skyOver } from './skies.js';

const SIZES = { small: 'Small', medium: 'Medium', large: 'Large' };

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

// A weather of its own for this place. Finer than by these names it goes in More > World > Weather and time.
const weather = ({ fleet }, spot) => {
    const there = placeAt(fleet.localWeather, spot);
    return {
        'Weather here': {
            '': there && { end: {
                title: `End “${there.name}”`,
                show: (app, box) => { form(box, '<button>As everywhere else</button>', async () => [await fleet.removeLocalWeather(there.name)]); },
            } },
            'A new one': Object.fromEntries(Object.entries(SKIES).map(([id, { name }]) => [id, {
                title: name,
                show: (app, box, at) => {
                    form(box, `<label>Up to, km around <input name="radius" type="number" min="1" max="300" step="any" value="${PLACE_KM}" required></label><button>Set the weather here</button>`,
                        async ({ radius }) => [await fleet.setLocalWeather({
                            name: placeName(id, fleet.localWeather), latitudeDeg: at.lat, longitudeDeg: at.lon, radiusKm: number(radius, PLACE_KM), weather: skyOver(id, app.world.heightAt(at) / 0.3048),
                        })]);
                },
            }])),
        },
    };
};

const OFFERS = [explosions, weather];

// spot: { lat, lon }. Whoever finds out more about it may set its `name` and `about`, lines of text for the top of the menu, and call `changed`.
export function groundOrders(app, spot, changed) {
    return { orders: () => Object.assign({}, ...OFFERS.map(offer => offer(app, spot))) };
}
