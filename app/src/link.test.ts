import { afterEach, describe, expect, it, vi } from "vitest";

import { BeatboxLink } from "./link";

class TestSerialPort {
  readonly readable = new ReadableStream<Uint8Array>();
  readonly writable = new WritableStream<Uint8Array>();
  openCalls = 0;
  closeCalls = 0;
  private opening = false;
  private opened = false;
  private releaseOpen: (() => void) | null = null;
  private resolveOpenStarted: () => void = () => {};
  private readonly openStarted = new Promise<void>((resolve) => {
    this.resolveOpenStarted = resolve;
  });

  getInfo() {
    return { usbVendorId: 0x303a };
  }

  async open() {
    this.openCalls += 1;
    if (this.opening || this.opened) throw new Error("串口被重复打开");
    this.opening = true;
    this.resolveOpenStarted();
    await new Promise<void>((resolve) => {
      this.releaseOpen = resolve;
    });
    this.opening = false;
    this.opened = true;
  }

  async close() {
    this.closeCalls += 1;
    this.opened = false;
  }

  waitUntilOpenStarts() {
    return this.openStarted;
  }

  finishOpening() {
    this.releaseOpen?.();
  }
}

afterEach(() => {
  vi.unstubAllGlobals();
});

describe("BeatboxLink 串口连接", () => {
  it("自动重连和手动连接同时发生时只打开一次同一串口", async () => {
    const port = new TestSerialPort();
    vi.stubGlobal("window", {
      setInterval: vi.fn(() => 1),
      clearInterval: vi.fn(),
      setTimeout: vi.fn(() => 1),
      clearTimeout: vi.fn(),
    });
    vi.stubGlobal("navigator", {
      serial: {
        getPorts: vi.fn(async () => [port as unknown as SerialPort]),
        requestPort: vi.fn(async () => port as unknown as SerialPort),
      },
    });

    const link = new BeatboxLink();
    const autoConnect = link.connect();
    await port.waitUntilOpenStarts();
    const manualConnect = link.requestPort();
    port.finishOpening();

    await Promise.all([autoConnect, manualConnect]);
    expect(port.openCalls).toBe(1);

    await link.disconnect();
    expect(port.closeCalls).toBe(1);
  });
});
