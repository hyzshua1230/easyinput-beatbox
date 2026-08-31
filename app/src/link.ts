import {
  applyLocalBpmDraft,
  applyLocalBrightnessDraft,
  applyLocalPattern,
  applyLocalVolumeDraft,
  clearBpmDraft,
  clearBrightnessDraft,
  clearVolumeDraft,
  createInitialState,
  markConnecting,
  markDisconnected,
  markSavePending,
  reduceHostLine,
  type DeviceState,
} from "./device-store";
import { bankHex, type PatternBanks } from "./pattern";
import { clampBpm, clampBrightness, clampSwing, clampVolume } from "./protocol";
import {
  DEFAULT_WIFI_WS_URL,
  SerialTransport,
  WebSocketTransport,
  type DeviceTransport,
  type TransportStatus,
} from "./transport";

export type { DeviceState as BeatboxState };

type Listener = (state: DeviceState) => void;

export class BeatboxLink {
  private listeners = new Set<Listener>();
  private state: DeviceState = createInitialState();
  private readonly serial = new SerialTransport();
  private readonly wifi = new WebSocketTransport();
  private activeTransport: DeviceTransport | null = null;
  private reconnectTimer: number | null = null;
  private userDisconnected = false;
  private staleTimer: number | null = null;
  private commitTimer: number | null = null;
  private pendingCommitBank: 0 | 1 | 2 | null = null;

  constructor() {
    this.bindTransport(this.serial);
    this.bindTransport(this.wifi);
  }

  getState() {
    return this.state;
  }

  subscribe(fn: Listener) {
    this.listeners.add(fn);
    fn(this.state);
    return () => this.listeners.delete(fn);
  }

  private setState(next: DeviceState) {
    this.state = next;
    for (const fn of this.listeners) fn(this.state);
  }

  private patch(reducer: (s: DeviceState) => DeviceState) {
    this.setState(reducer(this.state));
  }

  async connect() {
    if (!("serial" in navigator)) {
      throw new Error("当前浏览器不支持 Web Serial。请使用 Chrome / Edge，并允许串口权限。");
    }
    this.userDisconnected = false;
    await this.activateTransport(this.serial);
    this.scheduleAutoReconnect();
    await this.serial.connectExisting();
  }

  async requestPort() {
    if (!("serial" in navigator)) {
      throw new Error("当前浏览器不支持 Web Serial。");
    }
    this.userDisconnected = false;
    await this.activateTransport(this.serial);
    this.scheduleAutoReconnect();
    await this.serial.requestPort();
  }

  async connectWifi(url = DEFAULT_WIFI_WS_URL) {
    this.userDisconnected = false;
    await this.activateTransport(this.wifi);
    await this.wifi.connect(url);
  }

  async disconnect() {
    this.userDisconnected = true;
    await this.activeTransport?.disconnect();
    this.activeTransport = null;
    this.patch((s) => markDisconnected(s, "未连接"));
  }

  private scheduleAutoReconnect() {
    if (this.reconnectTimer != null) return;
    this.reconnectTimer = window.setInterval(() => {
      if (
        this.activeTransport === this.serial &&
        !this.state.connected &&
        !this.userDisconnected
      ) {
        void this.serial.connectExisting();
      }
    }, 1500);
  }

  private async activateTransport(transport: DeviceTransport) {
    if (this.activeTransport === transport) return;
    const previous = this.activeTransport;
    this.activeTransport = transport;
    await previous?.disconnect();
  }

  private armStaleWatch() {
    if (this.staleTimer != null) window.clearInterval(this.staleTimer);
    this.staleTimer = window.setInterval(() => {
      if (!this.state.connected) return;
      if (Date.now() - this.state.updatedAt > 4000 && this.state.sync === "synced") {
        this.patch((s) => ({ ...s, sync: "stale", updatedAt: Date.now() }));
      }
    }, 1000);
  }

  private bindTransport(transport: DeviceTransport) {
    transport.onMessage((message) => {
      if (this.activeTransport !== transport) return;
      this.patch((s) => reduceHostLine(s, message, transport.kind));
    });
    transport.onStatus((status, reason) => this.onTransportStatus(transport, status, reason));
  }

  private onTransportStatus(
    transport: DeviceTransport,
    status: TransportStatus,
    reason?: string,
  ) {
    if (this.activeTransport !== transport) return;
    if (status === "connected" || status === "connecting") {
      this.patch((s) => markConnecting(s, transport.kind));
      this.armStaleWatch();
      if (status === "connected") void this.writeLine('{"t":"ping"}');
    } else {
      this.patch((s) => markDisconnected(s, reason ?? "未连接"));
    }
  }

  private async writeLine(line: string) {
    await this.activeTransport?.send(line);
  }

  sendStart() {
    void this.writeLine('{"t":"start"}');
  }

  sendContinue() {
    void this.writeLine('{"t":"continue"}');
  }

  sendStop() {
    void this.writeLine('{"t":"stop"}');
  }

  sendBpm(bpm: number) {
    const v = clampBpm(bpm);
    this.patch((s) => applyLocalBpmDraft(s, v));
    void this.writeLine(`{"t":"bpm","v":${v}}`);
    window.setTimeout(() => this.patch((s) => clearBpmDraft(s)), 400);
  }

  sendSwing(swing: number) {
    const v = clampSwing(swing);
    this.patch((s) => ({ ...s, swing: v, updatedAt: Date.now() }));
    void this.writeLine(`{"t":"swing","v":${v}}`);
  }

  sendVariation(varIndex: number) {
    const v = varIndex ? 1 : 0;
    this.patch((s) => ({ ...s, variation: v, updatedAt: Date.now() }));
    void this.writeLine(`{"t":"variation","v":${v}}`);
  }

  sendFill(held: boolean) {
    this.patch((s) => ({ ...s, fill: held, updatedAt: Date.now() }));
    void this.writeLine(`{"t":"fill","v":${held ? 1 : 0}}`);
  }

  /** Arm host overdub on device: locks S7 / S8 / encoder transport. */
  sendRecord(armed: boolean) {
    void this.writeLine(`{"t":"record","v":${armed ? 1 : 0}}`);
  }

  sendNote(note: number, velocity = 127) {
    const n = note & 0x7f;
    const v = Math.max(1, velocity & 0x7f);
    this.patch((s) => ({ ...s, lastPadNote: n, updatedAt: Date.now() }));
    void this.writeLine(`{"t":"note","n":${n},"v":${v}}`);
  }

  sendClick(enabled: boolean) {
    this.patch((s) => ({ ...s, click: enabled, updatedAt: Date.now() }));
    void this.writeLine(`{"t":"click","v":${enabled ? 1 : 0}}`);
  }

  sendMode(drumMode: boolean) {
    this.patch((s) => ({ ...s, drumMode, updatedAt: Date.now() }));
    void this.writeLine(`{"t":"mode","v":${drumMode ? 1 : 0}}`);
  }

  sendVolume(volume: number) {
    const v = clampVolume(volume);
    this.patch((s) => applyLocalVolumeDraft(s, v));
    void this.writeLine(`{"t":"volume","v":${v}}`);
    window.setTimeout(() => this.patch((s) => clearVolumeDraft(s)), 400);
  }

  sendBrightness(brightness: number) {
    const v = clampBrightness(brightness);
    this.patch((s) => applyLocalBrightnessDraft(s, v));
    void this.writeLine(`{"t":"brightness","v":${v}}`);
    window.setTimeout(() => this.patch((s) => clearBrightnessDraft(s)), 400);
  }

  requestPattern() {
    void this.writeLine('{"t":"pattern_get"}');
  }

  /** Update local draft and push to device shortly after. */
  setLocalPattern(pattern: PatternBanks, bank: 0 | 1 | 2 = 0) {
    this.patch((s) => applyLocalPattern(s, pattern));
    this.pendingCommitBank = bank;
    if (this.commitTimer != null) window.clearTimeout(this.commitTimer);
    this.commitTimer = window.setTimeout(() => {
      this.commitTimer = null;
      const target = this.pendingCommitBank ?? 0;
      this.pendingCommitBank = null;
      this.commitPatternBank(target);
    }, 180);
  }

  /** Replace all banks locally and push A/B/Fill to the device. */
  setLocalPatternAll(pattern: PatternBanks) {
    this.patch((s) => applyLocalPattern(s, pattern));
    if (this.commitTimer != null) window.clearTimeout(this.commitTimer);
    this.pendingCommitBank = null;
    this.commitTimer = window.setTimeout(() => {
      this.commitTimer = null;
      this.commitPatternBank(0);
      this.commitPatternBank(1);
      this.commitPatternBank(2);
    }, 180);
  }

  commitPatternBank(bank: 0 | 1 | 2) {
    const s = this.state;
    if (!s.connected) return;
    const hex = bankHex(s.pattern, bank);
    void this.writeLine(
      `{"t":"pattern_set","bank":${bank},"rev":${s.revision},"p":"${hex}"}`,
    );
  }

  sendSave() {
    this.patch((s) => markSavePending(s));
    if (this.commitTimer != null) {
      window.setTimeout(() => void this.writeLine('{"t":"save"}'), 320);
      return;
    }
    void this.writeLine('{"t":"save"}');
  }
}
