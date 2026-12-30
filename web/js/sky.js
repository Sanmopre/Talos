// The dialog for the weather and the time of day. Aircraft feel the wind and the turbulence, everything else is for Iris to show.
import { CLOUDS, DAY_TIMES, PRECIPITATIONS, SEAS, SKIES, skyOver, sunTime } from './skies.js';

const LAYERS = 3;
const NUMBERS = ['windFromDeg', 'windKt', 'turbulence', 'precipitationMmH', 'visibilityKm', 'fogTopFt', 'fogVisibilityM', 'seaState'];

export function sky(app, dialog, tell) {
    const { fleet } = app, form = dialog.querySelector('form'), f = form.elements;
    const options = (select, names) => select.append(...Object.entries(names).map(([id, name]) => new Option(name, id)));
    options(f.precipitation, PRECIPITATIONS);
    options(f.seaState, SEAS);

    const box = dialog.querySelector('#cloud_layers');
    for (let i = 1; i <= LAYERS; ++i) {
        const row = document.createElement('div');
        row.className = 'cloud';
        row.setAttribute('role', 'group');
        row.setAttribute('aria-label', `Clouds ${i}`);
        const kind = document.createElement('select');
        kind.name = `cloud${i}`;
        kind.setAttribute('aria-label', 'Clouds');
        options(kind, { '': `Clouds ${i}: none`, ...CLOUDS });
        const number = (name, label, most) => {
            const field = document.createElement('input');
            Object.assign(field, { type: 'number', name: `${name}${i}`, min: 0, max: most, step: 'any', title: label });
            field.setAttribute('aria-label', label);
            return field;
        };
        const values = [number('cover', 'Cover, %', 100), number('base', 'Base, ft', 60000), number('top', 'Top, ft', 60000)];
        const about = () => { for (const v of values) { v.hidden = !kind.value; v.required = Boolean(kind.value); } };
        kind.onchange = () => {
            if (kind.value && !values[2].value) values.forEach((v, k) => { v.value = kind.value === 'cirrus' ? [50, 30000, 32000][k] : [50, 5000 * i, 5000 * i + 3000][k]; });
            about();
        };
        row.append(kind, ...values);
        box.append(row);
    }

    let filled = {}, clock = '';
    const put = weather => {
        for (const key of NUMBERS) if (key in weather) f[key].value = Math.round(weather[key] * 100) / 100;
        if ('turbulence' in weather) f.turbulence.value = [0, 1, 3, 5, 7].reduce((a, b) => (Math.abs(b - weather.turbulence) < Math.abs(a - weather.turbulence) ? b : a));
        if ('precipitation' in weather) f.precipitation.value = weather.precipitation;
        for (let i = 1; weather.clouds && i <= LAYERS; ++i) {
            const c = weather.clouds[i - 1];
            f[`cloud${i}`].value = c?.kind ?? '';
            for (const [name, key] of [['cover', 'coverPercent'], ['base', 'baseFt'], ['top', 'topFt']]) f[`${name}${i}`].value = c ? Math.round(c[key]) : '';
            f[`cloud${i}`].onchange();
        }
    };
    const putTime = unixSeconds => {
        const text = new Date(unixSeconds * 1000).toISOString();
        f.date.value = text.slice(0, 10);
        f.clock.value = text.slice(11, 19);
    };
    const timeIn = () => Date.parse(`${f.date.value}T${f.clock.value.padEnd(8, ':00')}Z`) / 1000;

    const button = (parent, name, act) => {
        const b = document.createElement('button');
        Object.assign(b, { type: 'button', textContent: name, onclick: act });
        dialog.querySelector(parent).append(b);
        return b;
    };
    // The one that was pressed stays lit, as its values may be folded away.
    const light = pressed => { for (const b of dialog.querySelectorAll('#skies button')) b.setAttribute('aria-pressed', b === pressed); };
    // A value that cannot be is shown, not kept out of sight.
    form.addEventListener('invalid', e => { const part = e.target.closest('details'); if (part) part.open = true; }, true);
    for (const [id, { name }] of Object.entries(SKIES)) {
        const b = button('#skies', name, () => { put(skyOver(id, app.world.heightAt(app.world.centre) / 0.3048)); light(b); });
    }
    for (const [id, name] of Object.entries(DAY_TIMES)) {
        button('#day_times', name, () => {
            const seconds = sunTime(id, timeIn() || fleet.dayTime.unixSeconds, app.world.centre);
            if (seconds === null) tell('Time', `There is no ${id} here on this day`);
            else putTime(seconds);
        });
    }

    const read = () => ({
        ...Object.fromEntries(NUMBERS.map(key => [key, Number(f[key].value)])), precipitation: f.precipitation.value,
        clouds: Array.from({ length: LAYERS }, (_, k) => k + 1).filter(i => f[`cloud${i}`].value)
            .map(i => ({ kind: f[`cloud${i}`].value, coverPercent: Number(f[`cover${i}`].value), baseFt: Number(f[`base${i}`].value), topFt: Number(f[`top${i}`].value) })),
    });
    // Only what was changed here is sent, as the clock runs on meanwhile and others can change the weather too.
    dialog.onclose = async () => {
        if (dialog.returnValue !== 'ok') return;
        const now = read(), change = Object.fromEntries(Object.entries(now).filter(([key, value]) => JSON.stringify(value) !== JSON.stringify(filled[key])));
        if (Object.keys(change).length) tell('Weather', (await fleet.setWeather(change)).message);
        const moved = `${f.date.value} ${f.clock.value}` !== clock;
        if (moved || f.frozen.checked !== fleet.dayTime.frozen)
            tell('Time', (await fleet.setTime({ ...(moved && { unixSeconds: timeIn() }), frozen: f.frozen.checked })).message);
    };
    return {
        fill() {
            light(null);
            put(fleet.weather);
            const { unixSeconds, frozen } = fleet.dayTime;
            putTime(unixSeconds);
            f.frozen.checked = frozen;
            filled = read();
            clock = `${f.date.value} ${f.clock.value}`;
        },
    };
}
