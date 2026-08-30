import { describe, expect, it } from "vitest";

import { generateGroove, GROOVE_PRESETS, remixTracks } from "./groove-tools";
import { createMidiFile } from "./midi-file";

describe("参赛节奏工具", () => {
  it("内置五套可下发的完整预设", () => {
    expect(GROOVE_PRESETS).toHaveLength(5);
    for (const preset of GROOVE_PRESETS) {
      for (const bank of [preset.pattern.a, preset.pattern.b, preset.pattern.fill]) {
        expect(bank).toHaveLength(6);
        expect(bank.every((track) => track.length === 16)).toBe(true);
        expect(bank.flat().every((value) => value >= 0 && value <= 127)).toBe(true);
      }
    }
  });

  it("从中文描述生成 BPM、风格和推进 B 段", () => {
    const result = generateGroove("112 BPM 轻快 City Pop，B 段更有推进感");
    expect(result.bpm).toBe(112);
    expect(result.explanation).toContain("City Pop");
    expect(result.pattern.b.flat().filter(Boolean).length)
      .toBeGreaterThan(result.pattern.a.flat().filter(Boolean).length);
  });

  it("Remix 保持值域并支持精简", () => {
    const source = GROOVE_PRESETS[2].pattern.a;
    const simplified = remixTracks(source, "simplify");
    expect(simplified.flat().filter(Boolean).length)
      .toBeLessThan(source.flat().filter(Boolean).length);
    expect(simplified.flat().every((value) => value >= 0 && value <= 127)).toBe(true);
  });

  it("导出标准 MIDI 头和单轨数据", () => {
    const bytes = createMidiFile(GROOVE_PRESETS[0].pattern, 112, 52);
    expect(new TextDecoder().decode(bytes.slice(0, 4))).toBe("MThd");
    expect(new TextDecoder().decode(bytes.slice(14, 18))).toBe("MTrk");
    expect(bytes.length).toBeGreaterThan(100);
  });
});
