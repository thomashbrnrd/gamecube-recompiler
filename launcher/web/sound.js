// The menu's music and sounds, original and made on the spot: no recording.
// The music is a slow round of chords; the bells above them are drawn at random, so it never quite repeats.

const beat = 60 / 72;
const chords = [
  // bass, then the pad, as MIDI notes; the bells play the pad's notes an octave or two higher
  [41, 57, 60, 64, 67], // F major 9
  [38, 57, 60, 65, 69], // D minor 7
  [43, 58, 62, 65, 69], // G minor 9
  [36, 58, 62, 64, 69], // C 13
  [45, 55, 60, 64, 67], // A minor 7
  [38, 57, 60, 64, 65], // D minor 9
  [46, 57, 62, 65, 69], // B flat major 7
  [36, 55, 58, 62, 65], // C 11
];
const pitch = note => 440 * 2 ** ((note - 69) / 12);

export function createSound(context) {
  const out = new GainNode(context, { gain: 0.9 });
  out.connect(new DynamicsCompressorNode(context, { threshold: -12, ratio: 6 })).connect(context.destination);
  const music = new GainNode(context, { gain: 0 });
  music.connect(out);

  // A room: noise that dies away
  const length = context.sampleRate * 3;
  const echo = new AudioBuffer({ length, numberOfChannels: 2, sampleRate: context.sampleRate });
  for (const channel of [0, 1]) {
    const samples = echo.getChannelData(channel);
    for (let i = 0; i < length; i++) samples[i] = (Math.random() * 2 - 1) * (1 - i / length) ** 4;
  }
  const room = new ConvolverNode(context, { buffer: echo });
  room.connect(new GainNode(context, { gain: 0.5 })).connect(music);

  /// One note: a swell over `rise` seconds, then a fall over `fall`.
  function note({ at, frequency, to = frequency, level, rise = 0.005, fall, type = 'sine', into = out }) {
    const voice = new OscillatorNode(context, { type, frequency });
    voice.frequency.exponentialRampToValueAtTime(to, at + rise + fall);
    voice.frequency.setValueAtTime(frequency, at);
    const envelope = new GainNode(context, { gain: 0 });
    envelope.gain.setValueAtTime(0, at);
    envelope.gain.linearRampToValueAtTime(level, at + rise);
    envelope.gain.setTargetAtTime(0, at + rise, fall / 4);
    voice.connect(envelope).connect(into);
    voice.start(at);
    voice.stop(at + rise + fall * 1.5);
  }

  function bell(at, midi, level) {
    for (const [multiple, part, fall] of [
      [1, 1, 2.2],
      [2, 0.25, 1.2],
      [5.4, 0.08, 0.3],
    ]) {
      for (const into of [music, room]) note({ at, frequency: pitch(midi) * multiple, level: level * part, fall, into });
    }
  }

  function playBar(bar, at) {
    const [bass, ...pad] = chords[bar % chords.length];
    note({ at, frequency: pitch(bass), level: 0.16, rise: 0.04, fall: beat * 4, into: music });
    note({ at: at + beat * 2.5, frequency: pitch(bass + 7), level: 0.08, rise: 0.04, fall: beat * 2, into: music });
    for (const midi of pad)
      for (const detune of [0.998, 1.002])
        note({ at, frequency: pitch(midi) * detune, level: 0.022, rise: beat * 1.5, fall: beat * 5, type: 'triangle', into: room });
    let last = -1;
    for (let half = 0; half < 8; half++) {
      if (Math.random() > (half % 2 ? 0.25 : 0.5)) continue;
      const pick = Math.floor(Math.random() * pad.length);
      if (pick === last) continue;
      last = pick;
      bell(at + (half * beat) / 2, pad[pick] + (Math.random() < 0.3 ? 24 : 12), 0.05 + Math.random() * 0.03);
    }
  }

  const effects = {
    move: at => note({ at, frequency: 1320, to: 1100, level: 0.25, fall: 0.09 }),
    select: at => note({ at, frequency: 880, to: 1175, level: 0.3, fall: 0.18 }),
    page: at => note({ at, frequency: 330, to: 660, level: 0.3, rise: 0.05, fall: 0.22, type: 'triangle' }),
    open: at => {
      for (const [i, midi] of [72, 77, 81].entries()) note({ at: at + i * 0.06, frequency: pitch(midi), level: 0.12, fall: 0.4 });
    },
    back: at => {
      for (const [i, midi] of [77, 72].entries()) note({ at: at + i * 0.07, frequency: pitch(midi), level: 0.1, fall: 0.25 });
    },
    play: at => {
      for (const [i, midi] of [65, 72, 77, 81, 88].entries()) note({ at: at + i * 0.09, frequency: pitch(midi), level: 0.12, fall: 0.9 });
    },
  };

  let bar = 0;
  let nextBar = 0;
  return {
    effect: name => effects[name](context.currentTime + 0.005),
    fade: (level, seconds) => music.gain.setTargetAtTime(level, context.currentTime, seconds / 4),
    /// Writes the bars that start before `time`. To call again before then.
    compose(time) {
      if (nextBar < context.currentTime) nextBar = context.currentTime + 0.1;
      for (; nextBar < time; nextBar += beat * 4) playBar(bar++, nextBar);
    },
  };
}
