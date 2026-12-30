// What this page exchanges with other programs by radio: the voices of the pilots and of the person go out, and who speaks on our frequency is
// heard. TALOS itself sends and receives it (radioManager); the sound is made and played here.
const RATE = 8000;          // samples a second on the radio
const PIECE = RATE / 4;     // samples of the microphone that are sent at once
const LONGEST = 8 * RATE;   // samples in one piece of a call
const TAIL = 200;           // ms that are still sent after the button is let go
const KEEP_OPEN = 60000;    // ms that the microphone stays open, as opening it takes a moment
const AHEAD = 0.25;         // s that the sound of others waits, so that it does not break off
const KEY = 'talos.net';

// ---- the sound of a radio: 8-bit mu-law (G.711), as base64 ----

export function toMuLaw(samples) {
    const bytes = new Uint8Array(samples.length);
    for (let i = 0; i < samples.length; ++i) {
        const s = Math.max(-1, Math.min(1, samples[i])) * 32767, size = Math.min(32635, Math.abs(Math.trunc(s))) + 132;
        const exponent = 31 - Math.clz32(size) - 7;
        bytes[i] = ~((s < 0 ? 128 : 0) | (exponent << 4) | ((size >> (exponent + 3)) & 15));
    }
    return bytes;
}

export function fromMuLaw(bytes) {
    return Float32Array.from(bytes, byte => {
        const b = ~byte & 255, size = ((((b & 15) << 3) + 132) << ((b >> 4) & 7)) - 132;
        return (b & 128 ? -size : size) / 32768;
    });
}

export function toBase64(bytes) {
    let text = '';
    for (let i = 0; i < bytes.length; i += 8192) text += String.fromCharCode(...bytes.subarray(i, i + 8192));
    return btoa(text);
}
export const fromBase64 = text => Uint8Array.from(atob(text), c => c.charCodeAt(0));

// Fewer samples a second: each one is the mean of those that it stands for.
export function slower(samples, from, to = RATE) {
    if (from <= to) return samples;
    const step = from / to, out = new Float32Array(Math.floor(samples.length / step));
    for (let i = 0; i < out.length; ++i) {
        const first = Math.floor(i * step), end = Math.max(first + 1, Math.floor((i + 1) * step));
        for (let k = first; k < end; ++k) out[i] += samples[k];
        out[i] /= end - first;
    }
    return out;
}

const stored = () => { try { return JSON.parse(localStorage.getItem(KEY)) ?? {}; } catch { return {}; } };

export class Net {
    settings = { pilots: true, person: false, ...stored() };
    #microphone = null;  // promise of { stream, audio, port }
    #closing = 0;
    #call = null;        // what the person says now: { name, sound, length, queue }
    #audio = null;
    #until = new Map();  // when the sound of each station that is heard ends

    // app.radio is the radio of the page, whose switch for voices also counts for those of others.
    constructor(app, $, tell) {
        Object.assign(this, { app, $, tell });
        app.fleet.addEventListener('radioHeard', ({ detail }) => this.#play(detail));
        app.fleet.addEventListener('radioNet', () => this.#show());
        for (const event of ['control', 'contactAdded', 'contactRemoved']) app.fleet.addEventListener(event, () => this.#show());
        this.#dialog();
    }

    // Whether somebody may be listening. The pilots then need voices that can be sent, and not those of the system.
    get listeners() { return this.settings.pilots && (this.app.fleet.others.length > 0 || this.app.fleet.radioNet.stations.length > 0); }

    // A pilot speaks. made: { samples, rate }, or null if the sound is not in our hands. Then others only see who speaks.
    async pilot(from, call, text, made) {
        const { fleet } = this.app;
        if (!this.settings.pilots || !call || !fleet.connected || fleet.recorder.state === 'playing') return;
        try {
            if (!made) return void await fleet.transmit(from, call, { seconds: Math.min(30, 0.5 + text.length * 0.06) });
            const sound = toMuLaw(slower(made.samples, made.rate));
            for (let at = 0; at < sound.length; at += LONGEST) {
                const reply = await fleet.transmit(from, call, { sound: toBase64(sound.subarray(at, at + LONGEST)), last: at + LONGEST >= sound.length });
                if (!reply.accepted) return; // another page has said it
            }
        } catch { /* it is only not heard elsewhere */ }
    }

    // ---- the person ----

    talk(on) {
        if (on) return this.settings.person ? this.#begin() : undefined;
        const call = this.#call;
        this.#call = null;
        if (call) setTimeout(() => this.#end(call), TAIL);
    }

    async #begin() {
        const call = this.#call = { name: `voice ${Math.random()}`, sound: [], length: 0, queue: Promise.resolve(), open: null };
        try {
            call.open = this.#open();
            const { port } = await call.open;
            port.onmessage = ({ data }) => {
                if (call.over) return;
                call.sound.push(data);
                if ((call.length += data.length) >= PIECE) this.#send(call, false);
            };
        } catch (error) {
            call.over = true;
            this.tell('Radio', `Others do not hear you: ${error.message}`);
        }
    }

    #end(call) {
        if (call.over) return;
        this.#send(call, true);
        call.over = true;
        clearTimeout(this.#closing);
        this.#closing = setTimeout(() => this.#close(), KEEP_OPEN);
    }

    // The pieces go one after the other.
    #send(call, last) {
        const samples = new Float32Array(call.length);
        let at = 0;
        for (const piece of call.sound) { samples.set(piece, at); at += piece.length; }
        call.sound = [];
        call.length = 0;
        const sound = toBase64(toMuLaw(samples));
        call.queue = call.queue.then(() => this.app.fleet.transmit('', call.name, { sound, last })).then(reply => {
            if (reply.accepted || call.refused) return;
            call.refused = call.over = true;
            this.tell('Radio', `Others do not hear you: ${reply.message}`);
        }).catch(() => {});
    }

    #open() {
        clearTimeout(this.#closing);
        return this.#microphone ??= (async () => {
            const stream = await navigator.mediaDevices.getUserMedia({ audio: { channelCount: 1, echoCancellation: true, noiseSuppression: true, autoGainControl: true } });
            const audio = new AudioContext({ sampleRate: RATE });
            await audio.audioWorklet.addModule(new URL('./capture.js', import.meta.url));
            const capture = new AudioWorkletNode(audio, 'capture', { numberOfOutputs: 0 });
            audio.createMediaStreamSource(stream).connect(capture);
            stream.getTracks()[0].onended = () => this.#close(); // unplugged
            return { stream, audio, port: capture.port };
        })().catch(error => { this.#microphone = null; throw error; });
    }

    #close() {
        const it = this.#microphone;
        this.#microphone = null;
        it?.then(({ stream, audio }) => { stream.getTracks().forEach(t => t.stop()); audio.close(); }, () => {});
    }

    // ---- the others ----

    #play({ station, sampleRate, sound, last }) {
        const { stations } = this.app.fleet.radioNet;
        if (!this.#until.has(station)) this.tell(stations.find(s => s.name === station)?.host || station, 'speaks on the radio');
        const samples = fromMuLaw(fromBase64(sound));
        let end = this.#until.get(station) ?? 0;
        if (samples.length && this.app.radio.settings.voices) {
            const audio = this.#audio ??= new AudioContext(), buffer = audio.createBuffer(1, samples.length, sampleRate);
            audio.resume();
            buffer.copyToChannel(samples, 0);
            const source = new AudioBufferSourceNode(audio, { buffer }), start = end > audio.currentTime ? end : audio.currentTime + AHEAD;
            source.connect(new BiquadFilterNode(audio, { type: 'bandpass', frequency: 1500, Q: 0.7 })).connect(audio.destination);
            source.start(start);
            end = start + buffer.duration;
        }
        if (last) this.#until.delete(station);
        else this.#until.set(station, end);
    }

    // ---- the dialog ----

    #dialog() {
        const { frequency, pilots, person, proof } = this.$('others_settings').querySelector('form').elements, { fleet } = this.app;
        const problem = text => { this.$('net_says').textContent = text; };
        const ask = async what => {
            const reply = await what().catch(error => ({ message: error.message }));
            problem(reply.accepted ? '' : reply.message);
            this.#show();
        };
        for (const [box, key] of [[pilots, 'pilots'], [person, 'person']]) {
            box.checked = this.settings[key];
            box.onchange = () => {
                this.settings[key] = box.checked;
                try { localStorage.setItem(KEY, JSON.stringify(this.settings)); } catch { /* a private window */ }
            };
        }
        this.tune = megahertz => ask(() => fleet.tune(megahertz));
        frequency.onchange = () => this.tune(Number(frequency.value));
        proof.onchange = () => ask(() => fleet.setTeamsByTransponder(proof.checked));
        // Enter in the field is for the frequency, not for the button.
        frequency.onkeydown = e => { if (e.key === 'Enter') { e.preventDefault(); frequency.blur(); } };
        this.$('others_settings').addEventListener('toggle', () => { problem(''); this.#show(true); });
    }

    // The field for the frequency is left alone while somebody writes in it.
    #show(all = false) {
        const dialog = this.$('others_settings');
        if (!dialog.open) return;
        const { frequency, proof } = dialog.querySelector('form').elements, { radioNet: { frequencyMHz, stations }, teamsByTransponder } = this.app.fleet;
        if (all || document.activeElement !== frequency) frequency.value = frequencyMHz.toFixed(3);
        proof.checked = teamsByTransponder;
        const list = this.$('stations'), key = JSON.stringify([stations, frequencyMHz]);
        if (list.dataset.key === key) return;
        list.dataset.key = key;
        list.replaceChildren(...stations.map(({ name, host, frequencyMHz: its, speaking, heard }) => {
            const item = document.createElement('li'), who = document.createElement('span'), state = document.createElement('small');
            const here = Math.abs(its - frequencyMHz) <= 0.0125;
            who.textContent = host || name;
            who.title = name;
            state.textContent = `${its.toFixed(3)} MHz${here && !heard ? ', encrypted' : ''}${speaking ? ', speaking' : ''}`;
            item.append(who, state);
            if (!here) item.append(Object.assign(document.createElement('button'), { type: 'button', className: 'quiet', textContent: 'Tune in', onclick: () => this.tune(its) }));
            return item;
        }));
        this.$('no_stations').hidden = stations.length > 0;
    }
}
