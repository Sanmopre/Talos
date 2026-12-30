// Kinds of weather by name, places with a weather of their own, times of day by the sun, and both in words. The page, the assistant and the commander share them.
import { distanceBetween } from './fleet.js';

const layer = (kind, coverPercent, baseFt, topFt) => ({ kind, coverPercent, baseFt, topFt });
const dry = { clouds: [], precipitation: 'none', precipitationMmH: 0, visibilityKm: 0, fogTopFt: 0, fogVisibilityM: 300 };

// What each changes. Those without a wind leave the wind as it is.
export const SKIES = {
    clear: { name: 'Clear', weather: dry },
    fair: { name: 'Fair', weather: { ...dry, clouds: [layer('cumulus', 40, 8000, 20000)] } },
    overcast: { name: 'Overcast', weather: { ...dry, clouds: [layer('stratus', 100, 5000, 9000)], visibilityKm: 25 } },
    rain: { name: 'Rain', weather: { ...dry, clouds: [layer('stratus', 100, 3500, 9000)], precipitation: 'rain', precipitationMmH: 5, visibilityKm: 8 } },
    storm: { name: 'Storm', weather: { ...dry, clouds: [layer('cumulus', 95, 3000, 30000)], precipitation: 'rain', precipitationMmH: 15, visibilityKm: 4, windKt: 45, turbulence: 5, seaState: -1 } },
    snow: { name: 'Snow', weather: { ...dry, clouds: [layer('stratus', 100, 3500, 9000)], precipitation: 'snow', precipitationMmH: 3, visibilityKm: 3 } },
    hail: { name: 'Hail', weather: { ...dry, clouds: [layer('cumulus', 90, 3500, 30000)], precipitation: 'hail', precipitationMmH: 6, visibilityKm: 8 } },
    fog: { name: 'Fog', weather: { ...dry, fogTopFt: 800 } },
};
export const CLOUDS = { cumulus: 'Cumulus', stratocumulus: 'Stratocumulus', stratus: 'Stratus', cirrus: 'Cirrus' };
export const PRECIPITATIONS = { none: 'None', rain: 'Rain', snow: 'Snow', hail: 'Hail' };
export const GROUNDS = { followsWeather: 'As the weather leaves it', dry: 'Dry', wet: 'Wet', puddles: 'With large puddles', flooded: 'Flooded' };
export const SEAS = { '-1': 'As the wind makes it', 0: 'Calm', 1: 'Rippled', 2: 'Smooth', 3: 'Slight', 4: 'Moderate', 5: 'Rough', 6: 'Very rough', 7: 'High', 8: 'Very high', 9: 'Phenomenal' };

// One of them where the ground is so high: the fog has to lie on it.
export function skyOver(id, groundFt = 0) {
    const { weather } = SKIES[id];
    return weather.fogTopFt ? { ...weather, fogTopFt: Math.min(20000, Math.max(0, Math.round(groundFt / 100) * 100) + weather.fogTopFt) } : { ...weather };
}

export const PLACE_KM = 25; // how far the weather of a place reaches, unless something else is said

// A name for one more place with a weather of its own: "Storm", then "Storm 2".
export function placeName(id, places) {
    const { name } = SKIES[id] ?? { name: 'Place' };
    for (let i = 1; ; ++i) {
        const one = i > 1 ? `${name} ${i}` : name;
        if (!places.some(p => p.name === one)) return one;
    }
}

// The place whose weather counts at a point, or nothing. Where two overlap it is the later one.
export const placeAt = (places, at) => places.findLast(p => distanceBetween({ lat: p.latitudeDeg, lon: p.longitudeDeg }, at) < p.radiusKm * 1000);

// "overcast at 3,500 ft, rain, 8 km of visibility". Nothing for a clear sky.
export function skyText({ clouds = [], precipitation = 'none', visibilityKm = 0, fogTopFt = 0, fogVisibilityM = 0, snowDepthCm = -1, ground = 'followsWeather' }) {
    const cover = p => (p >= 90 ? 'overcast' : p >= 60 ? 'broken clouds' : p >= 35 ? 'scattered clouds' : 'a few clouds');
    return [
        ...clouds.filter(c => c.coverPercent > 0).map(c => `${cover(c.coverPercent)} at ${Math.round(c.baseFt).toLocaleString('en')} ft`),
        precipitation !== 'none' && precipitation,
        visibilityKm > 0 && `${Number(visibilityKm.toFixed(1))} km of visibility`,
        fogTopFt > 0 && `fog up to ${Math.round(fogTopFt).toLocaleString('en')} ft with ${Math.round(fogVisibilityM)} m of visibility`,
        snowDepthCm > 0 && `${Number(snowDepthCm.toFixed(1))} cm of snow on the ground`,
        ground !== 'followsWeather' && { dry: 'dry ground', wet: 'wet ground', puddles: 'large puddles', flooded: 'flooded ground' }[ground],
    ].filter(Boolean).join(', ');
}

export const DAY_TIMES = { sunrise: 'Sunrise', noon: 'Noon', sunset: 'Sunset', night: 'Night' };

// When it is that time of day at a place, on the day that it is there at `unixSeconds`: seconds again, or null where the sun does not rise
// or set on that day. Good to a few minutes, by the sunrise equation.
export function sunTime(which, unixSeconds, { lat, lon }) {
    const RAD = Math.PI / 180, DAY = 86400;
    const day = Math.floor(unixSeconds / DAY + lon / 360); // there, by the sun
    const n = day + 0.5 - lon / 360 - 10957.5; // days since 2000-01-01 12:00 UTC, at about noon
    const anomaly = (357.5291 + 0.98560028 * n) * RAD;
    const long = (280.4665 + 0.98564736 * n) * RAD + (1.9148 * Math.sin(anomaly) + 0.02 * Math.sin(2 * anomaly)) * RAD;
    const noon = (day + 0.5 - lon / 360 + 0.0053 * Math.sin(anomaly) - 0.0069 * Math.sin(2 * long)) * DAY;
    if (which === 'noon') return noon;
    if (which === 'night') return noon + DAY / 2;
    const declination = Math.asin(Math.sin(long) * Math.sin(23.4393 * RAD));
    const cos = (Math.sin(-0.833 * RAD) - Math.sin(lat * RAD) * Math.sin(declination)) / (Math.cos(lat * RAD) * Math.cos(declination));
    if (Math.abs(cos) > 1) return null;
    const half = (Math.acos(cos) / (2 * Math.PI)) * DAY;
    return which === 'sunrise' ? noon - half : noon + half;
}

// "2026-06-21 21:45 Z"
export const dateText = unixSeconds => `${new Date(unixSeconds * 1000).toISOString().slice(0, 16).replace('T', ' ')} Z`;
