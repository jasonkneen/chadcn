// A music player: C++ composes five tracks from scales and chords, the page synthesises and plays them.
#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <print>
#include <random>
#include <string>
#include <vector>
#include <shadcn/core.hpp>

using namespace shadcn;

enum Voice { Pad, Bass, Pluck, Lead, Kick, Snare, Hat };

struct Note { int step, length, midi, voice, velocity; };  // 16 steps to a bar

struct Song {
    const char* title;
    const char* mood;
    int bpm, root;
    std::array<int, 7> scale;
    std::array<int, 4> chords;  // scale degrees, one per bar
    int drums;                  // 0 none, 1 laid back, 2 four on the floor
    const char* lead;           // oscillator type
    int swing, hue;
    unsigned seed;
};

constexpr std::array<int, 7> kMajor{0, 2, 4, 5, 7, 9, 11};
constexpr std::array<int, 7> kMinor{0, 2, 3, 5, 7, 8, 10};
constexpr std::array<int, 7> kDorian{0, 2, 3, 5, 7, 9, 10};
constexpr std::array<int, 7> kLydian{0, 2, 4, 6, 7, 9, 11};
constexpr int kBars = 32;
constexpr int kSteps = (kBars + 2) * 16;  // two extra bars for the last chord to ring

const std::array<Song, 5> kSongs{{
    {"Paper Lanterns", "Warm, unhurried", 82, 50, kMajor, {0, 5, 3, 4}, 1, "triangle", 30, 28, 11},
    {"Night Bus Home", "Late, a little blue", 90, 48, kDorian, {0, 3, 6, 4}, 1, "sine", 24, 215, 23},
    {"Glass Arcade", "Bright, quick on its feet", 118, 52, kMinor, {0, 5, 2, 6}, 2, "square", 0, 325, 37},
    {"Slow Orbit", "Weightless, no drums", 72, 53, kLydian, {0, 1, 5, 4}, 0, "sine", 0, 265, 41},
    {"Harbour Lights", "Steady, open air", 108, 50, kMajor, {5, 3, 0, 4}, 2, "triangle", 0, 165, 59},
}};

std::vector<Note> compose(const Song& song) {
    std::mt19937 random(song.seed);
    const auto pick = [&](int count) { return static_cast<int>(random() % static_cast<unsigned>(count)); };
    const auto pitch = [&](int degree) {
        const int octave = degree >= 0 ? degree / 7 : -((6 - degree) / 7);
        return song.root + 12 * octave + song.scale[static_cast<std::size_t>(degree - octave * 7)];
    };

    // A repeated figure for the plucks and a two-bar motif for the melody.
    std::array<int, 8> figure{};
    for (int& tone : figure) tone = std::array{0, 2, 4, 7, 9}[static_cast<std::size_t>(pick(5))];
    figure[0] = 0;
    std::array<int, 16> motif{};
    int walk = 4;
    for (std::size_t i = 0; i < motif.size(); ++i) {
        walk = std::clamp(walk + pick(5) - 2, 0, 9);
        motif[i] = i % 4 == 0 || pick(100) < 48 ? walk : -1;
    }

    std::vector<Note> notes;
    for (int bar = 0; bar < kBars; ++bar) {
        const int at = bar * 16;
        const int chord = song.chords[static_cast<std::size_t>(bar % 4)];
        const int low = chord > 3 ? chord - 7 : chord;
        const bool quiet = bar >= 20 && bar < 24;
        const bool rhythm = bar >= 4 && !quiet;

        for (int tone : {0, 2, 4, 6}) notes.push_back({at, 16, pitch(low + tone), Pad, 70});

        if (!quiet)
            for (int i = 0; i < 8; ++i)
                notes.push_back({at + i * 2, 2, pitch(low + figure[static_cast<std::size_t>(i)]) + 12, Pluck,
                                 i % 4 == 0 ? 85 : 60 + pick(12)});

        if (rhythm) {
            if (song.drums == 2) {
                for (int i = 0; i < 4; ++i) notes.push_back({at + i * 4 + 2, 2, pitch(low) - 12, Bass, 85});
            } else {
                notes.push_back({at, 6, pitch(low) - 12, Bass, 90});
                notes.push_back({at + 8, 5, pitch(low) - 12, Bass, 75});
                if (bar % 2) notes.push_back({at + 14, 2, pitch(low + 4) - 12, Bass, 65});
            }
        }

        if (bar >= 12) {
            const int offset = (bar % 2) * 8;
            const int limit = bar % 4 == 3 ? 5 : 8;  // breathe at the end of a phrase
            for (int i = 0; i < limit; ++i) {
                int degree = motif[static_cast<std::size_t>(offset + i)];
                if (degree < 0) continue;
                if (i % 2 == 0)  // land on a chord tone when the beat is strong
                    while ((degree - chord + 14) % 7 != 0 && (degree - chord + 14) % 7 != 2 &&
                           (degree - chord + 14) % 7 != 4) --degree;
                int next = i + 1;
                while (next < limit && motif[static_cast<std::size_t>(offset + next)] < 0) ++next;
                const int length = next == limit && limit < 8 ? 6 : std::min((next - i) * 2, 6);
                notes.push_back({at + i * 2, length, pitch(degree) + 12, Lead, 75 + pick(16)});
            }
        }

        if (rhythm && song.drums) {
            if (song.drums == 2) for (int i = 0; i < 4; ++i) notes.push_back({at + i * 4, 1, 36, Kick, 90});
            else for (int step : {0, 10}) notes.push_back({at + step, 1, 36, Kick, step ? 65 : 90});
            for (int step : {4, 12}) notes.push_back({at + step, 1, 38, Snare, 75});
            for (int i = 0; i < 8; ++i) notes.push_back({at + i * 2, 1, 42, Hat, i % 2 ? 70 : 40});
        }
    }
    const int home = kBars * 16;
    for (int tone : {0, 2, 4, 7}) notes.push_back({home, 24, pitch(tone), Pad, 75});
    notes.push_back({home, 20, pitch(0) - 12, Bass, 80});
    notes.push_back({home, 16, pitch(7) + 12, Lead, 65});
    std::ranges::stable_sort(notes, {}, &Note::step);
    return notes;
}

std::string css(Rgba colour) {
    const auto byte = [](double channel) { return static_cast<int>(channel * 255.0 + 0.5); };
    return std::format("rgba({},{},{},{:.3f})", byte(colour.r), byte(colour.g), byte(colour.b), colour.a);
}

constexpr const char* kPage = R"HTML(
* { box-sizing: border-box; }
html, body { min-height: 100%; margin: 0; }
body { min-height: 100vh; background: var(--bg); color: var(--fg); padding: 16px; display: grid; place-items: center;
       font: 14px/1.45 system-ui, -apple-system, "Segoe UI", sans-serif; }
main { width: 100%; max-width: 820px; display: flex; flex-wrap: wrap; overflow: hidden;
       background: var(--card); border: 1px solid var(--border); border-radius: 16px; }
#now { flex: 1 1 320px; min-width: 0; padding: 24px; }
#queue { flex: 1 1 280px; min-width: 0; padding: 12px; box-shadow: 0 0 0 1px var(--border); }
#disc { display: block; width: 100%; max-width: 320px; aspect-ratio: 1; margin: 0 auto 18px; cursor: pointer; }
h1 { margin: 0; font-size: 22px; line-height: 1.2; letter-spacing: -.01em; }
#mood { margin: 4px 0 16px; color: var(--muted); }
input[type=range] { -webkit-appearance: none; appearance: none; display: block; width: 100%; height: 20px;
  margin: 0; background: transparent; cursor: pointer; --fill: 0%; border-radius: 6px; }
input::-webkit-slider-runnable-track { height: 4px; border-radius: 2px;
  background: linear-gradient(to right, var(--accent) var(--fill), var(--border) var(--fill)); }
input::-moz-range-track { height: 4px; border-radius: 2px;
  background: linear-gradient(to right, var(--accent) var(--fill), var(--border) var(--fill)); }
input::-webkit-slider-thumb { -webkit-appearance: none; width: 14px; height: 14px; margin-top: -5px;
  border-radius: 50%; background: var(--fg); }
input::-moz-range-thumb { width: 14px; height: 14px; border: 0; border-radius: 50%; background: var(--fg); }
.times { display: flex; justify-content: space-between; color: var(--muted); font-size: 12px;
         font-variant-numeric: tabular-nums; }
.row { display: flex; align-items: center; justify-content: center; gap: 8px; margin: 12px 0; }
button { font: inherit; color: inherit; background: transparent; border: 0; cursor: pointer; }
.icon { position: relative; width: 40px; height: 40px; padding: 0; display: grid; place-items: center;
        border-radius: 50%; color: var(--muted); }
.icon:hover { color: var(--fg); }
.icon.on { color: var(--accent); }
.icon.on::after { content: ''; position: absolute; bottom: 3px; width: 4px; height: 4px;
                  border-radius: 50%; background: currentColor; }
#play { width: 56px; height: 56px; margin: 0 6px; background: var(--fg); color: var(--bg); }
#play:active { transform: scale(.96); }
svg { width: 20px; height: 20px; fill: none; stroke: currentColor; stroke-width: 2;
      stroke-linecap: round; stroke-linejoin: round; }
svg .solid { fill: currentColor; }
:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
.volume { max-width: 220px; margin: 0 auto; }
#queue h2 { margin: 8px 10px; font-size: 13px; font-weight: 600; color: var(--muted); }
ol { list-style: none; margin: 0; padding: 0; }
.track { width: 100%; display: flex; align-items: center; gap: 12px; padding: 8px 10px;
         border-radius: 10px; text-align: left; }
.track:hover, .track[aria-current=true] { background: var(--bg); }
.track:focus-visible { outline-offset: -2px; }
.track canvas { width: 44px; height: 44px; flex: none; }
.track span { flex: 1; min-width: 0; }
.track b { display: block; font-weight: 600; }
.track[aria-current=true] b { color: var(--accent); }
.track small { color: var(--muted); font-size: 12px; font-variant-numeric: tabular-nums; }
#note { margin: 12px 10px 6px; color: var(--muted); font-size: 12px; }
</style>
</head>
<body>
<main>
  <section id="now" aria-label="Now playing">
    <canvas id="disc" aria-hidden="true"></canvas>
    <h1 id="title" aria-live="polite"></h1>
    <p id="mood"></p>
    <input id="seek" type="range" min="0" step="1" value="0" aria-label="Position">
    <div class="times"><span id="elapsed">0:00</span><span id="total"></span></div>
    <div class="row">
      <button class="icon" id="shuffle" type="button" aria-label="Shuffle" aria-pressed="false" title="Shuffle (S)">
        <svg viewBox="0 0 24 24"><path d="M3 6h3c5 0 7 12 12 12h3M3 18h3c2 0 3.500-2 4.700-4.500M13.500 9C14.700 7.200 16 6 18 6h3M18 3l3 3-3 3M18 15l3 3-3 3"/></svg></button>
      <button class="icon" id="prev" type="button" aria-label="Previous track" title="Previous (P)">
        <svg viewBox="0 0 24 24"><path class="solid" d="M19 5v14L8 12z"/><path d="M5 5v14"/></svg></button>
      <button class="icon" id="play" type="button" aria-label="Play" title="Play or pause (Space)">
        <svg viewBox="0 0 24 24"><path class="solid" id="playIcon" d="M8 5v14l11-7z"/></svg></button>
      <button class="icon" id="next" type="button" aria-label="Next track" title="Next (N)">
        <svg viewBox="0 0 24 24"><path class="solid" d="M5 5v14l11-7z"/><path d="M19 5v14"/></svg></button>
      <button class="icon" id="repeat" type="button" title="Repeat (R)">
        <svg viewBox="0 0 24 24"><path d="M17 2l4 4-4 4M3 11V9a3 3 0 0 1 3-3h15M7 22l-4-4 4-4M21 13v2a3 3 0 0 1-3 3H3"/><path id="one" d="M11 10.500l1.500-1V14.500"/></svg></button>
    </div>
    <div class="row volume">
      <button class="icon" id="mute" type="button" aria-label="Mute" aria-pressed="false" title="Mute (M)">
        <svg viewBox="0 0 24 24"><path class="solid" d="M4 9v6h4l5 4V5L8 9z"/><path id="waves" d=""/></svg></button>
      <input id="volume" type="range" min="0" max="100" value="70" aria-label="Volume">
    </div>
  </section>
  <section id="queue" aria-label="Tracks">
    <h2>Tracks</h2>
    <ol id="list"></ol>
    <p id="note" role="status">Each disc is its own score: time runs clockwise, pitch runs outwards. Click it to jump.</p>
  </section>
</main>
<script>
(() => {
'use strict';
const $ = id => document.getElementById(id);
const PAD = 0, BASS = 1, PLUCK = 2, LEAD = 3, KICK = 4, SNARE = 5;
const TAU = Math.PI * 2;
const clock = s => Math.floor(s / 60) + ':' + String(Math.floor(s % 60)).padStart(2, '0');

// Unpack the notes C++ wrote: step, length, midi, voice, velocity.
for (const track of TRACKS) {
  const step = 15 / track.bpm;
  track.length = track.steps * step;
  track.notes = [];
  for (let i = 0; i < track.data.length; i += 5) {
    const [s, len, midi, voice, vel] = track.data.slice(i, i + 5);
    track.notes.push({ t: (s + (s % 4 === 2 ? track.swing / 50 : 0)) * step, d: len * step, midi, voice, vel: vel / 100 });
  }
  track.notes.sort((a, b) => a.t - b.t);
}

// Sound
let ctx, master, noise, bus, echo, timer, live = new Set();
let current = 0, offset = 0, startedAt = 0, nextNote = 0, playing = false;
let order = TRACKS.map((_, i) => i), shuffled = false, repeat = 1, muted = false, dragging = false;
const track = () => TRACKS[current];
const position = () => Math.min(track().length,
  playing ? offset + Math.max(0, ctx.currentTime - startedAt) : offset);
const loudness = () => muted ? 0 : (Number($('volume').value) / 100) ** 2;

function openAudio() {
  if (ctx) return;
  ctx = new (window.AudioContext || window.webkitAudioContext)();
  const limiter = ctx.createDynamicsCompressor();
  master = ctx.createGain();
  master.gain.value = loudness();
  limiter.connect(master).connect(ctx.destination);
  master.input = limiter;
  noise = ctx.createBuffer(1, ctx.sampleRate / 2, ctx.sampleRate);
  const samples = noise.getChannelData(0);
  for (let i = 0; i < samples.length; i++) samples[i] = Math.random() * 2 - 1;
}
function openBus() {
  bus = ctx.createGain();
  bus.connect(master.input);
  echo = ctx.createDelay(2);
  echo.delayTime.value = 45 / track().bpm;
  const feedback = ctx.createGain(), wet = ctx.createGain();
  feedback.gain.value = .35; wet.gain.value = .3;
  echo.connect(feedback).connect(echo);
  echo.connect(wet).connect(bus);
}
function sound(source, when, length, peak, attack, release, filter, send) {
  const gain = ctx.createGain(), hold = Math.max(length, attack);
  gain.gain.setValueAtTime(0, when);
  gain.gain.linearRampToValueAtTime(peak, when + attack);
  gain.gain.setTargetAtTime(0, when + hold, release / 5);
  let tail = source;
  if (filter) {
    const node = ctx.createBiquadFilter();
    node.type = filter[0]; node.frequency.value = filter[1];
    tail = source.connect(node);
  }
  tail.connect(gain).connect(bus);
  if (send) gain.connect(echo);
  source.start(when); source.stop(when + hold + release);
  live.add(source);
  source.onended = () => { live.delete(source); gain.disconnect(); };
}
function tone(type, midi, detune) {
  const osc = ctx.createOscillator();
  osc.type = type; osc.detune.value = detune || 0;
  osc.frequency.value = 440 * 2 ** ((midi - 69) / 12);
  return osc;
}
function hiss() { const node = ctx.createBufferSource(); node.buffer = noise; return node; }
function playNote({ midi, voice, vel }, when, d) {
  if (voice === PAD) for (const cents of [-7, 7])
    sound(tone('sawtooth', midi, cents), when, d, .045 * vel, Math.min(.35, d / 2), .9, ['lowpass', 850]);
  else if (voice === BASS) sound(tone('triangle', midi), when, d * .85, .34 * vel, .012, .18);
  else if (voice === PLUCK) sound(tone('triangle', midi), when, .01, .15 * vel, .005, .7, ['lowpass', 2600], true);
  else if (voice === LEAD) {
    const type = track().lead;
    sound(tone(type, midi), when, d * .9, (type === 'square' ? .07 : .19) * vel, .02, .35, ['lowpass', 2400], true);
  } else if (voice === KICK) {
    const osc = tone('sine', midi);
    osc.frequency.setValueAtTime(130, when);
    osc.frequency.exponentialRampToValueAtTime(44, when + .11);
    sound(osc, when, .05, .55 * vel, .003, .3);
  } else if (voice === SNARE) sound(hiss(), when, .02, .2 * vel, .002, .22, ['bandpass', 1900]);
  else sound(hiss(), when, .005, .09 * vel, .001, .07, ['highpass', 7500]);
}
// Notes are queued well ahead so that a throttled background tab keeps playing.
function schedule() {
  if (!playing) return;
  const { notes, length } = track(), until = position() + 1.6;
  while (nextNote < notes.length && notes[nextNote].t < until) {
    const note = notes[nextNote++];
    playNote(note, Math.max(ctx.currentTime, startedAt + note.t - offset), note.d);
  }
  if (position() >= length) advance(1, true);
}
function begin() {
  openBus();
  startedAt = ctx.currentTime + .06;
  const { notes } = track();
  nextNote = notes.findIndex(note => note.t >= offset);
  if (nextNote < 0) nextNote = notes.length;
  for (const note of notes.slice(0, nextNote))
    if (note.voice === PAD && note.t + note.d > offset + .2) playNote(note, startedAt, note.t + note.d - offset);
  playing = true;
  clearInterval(timer); timer = setInterval(schedule, 200);
  schedule();
}
function halt() {
  if (!playing) return;
  offset = position(); playing = false; clearInterval(timer);
  const old = bus, now = ctx.currentTime;
  old.gain.setValueAtTime(1, now);
  old.gain.linearRampToValueAtTime(0, now + .04);
  for (const source of live) source.stop(now + .05);
  live.clear();
  setTimeout(() => old.disconnect(), 150);
}

// Transport
function play() {
  try { openAudio(); } catch { $('note').textContent = 'This browser has audio turned off, so nothing can play here.'; return; }
  ctx.resume();
  if (offset >= track().length - .05) offset = 0;
  if (!playing) begin();
  refresh();
}
function toggle() { if (playing) { halt(); refresh(); } else play(); }
function seekTo(seconds) {
  const resume = playing;
  halt();
  offset = Math.max(0, Math.min(track().length - .1, seconds));
  if (resume) begin();
  refresh();
}
function load(index, start) {
  halt();
  current = index; offset = 0; dragging = false;
  buildDisc();
  if (start) play(); else refresh();
}
function advance(step, automatic) {
  if (automatic && repeat === 2) return load(current, true);
  const at = order.indexOf(current) + step, wrapped = (at + order.length) % order.length;
  load(order[wrapped], automatic ? at < order.length || repeat === 1 : playing);
}
function back() { if (position() > 3) seekTo(0); else advance(-1); }
function shuffle() {
  shuffled = !shuffled;
  order = TRACKS.map((_, i) => i);
  if (shuffled) {
    order.splice(current, 1);
    for (let i = order.length - 1; i > 0; i--) {
      const j = Math.floor(Math.random() * (i + 1));
      [order[i], order[j]] = [order[j], order[i]];
    }
    order.unshift(current);
  }
  refresh();
}
function setVolume() {
  if (master) master.gain.setTargetAtTime(loudness(), ctx.currentTime, .015);
  refresh();
}

// Discs
const disc = $('disc'), brush = disc.getContext('2d');
let dim, bright;
const angle = (t, song) => t / song.length * TAU - Math.PI / 2;
const radius = (note, half) => note.voice >= KICK ? half * .95 : half * (.24 + .66 * (note.midi - 32) / 56);
function stroke(pen, note, song, half, colour, width) {
  const from = angle(note.t, song), to = angle(note.t + Math.max(note.d * .85, .12), song);
  pen.strokeStyle = colour; pen.lineWidth = width;
  pen.beginPath(); pen.arc(half, half, radius(note, half), from, to); pen.stroke();
}
function paintScore(pen, song, size, lit) {
  const half = size / 2, thick = Math.max(1, size / 110);
  pen.lineCap = 'round';
  pen.fillStyle = `hsl(${song.hue} 35% ${lit ? 17 : 12}%)`;
  pen.beginPath(); pen.arc(half, half, half, 0, TAU); pen.fill();
  for (const note of song.notes) {
    if (note.voice > KICK) continue;
    const light = [38, 55, 62, 80, 45][note.voice] * (lit ? 1 : .55);
    stroke(pen, note, song, half, `hsl(${song.hue + (note.voice === LEAD ? 25 : 0)} ${lit ? 80 : 40}% ${light}%)`,
      note.voice === LEAD ? thick * 1.7 : thick);
  }
}
function layer(size, lit) {
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = size;
  paintScore(canvas.getContext('2d'), track(), size, lit);
  return canvas;
}
function buildDisc() {
  const size = Math.round(disc.clientWidth * Math.min(2, devicePixelRatio || 1));
  if (!size) return;
  disc.width = disc.height = size;
  dim = layer(size, false); bright = layer(size, true);
}
function drawDisc(at) {
  if (!dim) return;
  const song = track(), size = disc.width, half = size / 2, hand = angle(at, song);
  brush.clearRect(0, 0, size, size);
  brush.drawImage(dim, 0, 0);
  brush.save();
  brush.beginPath(); brush.moveTo(half, half); brush.arc(half, half, half, -Math.PI / 2, hand); brush.closePath();
  brush.clip(); brush.drawImage(bright, 0, 0); brush.restore();
  brush.lineCap = 'round';
  if (playing) for (const note of song.notes) {
    if (note.t > at) break;
    if (note.voice <= KICK && at < note.t + Math.max(note.d, .15)) stroke(brush, note, song, half, '#fff', size / 60);
  }
  brush.strokeStyle = 'rgba(255,255,255,.8)'; brush.lineWidth = Math.max(1, size / 260);
  brush.beginPath();
  brush.moveTo(half + Math.cos(hand) * half * .16, half + Math.sin(hand) * half * .16);
  brush.lineTo(half + Math.cos(hand) * half * .98, half + Math.sin(hand) * half * .98);
  brush.stroke();
  brush.fillStyle = `hsl(${song.hue} 75% 70%)`;
  brush.beginPath(); brush.arc(half, half, half * .09, 0, TAU); brush.fill();
}

// Interface
const rows = TRACKS.map((song, i) => {
  const item = document.createElement('li'), button = document.createElement('button');
  const art = document.createElement('canvas'), words = document.createElement('span');
  const name = document.createElement('b'), mood = document.createElement('small'), time = document.createElement('small');
  button.type = 'button'; button.className = 'track';
  art.width = art.height = 88; paintScore(art.getContext('2d'), song, 88, true);
  name.textContent = song.title; mood.textContent = song.mood; time.textContent = clock(song.length);
  words.append(name, mood); button.append(art, words, time); item.append(button); $('list').append(item);
  button.addEventListener('click', () => i === current ? toggle() : load(i, true));
  return button;
});
function showTime(at) {
  const seek = $('seek');
  seek.style.setProperty('--fill', at / track().length * 100 + '%');
  $('elapsed').textContent = clock(at);
  seek.setAttribute('aria-valuetext', clock(at) + ' of ' + clock(track().length));
}
function refresh() {
  const song = track(), volume = $('volume');
  $('title').textContent !== song.title && ($('title').textContent = song.title);
  $('mood').textContent = song.mood + ', ' + song.bpm + ' bpm';
  $('total').textContent = clock(song.length);
  $('seek').max = Math.floor(song.length);
  $('playIcon').setAttribute('d', playing ? 'M7 5h3v14H7zM14 5h3v14h-3z' : 'M8 5v14l11-7z');
  $('play').setAttribute('aria-label', playing ? 'Pause' : 'Play');
  $('shuffle').classList.toggle('on', shuffled); $('shuffle').setAttribute('aria-pressed', shuffled);
  $('repeat').classList.toggle('on', repeat > 0);
  $('repeat').setAttribute('aria-label', 'Repeat: ' + ['off', 'all tracks', 'this track'][repeat]);
  $('one').style.display = repeat === 2 ? '' : 'none';
  $('mute').setAttribute('aria-pressed', muted);
  $('waves').setAttribute('d', loudness() ? 'M16.5 9a4 4 0 0 1 0 6M19 6.500a8 8 0 0 1 0 11' : 'M17 9.500l5 5M22 9.500l-5 5');
  volume.style.setProperty('--fill', (muted ? 0 : volume.value) + '%');
  rows.forEach((row, i) => row.setAttribute('aria-current', i === current));
}
function frame() {
  const at = dragging ? Number($('seek').value) : position();
  if (!dragging) $('seek').value = at;
  showTime(at); drawDisc(at);
  requestAnimationFrame(frame);
}

$('play').addEventListener('click', toggle);
$('next').addEventListener('click', () => advance(1));
$('prev').addEventListener('click', back);
$('shuffle').addEventListener('click', shuffle);
$('repeat').addEventListener('click', () => { repeat = (repeat + 1) % 3; refresh(); });
$('mute').addEventListener('click', () => { muted = !muted; setVolume(); });
$('volume').addEventListener('input', () => { muted = false; setVolume(); });
$('seek').addEventListener('input', () => { dragging = true; });
$('seek').addEventListener('change', () => { dragging = false; seekTo(Number($('seek').value)); });
disc.addEventListener('click', event => {
  const box = disc.getBoundingClientRect();
  const turn = Math.atan2(event.clientY - box.top - box.height / 2, event.clientX - box.left - box.width / 2) + Math.PI / 2;
  seekTo((turn + TAU) % TAU / TAU * track().length);
});
document.addEventListener('keydown', event => {
  if (event.ctrlKey || event.metaKey || event.altKey) return;
  const key = event.key.toLowerCase(), slider = event.target.matches('input');
  if (key === ' ') { if (event.target.closest('button') || event.repeat) return; toggle(); }
  else if (key === 'arrowright' && !slider) seekTo(position() + 5);
  else if (key === 'arrowleft' && !slider) seekTo(position() - 5);
  else {
    const button = { n: 'next', p: 'prev', s: 'shuffle', r: 'repeat', m: 'mute' }[key];
    if (!button || event.repeat) return;
    $(button).click();
  }
  event.preventDefault();
});
new ResizeObserver(buildDisc).observe(disc);
buildDisc(); refresh(); frame();
})();
</script>
</body>
</html>
)HTML";

int main() {
    const Theme theme = Theme::preset(ThemePreset::Violet, ColorMode::Dark);
    const auto paint = [&](Role role) { return css(theme.color(role)); };

    std::string tracks;
    for (const Song& song : kSongs) {
        tracks += std::format("{{title:\"{}\",mood:\"{}\",bpm:{},lead:\"{}\",swing:{},hue:{},steps:{},data:[",
                              song.title, song.mood, song.bpm, song.lead, song.swing, song.hue, kSteps);
        for (const Note& note : compose(song))
            tracks += std::format("{},{},{},{},{},", note.step, note.length, note.midi, note.voice, note.velocity);
        tracks += "]},\n";
    }

    std::print("<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
               "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
               "<title>Music player</title>\n<script>const TRACKS = [\n{}];</script>\n<style>\n", tracks);
    std::print(":root {{ color-scheme: dark; --bg: {}; --card: {}; --border: {}; --fg: {}; --muted: {}; --accent: {}; }}",
               paint(Role::Background), paint(Role::Card), paint(Role::Border), paint(Role::CardForeground),
               paint(Role::MutedForeground), paint(Role::Chart1));
    std::fputs(kPage, stdout);
}
