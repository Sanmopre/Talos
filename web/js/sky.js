// The dialog for the weather, everywhere or around one place, and for the time of day. Aircraft feel the wind and the turbulence, everything else is for Iris to show.
import { CLOUDS, DAY_TIMES, GROUNDS, PLACE_KM, PRECIPITATIONS, SEAS, SKIES, placeName, skyOver, sunTime } from './skies.js';

const LAYERS = 3;
const NUMBERS = ['windFromDeg', 'windKt', 'turbulence', 'precipitationMmH', 'visibilityKm', 'fogTopFt', 'fogVisibilityM', 'seaState'];

export function sky(app, dialog, tell) {
    const { fleet } = app, form = dialog.querySelector('form'), f = form.elements;
    const options = (select, names) => select.append(...Object.entries(names).map(([id, name]) => new Option(name, id)));
    options(f.precipitation, PRECIPITATIONS);
    options(f.seaState, SEAS);
    options(f.ground, GROUNDS);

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
    let kind = ''; // of the weather whose button was pressed last, for the name of a new place
    const place = () => fleet.localWeather.find(p => `at ${p.name}` === f.where.value);
    const put = weather => {
        for (const key of NUMBERS) if (key in weather) f[key].value = Math.round(weather[key] * 100) / 100;
        if ('turbulence' in weather) f.turbulence.value = [0, 1, 3, 5, 7].reduce((a, b) => (Math.abs(b - weather.turbulence) < Math.abs(a - weather.turbulence) ? b : a));
        if ('snowDepthCm' in weather) f.snowDepthCm.value = weather.snowDepthCm < 0 ? '' : Math.round(weather.snowDepthCm * 10) / 10;
        if ('ground' in weather) f.ground.value = weather.ground;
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
        const b = button('#skies', name, () => {
            const p = !f.moved.checked && place(), at = p ? { lat: p.latitudeDeg, lon: p.longitudeDeg } : app.world.centre;
            put(skyOver(id, app.world.heightAt(at) / 0.3048));
            kind = id;
            light(b);
        });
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
        snowDepthCm: f.snowDepthCm.value === '' ? -1 : Number(f.snowDepthCm.value), ground: f.ground.value,
        clouds: Array.from({ length: LAYERS }, (_, k) => k + 1).filter(i => f[`cloud${i}`].value)
            .map(i => ({ kind: f[`cloud${i}`].value, coverPercent: Number(f[`cover${i}`].value), baseFt: Number(f[`base${i}`].value), topFt: Number(f[`top${i}`].value) })),
    });
    // Only what was changed here is sent, as the clock runs on meanwhile and others can change the weather too.
    dialog.onclose = async () => {
        const wanted = f.where.value, old = place();
        if (dialog.returnValue === 'remove' && old) tell('Weather', (await fleet.removeLocalWeather(old.name)).message);
        if (dialog.returnValue !== 'ok') return;
        const now = read(), change = Object.fromEntries(Object.entries(now).filter(([key, value]) => JSON.stringify(value) !== JSON.stringify(filled[key])));
        if (wanted !== 'everywhere') {
            // Somebody else may have ended it meanwhile.
            if (wanted !== 'new' && !old) return tell('Weather', 'this place has the weather of everywhere else again');
            const { lat, lon } = old && !f.moved.checked ? { lat: old.latitudeDeg, lon: old.longitudeDeg } : app.world.centre;
            return tell('Weather', (await fleet.setLocalWeather({
                name: old?.name ?? placeName(kind, fleet.localWeather), latitudeDeg: lat, longitudeDeg: lon, radiusKm: Number(f.radiusKm.value) || PLACE_KM, weather: { ...old?.weather, ...change },
            })).message);
        }
        if (Object.keys(change).length) tell('Weather', (await fleet.setWeather(change)).message);
        const moved = `${f.date.value} ${f.clock.value}` !== clock;
        if (moved || f.frozen.checked !== fleet.dayTime.frozen)
            tell('Time', (await fleet.setTime({ ...(moved && { unixSeconds: timeIn() }), frozen: f.frozen.checked })).message);
    };
    // Fills in the weather of what is chosen under "Where". A new place begins with the one of everywhere.
    const choose = () => {
        const p = place(), about = { place: f.where.value !== 'everywhere', old: Boolean(p), world: f.where.value === 'everywhere' };
        for (const part of dialog.querySelectorAll('[data-of]')) part.hidden = !about[part.dataset.of];
        f.radiusKm.required = about.place;
        f.date.required = f.clock.required = about.world;
        f.radiusKm.value = p?.radiusKm ?? PLACE_KM;
        f.moved.checked = false;
        kind = '';
        light(null);
        put(p?.weather ?? fleet.weather);
        filled = read();
    };
    f.where.onchange = choose;
    return {
        fill() {
            f.where.replaceChildren(new Option('Everywhere', 'everywhere'), ...fleet.localWeather.map(p => new Option(p.name, `at ${p.name}`)), new Option('New, in this view', 'new'));
            choose();
            const { unixSeconds, frozen } = fleet.dayTime;
            putTime(unixSeconds);
            f.frozen.checked = frozen;
            clock = `${f.date.value} ${f.clock.value}`;
        },
    };
}
