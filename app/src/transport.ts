export type TransportKind = "serial" | "wifi";
export type TransportStatus = "connecting" | "connected" | "disconnected";

type MessageListener = (message: string) => void;
type StatusListener = (status: TransportStatus, reason?: string) => void;

export interface DeviceTransport {
  readonly kind: TransportKind;
  onMessage(listener: MessageListener): () => void;
  onStatus(listener: StatusListener): () => void;
  send(line: string): Promise<void>;
  disconnect(): Promise<void>;
}

const ESPRESSIF_VID = 0x303a;

export class SerialTransport implements DeviceTransport {
  readonly kind = "serial" as const;

  private readonly messageListeners = new Set<MessageListener>();
  private readonly statusListeners = new Set<StatusListener>();
  private port: SerialPort | null = null;
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private writer: WritableStreamDefaultWriter<Uint8Array> | null = null;
  private readLoopActive = false;
  private rxText = "";
  private readonly encoder = new TextEncoder();
  private readonly decoder = new TextDecoder();
  private openPromise: Promise<void> | null = null;
  private closePromise: Promise<void> | null = null;
  private userDisconnected = false;

  onMessage(listener: MessageListener) {
    this.messageListeners.add(listener);
    return () => this.messageListeners.delete(listener);
  }

  onStatus(listener: StatusListener) {
    this.statusListeners.add(listener);
    return () => this.statusListeners.delete(listener);
  }

  private emitMessage(message: string) {
    for (const listener of this.messageListeners) listener(message);
  }

  private emitStatus(status: TransportStatus, reason?: string) {
    for (const listener of this.statusListeners) listener(status, reason);
  }

  async connectExisting() {
    this.userDisconnected = false;
    if (this.readLoopActive || this.openPromise || !this.hasSerialSupport()) {
      return;
    }
    const ports = await navigator.serial.getPorts();
    for (const port of ports) {
      const info = port.getInfo();
      if (info.usbVendorId != null && info.usbVendorId !== ESPRESSIF_VID) continue;
      try {
        await this.openPort(port);
        return;
      } catch {
        /* 尝试下一个已授权串口 */
      }
    }
    this.emitStatus("disconnected", "等待设备…点击「连接」授权串口");
  }

  async requestPort() {
    if (!this.hasSerialSupport()) {
      throw new Error("当前浏览器不支持 Web Serial。请使用 Chrome / Edge，并允许串口权限。");
    }
    this.userDisconnected = false;
    const port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: ESPRESSIF_VID }],
    });
    await this.openPort(port);
  }

  private hasSerialSupport(): boolean {
    return "serial" in navigator;
  }

  private async openPort(port: SerialPort) {
    const previousOpen = this.openPromise;
    const operation = (async () => {
      if (previousOpen) {
        try {
          await previousOpen;
        } catch {
          /* 前一次失败不阻止本次连接 */
        }
      }
      if (this.port === port && (this.readLoopActive || this.writer)) return;
      await this.doOpenPort(port);
    })();

    this.openPromise = operation;
    try {
      await operation;
    } finally {
      if (this.openPromise === operation) this.openPromise = null;
    }
  }

  private async doOpenPort(port: SerialPort) {
    await this.closePort();
    this.port = port;
    try {
      await port.open({ baudRate: 115200 });
      this.writer = port.writable?.getWriter() ?? null;
      this.reader = port.readable?.getReader() ?? null;
      const reader = this.reader;
      this.readLoopActive = true;
      this.rxText = "";
      this.emitStatus("connected");
      if (reader) void this.readLoop(reader, port);
    } catch (error) {
      if (this.port === port) await this.closePort();
      throw error;
    }
  }

  private async closePort() {
    if (this.closePromise) {
      await this.closePromise;
      return;
    }
    const operation = this.doClosePort();
    this.closePromise = operation;
    try {
      await operation;
    } finally {
      if (this.closePromise === operation) this.closePromise = null;
    }
  }

  private async doClosePort() {
    this.readLoopActive = false;
    const reader = this.reader;
    const writer = this.writer;
    const port = this.port;
    this.reader = null;
    this.writer = null;
    this.port = null;
    try {
      await reader?.cancel();
    } catch {
      /* ignore */
    }
    try {
      reader?.releaseLock();
    } catch {
      /* ignore */
    }
    try {
      writer?.releaseLock();
    } catch {
      /* ignore */
    }
    try {
      await port?.close();
    } catch {
      /* ignore */
    }
  }

  private async readLoop(reader: ReadableStreamDefaultReader<Uint8Array>, port: SerialPort) {
    try {
      while (this.readLoopActive && this.reader === reader && this.port === port) {
        const { value, done } = await reader.read();
        if (done) break;
        if (this.reader !== reader || this.port !== port) break;
        if (!value) continue;
        this.rxText += this.decoder.decode(value, { stream: true });
        let nl: number;
        while ((nl = this.rxText.indexOf("\n")) >= 0) {
          const line = this.rxText.slice(0, nl).trim();
          this.rxText = this.rxText.slice(nl + 1);
          if (line) this.emitMessage(line);
        }
      }
    } catch {
      /* disconnect */
    } finally {
      if (this.reader !== reader || this.port !== port) return;
      this.readLoopActive = false;
      this.emitStatus(
        "disconnected",
        this.userDisconnected ? "未连接" : "已断开，正在重连…",
      );
      await this.closePort();
    }
  }

  async send(line: string) {
    const writer = this.writer;
    if (!writer) return;
    try {
      await writer.write(this.encoder.encode(line + "\n"));
    } catch {
      if (this.writer !== writer) return;
      this.emitStatus("disconnected", "写入失败，正在重连…");
      void this.closePort();
    }
  }

  async disconnect() {
    this.userDisconnected = true;
    try {
      await this.openPromise;
    } catch {
      /* 打开失败后仍继续清理 */
    }
    await this.closePort();
    this.emitStatus("disconnected", "未连接");
  }
}

export const DEFAULT_WIFI_WS_URL = "ws://192.168.4.1/ws";

export class WebSocketTransport implements DeviceTransport {
  readonly kind = "wifi" as const;

  private readonly messageListeners = new Set<MessageListener>();
  private readonly statusListeners = new Set<StatusListener>();
  private socket: WebSocket | null = null;
  private url = DEFAULT_WIFI_WS_URL;
  private reconnectTimer: number | null = null;
  private reconnectAttempt = 0;
  private userDisconnected = true;
  private readonly reconnectDelays = [500, 1000, 2000, 4000, 8000, 10000];
  private readonly decoder = new TextDecoder();

  onMessage(listener: MessageListener) {
    this.messageListeners.add(listener);
    return () => this.messageListeners.delete(listener);
  }

  onStatus(listener: StatusListener) {
    this.statusListeners.add(listener);
    return () => this.statusListeners.delete(listener);
  }

  private emitMessage(message: string) {
    for (const listener of this.messageListeners) listener(message);
  }

  private emitStatus(status: TransportStatus, reason?: string) {
    for (const listener of this.statusListeners) listener(status, reason);
  }

  async connect(url = DEFAULT_WIFI_WS_URL) {
    if (!/^ws:\/\//i.test(url)) {
      throw new Error("Wi-Fi 连接地址必须使用 ws://，例如 ws://192.168.4.1/ws。");
    }
    this.url = url;
    this.userDisconnected = false;
    this.reconnectAttempt = 0;
    this.clearReconnectTimer();
    await this.closeSocket();
    return this.openSocket(true);
  }

  private openSocket(initial: boolean): Promise<void> {
    if (this.userDisconnected) return Promise.resolve();
    const socket = new WebSocket(this.url);
    socket.binaryType = "arraybuffer";
    this.socket = socket;
    this.emitStatus("connecting");

    return new Promise<void>((resolve, reject) => {
      let settled = false;
      socket.onopen = () => {
        if (this.socket !== socket) return;
        this.reconnectAttempt = 0;
        this.emitStatus("connected");
        if (!settled) {
          settled = true;
          resolve();
        }
      };
      socket.onmessage = (event) => {
        if (this.socket !== socket) return;
        if (typeof event.data === "string") {
          this.emitMessage(event.data);
        } else if (event.data instanceof ArrayBuffer) {
          this.emitMessage(this.decoder.decode(new Uint8Array(event.data)));
        }
      };
      socket.onerror = () => {
        if (initial && !settled) {
          settled = true;
          reject(new Error("Wi-Fi WebSocket 连接失败，请确认已连接 EasyInput 热点。"));
        }
      };
      socket.onclose = () => {
        if (this.socket !== socket) return;
        this.socket = null;
        if (!settled) {
          settled = true;
          reject(new Error("Wi-Fi WebSocket 已关闭。"));
        }
        this.emitStatus(
          "disconnected",
          this.userDisconnected ? "未连接" : "已断开，正在重连…",
        );
        if (!this.userDisconnected) this.scheduleReconnect();
      };
    });
  }

  private scheduleReconnect() {
    if (this.reconnectTimer != null || this.userDisconnected) return;
    const base =
      this.reconnectDelays[Math.min(this.reconnectAttempt, this.reconnectDelays.length - 1)];
    this.reconnectAttempt += 1;
    const jitter = Math.round(Math.random() * Math.min(250, base * 0.2));
    this.reconnectTimer = window.setTimeout(() => {
      this.reconnectTimer = null;
      void this.openSocket(false).catch(() => undefined);
    }, base + jitter);
  }

  private clearReconnectTimer() {
    if (this.reconnectTimer == null) return;
    window.clearTimeout(this.reconnectTimer);
    this.reconnectTimer = null;
  }

  private async closeSocket() {
    const socket = this.socket;
    this.socket = null;
    if (!socket) return;
    try {
      socket.close();
    } catch {
      /* ignore */
    }
  }

  async send(line: string) {
    if (this.socket?.readyState === WebSocket.OPEN) this.socket.send(line);
  }

  async disconnect() {
    this.userDisconnected = true;
    this.clearReconnectTimer();
    await this.closeSocket();
    this.emitStatus("disconnected", "未连接");
  }
}
