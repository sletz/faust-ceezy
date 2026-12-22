// Ceezy — a phase distortion synthesizer after the Casio CZ-101.
//
// Faust port of ceezy by kunitoki (reference/ceezy/patch/Ceezy.cmajor,
// processor Ceezy, (c) 2026 kunitoki@gmail.com, ISC license). Every parameter
// keeps the name, range and default of the Cmajor endpoint annotations, and
// every per-sample rule follows a function of the Cmajor processor; the
// comment of each definition names the function it ports.
//
// Polyphony: this file is one voice (`key`, `gate`). The Cmajor processor
// allocates its eight voices itself (noteOn, start, begin, stop); here the
// host does: a Faust polyphonic host (mydsp_poly, faustprobe --nvoices) with
// its own rules, or the web and JUCE hosts of this project, which follow the
// Cmajor ones and drive the two hidden controls `damp` and `glides`. The
// output stage (the DC blocker and the volume) runs once on the sum of the
// voices, in `effect.dsp`.
//
// Outputs: the sound, then two flags for the hosts, discarded by `effect`:
// whether the voice still sounds (Voice.active), and whether its volume
// envelopes are done while it sounds (isDamped).

declare name "Ceezy";
declare version "1.0";
declare author "Faust port of ceezy by kunitoki";
declare license "ISC";
declare description "Phase distortion synthesizer after the Casio CZ-101, port of the ceezy Cmajor patch";
declare nvoices "8";

import("stdfaust.lib");

effect = component("effect.dsp");

if(c, t, e) = select2(c, e, t);

//==============================================================================
// Host voice controls.

// The MIDI note (Voice.note), as mydsp_poly sets a control named `key`.
key  = nentry("key", 60, 0, 127, 1);
gate = button("gate");

// Set by the hosts of this project, which allocate the voices as the Cmajor
// processor does. `damp`: the voice is taken for another note (start(): its
// volume falls in a few milliseconds, then the host starts the note). `glides`:
// the note glides from the one the voice played before, with the portamento
// on (begin(): `glides` is false for a key alone in solo). A Faust polyphonic
// host leaves them at their defaults, as Cmajor's polyphonic noteOn does.
damp   = button("damp [hide:1]");
glides = nentry("glides [hide:1]", 1, 0, 1, 1);

// The vibrato and the noise of the Cmajor processor are one for all its
// voices (vibrato(), noiseState). A host that keeps them as it does hands
// each voice their state; a Faust polyphonic host leaves the defaults, and
// each voice has its own (README, known differences).
//   vibrato phase, vibrato wait, follow count: the processor's vibrato
//   (lfoPhase, lfoWait) and the frames to its next retarget() (followCount)
//   before the frame, taken when `sync` changes: by a voice that begins, and
//   by every voice that sounds when a key alone starts the vibrato again.
//   Without, the voice's own vibrato starts with its note, and its own count
//   with its first frame.
//   noise seed hi, lo: the random state (noiseState, 31 bits in two halves
//   that a float control holds exactly) before the next draw of the voice;
//   taken when `noise sync` changes. noise stride: the voices rendered, the
//   draws of the processor from one draw of the voice to its next.
hostSync    = nentry("sync [hide:1]", 0, 0, 1, 1);
lfoPhaseIn  = hslider("vibrato phase [hide:1]", 0, 0, 1, 1.0 / 16777216.0);
lfoWaitIn   = nentry("vibrato wait [hide:1]", 0, 0, 16777216, 1);
followIn    = nentry("follow count [hide:1]", 0, 0, 32, 1);
synced      = hostSync != hostSync';
noiseSync   = nentry("noise sync [hide:1]", 0, 0, 1, 1);
noiseSeedHi = nentry("noise seed hi [hide:1]", 0, 0, 32767, 1);
noiseSeedLo = nentry("noise seed lo [hide:1]", 0, 0, 65535, 1);
noiseStride = nentry("noise stride [hide:1]", 1, 1, 8, 1);

// The MIDI pitch wheel, -1 to 1 (handle(): (value - 8192) / 8192): the range
// maps the 14 bits of the wheel to exactly that.
midiBend = hslider("Pitch Wheel [midi:pitchwheel] [hide:1]", 0, -1, 8191.0 / 8192.0, 1.0 / 8192.0);

// The sample rate, for the divisions of the Cmajor code. Faust turns a
// division by a constant into a product by its inverse, which rounds
// differently: a phase or an envelope that adds x / SR every frame then
// drifts from Cmajor's. Read through a one-frame delay (the first frame
// reads the value itself), a constant is a signal and the divisions by it
// stay divisions (the same for the 12 of the frequency of a pitch).
sr = opaque(ma.SR);
opaque(x) = x <: if(1 - 1', _, mem);

// A note begins when the gate rises, or when it moves to another positive
// value: a host that hands a held voice a new note (Cmajor's startNote on a
// voice still playing, as the web and JUCE engines do) writes 1 or 2 in turn.
onset   = (gate > 0) & (gate != gate');
dampEv  = (damp > 0) & (damp' <= 0);
release = (gate <= 0) & (gate' > 0) & (damp <= 0);
held    = gate > 0;

//==============================================================================
// Panel parameters (Ceezy's input endpoints, in their order). Volume is in
// effect.dsp. MIDI Channel, Solo and Tone Mix are read by the hosts, which
// filter the channel and play one voice in solo (isMono()), as the Cmajor
// processor does in handle() and noteOn().

power          = nentry("Power [style:menu{'Off':0;'On':1}]", 1, 0, 1, 1);
masterTune     = hslider("Master Tune [unit:cents]", 0, -100, 100, 1);
midiChannel    = hslider("MIDI Channel", 1, 1, 16, 1);
pitchBend      = hslider("Pitch Bend", 0.5, 0, 1, 0.001);
bendRange      = hslider("Bend Range", 2, 0, 12, 1);
vibratoOn      = checkbox("Vibrato On");
portamentoOn   = checkbox("Portamento On");
portamentoTime = hslider("Portamento Time", 50, 0, 99, 1);
solo           = checkbox("Solo");
toneMix        = checkbox("Tone Mix");
keyTranspose   = hslider("Key Transpose [unit:st]", 0, -5, 6, 1);

lineSelect     = nentry("Line Select [style:menu{'1':0;'2':1;'1+2 detuned':2;'1+1 detuned':3}]", 0, 0, 3, 1);
octave         = hslider("Octave", 0, -1, 1, 1);
ring           = checkbox("Ring Modulation");
noise          = checkbox("Noise Modulation");
detunePolarity = nentry("Detune Polarity [style:menu{'+':0;'-':1}]", 0, 0, 1, 1);
detuneOctave   = hslider("Detune Octave", 0, 0, 3, 1);
detuneNote     = hslider("Detune Note", 0, 0, 11, 1);
detuneFine     = hslider("Detune Fine", 0, 0, 60, 1);
vibratoWave    = nentry("Vibrato Wave [style:menu{'Triangle':0;'Saw Up':1;'Saw Down':2;'Square':3}]", 0, 0, 3, 1);
vibratoDelay   = hslider("Vibrato Delay", 0, 0, 99, 1);
vibratoRate    = hslider("Vibrato Rate", 0, 0, 99, 1);
vibratoDepth   = hslider("Vibrato Depth", 0, 0, 99, 1);

// The two lines of the tone, l = 1 or 2 (dco1WaveFirst ... dca2End).
waveFirst(l)  = nentry("DCO %l Wave First [style:menu{'Sawtooth':0;'Square':1;'Pulse':2;'Double Sine':3;'Saw Pulse':4;'Resonance I':5;'Resonance II':6;'Resonance III':7}]", 0, 0, 7, 1);
waveSecond(l) = nentry("DCO %l Wave Second [style:menu{'Off':0;'Sawtooth':1;'Square':2;'Pulse':3;'Double Sine':4;'Saw Pulse':5;'Resonance I':6;'Resonance II':7;'Resonance III':8}]", 0, 0, 8, 1);
waveFollowP(l)= hslider("DCW %l Key Follow", 0, 0, 9, 1);
ampFollowP(l) = hslider("DCA %l Key Follow", 0, 0, 9, 1);
lineLevel(l)  = hslider("Line %l Level", 99, 0, 99, 1);
lineMult(l)   = nentry("Line %l Multiple [style:menu{'0.5':0;'1':1;'2':2;'3':3;'4':4;'5':5;'6':6;'7':7;'8':8}]", 1, 0, 8, 1);

// The envelopes, k = 0 (DCO, the pitch), 1 (DCW, the wave) or 2 (DCA, the
// volume), steps i = 0 to 7. The DCW and DCA start at rate and level 99.
rateP(0, l, i)  = hslider("DCO %l Rate %j", 50, 0, 99, 1) with { j = i + 1; };
rateP(1, l, 0)  = hslider("DCW %l Rate 1", 99, 0, 99, 1);
rateP(1, l, i)  = hslider("DCW %l Rate %j", 50, 0, 99, 1) with { j = i + 1; };
rateP(2, l, 0)  = hslider("DCA %l Rate 1", 99, 0, 99, 1);
rateP(2, l, i)  = hslider("DCA %l Rate %j", 50, 0, 99, 1) with { j = i + 1; };
levelP(0, l, i) = hslider("DCO %l Level %j", 0, 0, 99, 1) with { j = i + 1; };
levelP(1, l, 0) = hslider("DCW %l Level 1", 99, 0, 99, 1);
levelP(1, l, i) = hslider("DCW %l Level %j", 0, 0, 99, 1) with { j = i + 1; };
levelP(2, l, 0) = hslider("DCA %l Level 1", 99, 0, 99, 1);
levelP(2, l, i) = hslider("DCA %l Level %j", 0, 0, 99, 1) with { j = i + 1; };
susP(0, l) = hslider("DCO %l Sustain Step", 1, 0, 8, 1);
susP(1, l) = hslider("DCW %l Sustain Step", 1, 0, 8, 1);
susP(2, l) = hslider("DCA %l Sustain Step", 1, 0, 8, 1);
endP(0, l) = hslider("DCO %l End Step", 8, 1, 8, 1);
endP(1, l) = hslider("DCW %l End Step", 8, 1, 8, 1);
endP(2, l) = hslider("DCA %l End Step", 8, 1, 8, 1);

// A parameter of the tone a line plays: ts = 0 for line 1's, 1 for line 2's.
ofTone(ts, P) = select2(ts, P(1), P(2));
stepOf(ts, k, P, st) = select2(ts, ba.selectn(8, st, par(i, 8, P(k, 1, i))),
                                   ba.selectn(8, st, par(i, 8, P(k, 2, i))));

// The event handlers of the tone: first = int (v) + 1 ... (dco1WaveFirst ...).
firstOf(ts)    = ofTone(ts, waveFirst) : int : +(1);
secondOf(ts)   = ofTone(ts, waveSecond) : int;
levelOfLine(ts)= v * v / 9801.0 with { v = ofTone(ts, lineLevel); };
multipleOf(ts) = if(v < 0.5, 0.5, float(int(v + 0.5))) with { v = ofTone(ts, lineMult); };

// isMono(), hasTwoLines() and toneOfLine(): the tone of each line.
twoLines = lineSelect > 1.5;
toneOf0  = (lineSelect > 0.5) & (lineSelect < 1.5);
toneOf1  = lineSelect < 2.5;

//==============================================================================
// Envelopes (chipSpeed, levelOf, speedOf, enter, tick, release, damp).

// chipSpeed(): what the sound chip moves an envelope by, at a rate of 0 to 127.
chipSpeed(r) = float((8 | (r & 7)) << (r >> 3));

// levelOf(): the volume and the bend 0 to 1, the pitch in semitones.
levelOf(2, panel, follow) = if(panel < 1.0, 0.0, (panel + 28.0) / 127.0);
levelOf(1, panel, follow) = max(0.0, float(int(int(panel + 0.5) * 127 / 99)) - follow) / 127.0;
levelOf(0, panel, follow) = if(panel < 64.0, panel / 16.0, (panel - 60.0) * 2.0);

// speedOf(): how fast a step moves to its level, per second.
speedOf(0, panel, follow, ends) = 0.038147 * chipSpeed(int(int(panel + 0.5) * 127 / 99));
speedOf(1, panel, follow, ends) = 0.00060074 * chipSpeed(8 + int(int(panel + 0.5) * 119 / 99));
speedOf(2, panel, follow, ends) = 0.0012015 * chipSpeed(min(int(int(panel + 0.5) * 119 / 99) + int(follow), if(ends, 102, 127)));

// damp(): the speed of a volume that falls for another note.
dampSpeed = 0.0012015 * chipSpeed(107);

// A Stage of one envelope: (value, step, finished, damped), the last for the
// damp() state the Cmajor stage keeps in its target and increment.
//   on: begin() (value 0, step 0); dmp: damp(); rel: release(); hd: the key
//   is held; fol: the frame of retarget() (follows). The events come in as
//   arguments: line 2 computes only on some frames (voice), where delays of
//   its own would miss them.
//   run: the frame renders this line (render() ticks it).
// The stage keeps the target and the increment that enter() gave its step,
// from the panel as it was: at begin(), at release(), when the step follows
// another, and every 32 frames for a held key (retarget()). A tail goes on
// as it was released.
stage(k, ts, follow, run, on, hd, rel, dmp, fol) = loop ~ (_, _, _, _, _) : (_, !, _, !, !)
with {
    endS = stepEnd;
    stepEnd = ofTone(ts, endP(k));
    susS = ofTone(ts, susP(k));
    rateAt(st) = stepOf(ts, k, rateP, st);
    levelAt(st) = stepOf(ts, k, levelP, st);
    ends(st) = st >= endS - 1;
    // enter(): the target and the increment of a step
    targetAt(st) = if(ends(st), 0.0, levelOf(k, levelAt(st), follow));
    incAt(st) = speedOf(k, rateAt(st), follow, ends(st)) / sr;

    // (value, step, finished, target, increment): Cmajor's Stage
    loop(v, s, f, t, i) = v2, s2, f2, t2, i2
    with {
        // release(): from the step after the sustain point when the envelope
        // waited there, else from the last step.
        waited = (s == susS - 1) & (v == t);
        relStep = if(waited, s + 1, max(0, endS - 1));
        releases = rel & (f == 0);
        damps = dmp & (k == 2);
        v1 = if(on, 0.0, v);
        s1 = if(on, 0, if(damps, 7, if(releases, relStep, s)));
        f1 = if(on, 0, f);
        // damp(): the last step, falling to 0 at its own speed. begin(),
        // release() and retarget() (a held key, a step that plays) enter s1.
        enters = on | releases | (fol & run & hd & (f1 == 0));
        t1 = if(damps, 0.0, if(enters, targetAt(s1), t));
        i1 = if(damps, dampSpeed / sr, if(enters, incAt(s1), i));

        // tick(): the next step entered when the target is reached
        distance = t1 - v1;
        moving = abs(distance) > i1;
        ticks = run & (f1 == 0);
        v2 = if(ticks, if(moving, v1 + if(distance > 0.0, i1, 0.0 - i1), t1), v1);
        last = ends(s1);
        f2 = if(ticks & (moving == 0) & last, 1, f1);
        advances = ticks & (moving == 0) & (last == 0) & ((hd & (s1 == susS - 1)) == 0);
        s2 = if(advances, s1 + 1, s1);
        t2 = if(advances, targetAt(s2), t1);
        i2 = if(advances, incAt(s2), i1);
    };
};

//==============================================================================
// shape(): the cosine of the bent phase, -1 to 1.

shape(wave, window, position, depth) = (1.0 - cos(2.0 * ma.PI * angle)) * gain - 1.0
with {
    pivot = 0.5 - 0.5 * depth;
    half = if(position < 0.5, position, position - 0.5);
    a1 = if(position < pivot, position * 0.5 / pivot, 0.5 + (position - pivot) * 0.5 / (1.0 - pivot));
    a2 = if(half < pivot, half * 0.5 / pivot, 0.5) + if(position < 0.5, 0.0, 0.5);
    a3 = if(position < 2.0 * pivot, position / (2.0 * pivot), 1.0);
    a4 = if(position < pivot, position / pivot, (position - pivot) / (1.0 - pivot));
    a5 = if(position < 0.5, position, if(half < pivot, 0.5 + half * 0.5 / pivot, 1.0));
    a6 = position * (1.0 + depth * 16.0);
    angle = ba.selectn(8, wave - 1, a1, a2, a3, a4, a5, a6, a6, a6);
    gain = if(window == 6, 1.0 - position,
           if(window == 7, if(position < 0.5, 2.0 * position, 2.0 - 2.0 * position),
           if(window == 8, if(position < 0.5, 1.0, 2.0 - 2.0 * position), 1.0)));
};

//==============================================================================
// Pitch (scaleOf, followAt, ampFollowOf, waveFollowOf, detune, glideTime,
// glideTo, vibrato).

// scaleOf(): 0 to 15 as they are, then sixteen steps to every doubling.
scaleOf(panel) = float(if(steps < 16, steps, ((17 + (steps & 15)) << ((steps >> 4) - 1)) - 1))
with { steps = int(panel + 0.5); };

// followAt(): how much of its key follow a key gets, 0 to 127.
followAt(k) = max(0.0, floor(131.0 * pow(2.0, (max(36.0, min(96.0, floor(k))) - 96.0) / 12.0) - 3.6));
ampFollowOf(p) = floor(8.0 * p + 0.285 * p * p);
waveFollowOf(p) = if(p < 0.5, 0.0, if(p < 7.5, 18.0 + 13.0 * p, if(p < 8.5, 146.0, 255.0)));

// detune(): the detune of the second line, in semitones.
detune = if(detunePolarity > 0.5, 0.0 - amount, amount)
with {
    fine = int(detuneFine + 0.5);
    amount = detuneOctave * 12.0 + detuneNote + float(fine + int(max(0, fine - 1) / 15)) / 64.0;
};

// glideTime(): how long a glide takes, in seconds.
glideTime = 16.7756 / speed
with {
    speed = if(portamentoTime < 0.5, 2048.0,
            if(portamentoTime < 4.5, 1152.0 - 128.0 * portamentoTime, scaleOf(100.0 - portamentoTime)));
};

// vibrato(): the vibrato in semitones, once its delay has passed. Cmajor has
// one for every voice, started again by a key that is alone (noteOn()); the
// voice takes its state from the host (sync) and moves with it from there,
// or starts its own with its note.
vibrato = loop ~ (_, _) : (!, !, _)
with {
    loop(p, w) = p2, w2, out
    with {
        p0 = if(synced, lfoPhaseIn, if(onset, 0.0, p));
        w0 = if(synced, int(lfoWaitIn), if(onset, int(scaleOf(vibratoDelay) * 0.0081912 * sr), w));
        waits = (w0 > 0) & (power > 0);
        pa = p0 + 0.05961 * scaleOf(vibratoRate + 1.0) / sr;
        pb = if(pa >= 1.0, pa - 1.0, pa);
        p2 = if(power > 0, if(waits, p0, pb), p0);
        w2 = if(waits, w0 - 1, w0);
        depth = if(vibratoDepth > 98.5, 12.0, scaleOf(vibratoDepth + 1.0) / 64.0);
        q = pb;
        wave = if(vibratoWave < 0.5, depth * if(q < 0.25, 4.0 * q, if(q < 0.75, 2.0 - 4.0 * q, 4.0 * q - 4.0)),
               if(vibratoWave < 1.5, depth * if(q < 0.5, 2.0 * q, 2.0 * q - 2.0),
               if(vibratoWave < 2.5, depth * (1.0 - 2.0 * q),
                  if(q < 0.5, 0.0, depth))));
        out = if(waits | (power <= 0), 0.0, wave);
    };
};

// main(): `follows` every 32 frames (followFrames), when retarget() takes
// the panel into the envelopes of the held keys. The count is the
// processor's (sync), else the voice's own.
follows = loop ~ _ : (!, _)
with {
    loop(c) = c2, pulse
    with {
        c0 = if(synced, int(followIn), c);
        c1 = if(power > 0, c0 - 1, c0);
        pulse = (power > 0) & (c1 <= 0);
        c2 = if(pulse, 32, c1);
    };
};

// The pitch shift of every voice (main()).
shift = keyTranspose + octave * 12.0 + masterTune / 100.0
      + (midiBend + (pitchBend - 0.5) * 2.0) * bendRange + if(vibratoOn > 0, vibrato, 0.0);

// begin(), glideTo() and the glide of render(): the glide in semitones and
// its step per frame. A note glides from the voice's previous one with the
// portamento on, when the voice has played before (Voice.age); a key that
// changes while the gate is held (solo, portamento) only glides there.
glide(run) = loop ~ (_, _, _, _) : (!, !, !, !, _)
with {
    loop(g, st, prev, played) = g2, st1, key, played1, g2
    with {
        keyEv = (key != prev) & held & (gate' > 0);
        keeps = (portamentoOn > 0) & (glides > 0) & (played > 0);
        // glide += float (v.note - note): the difference of the notes first
        moved = g + float(int(prev) - int(key));
        g1 = if(onset, if(keeps, moved, 0.0), if(keyEv, moved, g));
        st1 = if(onset | keyEv, abs(g1) / max(1.0, glideTime * sr), st);
        played1 = played | onset;
        g2 = if(run, if(g1 > 0.0, max(0.0, g1 - st1), if(g1 < 0.0, min(0.0, g1 + st1), g1)), g1);
    };
};

// The noise of render(): a pitch jumping between the note and 32 semitones
// above it, five thousand times a second. Cmajor's random state is one for
// the processor, drawn by every voice in turn. The voice keeps the state
// before its next draw (from noiseState's seed, or from the host: noise
// sync), and goes from one draw to its next by `noise stride` steps of the
// generator at once: x -> (x * a^n + c (a^(n-1) + ... + 1)) mod 2^31.
noiseOffset(run) = loop ~ (_, _, _) : (!, !, _)
with {
    stride = max(1, min(8, int(noiseStride)));
    jumpA = ba.selectn(8, stride - 1, 1103515245, 1117952617, 8240309, 1845919505,
                       1805731901, 1406949369, 456479493, 1339940641);
    jumpC = ba.selectn(8, stride - 1, 12345, 1406932606, 654583775, 1449466924,
                       229283573, 1109335178, 1051550459, 1293799192);
    seed = int(noiseSeedHi) * 65536 + int(noiseSeedLo);
    sync = noiseSync != noiseSync';
    loop(x, c, o) = x2, c2, o2
    with {
        state = if(sync, seed, x + 12345);
        c1 = c - 1;
        steps = run & (c1 <= 0);
        next = (state * 1103515245 + 12345) & 2147483647;
        later = (state * jumpA + jumpC) & 2147483647;
        x2 = if(steps, later, state) - 12345;
        c2 = if(run, if(c1 <= 0, max(1, int(ma.SR / 5000.0)), c1), c);
        o2 = if(steps, if((next & 65536) != 0, 32.0, 0.0), o);
    };
};

//==============================================================================
// One line of a voice (the loop of render() over the lines).
//   L: 0 or 1; run: the voice renders this frame; pitch: note + glide + shift.
//   on, hd, rel, dmp, fol: onset, held, release, dampEv, follows (stage).
// Outputs: the sample, whether the line sounds, whether its volume is done.

smoothing = 1.0 - exp(-1.0 / (0.002 * ma.SR));

line(L, run, pitch, noiseOff, on, hd, rel, dmp, fol) = phaseLoop ~ (_, _, _) : (!, !, !, _, _, _)
with {
    ts = if(L == 0, toneOf0, toneOf1);
    runL = run & ((L == 0) | twoLines);
    lineKey = float(key) + keyTranspose + octave * 12.0 + if(L == 1, detune, 0.0);
    part = followAt(lineKey);
    ampFollow = ba.sAndH(on, floor(part * ampFollowOf(ofTone(ts, ampFollowP)) / 256.0));
    waveFollow = ba.sAndH(on, floor(part * waveFollowOf(ofTone(ts, waveFollowP)) / 256.0));

    pitchEnv = stage(0, ts, 0.0, runL, on, hd, rel, dmp, fol) : (_, !);
    waveEnv = stage(1, ts, waveFollow, runL, on, hd, rel, dmp, fol) : (_, !);
    ampEnv = stage(2, ts, ampFollow, runL, on, hd, rel, dmp, fol);
    ampV = ampEnv : (_, !);
    ampF = ampEnv : (!, _);

    first = firstOf(ts);
    second = secondOf(ts);
    linePitch = min(pitch + if(L == 1, detune, 0.0) + pitchEnv, 120.0)
              + if((L == 1) & (noise > 0), noiseOff, 0.0);
    frequency = min(440.0 * pow(2.0, (min(linePitch, 135.0) - 69.0) / opaque(12.0)) * multipleOf(ts), 20000.0);
    window = if(first > 5, first, if(second > 5, second, 0));
    bend = if(window > 0, max(waveEnv, 0.0551), waveEnv);
    depth = max(0.0, min(1.0, min(bend, 1.0 - frequency / 5000.0))) * 0.992;
    volume = if((ampV > 0.0) & (ampF == 0), levelOfLine(ts) * pow(2.0, 13.0 * (ampV * 0.9941 - 1.0)), 0.0);

    phaseLoop(g, p, a) = g2, p2, a2, sample, sounding, ampF
    with {
        p0 = if(on, 0.0, p);
        a0 = if(on, 0, a);
        skip = (runL == 0) | ((ampF > 0) & (g < 0.0001));
        g2 = if(skip, g, g + (volume - g) * smoothing);
        wave = if((a0 > 0) & (second > 0), second, first);
        sample = if(skip, 0.0, shape(wave, window, p0, depth) * g2);
        pa = p0 + frequency / sr;
        wraps = pa >= 1.0;
        p2 = if(skip, p0, if(wraps, pa - floor(pa), pa));
        a2 = if(skip, a0, if(wraps, 1 - a0, a0));
        sounding = skip == 0;
    };
};

//==============================================================================
// A voice (render()). The recursion carries Voice.active: a voice renders
// while it sounds, and from its note on; power off stops every voice (main()).

voice = core ~ _ : (!, _, _, _)
with {
    core(activePrev) = active, out, active, damped
    with {
        live = if(onset, 1, activePrev);
        run = (power > 0) & (live > 0);
        pitch = float(key) + glide(run) + shift;
        noiseOff = noiseOffset(run);
        fol = follows;
        l0 = line(0, run, pitch, noiseOff, onset, held, release, dampEv, fol);
        // Line 2 is computed on the frames of a tone with two lines only
        // (render(): `if (line == 1 && ! twoLines) break;`), and on those of
        // the events that begin(), stop() and start() apply to both lines;
        // its state stays as it is on the others. Between them, its outputs
        // are the last ones: what reads them reads them with twoLines.
        // (`ondemand` is a primitive of faust-rs; scripts/portable_voice.py
        // writes the voice without it, line 2 computed on every frame, for a
        // Faust compiler that does not have it.)
        l1 = (twoLines | onset | release | dampEv, run, pitch, noiseOff, onset, held, release, dampEv, fol)
           : ondemand(line(1));
        s0 = l0 : (_, !, !);
        s1 = l1 : (_, !, !);
        sounding = (l0 : (!, _, !)) | (twoLines & (l1 : (!, _, !)));
        done = (l0 : (!, !, _)) & ((twoLines == 0) | (l1 : (!, !, _)));
        active = if(power > 0, if(run, sounding, live), 0);
        // MIDI Channel, Solo and Tone Mix are for the hosts: attached so
        // that they are controls of the voice, which the hosts read.
        out = s0 + if(twoLines, if(ring > 0, s0 * s1 * 2.0, s1), 0.0)
            : attach(_, midiChannel) : attach(_, solo) : attach(_, toneMix);
        damped = active & done;
    };
};

process = voice;
