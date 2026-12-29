// The live video of Iris: a window for each picture, received by videoManager of TALOS (docs/bus.md#live-video-from-iris).
// Iris streams a picture only while a window here shows it.
import { describeKlv, readKlv } from './klv.js';

const KEPT = 'talos.videos';
const MOST = 6;            // at once: a browser opens no more connections to one place
const AGAIN = 1500;        // ms until the next try after the connection was lost
const QUIET = 2500;        // ms without a picture until the window says so
const OVER = 3000;         // ms over which their rate is counted
const BEHIND = 12;         // pictures waiting for the decoder, until the rest is left out
const LARGEST = 64 << 20;  // bytes of a picture that can be true
const [NOTE, , KEY, JPEG, KLV] = [0, 1, 2, 3, 4];

const NAMES = { free: 'Own camera of Iris', window: 'Window of Iris' };
export const videoName = source => NAMES[source] ?? source;

// Whether this browser shows H.264. If not, Iris sends JPEG pictures, which need several times as much of the network.
const decodes = (async () => {
    try { return (await VideoDecoder.isConfigSupported({ codec: 'avc1.640028' })).supported; } catch { return false; }
})();

export class Videos extends EventTarget {
    #fleet;
    #box;
    #kept = { on: false, shown: {} }; // shown: what somebody has chosen, by source
    #windows = new Map();
    #large = null;

    constructor(fleet, box) {
        super();
        this.#fleet = fleet;
        this.#box = box;
        try { Object.assign(this.#kept, JSON.parse(localStorage.getItem(KEPT))); } catch { /* nothing kept */ }
        fleet.addEventListener('videos', () => this.#refresh());
    }

    get on() { return this.#kept.on; }
    set on(on) { this.#keep({ on }); }

    // Whether there are any windows now.
    get shown() { return this.#windows.size > 0; }
    get sources() { return this.#fleet.videos.sources; }
    get windows() { return this.#windows; }

    // The cameras that were made for Iris are shown by themselves, and what Iris shows anyway only when it is asked for.
    wants(source) { return this.#kept.shown[source] ?? !(source in NAMES); }

    show(source, on = true) {
        this.#keep({ on: this.on || on, shown: { ...this.#kept.shown, [source]: on } });
    }

    // Makes one of them large, or none.
    enlarge(source) {
        this.#large = source;
        for (const [name, one] of this.#windows) one.large = name === source;
    }

    #keep(values) {
        Object.assign(this.#kept, values);
        try { localStorage.setItem(KEPT, JSON.stringify(this.#kept)); } catch { /* then only until the page closes */ }
        this.#refresh();
    }

    #refresh() {
        const { port, sources } = this.#fleet.videos;
        const wanted = this.on && port ? sources.filter(s => this.wants(s)).slice(0, MOST) : [];
        for (const [source, one] of this.#windows) {
            if (wanted.includes(source)) continue;
            one.close();
            this.#windows.delete(source);
            if (this.#large === source) this.#large = null;
        }
        for (const source of wanted) {
            if (this.#windows.has(source)) continue;
            this.#windows.set(source, new Video(source, () => `http://${location.hostname}:${this.#fleet.videos.port}/${encodeURIComponent(source)}`, {
                onClose: () => this.show(source, false),
                onLarge: () => this.enlarge(this.#large === source ? null : source),
            }));
        }
        this.#box.replaceChildren(...wanted.map(source => this.#windows.get(source).element));
        this.#box.hidden = !wanted.length;
        this.dispatchEvent(new Event('changed'));
    }
}

class Video {
    element = document.createElement('div');
    pictures = 0; // so far
    data = null;  // what Iris says about the picture that is shown: see klv.js
    #next = null; // the same for the picture that comes next
    #waiting = new Map(); // and for those in the decoder, by their time
    #facts = document.createElement('small');
    #canvas = document.createElement('canvas');
    #pen = this.#canvas.getContext('2d');
    #about = document.createElement('span');
    #note = document.createElement('p');
    #largeButton = document.createElement('button');
    #source;
    #address;
    #stop = new AbortController();
    #decoder = null;
    #waits = true;       // for a picture that needs no other one before it
    #said = '';          // why there is nothing, as TALOS says
    #last = -Infinity;   // when the last picture came
    #times = [];         // of the pictures of the last seconds
    #timer;

    constructor(source, address, { onClose, onLarge }) {
        this.#source = source;
        this.#address = address;
        const bar = document.createElement('div'), name = document.createElement('b'), close = document.createElement('button');
        this.element.className = 'video';
        this.element.dataset.source = source;
        name.textContent = videoName(source);
        this.#canvas.setAttribute('role', 'img');
        this.#canvas.setAttribute('aria-label', `Live video of ${videoName(source)}`);
        this.#canvas.onclick = this.#largeButton.onclick = onLarge;
        close.textContent = '✕';
        close.setAttribute('aria-label', `Close the video of ${videoName(source)}`);
        close.onclick = onClose;
        bar.append(name, this.#about, this.#largeButton, close);
        this.element.append(this.#canvas, this.#note, this.#facts, bar);
        this.large = false;
        this.#timer = setInterval(() => this.#tell(), 1000);
        this.#tell();
        this.#run();
    }

    set large(on) {
        this.element.classList.toggle('large', on);
        this.#largeButton.textContent = on ? '⤡' : '⤢';
        this.#largeButton.setAttribute('aria-label', `${on ? 'Smaller' : 'Larger'}: ${videoName(this.#source)}`);
    }

    get note() { return this.#note.textContent; }

    close() {
        this.#stop.abort();
        clearInterval(this.#timer);
        this.#forget();
        this.element.remove();
    }

    async #run() {
        const { signal } = this.#stop, codec = await decodes ? 'h264' : 'mjpeg';
        while (!signal.aborted) {
            try {
                const answer = await fetch(`${this.#address()}?codec=${codec}`, { signal, cache: 'no-store' });
                if (!answer.ok) throw new Error(`TALOS gives no video (${answer.status})`);
                await this.#read(answer.body.getReader());
                this.#said = 'The connection to TALOS was lost';
            } catch (error) {
                if (signal.aborted) return;
                this.#said = error instanceof TypeError ? 'TALOS cannot be reached for video' : error.message;
            }
            this.#forget();
            this.#tell();
            await new Promise(resolve => { setTimeout(resolve, AGAIN); });
        }
    }

    // Each picture has its length in front, and its kind.
    async #read(reader) {
        let parts = [], size = 0;
        const take = n => {
            const whole = new Uint8Array(n);
            for (let at = 0; at < n;) {
                const part = parts[0], piece = part.subarray(0, n - at);
                whole.set(piece, at);
                at += piece.length;
                if (piece.length === part.length) parts.shift();
                else parts[0] = part.subarray(piece.length);
            }
            size -= n;
            return whole;
        };
        let length = null;
        for (;;) {
            const { done, value } = await reader.read();
            if (done) return;
            parts.push(value);
            size += value.length;
            for (;;) {
                if (length === null) {
                    if (size < 4) break;
                    length = new DataView(take(4).buffer).getUint32(0);
                    if (!length || length > LARGEST) throw new Error('This is not a video of TALOS');
                }
                if (size < length) break;
                const it = take(length);
                length = null;
                await this.#got(it[0], it.subarray(1));
            }
        }
    }

    async #got(kind, bytes) {
        if (kind === NOTE) {
            this.#said = new TextDecoder().decode(bytes);
            return this.#tell();
        }
        if (kind === KLV) {
            this.#next = readKlv(bytes);
            return;
        }
        const data = this.#next;
        this.#next = null;
        if (kind === JPEG) {
            const picture = await createImageBitmap(new Blob([bytes], { type: 'image/jpeg' })).catch(() => null);
            if (picture) this.#show(picture, picture.width, picture.height, data);
            return;
        }
        const whole = kind === KEY;
        // Rather a gap than a picture that comes later and later.
        if (this.#decoder?.decodeQueueSize > BEHIND) this.#waits = true;
        if (this.#waits && !whole) return;
        if (whole) this.#prepare(bytes);
        if (this.#decoder?.state !== 'configured') return;
        this.#waits = false;
        const timestamp = Math.round(performance.now() * 1000);
        this.#waiting.set(timestamp, data);
        this.#decoder.decode(new EncodedVideoChunk({ type: whole ? 'key' : 'delta', timestamp, data: bytes }));
    }

    // Iris may change the size or the kind of H.264 on the way. A decoder is only made anew when it does.
    #prepare(bytes) {
        const codec = codecOf(bytes);
        if (!codec || (this.#decoder?.state === 'configured' && this.#decoder.codec === codec)) return;
        this.#forget();
        this.#decoder = new VideoDecoder({
            output: frame => {
                const data = this.#waiting.get(frame.timestamp) ?? null;
                for (const time of this.#waiting.keys()) if (time <= frame.timestamp) this.#waiting.delete(time);
                this.#show(frame, frame.displayWidth, frame.displayHeight, data);
            },
            error: error => {
                console.warn(`Video of ${this.#source}: ${error.message}`);
                this.#waits = true; // the next whole picture starts another one
            },
        });
        this.#decoder.codec = codec;
        this.#decoder.configure({ codec, optimizeForLatency: true });
    }

    #forget() {
        if (this.#decoder && this.#decoder.state !== 'closed') this.#decoder.close();
        this.#decoder = null;
        this.#waits = true;
        this.#next = null;
        this.#waiting.clear();
    }

    #show(picture, width, height, data) {
        this.data = data;
        const canvas = this.#canvas;
        if (canvas.width !== width || canvas.height !== height) Object.assign(canvas, { width, height });
        this.#pen.drawImage(picture, 0, 0, width, height);
        picture.close();
        ++this.pictures;
        this.#last = performance.now();
        this.#times.push(this.#last);
        if (this.#note.textContent) this.#tell();
        const facts = data ? describeKlv(data) : [];
        if (facts.join() !== this.#facts.dataset.said) {
            this.#facts.dataset.said = facts.join();
            this.#facts.replaceChildren(...facts.map(fact => Object.assign(document.createElement('i'), { textContent: fact })));
        }
    }

    #tell() {
        const now = performance.now(), live = now - this.#last < QUIET, { width, height } = this.#canvas;
        this.#times = this.#times.filter(t => now - t < OVER);
        const rate = this.#times.length / (OVER / 1000);
        this.element.classList.toggle('live_now', live);
        this.#note.textContent = live ? '' : this.#said || (this.pictures ? 'No new pictures from Iris' : 'Waiting for the first picture');
        this.#about.textContent = live ? `${width} × ${height}, ${rate.toFixed(rate < 5 ? 1 : 0)}/s` : '';
    }
}

// The name of this kind of H.264, such as avc1.64001f, from the settings that come with every whole picture.
function codecOf(bytes) {
    for (let i = 0; i + 6 < bytes.length; ++i) {
        if (bytes[i] || bytes[i + 1] || bytes[i + 2] !== 1 || (bytes[i + 3] & 0x1f) !== 7) continue;
        return `avc1.${[...bytes.subarray(i + 4, i + 7)].map(b => b.toString(16).padStart(2, '0')).join('')}`;
    }
    return null;
}
