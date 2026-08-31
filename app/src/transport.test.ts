import { afterEach, describe, expect, it, vi } from "vitest";

import { WebSocketTransport } from "./transport";

class TestWebSocket {
  static readonly OPEN = 1;
  static readonly CONNECTING = 0;
  static readonly CLOSED = 3;
  static instances: TestWebSocket[] = [];

  readonly url: string;
  readyState = TestWebSocket.CONNECTING;
  binaryType = "";
  sent: string[] = [];
  onopen: (() => void) | null = null;
  onmessage: ((event: { data: unknown }) => void) | null = null;
  onerror: (() => void) | null = null;
  onclose: (() => void) | null = null;

  constructor(url: string) {
    this.url = url;
    TestWebSocket.instances.push(this);
  }

  open() {
    this.readyState = TestWebSocket.OPEN;
    this.onopen?.();
  }

  receive(data: unknown) {
    this.onmessage?.({ data });
  }

  send(data: string) {
    this.sent.push(data);
  }

  close() {
    this.readyState = TestWebSocket.CLOSED;
    this.onclose?.();
  }

  closeFromPeer() {
    this.readyState = TestWebSocket.CLOSED;
    this.onclose?.();
  }
}

afterEach(() => {
  TestWebSocket.instances = [];
  vi.unstubAllGlobals();
});

describe("WebSocketTransport", () => {
  it("以完整文本帧收发，并在断线后按退避计划重连", async () => {
    const timers: Array<{ delay: number; run: () => void }> = [];
    vi.stubGlobal("WebSocket", TestWebSocket as unknown as typeof WebSocket);
    vi.stubGlobal("window", {
      setTimeout: vi.fn((run: () => void, delay: number) => {
        timers.push({ delay, run });
        return timers.length;
      }),
      clearTimeout: vi.fn(),
    });

    const transport = new WebSocketTransport();
    const messages: string[] = [];
    const statuses: string[] = [];
    transport.onMessage((message) => messages.push(message));
    transport.onStatus((status) => statuses.push(status));

    const connected = transport.connect("ws://192.168.4.1/ws");
    await Promise.resolve();
    const first = TestWebSocket.instances[0];
    expect(first.url).toBe("ws://192.168.4.1/ws");
    first.open();
    await connected;
    expect(statuses).toEqual(["connecting", "connected"]);

    first.receive('{"t":"hello","v":2}');
    expect(messages).toEqual(['{"t":"hello","v":2}']);
    await transport.send('{"t":"ping"}');
    expect(first.sent).toEqual(['{"t":"ping"}']);

    first.closeFromPeer();
    expect(timers[0].delay).toBeGreaterThanOrEqual(500);
    expect(timers[0].delay).toBeLessThanOrEqual(600);
    timers[0].run();
    const second = TestWebSocket.instances[1];
    second.open();
    expect(statuses).toContain("disconnected");
    expect(statuses.at(-1)).toBe("connected");

    await transport.disconnect();
    expect(statuses.at(-1)).toBe("disconnected");
  });
});
