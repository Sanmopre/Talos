// The dialog for the buildings and lights of the whole world. Those of one place are in the menu of a right click there (ground_orders.js).
import { options } from './forms.js';
import { EVERYWHERE, LEVELS, buildingText } from './scenery.js';

const MOST = 40; // buildings in the list

export function sceneryPanel(app, dialog, tell) {
    const { scenery } = app.fleet, $ = id => dialog.querySelector(`#scenery_${id}`);
    const run = async what => { const reply = await what; if (!reply.accepted) tell('Iris', reply.message); };
    const row = (text, act, name) => {
        const item = document.createElement('li'), button = Object.assign(document.createElement('button'), { type: 'button', textContent: name, className: 'quiet', onclick: act });
        button.setAttribute('aria-label', `${name}: ${text}`);
        item.append(Object.assign(document.createElement('span'), { textContent: text }), button);
        return item;
    };

    const switches = Object.entries(EVERYWHERE).map(([id, { title, groups }]) => {
        const label = document.createElement('label'), select = document.createElement('select');
        select.innerHTML = options(LEVELS);
        select.onchange = () => run(scenery.setEverywhere(id, Number(select.value)));
        label.append(title, ' ', select);
        $('lights').append(label);
        // Somebody else may have set a brightness that is not in the list.
        return () => { const now = scenery.level(groups[0]); select.value = Object.keys(LEVELS).reduce((a, b) => (Math.abs(b - now) < Math.abs(a - now) ? b : a)); };
    });
    $('normal').onclick = () => run(scenery.resetLights());
    $('repair').onclick = () => run(scenery.resetBuildings());
    $('damage').onchange = () => run(scenery.setDamage($('damage').checked));

    let turn = 0;
    async function show() {
        const mine = ++turn, { changed } = scenery;
        const names = await Promise.all(changed.slice(0, MOST).map(async ({ ref, state }) => { const b = await scenery.building(ref); return [ref, `${b ? buildingText(b) : ref}, ${state}`]; }));
        if (mine !== turn) return;
        $('note').textContent = scenery.canLight ? '' : app.fleet.iris ? 'This Iris is too old for it: it needs the interface version 1.4.' : 'Iris is not here. The buildings and lights are in its picture.';
        $('note').hidden = scenery.canLight;
        $('lights').inert = !scenery.canLight;
        for (const update of switches) update();
        $('areas').replaceChildren(...scenery.areas.map(a => {
            const near = app.world.chart.nearest({ lat: a.latitude, lon: a.longitude }), size = a.radius < 1000 ? `${Math.round(a.radius)} m` : `${Number((a.radius / 1000).toFixed(1))} km`;
            return row(`${a.level === 0 ? 'Dark' : `${Math.round(100 * a.level)} %`} within ${size}${near && near.metres < 50000 ? `, near ${near.name}` : ''}`, () => run(scenery.removeArea(a.name)), 'End');
        }));
        $('normal').disabled = scenery.allLit;
        $('buildings').hidden = !scenery.canBuild;
        $('damage').checked = scenery.buildings?.detonationDamage ?? false;
        $('repair').disabled = !changed.length;
        $('changed').replaceChildren(...names.map(([ref, text]) => row(text, () => run(scenery.setBuilding(ref, 'intact')), 'Repair')));
        $('more').hidden = changed.length <= MOST;
        $('more').textContent = `and ${changed.length - MOST} more`;
    }
    scenery.addEventListener('changed', () => { if (dialog.open) show(); });
    return { show };
}
