import { cloneBanks, cloneTracks, createEmptyBanks, type PatternBanks } from "./pattern";
import { STEPS, TRACKS } from "./protocol";

export type GroovePreset = {
  id: string;
  name: string;
  description: string;
  bpm: number;
  swing: number;
  pattern: PatternBanks;
};

export type RemixMode = "humanize" | "energy" | "simplify";

function blankTracks(): number[][] {
  return Array.from({ length: TRACKS }, () => Array(STEPS).fill(0));
}

function put(tracks: number[][], track: number, steps: number[], velocity: number) {
  for (const step of steps) tracks[track][step & 0x0f] = velocity;
}

function makePreset(
  id: string,
  name: string,
  description: string,
  bpm: number,
  swing: number,
  build: (a: number[][], b: number[][], fill: number[][]) => void,
): GroovePreset {
  const pattern = createEmptyBanks(1);
  build(pattern.a, pattern.b, pattern.fill);
  return { id, name, description, bpm, swing, pattern };
}

export const GROOVE_PRESETS: GroovePreset[] = [
  makePreset("pop", "流行 Pop", "稳定四拍，适合现场演示", 112, 52, (a, b, fill) => {
    put(a, 0, [0, 4, 8, 12], 116);
    put(a, 1, [4, 12], 120);
    put(a, 2, [0, 2, 4, 6, 8, 10, 12, 14], 58);
    put(b, 0, [0, 3, 8, 10, 12], 118);
    put(b, 1, [4, 12], 122);
    put(b, 2, [0, 2, 4, 6, 8, 10, 12, 14], 62);
    put(b, 4, [7, 15], 88);
    put(fill, 1, [8, 10, 12, 13, 14, 15], 110);
    put(fill, 2, [0, 2, 4, 6], 48);
  }),
  makePreset("hiphop", "Hip-Hop", "松弛后拍与幽灵鼓点", 92, 62, (a, b, fill) => {
    put(a, 0, [0, 7, 10], 122);
    put(a, 1, [4, 12], 118);
    put(a, 1, [11], 42);
    put(a, 2, [0, 2, 4, 6, 8, 10, 12, 14], 46);
    put(b, 0, [0, 6, 10, 14], 122);
    put(b, 1, [4, 12], 120);
    put(b, 5, [3, 11], 58);
    put(b, 2, [0, 2, 4, 6, 8, 10, 12, 14], 50);
    put(fill, 1, [8, 11, 12, 14, 15], 104);
    put(fill, 5, [10, 13], 75);
  }),
  makePreset("edm", "EDM", "四踩推进与开放踩镲", 128, 50, (a, b, fill) => {
    put(a, 0, [0, 4, 8, 12], 127);
    put(a, 1, [4, 12], 118);
    put(a, 2, [0, 2, 4, 6, 8, 10, 12, 14], 60);
    put(a, 3, [2, 6, 10, 14], 88);
    put(b, 0, [0, 4, 8, 12], 127);
    put(b, 1, [4, 12], 122);
    put(b, 2, [0, 2, 4, 6, 8, 10, 12, 14], 68);
    put(b, 3, [2, 6, 10, 14], 98);
    put(b, 4, [15], 105);
    put(fill, 1, [8, 10, 12, 13, 14, 15], 118);
    put(fill, 4, [7, 15], 110);
  }),
  makePreset("citypop", "City Pop", "轻快切分与细腻踩镲", 110, 56, (a, b, fill) => {
    put(a, 0, [0, 3, 8, 11], 116);
    put(a, 1, [4, 12], 118);
    put(a, 2, [0, 2, 4, 6, 8, 10, 12, 14], 52);
    put(a, 4, [7, 15], 72);
    put(b, 0, [0, 3, 6, 8, 11, 14], 112);
    put(b, 1, [4, 12], 120);
    put(b, 2, [0, 2, 4, 6, 8, 10, 12, 14], 58);
    put(b, 3, [14], 78);
    put(fill, 1, [8, 10, 12, 14, 15], 106);
    put(fill, 5, [9, 13], 82);
  }),
  makePreset("rock", "Rock", "强拍军鼓与开放踩镲", 120, 50, (a, b, fill) => {
    put(a, 0, [0, 6, 8, 14], 124);
    put(a, 1, [4, 12], 127);
    put(a, 2, [0, 2, 4, 6, 8, 10, 12, 14], 72);
    put(b, 0, [0, 3, 6, 8, 11, 14], 124);
    put(b, 1, [4, 12], 127);
    put(b, 3, [2, 6, 10, 14], 85);
    put(fill, 1, [8, 10, 12, 13, 14, 15], 122);
    put(fill, 4, [7, 15], 110);
  }),
];

function seededDelta(track: number, step: number): number {
  const value = ((track + 3) * 37 + (step + 5) * 19) % 9;
  return value - 4;
}

export function remixTracks(tracks: number[][], mode: RemixMode): number[][] {
  const next = cloneTracks(tracks);
  for (let track = 0; track < TRACKS; track++) {
    for (let step = 0; step < STEPS; step++) {
      const value = next[track][step];
      if (!value) continue;
      if (mode === "humanize") {
        next[track][step] = Math.max(25, Math.min(127, value + seededDelta(track, step) * 3));
      } else if (mode === "energy") {
        next[track][step] = Math.min(127, value + 12);
      } else if (step % 4 !== 0 && track !== 1) {
        next[track][step] = 0;
      }
    }
  }
  if (mode === "energy") {
    put(next, 0, [0, 6, 8, 14], 122);
    put(next, 2, [2, 6, 10, 14], 72);
    put(next, 4, [15], 100);
  }
  return next;
}

export function generateGroove(prompt: string): {
  name: string;
  explanation: string;
  bpm: number;
  swing: number;
  pattern: PatternBanks;
} {
  const normalized = prompt.trim().toLowerCase();
  let preset = GROOVE_PRESETS[0];
  if (/hip|嘻哈|lo.?fi/.test(normalized)) preset = GROOVE_PRESETS[1];
  else if (/edm|电子|dance|舞曲/.test(normalized)) preset = GROOVE_PRESETS[2];
  else if (/city|城市|日系|funk/.test(normalized)) preset = GROOVE_PRESETS[3];
  else if (/rock|摇滚/.test(normalized)) preset = GROOVE_PRESETS[4];

  const pattern = cloneBanks(preset.pattern);
  const bpmMatch = normalized.match(/(?:bpm\s*)?(\d{2,3})/);
  const requestedBpm = bpmMatch ? Number(bpmMatch[1]) : preset.bpm;
  const bpm = Math.max(60, Math.min(240, requestedBpm));
  let swing = preset.swing;

  const choices: string[] = [`以「${preset.name}」为骨架`];
  if (/松|摇摆|swing|groove/.test(normalized)) {
    swing = Math.max(swing, 62);
    choices.push("加强反拍摇摆");
  }
  if (/简洁|不要太密|稀疏|minimal/.test(normalized)) {
    pattern.a = remixTracks(pattern.a, "simplify");
    pattern.b = remixTracks(pattern.b, "simplify");
    choices.push("降低节奏密度");
  }
  if (/有力|推进|能量|强|power/.test(normalized)) {
    pattern.b = remixTracks(pattern.b, "energy");
    choices.push("让 B 段更有推进感");
  }
  if (/自然|human|真人/.test(normalized)) {
    pattern.a = remixTracks(pattern.a, "humanize");
    pattern.b = remixTracks(pattern.b, "humanize");
    choices.push("加入可重复的力度微差");
  }
  if (/少.*踩镲|不要.*踩镲/.test(normalized)) {
    pattern.a[2] = pattern.a[2].map((v, i) => (i % 4 === 0 ? v : 0));
    pattern.b[2] = pattern.b[2].map((v, i) => (i % 4 === 0 ? v : 0));
    choices.push("减少踩镲");
  }

  return {
    name: prompt.trim() || preset.name,
    explanation: `${choices.join("，")}；生成 A、B 与 Fill，可继续编辑力度。`,
    bpm,
    swing,
    pattern,
  };
}
