// The live video of Iris: switched on by the page, received by videoManager and shown. A stand-in has the settings of Iris'
// streams, and this test sends the pictures that Iris would send.
import { after, before, test } from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'node:http';
import { createRequire } from 'node:module';
import { connect } from 'node:net';
import { sleep, startSen, startTogether, talkTo } from './harness.js';
import { more } from './page.js';
import { FROM_IRIS } from '../klv.js';

const { chromium } = createRequire(import.meta.url)('playwright');
let sen, iris, fleet, there, browser, page, box, red, blue;
const streams = new Map(); // what is on iris.control, as Iris has it: name of the picture to its settings
const problems = [], open = new Set();

const setUp = async () => {
    [sen, iris] = await Promise.all([startSen('config/talos.yaml', { online: true }), startSen('tests/guests/iris.yaml')]);
    fleet = await sen.connect();
    await fleet.watchCameras();
    there = await talkTo(iris);
    await there.watch('streams', 'SELECT iris.VideoStream FROM iris.control', {
        events: false,
        added: (name, values) => streams.set(name.replace('stream_', ''), values),
        changed: (name, values) => Object.assign(streams.get(name.replace('stream_', '')) ?? {}, values),
        removed: name => streams.delete(name.replace('stream_', '')),
    });
    await there.watch('standIn', 'SELECT guests.IrisStandIn FROM local.guests', { events: false });
    await fleet.until(() => fleet.aircraft.size === 5 && fleet.iris && fleet.videos.port && fleet.videos.sources.length === 2);
    browser = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
    page = await browser.newPage({ viewport: { width: 1360, height: 900 } });
    page.setDefaultTimeout(10000);
    page.on('pageerror', error => problems.push(error.message));
    const paint = async colour => {
        await page.setContent(`<body style="background:${colour}">`);
        return page.screenshot({ type: 'jpeg', clip: { x: 0, y: 0, width: 320, height: 180 } });
    };
    [red, blue] = [await paint('red'), await paint('blue')];
    await page.route(/amazonaws/, route => route.abort());
    // Whether the browser of the tests has H.264 depends on its version, so it goes without it at first.
    await page.addInitScript(() => { if (!sessionStorage.h264) delete globalThis.VideoDecoder; });
    await page.goto(sen.page);
    await page.waitForFunction(() => document.querySelectorAll('#list button').length === 5 && talosPage.fleet.videos.sources.length === 2).catch(() => { throw new Error('waited in vain'); });
    box = page.locator('#cameras');
};
const tearDown = async () => {
    for (const it of open) it.destroy();
    await browser?.close();
    fleet?.close();
    there?.close();
    await Promise.all([sen?.stop(), iris?.stop()]);
    streams.clear();
};
before(() => startTogether(setUp, tearDown));
after(tearDown);

const until = (test, seconds = 8) => fleet.until(test, seconds).catch(() => { throw new Error(`waited in vain for ${test}`); });
const shot = async name => { if (process.env.SHOTS) await page.screenshot({ path: `${process.env.SHOTS}/${name}.png` }); };

// A picture in MPEG-TS, as FFmpeg writes it: the first packet has a clock, and the last one is filled up in front of the picture.
let count = 0;
function packets(picture, id = 0x100, kind = 0xe0) {
    const all = [], pes = Buffer.concat([Buffer.from([0, 0, 1, kind, ...(kind !== 0xe0 ? [picture.length + 8 >> 8, picture.length + 8 & 0xff] : [0, 0]), 0x80, 0x80, 5, 0x21, 0, 1, 0, 1]), picture]);
    for (let at = 0; at < pes.length;) {
        let extra = at ? Buffer.alloc(0) : Buffer.from([7, 0x10, 0, 0, 0, 0, 0, 0]);
        const free = 184 - extra.length - (pes.length - at);
        if (free > 0) {
            extra = extra.length ? Buffer.concat([extra, Buffer.alloc(free, 0xff)]) : free === 1 ? Buffer.from([0]) : Buffer.concat([Buffer.from([0, 0]), Buffer.alloc(free - 2, 0xff)]);
            extra[0] = extra.length - 1;
        }
        const n = 184 - extra.length;
        all.push(Buffer.from([0x47, (at ? 0 : 0x40) | (id >> 8), id & 0xff, (extra.length ? 0x30 : 0x10) | (count++ & 15)]), extra, pes.subarray(at, at + n));
        at += n;
    }
    return Buffer.concat(all);
}

// What Iris says about a picture goes in front of it. Unlike a picture, it says how long it is.
// Iris sends them with stream id 0xfc, others with 0xbd.
const facts = (klv, kind = 0xfc) => packets(klv, 0x101, kind);

// Does what Iris does once a stream is switched on.
async function stream(source) {
    await until(() => streams.get(source)?.enabled);
    const { hostname, port } = new URL(streams.get(source).url.replace('tcp:', 'http:'));
    const socket = connect(Number(port), hostname);
    open.add(socket.on('error', () => {}));
    await new Promise((resolve, reject) => { socket.on('connect', resolve).on('error', reject); });
    return socket;
}

// Watches like another program: { status, seen: [[kind, bytes]] }.
const watch = (path, headers = {}) => new Promise((resolve, reject) => {
    const request = get({ host: '127.0.0.1', port: fleet.videos.port, path, headers }, answer => {
        const seen = [];
        let rest = Buffer.alloc(0);
        answer.on('error', () => {}).on('data', part => {
            rest = Buffer.concat([rest, part]);
            while (rest.length >= 4 && rest.length >= 4 + rest.readUInt32BE(0)) {
                const end = 4 + rest.readUInt32BE(0);
                seen.push([rest[4], rest.subarray(5, end)]);
                rest = rest.subarray(end);
            }
        });
        resolve({ status: answer.statusCode, seen, pictures: () => seen.filter(([kind]) => kind && kind !== 4), notes: () => seen.filter(([kind]) => !kind).map(([, text]) => text.toString()), close: () => answer.destroy() });
    }).on('error', reject);
    open.add(request);
});

// Iris has its own settings again. Before that, TALOS may still overwrite what a test tells Iris.
const givenBack = source => until(() => !streams.get(source).enabled && !streams.get(source).url.includes('for=talos'));

const colour = source => page.evaluate(source => {
    const canvas = document.querySelector(`.video[data-source="${source}"] canvas`);
    const [r, , b] = canvas.getContext('2d').getImageData(canvas.width / 2, canvas.height / 2, 1, 1).data;
    return r > 200 ? 'red' : b > 200 ? 'blue' : 'none';
}, source);
const shows = async (source, wanted) => {
    for (let i = 0; i < 80; ++i) {
        if (await colour(source) === wanted) return;
        await sleep(0.1);
    }
    assert.fail(`${source} never showed ${wanted}`);
};

test('nothing is streamed until somebody wants it', async () => {
    await more(page, 'Cameras');
    await box.getByRole('button', { name: 'Attached', exact: true }).click();
    await until(() => streams.has('camera_1') && fleet.videos.sources.join() === 'camera_1,free,window');
    await sleep(0.5);
    assert.ok([...streams.values()].every(s => !s.enabled));
    assert.equal(await page.locator('#videos').isVisible(), false);
});

test('the switch in the panel shows the cameras live', async () => {
    await box.getByLabel('Live video from Iris').check();
    const socket = await stream('camera_1');
    assert.equal(streams.get('camera_1').codec, 'mjpeg');
    assert.equal(streams.get('free').enabled, false);
    assert.equal(await page.locator('.video').count(), 1);
    socket.write(packets(red));
    await shows('camera_1', 'red');
    socket.write(packets(blue));
    await shows('camera_1', 'blue');
    socket.write(Buffer.concat([facts(Buffer.from(FROM_IRIS)), packets(red)]));
    await shows('camera_1', 'red');
    const said = page.locator('.video small');
    await page.waitForFunction(() => document.querySelector('.video small').textContent);
    assert.equal(await said.locator('i').first().textContent(), 'Looks 090°, 85° down, 30° wide');
    assert.equal(await page.evaluate(() => talosPage.app.videos.windows.get('camera_1').data.callSign), 'viper1');
    socket.write(packets(blue)); // and nothing about this one
    await page.waitForFunction(() => !document.querySelector('.video small').textContent);
    const flow = setInterval(() => socket.write(packets(red)), 40);
    await page.waitForFunction(() => /320 × 180, [\d.]+\/s/.test(document.querySelector('.video span').textContent));
    await shot('videos');
    clearInterval(flow);
    await page.waitForFunction(() => /./.test(document.querySelector('.video p').textContent)); // it says that nothing comes any more
});

test('a connection that is cut comes back', async () => {
    const [old] = [...open].filter(s => s.remotePort);
    old.destroy();
    const socket = await stream('camera_1');
    socket.write(packets(blue));
    await shows('camera_1', 'blue');
});

test('large, and closed', async () => {
    const video = page.locator('.video'), small = await video.boundingBox();
    await page.getByRole('button', { name: 'Larger: camera_1' }).click();
    const large = await video.boundingBox(), panel = await box.boundingBox();
    assert.ok(large.width > small.width * 1.5 && large.x + large.width <= panel.x && large.y >= 60, JSON.stringify(large));
    await shot('videos-large');
    await page.getByRole('button', { name: 'Close the video of camera_1' }).click();
    assert.equal(await video.count(), 0);
    // Iris stops, and has its own settings again.
    await until(() => !streams.get('camera_1').enabled && streams.get('camera_1').url.startsWith('srt:') && streams.get('camera_1').codec === 'automatic');
    await box.locator('#camera_video').getByRole('button', { name: 'Own camera of Iris' }).click();
    await until(() => streams.get('free').enabled);
    await box.getByRole('button', { name: 'Live video', exact: true }).click();
    await until(() => streams.get('camera_1').enabled);
    await box.getByLabel('Live video from Iris').uncheck();
    await until(() => !streams.get('camera_1').enabled && !streams.get('free').enabled);
});

test('H.264 arrives picture by picture, also for those who come later', async () => {
    const first = await watch('/free?codec=h264');
    assert.equal(first.status, 200);
    const socket = await stream('free');
    assert.equal(streams.get('free').codec, 'h264');
    const unit = (type, size) => Buffer.concat([Buffer.from([0, 0, 0, 1, type]), Buffer.alloc(size, 0xab)]);
    // Of every length around the ones that fill a packet exactly. Those are only complete when the next one begins.
    const sent = [Buffer.concat([unit(0x67, 9), unit(0x65, 90000)]), ...Array.from({ length: 200 }, (_, i) => unit(0x41, 100 + i))];
    // Two out of three have something said about them, also of every length.
    const about = i => Buffer.concat([Buffer.from(FROM_IRIS.subarray(0, 16)), Buffer.alloc(60 + i, i)]);
    const bytes = Buffer.concat([packets(Buffer.from('not a video'), 0x1f).fill(0x55, 4), ...sent.map((p, i) => i % 3 ? Buffer.concat([facts(about(i), i % 2 ? 0xfc : 0xbd), packets(p)]) : packets(p))]);
    for (let at = 0; at < bytes.length; at += 1000) socket.write(bytes.subarray(at, at + 1000));
    await until(() => first.pictures().length >= sent.length);
    assert.deepEqual(first.pictures().map(([kind]) => kind), [2, ...Array(200).fill(1)]);
    first.pictures().forEach(([, bytes], i) => assert.ok(bytes.equals(sent[i]), `picture ${i}`));
    // Each is told right before its own picture, and only there.
    const wanted = sent.flatMap((_, i) => i % 3 ? [4, i ? 1 : 2] : [i ? 1 : 2]);
    const row = first.seen.filter(([kind]) => kind);
    assert.deepEqual(row.map(([kind]) => kind), wanted);
    let i = 0;
    for (const [kind, bytes] of row) {
        if (kind === 4) assert.ok(bytes.equals(about(i)), `about picture ${i}`);
        else ++i;
    }
    const second = await watch('/free?codec=h264');
    await until(() => second.pictures().length === sent.length);
    assert.equal(second.pictures()[0][0], 2);
    // What is not MPEG-TS is hung up on, and Iris can try again.
    const hungUp = new Promise(resolve => { socket.on('close', resolve); });
    socket.write(Buffer.alloc(500, 1));
    await hungUp;
    (await stream('free')).write(packets(sent[0]));
    await until(() => first.pictures().length === sent.length + 1);
    first.close();
    second.close();
    await until(() => !streams.get('free').enabled);
});

test('the page shows H.264 where the browser can', async t => {
    await page.evaluate(() => { sessionStorage.h264 = 1; });
    await page.reload();
    await page.waitForFunction(() => globalThis.talosPage?.fleet.videos.sources.length === 3);
    if (!await page.evaluate(() => globalThis.VideoDecoder?.isConfigSupported({ codec: 'avc1.640028' }).then(it => it.supported))) return t.skip('this browser has no H.264');
    // Two red pictures, the second of which only tells what is different.
    const units = Buffer.from('AAAAAWdkABWsTCIKDPz4CIAAAAMAgAAABQeLFwjAAAAAAWjoQw8siwAAAWWIggIf/ubA+ZZVDVd//Wk9K/jNIuUl4pMMreD6cQDLkNDy58AAnqU69xcRCLFcLYCLAAAHRDYgK2UyWbxpcQAAAAFBmh2If//+qZYAAgY=', 'base64');
    const second = units.length - 16, pictures = [units.subarray(0, second), units.subarray(second)];
    assert.equal(pictures[1].readUInt32BE(0), 1);
    await more(page, 'Cameras');
    await box.locator('#camera_list button').click();
    await box.getByRole('button', { name: 'Live video', exact: true }).click();
    const socket = await stream('camera_1');
    assert.equal(streams.get('camera_1').codec, 'h264');
    const from = () => page.evaluate(() => talosPage.app.videos.windows.get('camera_1').pictures);
    for (const picture of pictures) socket.write(packets(picture));
    await shows('camera_1', 'red');
    for (let i = 0; i < 50 && await from() < 2; ++i) await sleep(0.1);
    assert.equal(await from(), 2);
});

test('other web sites do not get to see it, and neither does nonsense', async () => {
    const own = `127.0.0.1:${fleet.videos.port}`;
    assert.equal((await watch('/free', { origin: 'https://example.com', host: own })).status, 403);
    assert.equal((await watch('/free', { origin: 'null', host: own })).status, 403);
    assert.equal((await watch('/')).status, 404);
    const page = await watch('/window', { origin: 'http://127.0.0.1:1234', host: own });
    assert.equal(page.status, 200);
    await until(() => streams.get('window').url.includes('for=talos'));
    page.close();
    await givenBack('window');
});

test('a picture that Iris sends somewhere else is left alone', async () => {
    await there.invoke('standIn', 'standIn', 'send', 'window', 'udp://239.0.0.1:5000');
    await until(() => streams.get('window').enabled);
    await sleep(0.5);
    const it = await watch('/window'), none = await watch('/nobody');
    await until(() => it.notes().some(n => /elsewhere: udp:/.test(n)) && none.notes().some(n => /does not show nobody/.test(n)));
    assert.equal(streams.get('window').url, 'udp://239.0.0.1:5000');
    it.close();
    none.close();
});

test('a stream that a TALOS left behind is stopped', async () => {
    await box.getByLabel('Live video from Iris').uncheck();
    await givenBack('free');
    await there.invoke('standIn', 'standIn', 'send', 'free', 'tcp://127.0.0.1:9?tcp_nodelay=1&for=talos');
    await until(() => streams.get('free').enabled);
    await until(() => !streams.get('free').enabled, 15);
});

test('nothing went wrong on the page', () => assert.deepEqual(problems, []));
