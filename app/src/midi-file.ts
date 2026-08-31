import type { PatternBanks } from "./pattern";
import { TRACK_NOTES, TICKS_PER_16TH } from "./protocol";

function u32(value: number): number[] {
  return [(value >>> 24) & 0xff, (value >>> 16) & 0xff, (value >>> 8) & 0xff, value & 0xff];
}

function u16(value: number): number[] {
  return [(value >>> 8) & 0xff, value & 0xff];
}

function variableLength(value: number): number[] {
  let buffer = value & 0x7f;
  const bytes: number[] = [];
  while ((value >>= 7)) {
    buffer <<= 8;
    buffer |= (value & 0x7f) | 0x80;
  }
  while (true) {
    bytes.push(buffer & 0xff);
    if (buffer & 0x80) buffer >>= 8;
    else break;
  }
  return bytes;
}

type MidiEvent = { tick: number; order: number; bytes: number[] };

export function createMidiFile(pattern: PatternBanks, bpm: number, swing: number): Uint8Array {
  const division = 96;
  const bars = [pattern.a, pattern.a, pattern.b, pattern.b, pattern.fill];
  const events: MidiEvent[] = [];
  const tempo = Math.round(60000000 / Math.max(60, Math.min(240, bpm)));
  events.push({
    tick: 0,
    order: 0,
    bytes: [0xff, 0x51, 0x03, (tempo >> 16) & 0xff, (tempo >> 8) & 0xff, tempo & 0xff],
  });
  events.push({ tick: 0, order: 1, bytes: [0xff, 0x03, 0x11, ...new TextEncoder().encode("EasyInput Beatbox")] });

  const swingDelay = Math.round(((Math.max(50, Math.min(75, swing)) - 50) / 25) * 12);
  bars.forEach((tracks, bar) => {
    tracks.forEach((steps, track) => {
      steps.forEach((velocity, step) => {
        if (!velocity) return;
        const tick =
          bar * division * 4 +
          step * TICKS_PER_16TH +
          (step % 2 === 1 ? swingDelay : 0);
        const note = TRACK_NOTES[track] ?? 36;
        events.push({ tick, order: 2, bytes: [0x99, note & 0x7f, velocity & 0x7f] });
        events.push({ tick: tick + 12, order: 1, bytes: [0x89, note & 0x7f, 0] });
      });
    });
  });
  events.sort((a, b) => a.tick - b.tick || a.order - b.order);

  const trackData: number[] = [];
  let previousTick = 0;
  for (const event of events) {
    trackData.push(...variableLength(event.tick - previousTick), ...event.bytes);
    previousTick = event.tick;
  }
  trackData.push(0x00, 0xff, 0x2f, 0x00);

  return new Uint8Array([
    0x4d, 0x54, 0x68, 0x64, ...u32(6), ...u16(0), ...u16(1), ...u16(division),
    0x4d, 0x54, 0x72, 0x6b, ...u32(trackData.length), ...trackData,
  ]);
}

export function downloadMidiFile(filename: string, bytes: Uint8Array) {
  const data = new ArrayBuffer(bytes.byteLength);
  new Uint8Array(data).set(bytes);
  const blob = new Blob([data], { type: "audio/midi" });
  const url = URL.createObjectURL(blob);
  const anchor = document.createElement("a");
  anchor.href = url;
  anchor.download = filename;
  anchor.click();
  URL.revokeObjectURL(url);
}
