// What can be done at a place on the ground, for the menu that opens with a right click there. The same form as orders.js:
// { name of a combo box: { a heading in it, or '': { id: { title, show(app, box, spot), off } } } }. show() fills `box` with what the order still
// needs; the event `ordered` with [{ accepted, message }], which form() sends, ends it.
//
// To add something here, write a function (app, spot) that returns such combo boxes and put it into OFFERS. Leave out what cannot be used now, so that
// the menu stays short.
import { form } from './forms.js';
import { surfaceHere } from './surface_orders.js';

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

const OFFERS = [surfaceHere, explosions];

// spot: { lat, lon }. Whoever finds out more about it may set its `name` and `about`, lines of text for the top of the menu, and call `changed`.
export function groundOrders(app, spot, changed) {
    return { orders: () => Object.assign({}, ...OFFERS.map(offer => offer(app, spot))) };
}
