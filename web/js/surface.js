// Ships and ground vehicles on the page: their rows in the list, the instruments of the one that is chosen, and the dialog More > World > Ships and vehicles.
import { breakdownsOf, dutyOf, freeName, modelOptions, speedOf } from './surface_orders.js';

const NEAR = 40; // km around the middle of the view, to begin with
const write = (element, text) => { if (element.textContent !== text) element.textContent = text; };
const el = (tag, props) => Object.assign(document.createElement(tag), props);

export class Surface {
    #app;
    #$;
    #rows = new Map();
    #numbers = {};
    #form;

    // rowOf(row, name) adds what every row of a list can do.
    constructor(app, $, rowOf) {
        Object.assign(this, { rowOf });
        this.#app = app;
        this.#$ = $;
        const { fleet } = app;
        for (const text of ['Speed', 'Heading', 'Fuel', 'Damage']) {
            this.#numbers[text] = el('dd');
            $('unit_numbers').append(el('dt', { textContent: text }), this.#numbers[text]);
        }
        this.#form = $('surface').querySelector('form').elements;
        const form = this.#form;
        form.model.onchange = () => { form.name.value = freeName(fleet, form.model.value); };
        $('surface').querySelector('form').onsubmit = e => {
            e.preventDefault();
            const { lat, lon } = app.world.centre;
            this.#say(app.addUnit({ name: form.name.value, model: form.model.value, team: form.team.value, headingDeg: Number(form.heading.value), latitudeDeg: lat, longitudeDeg: lon }), true);
        };
        const area = () => ({ latitudeDeg: app.world.centre.lat, longitudeDeg: app.world.centre.lon, radiusKm: Number(form.radius.value) || NEAR });
        $('traffic_set').onclick = () => this.#say(fleet.askSea('setTraffic', { ...area(), ships: Math.round(Number(form.ships.value)) }));
        $('traffic_none').onclick = () => this.#say(fleet.askSea('setTraffic', { ...fleet.sea.traffic, ships: 0 }));
        $('ais_set').onclick = () => this.#say(fleet.askSea('setAisArea', fleet.sea.aisArea.on ? { ...fleet.sea.aisArea, on: false } : { ...area(), on: true }));
        $('surface_close').onclick = () => $('surface').close();
        fleet.addEventListener('sea', () => { if ($('surface').open) this.#status(); });
    }

    // Before the dialog opens.
    prepare() {
        const form = this.#form, { sea } = this.#app.fleet, there = Boolean(sea?.models);
        this.#$('surface_problem').textContent = there ? '' : 'This TALOS has no surfaceManager in its configuration.';
        for (const input of form) input.disabled = !there && input.id !== 'surface_close';
        if (!there) return;
        if (!form.model.options.length) form.model.innerHTML = modelOptions(sea.models);
        form.model.onchange();
        if (sea.traffic.ships) form.ships.value = sea.traffic.ships;
        this.#status();
    }

    async #say(answer, close = false) {
        const problem = this.#$('surface_problem');
        problem.textContent = '';
        const { accepted, message } = await Promise.resolve(answer).catch(error => ({ accepted: false, message: error.message }));
        if (!accepted) problem.textContent = message;
        else if (close) this.#$('surface').close();
    }

    #status() {
        const { traffic, aisArea, aisStatus, aisFeed } = this.#app.fleet.sea, $ = this.#$, none = !aisFeed || aisFeed.kind === 'none';
        write($('traffic_now'), traffic.ships ? `${traffic.ships} ships sail within ${Math.round(traffic.radiusKm)} km of ${traffic.latitudeDeg.toFixed(2)}, ${traffic.longitudeDeg.toFixed(2)}.` : 'None now.');
        $('traffic_none').disabled = !traffic.ships;
        write($('ais_now'), none ? 'There is no receiver: name one under aisFeed of surfaceManager in talos.yaml.'
            : !aisArea.on ? `From the receiver at ${aisFeed.kind === 'udp' ? 'port' : aisFeed.host} ${aisFeed.port}. It is off.`
                : aisStatus.connected ? `Connected: ${aisStatus.messages} messages a second, ${aisStatus.ships} ships within ${Math.round(aisArea.radiusKm)} km.` : `Not connected${aisStatus.problem ? `: ${aisStatus.problem}` : ' yet'}.`);
        write($('ais_set'), aisArea.on ? 'Switch it off' : 'Show them around here');
        $('ais_set').disabled = none;
    }

    // The rows of the list, one for each of ours.
    list() {
        const { fleet } = this.#app, list = this.#$('units_list');
        for (const [name, row] of this.#rows) {
            if (fleet.surface.has(name)) continue;
            row.parentElement.remove();
            this.#rows.delete(name);
        }
        for (const [name, unit] of fleet.surface) {
            if (this.#rows.has(name)) continue;
            const row = el('button', { innerHTML: '<b></b><span class="num"></span><small></small>', title: unit.model.name }), item = el('li');
            row.dataset.team = unit.team;
            row.firstChild.textContent = name;
            this.rowOf(row, name);
            item.append(row);
            list.append(item);
            this.#rows.set(name, row);
        }
        this.#$('units').hidden = !fleet.surface.size;
    }

    // Everything that changes while time passes.
    show() {
        const { fleet, unit: chosen } = this.#app, $ = this.#$, unit = fleet.surface.get(chosen);
        for (const [name, row] of this.#rows) {
            const its = fleet.surface.get(name);
            if (!its) continue;
            row.setAttribute('aria-pressed', name === chosen);
            write(row.children[1], speedOf(its));
            write(row.children[2], [...breakdownsOf(its), dutyOf(its)].join(', '));
            row.classList.toggle('broken', Boolean(its.troubles?.length));
        }
        $('unit').hidden = !unit;
        if (!unit) return;
        write($('unit_who'), `${unit.name}, ${unit.model.name}`);
        write($('unit_task'), dutyOf(unit));
        const numbers = this.#numbers, { duty, instruments: i } = unit;
        write(numbers.Speed, speedOf(unit));
        write(numbers.Heading, `${String(Math.round(i.headingDeg) % 360).padStart(3, '0')}°`);
        write(numbers.Fuel, `${Math.round(duty.fuelPercent)} %`);
        write(numbers.Damage, `${Math.round(duty.damagePercent)} %`);
        const troubles = breakdownsOf(unit);
        $('unit_troubles').hidden = !troubles.length;
        if ($('unit_troubles').dataset.key !== troubles.join()) {
            $('unit_troubles').dataset.key = troubles.join();
            $('unit_troubles').replaceChildren(...troubles.map(textContent => el('li', { textContent })));
        }
        this.#gauges(unit);
    }

    // One part for each system, closed until somebody wants to see it.
    #gauges({ name, gauges }) {
        const box = this.#$('unit_systems'), key = JSON.stringify([name, gauges.map(g => [g.system, g.name])]);
        if (box.dataset.key !== key) {
            const open = new Set([...box.querySelectorAll('details[open]')].map(d => d.dataset.system)), parts = new Map();
            box.dataset.key = key;
            for (const g of gauges) {
                if (!parts.has(g.system)) {
                    const part = el('details', { open: open.has(g.system) });
                    part.dataset.system = g.system;
                    part.append(el('summary', { textContent: g.system }), el('dl', { className: 'numbers' }));
                    parts.set(g.system, part);
                }
                parts.get(g.system).lastChild.append(el('dt', { textContent: g.name }), el('dd'));
            }
            box.replaceChildren(...parts.values());
        }
        const values = box.querySelectorAll('dd'), worst = {};
        gauges.forEach((g, i) => {
            const digits = Math.abs(g.value) < 10 && !Number.isInteger(g.value) ? 1 : 0;
            write(values[i], g.unit === 'damaged' ? (g.value ? g.value.toFixed(0) + ' lost' : 'good') : `${g.value.toFixed(digits)} ${g.unit}`);
            if (values[i].dataset.level !== g.level) values[i].dataset.level = g.level;
            if (g.level === 'alarm' || (g.level === 'warning' && worst[g.system] !== 'alarm')) worst[g.system] = g.level;
        });
        for (const part of box.children) if (part.dataset.level !== (worst[part.dataset.system] ?? '')) part.dataset.level = worst[part.dataset.system] ?? '';
    }
}
