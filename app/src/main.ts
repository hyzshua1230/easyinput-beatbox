import {
  createIcons,
  Download,
  Eraser,
  Pause,
  Play,
  Trash2,
  Upload,
  Volume2,
  VolumeX,
} from "lucide";
import "./styles.css";
import { DRUM_ICONS, type DrumIconId } from "./drum-icons";
import {
  generateGroove,
  GROOVE_PRESETS,
  remixTracks,
  type RemixMode,
} from "./groove-tools";
import { BeatboxLink } from "./link";
import { createMidiFile, downloadMidiFile } from "./midi-file";
import {
  clearPattern,
  clearTrack,
  overdubStep,
  setStepVelocity,
  toggleStep,
  type PatternBanks,
} from "./pattern";
import {
  downloadTextFile,
  exportPatternFile,
  parsePatternFile,
  patternFileToJson,
} from "./pattern-io";
import {
  NOTE_CHH,
  NOTE_CLAP,
  NOTE_KICK,
  NOTE_OHH,
  NOTE_RIM,
  NOTE_SNARE,
  TRACK_LABELS,
  TRACK_NOTES,
} from "./protocol";

/**
 * Physical 4×2 matrix (S1–S4 top, S5–S8 bottom).
 * Order follows common finger-drumming / MPC practice:
 * foundation Kick+Snare on the bottom row; hats & perc above.
 */
const HW_PADS: {
  key: number;
  label: string;
  role: "drum" | "abfill" | "play";
  note: number | null;
  icon: DrumIconId;
}[] = [
  { key: 0, label: "CHH", role: "drum", note: NOTE_CHH, icon: "chh" },
  { key: 1, label: "OHH", role: "drum", note: NOTE_OHH, icon: "ohh" },
  { key: 2, label: "CLAP", role: "drum", note: NOTE_CLAP, icon: "clap" },
  { key: 3, label: "RIM", role: "drum", note: NOTE_RIM, icon: "rim" },
  { key: 4, label: "KICK", role: "drum", note: NOTE_KICK, icon: "kick" },
  { key: 5, label: "SNARE", role: "drum", note: NOTE_SNARE, icon: "snare" },
  { key: 6, label: "A/B FILL", role: "abfill", note: null, icon: "abfill" },
  { key: 7, label: "PLAY", role: "play", note: null, icon: "play" },
];

const link = new BeatboxLink();
const root = document.querySelector<HTMLDivElement>("#app")!;

root.innerHTML = `
  <header class="top">
    <div class="titlebar-spacer" aria-hidden="true"></div>
    <div class="top-bar">
      <div class="identity">
        <h1 class="brand">Beatbox</h1>
        <span class="eyebrow">EasyInput · Performance</span>
      </div>
      <div class="top-actions">
        <button class="mode-button" id="btnPerformance" type="button">演出模式</button>
        <div class="device-telemetry" id="deviceTelemetry" hidden>
          <span id="batteryStatus">电池 —</span>
          <span id="uptimeStatus">运行 —</span>
        </div>
        <div class="wifi-connect">
          <input class="wifi-url" id="wifiUrl" type="text" value="ws://192.168.4.1/ws"
                 aria-label="Wi-Fi WebSocket 地址" spellcheck="false" />
          <button class="connect-button wifi-button" id="btnWifi" type="button">Wi-Fi 连接</button>
        </div>
        <button class="connect-button" id="btnConnect" type="button" aria-label="连接设备">
          <span class="dot" id="connDot"></span>
          <span id="connLabel">USB 连接</span>
        </button>
      </div>
    </div>
  </header>

  <main class="workspace">
    <section class="panel metro">
      <div class="panel-head">
        <div>
          <span class="section-index">01</span>
          <h2>Metronome</h2>
        </div>
        <label class="toggle" title="启用节拍器">
          <input id="metroEnable" type="checkbox" checked disabled />
          <span class="toggle-ui" aria-hidden="true">
            <span class="toggle-rail">
              <span class="toggle-knob"></span>
            </span>
            <span class="toggle-text">
              <span class="toggle-label">节拍器</span>
              <span class="toggle-state" id="metroState">开</span>
            </span>
          </span>
        </label>
      </div>

      <div class="transport-row">
        <div class="bpm-lockup">
          <div class="bpm" id="bpm">120</div>
          <div class="bpm-unit">BPM</div>
        </div>
        <button class="transport-button" id="btnTransport" type="button" disabled
                aria-label="播放" title="播放">
          <i data-lucide="play"></i>
        </button>
      </div>

      <div class="beat-section under-bpm">
        <div class="beat-header">
          <span>Measure</span>
          <span id="beatLabel">— / 4</span>
        </div>
        <div class="beat-slices" id="beats" aria-label="四拍节拍指示器">
          <span class="beat-slice accent" data-beat="0"></span>
          <span class="beat-slice" data-beat="1"></span>
          <span class="beat-slice" data-beat="2"></span>
          <span class="beat-slice" data-beat="3"></span>
        </div>
      </div>

      <div class="tempo-control">
        <div class="tempo-labels">
          <span>Tempo</span>
          <span id="tempoValue">120 BPM</span>
        </div>
        <div class="slider-row">
          <span>60</span>
          <input id="tempoSlider" type="range" min="60" max="240" step="1" value="120"
                 aria-label="调整 BPM" disabled />
          <span>240</span>
        </div>
      </div>

      <div class="tempo-control">
        <div class="tempo-labels">
          <span>节奏摇摆</span>
          <span id="swingValue">均匀</span>
        </div>
        <div class="slider-row">
          <span>均匀</span>
          <input id="swingSlider" type="range" min="50" max="75" step="1" value="50"
                 aria-label="节奏摇摆：提高后反拍更靠后" disabled />
          <span>强摆</span>
        </div>
      </div>

      <div class="tempo-control">
        <div class="tempo-labels">
          <span>总音量</span>
          <span id="volumeValue">100</span>
        </div>
        <div class="slider-row volume-row">
          <i data-lucide="volume-x" class="slider-icon" aria-hidden="true"></i>
          <input id="volumeSlider" type="range" min="0" max="127" step="1" value="100"
                 aria-label="总音量" disabled />
          <i data-lucide="volume-2" class="slider-icon" aria-hidden="true"></i>
        </div>
      </div>

      <div class="tempo-control" id="brightnessControl" hidden>
        <div class="tempo-labels">
          <span>灯光亮度</span>
          <span id="brightnessValue">100%</span>
        </div>
        <div class="slider-row">
          <span>0</span>
          <input id="brightnessSlider" type="range" min="0" max="100" step="1" value="100"
                 aria-label="灯光亮度" disabled />
          <span>100</span>
        </div>
      </div>

      <div class="error" id="err" hidden></div>
    </section>

    <section class="panel drum">
      <div class="panel-head">
        <div>
          <span class="section-index">02</span>
          <h2>Drum Machine</h2>
        </div>
        <label class="toggle" title="启用鼓机">
          <input id="drumEnable" type="checkbox" disabled />
          <span class="toggle-ui" aria-hidden="true">
            <span class="toggle-rail">
              <span class="toggle-knob"></span>
            </span>
            <span class="toggle-text">
              <span class="toggle-label">鼓机</span>
              <span class="toggle-state" id="drumState">关</span>
            </span>
          </span>
        </label>
      </div>

      <div class="drum-toolbar">
        <div class="seg" role="group" aria-label="Pattern bank">
          <button type="button" class="seg-btn active" id="btnBankA"
                  title="切换到 Pattern A">A</button>
          <button type="button" class="seg-btn" id="btnBankB"
                  title="切换到 Pattern B">B</button>
          <button type="button" class="seg-btn" id="btnBankFill"
                  title="编辑加花谱；按住试听">加花</button>
        </div>
        <button type="button" class="rec-btn" id="btnRec" disabled
                title="叠录到当前 A / B Pattern">
          <span class="rec-dot" aria-hidden="true"></span>
          <span>REC</span>
        </button>
        <p class="pattern-status" id="patternStatus">PATTERN A</p>
      </div>

      <div class="creator-tools">
        <div class="tool-card preset-card">
          <div class="tool-card-head">
            <span>作品预设</span>
            <small>加载后可继续编辑</small>
          </div>
          <div class="tool-row">
            <select id="presetSelect" aria-label="节奏预设"></select>
            <button type="button" class="tool-btn" id="btnLoadPreset">加载</button>
            <button type="button" class="tool-btn primary" id="btnSaveDevice" disabled>保存到设备</button>
          </div>
          <p class="tool-hint" id="presetHint">选择一套节奏作为作品起点。</p>
        </div>

        <div class="tool-card ai-card">
          <div class="tool-card-head">
            <span>智能节奏助手</span>
            <small>离线规则引擎 · 无需网络</small>
          </div>
          <div class="ai-compose">
            <input id="aiPrompt" type="text"
                   placeholder="例如：112 BPM 轻快 City Pop，B 段更有推进感" />
            <button type="button" class="tool-btn primary" id="btnGenerate">生成 A/B/Fill</button>
          </div>
          <p class="tool-hint" id="aiResult">输入风格、速度、密度或情绪。</p>
        </div>

        <div class="tool-card remix-card">
          <div class="tool-card-head">
            <span>一键 Remix</span>
            <small>作用于当前 A/B/Fill</small>
          </div>
          <div class="tool-row">
            <button type="button" class="tool-btn remix-btn" data-remix="humanize">Humanize</button>
            <button type="button" class="tool-btn remix-btn" data-remix="energy">提升能量</button>
            <button type="button" class="tool-btn remix-btn" data-remix="simplify">精简</button>
            <button type="button" class="tool-btn" id="btnMidiExport">导出 MIDI</button>
          </div>
        </div>
      </div>

      <div class="pads-matrix" id="pads" aria-label="4×2 实体键位"></div>

      <div class="seq-wrap">
        <div class="seq-head">
          <span class="seq-label"></span>
          <div class="seq-steps-head" id="stepHeads"></div>
        </div>
        <div class="seq-grid" id="seqGrid"></div>
      </div>

      <div class="seq-footer">
        <label class="velocity-editor">
          <span>力度 <strong id="velocityValue">110</strong></span>
          <input id="velocitySlider" type="range" min="1" max="127" value="110"
                 aria-label="当前音符力度" />
        </label>
        <div class="footer-left">
          <button type="button" class="ghost-btn" id="btnImport" disabled title="导入 Pattern JSON">
            <i data-lucide="upload"></i>
            <span>导入</span>
          </button>
          <button type="button" class="ghost-btn" id="btnExport" disabled title="导出 Pattern JSON">
            <i data-lucide="download"></i>
            <span>导出</span>
          </button>
          <input id="importFile" type="file" accept="application/json,.json" hidden />
        </div>
        <div class="footer-right">
          <button type="button" class="ghost-btn" id="btnClearTrack" disabled
                  title="清空当前选中轨道">
            <i data-lucide="eraser"></i>
            <span>清空本轨</span>
          </button>
          <button type="button" class="ghost-btn" id="btnClearPattern" disabled
                  title="清空当前 Pattern 全部轨道">
            <i data-lucide="trash-2"></i>
            <span>清空全部</span>
          </button>
        </div>
      </div>
    </section>
  </main>
`;

createIcons({ icons: { Download, Eraser, Pause, Play, Trash2, Upload, Volume2, VolumeX } });

const padsEl = root.querySelector<HTMLDivElement>("#pads")!;
for (const pad of HW_PADS) {
  const btn = document.createElement("button");
  btn.type = "button";
  btn.className = "pad" + (pad.role !== "drum" ? " pad-control" : "");
  btn.dataset.pad = String(pad.key);
  btn.dataset.role = pad.role;
  btn.innerHTML = `
    <span class="pad-key">S${pad.key + 1}</span>
    <span class="pad-icon">${DRUM_ICONS[pad.icon]}</span>
    <strong class="pad-name">${pad.label}</strong>
  `;
  btn.disabled = true;
  padsEl.appendChild(btn);
}

const stepHeads = root.querySelector<HTMLDivElement>("#stepHeads")!;
for (let s = 0; s < 16; s++) {
  const el = document.createElement("span");
  el.className = "step-head" + (s % 4 === 0 ? " beat-mark" : "");
  el.textContent = String(s + 1);
  el.dataset.step = String(s);
  stepHeads.appendChild(el);
}

const seqGrid = root.querySelector<HTMLDivElement>("#seqGrid")!;
const stepButtons: HTMLButtonElement[][] = [];
for (let t = 0; t < TRACK_LABELS.length; t++) {
  const row = document.createElement("div");
  row.className = "seq-row";
  const label = document.createElement("button");
  label.type = "button";
  label.className = "seq-label track-select";
  label.dataset.track = String(t);
  label.textContent = TRACK_LABELS[t];
  row.appendChild(label);

  const steps = document.createElement("div");
  steps.className = "seq-steps";
  const rowBtns: HTMLButtonElement[] = [];
  for (let s = 0; s < 16; s++) {
    const cell = document.createElement("button");
    cell.type = "button";
    cell.className = "step-cell" + (s % 4 === 0 ? " beat-mark" : "");
    cell.dataset.track = String(t);
    cell.dataset.step = String(s);
    cell.disabled = true;
    steps.appendChild(cell);
    rowBtns.push(cell);
  }
  row.appendChild(steps);
  seqGrid.appendChild(row);
  stepButtons.push(rowBtns);
}

const els = {
  connDot: root.querySelector<HTMLElement>("#connDot")!,
  connLabel: root.querySelector<HTMLElement>("#connLabel")!,
  btnPerformance: root.querySelector<HTMLButtonElement>("#btnPerformance")!,
  deviceTelemetry: root.querySelector<HTMLElement>("#deviceTelemetry")!,
  batteryStatus: root.querySelector<HTMLElement>("#batteryStatus")!,
  uptimeStatus: root.querySelector<HTMLElement>("#uptimeStatus")!,
  bpm: root.querySelector<HTMLElement>("#bpm")!,
  tempoValue: root.querySelector<HTMLElement>("#tempoValue")!,
  tempoSlider: root.querySelector<HTMLInputElement>("#tempoSlider")!,
  swingValue: root.querySelector<HTMLElement>("#swingValue")!,
  swingSlider: root.querySelector<HTMLInputElement>("#swingSlider")!,
  volumeValue: root.querySelector<HTMLElement>("#volumeValue")!,
  volumeSlider: root.querySelector<HTMLInputElement>("#volumeSlider")!,
  brightnessControl: root.querySelector<HTMLElement>("#brightnessControl")!,
  brightnessValue: root.querySelector<HTMLElement>("#brightnessValue")!,
  brightnessSlider: root.querySelector<HTMLInputElement>("#brightnessSlider")!,
  beatLabel: root.querySelector<HTMLElement>("#beatLabel")!,
  beats: [...root.querySelectorAll<HTMLElement>(".beat-slice")],
  btnTransport: root.querySelector<HTMLButtonElement>("#btnTransport")!,
  btnConnect: root.querySelector<HTMLButtonElement>("#btnConnect")!,
  metroEnable: root.querySelector<HTMLInputElement>("#metroEnable")!,
  metroState: root.querySelector<HTMLElement>("#metroState")!,
  drumEnable: root.querySelector<HTMLInputElement>("#drumEnable")!,
  drumState: root.querySelector<HTMLElement>("#drumState")!,
  err: root.querySelector<HTMLElement>("#err")!,
  btnBankA: root.querySelector<HTMLButtonElement>("#btnBankA")!,
  btnBankB: root.querySelector<HTMLButtonElement>("#btnBankB")!,
  btnBankFill: root.querySelector<HTMLButtonElement>("#btnBankFill")!,
  btnRec: root.querySelector<HTMLButtonElement>("#btnRec")!,
  patternStatus: root.querySelector<HTMLElement>("#patternStatus")!,
  btnImport: root.querySelector<HTMLButtonElement>("#btnImport")!,
  btnExport: root.querySelector<HTMLButtonElement>("#btnExport")!,
  importFile: root.querySelector<HTMLInputElement>("#importFile")!,
  btnClearTrack: root.querySelector<HTMLButtonElement>("#btnClearTrack")!,
  btnClearPattern: root.querySelector<HTMLButtonElement>("#btnClearPattern")!,
  presetSelect: root.querySelector<HTMLSelectElement>("#presetSelect")!,
  btnLoadPreset: root.querySelector<HTMLButtonElement>("#btnLoadPreset")!,
  btnSaveDevice: root.querySelector<HTMLButtonElement>("#btnSaveDevice")!,
  presetHint: root.querySelector<HTMLElement>("#presetHint")!,
  aiPrompt: root.querySelector<HTMLInputElement>("#aiPrompt")!,
  btnGenerate: root.querySelector<HTMLButtonElement>("#btnGenerate")!,
  aiResult: root.querySelector<HTMLElement>("#aiResult")!,
  remixButtons: [...root.querySelectorAll<HTMLButtonElement>(".remix-btn")],
  btnMidiExport: root.querySelector<HTMLButtonElement>("#btnMidiExport")!,
  velocitySlider: root.querySelector<HTMLInputElement>("#velocitySlider")!,
  velocityValue: root.querySelector<HTMLElement>("#velocityValue")!,
  pads: [...root.querySelectorAll<HTMLButtonElement>(".pad")],
  stepHeads: [...root.querySelectorAll<HTMLElement>(".step-head")],
  trackLabels: [...root.querySelectorAll<HTMLButtonElement>(".track-select")],
  wifiUrl: root.querySelector<HTMLInputElement>("#wifiUrl")!,
  btnWifi: root.querySelector<HTMLButtonElement>("#btnWifi")!,
};

for (const preset of GROOVE_PRESETS) {
  const option = document.createElement("option");
  option.value = preset.id;
  option.textContent = `${preset.name} · ${preset.bpm} BPM`;
  els.presetSelect.appendChild(option);
}

let lastBeatIndex = -1;
let lastStep = -1;
let sliderDragging = false;
let swingDragging = false;
let volumeDragging = false;
let brightnessDragging = false;
let pendingSliderBpm: number | null = null;
let pendingSliderVolume: number | null = null;
let pendingSliderBrightness: number | null = null;
let sliderFrame = 0;
let volumeFrame = 0;
let brightnessFrame = 0;
let editBank: 0 | 1 | 2 = 0;
let selectedTrack = 0;
let selectedStep = 0;
let selectedVelocity = 110;
let performanceMode = false;
let undoStack: PatternBanks[] = [];
let recording = false;
let prevKeysDown = [false, false, false, false, false, false, false, false];
let prevRunning = false;
let prevVariation = 0;
let statusFlashTimer = 0;

function flashPatternStatus() {
  els.patternStatus.classList.remove("flash");
  void els.patternStatus.offsetWidth;
  els.patternStatus.classList.add("flash");
  if (statusFlashTimer) window.clearTimeout(statusFlashTimer);
  statusFlashTimer = window.setTimeout(() => {
    els.patternStatus.classList.remove("flash");
  }, 700);
}

function formatUptime(totalSeconds: number | null): string {
  if (totalSeconds == null) return "运行 —";
  const seconds = Math.max(0, Math.floor(totalSeconds));
  const days = Math.floor(seconds / 86400);
  const hours = Math.floor((seconds % 86400) / 3600);
  const minutes = Math.floor((seconds % 3600) / 60);
  if (days > 0) return `运行 ${days}天 ${hours}小时`;
  if (hours > 0) return `运行 ${hours}小时 ${minutes}分`;
  return `运行 ${minutes}分`;
}

function formatBattery(
  percent: number | null,
  externalPower: boolean | null,
  charging: boolean | null,
): string {
  const level = percent == null ? "—" : `${percent}%`;
  if (externalPower) return charging ? `充电中 ${level}` : `外接电源 ${level}`;
  return `电池 ${level}`;
}

function currentTracks(pattern: PatternBanks) {
  if (editBank === 1) return pattern.b;
  if (editBank === 2) return pattern.fill;
  return pattern.a;
}

function withCurrentTracks(pattern: PatternBanks, tracks: number[][]): PatternBanks {
  if (editBank === 1) return { ...pattern, b: tracks };
  if (editBank === 2) return { ...pattern, fill: tracks };
  return { ...pattern, a: tracks };
}

function pushUndo(pattern: PatternBanks) {
  undoStack.push(structuredClone(pattern));
  if (undoStack.length > 32) undoStack.shift();
}

function updateTransportIcon(running: boolean) {
  const iconName = running ? "pause" : "play";
  const label = running ? "暂停" : "播放";
  if (els.btnTransport.dataset.icon === iconName) return;
  els.btnTransport.dataset.icon = iconName;
  els.btnTransport.innerHTML = `<i data-lucide="${iconName}"></i>`;
  els.btnTransport.ariaLabel = label;
  els.btnTransport.title = label;
  createIcons({ icons: { Pause, Play } });
}

function patternStatusText(edit: 0 | 1 | 2, isRecording: boolean): string {
  if (edit === 2) return "FILL · HOLD TO AUDITION";
  const bank = edit === 1 ? "PATTERN B" : "PATTERN A";
  if (!isRecording) return bank;
  return `RECORDING · ${bank} · S7/S8 LOCKED`;
}

function stopRecording(announce = true, stopTransport = false) {
  if (!recording) return;
  recording = false;
  if (link.getState().connected) link.sendRecord(false);
  if (stopTransport && link.getState().running) link.sendStop();
  if (announce) flashPatternStatus();
}

/** Transport stop also ends overdub so REC and playhead stay in sync. */
function stopTransportAndRecording() {
  if (recording) stopRecording(true, false);
  if (link.getState().running) link.sendStop();
}

function toggleTransport() {
  const s = link.getState();
  if (!s.connected) return;
  if (s.running) {
    stopTransportAndRecording();
    return;
  }
  if (s.bar === 0 && s.step === 0 && s.tick === 0) link.sendStart();
  else link.sendContinue();
}

function noteToTrack(note: number): number {
  return TRACK_NOTES.indexOf(note as (typeof TRACK_NOTES)[number]);
}

/** Quantized overdub into the active A/B bank using the device playhead step. */
function recordHit(note: number, velocity = 110) {
  if (!recording || editBank > 1) return;
  const track = noteToTrack(note);
  if (track < 0) return;
  const step = link.getState().step & 0x0f;
  selectedTrack = track;
  mutatePattern((p) =>
    withCurrentTracks(p, overdubStep(currentTracks(p), track, step, velocity)),
  );
}

function startRecording() {
  if (editBank > 1) return;
  const s = link.getState();
  if (!s.connected) return;
  recording = true;
  link.sendRecord(true);
  if (!s.drumMode) link.sendMode(true);
  if (!s.running) link.sendStart();
  flashPatternStatus();
}

function renderPatternGrid() {
  const s = link.getState();
  const tracks = currentTracks(s.pattern);
  for (let t = 0; t < TRACK_LABELS.length; t++) {
    els.trackLabels[t].classList.toggle("active", t === selectedTrack);
    for (let step = 0; step < 16; step++) {
      const cell = stepButtons[t][step];
      const vel = tracks[t][step];
      cell.classList.toggle("on", vel > 0);
      cell.classList.toggle("playhead", s.running && s.step === step);
      cell.classList.toggle("selected", t === selectedTrack && step === selectedStep);
      cell.style.setProperty("--vel", String(Math.max(0.16, vel / 127)));
      cell.title = vel > 0
        ? `${TRACK_LABELS[t]} · Step ${step + 1} · 力度 ${vel}`
        : `${TRACK_LABELS[t]} · Step ${step + 1} · 关闭`;
      cell.disabled = !s.connected;
    }
  }
  for (const head of els.stepHeads) {
    head.classList.toggle("playhead", s.running && Number(head.dataset.step) === s.step);
  }
}

function render() {
  const s = link.getState();
  const usbConnected = s.connected && s.link === "serial";
  const wifiConnected = s.connected && s.link === "wifi";
  els.connDot.classList.toggle("on", s.connected && s.sync !== "stale");
  els.connDot.classList.toggle("stale", s.sync === "stale");
  els.btnConnect.classList.toggle("connected", usbConnected);
  els.btnConnect.classList.toggle("stale", s.sync === "stale");
  els.btnWifi.classList.toggle("connected", wifiConnected);
  els.btnWifi.classList.toggle("stale", wifiConnected && s.sync === "stale");
  const transportLabel = s.link === "wifi" ? "Wi-Fi" : "USB";
  const syncText = !s.connected
    ? "未连接"
    : s.sync === "connecting"
      ? "同步中…"
      : s.sync === "stale"
        ? `${s.deviceName} · ${transportLabel} · 延迟`
        : `${s.deviceName} · ${transportLabel}`;
  els.connLabel.textContent = syncText;
  els.btnConnect.ariaLabel = usbConnected ? "断开 USB" : "连接 USB";
  els.btnConnect.title = usbConnected ? "点击断开 USB" : "点击连接 USB";
  els.btnWifi.textContent = wifiConnected ? "断开 Wi-Fi" : "Wi-Fi 连接";
  els.btnWifi.ariaLabel = wifiConnected ? "断开 Wi-Fi" : "连接 Wi-Fi";

  els.bpm.textContent = String(s.bpm);
  els.tempoValue.textContent = `${s.bpm} BPM`;
  if (!sliderDragging) els.tempoSlider.value = String(s.bpm);
  els.tempoSlider.style.setProperty("--value", `${((s.bpm - 60) / 180) * 100}%`);

  els.swingValue.textContent = swingLabel(s.swing);
  if (!swingDragging) els.swingSlider.value = String(s.swing);
  els.swingSlider.style.setProperty("--value", `${((s.swing - 50) / 25) * 100}%`);

  els.volumeValue.textContent = String(s.volume);
  if (!volumeDragging) els.volumeSlider.value = String(s.volume);
  els.volumeSlider.style.setProperty("--value", `${(s.volume / 127) * 100}%`);

  const brightnessSupported = s.caps.includes("brightness");
  const batterySupported = s.caps.includes("battery");
  const uptimeSupported = s.caps.includes("uptime");
  els.brightnessControl.hidden = !brightnessSupported;
  els.brightnessValue.textContent = `${s.brightness}%`;
  if (!brightnessDragging) els.brightnessSlider.value = String(s.brightness);
  els.brightnessSlider.style.setProperty("--value", `${s.brightness}%`);
  els.deviceTelemetry.hidden = !s.connected || (!batterySupported && !uptimeSupported);
  els.batteryStatus.hidden = !batterySupported;
  els.uptimeStatus.hidden = !uptimeSupported;
  els.batteryStatus.textContent = formatBattery(
    s.batteryPercent,
    s.externalPower,
    s.charging,
  );
  els.batteryStatus.title =
    s.batteryMv == null ? "电池电压暂不可用" : `估算电压 ${s.batteryMv} mV`;
  els.uptimeStatus.textContent = formatUptime(s.uptimeSeconds);

  els.beatLabel.textContent = s.running ? `${s.beatInBar + 1} / 4 · step ${s.step + 1}` : "— / 4";

  for (const el of els.beats) {
    const active = s.running && Number(el.dataset.beat) === s.beatInBar;
    el.classList.toggle("active", active);
  }

  updateTransportIcon(s.running);
  const ready = s.connected && s.sync !== "disconnected";
  els.btnTransport.disabled = !ready;
  els.tempoSlider.disabled = !ready;
  els.swingSlider.disabled = !ready;
  els.volumeSlider.disabled = !ready;
  els.brightnessSlider.disabled = !ready || !brightnessSupported;
  els.metroEnable.disabled = !ready;
  els.drumEnable.disabled = !ready;
  if (document.activeElement !== els.metroEnable) {
    els.metroEnable.checked = s.click;
  }
  if (document.activeElement !== els.drumEnable) {
    els.drumEnable.checked = s.drumMode;
  }
  els.metroState.textContent = s.click ? "开" : "关";
  els.drumState.textContent = s.drumMode ? "开" : "关";
  if (!s.connected && recording) stopRecording();

  els.btnClearTrack.disabled = !ready;
  els.btnClearPattern.disabled = !ready;
  els.btnImport.disabled = !ready;
  els.btnExport.disabled = !ready;
  els.btnBankA.disabled = !ready;
  els.btnBankB.disabled = !ready;
  els.btnBankFill.disabled = !ready;
  const recAllowed = ready && editBank < 2;
  els.btnRec.disabled = !recAllowed;
  els.btnRec.title = editBank > 1
    ? "请先选 A 或 B 再录音"
    : recording
      ? "结束录音（运输继续）"
      : "开始叠录到当前 A / B";
  els.btnRec.classList.toggle("armed", recording);
  els.btnRec.setAttribute("aria-pressed", recording ? "true" : "false");
  const recLabel = els.btnRec.querySelector("span:last-child");
  if (recLabel) recLabel.textContent = recording ? "STOP" : "REC";
  els.patternStatus.classList.toggle("recording", recording);
  const now = Date.now();
  for (const pad of els.pads) {
    const idx = Number(pad.dataset.pad);
    const meta = HW_PADS[idx];
    const controlLocked = recording && meta.role !== "drum";
    pad.disabled = !ready || controlLocked;
    pad.classList.toggle("locked", controlLocked);
    const lit = !controlLocked && (!!s.keysDown[idx] || now < (s.keyFlashUntil[idx] ?? 0));
    pad.classList.toggle("lit", lit);
    pad.classList.toggle("held", !controlLocked && !!s.keysDown[idx]);
  }
  root.querySelector(".panel.drum")?.classList.toggle("layer-off", ready && !s.drumMode);
  root.querySelector(".panel.metro")?.classList.toggle("layer-off", ready && !s.click);
  root.querySelector(".panel.drum")?.classList.toggle("recording", recording);

  els.btnBankA.classList.toggle("active", editBank === 0);
  els.btnBankB.classList.toggle("active", editBank === 1);
  els.btnBankFill.classList.toggle("active", editBank === 2);
  els.btnBankFill.classList.toggle("audition", s.fill && !recording);
  els.btnBankFill.disabled = !ready || recording;
  els.patternStatus.textContent = patternStatusText(editBank, recording);
  els.btnSaveDevice.disabled = !ready || !s.caps.includes("storage");
  if (s.saveState === "pending") els.presetHint.textContent = "正在保存到设备…";
  else if (s.saveState === "saved") els.presetHint.textContent = "当前作品已保存到设备。";
  else if (s.saveState === "error") els.presetHint.textContent = "设备保存失败，请重试。";
  els.btnLoadPreset.disabled = !ready;
  els.btnGenerate.disabled = !ready;
  els.btnMidiExport.disabled = !ready;
  for (const button of els.remixButtons) button.disabled = !ready;
  els.btnPerformance.textContent = performanceMode ? "返回编辑" : "演出模式";
  root.classList.toggle("performance-mode", performanceMode);
  els.velocityValue.textContent = String(selectedVelocity);
  els.velocitySlider.value = String(selectedVelocity);
  els.velocitySlider.style.setProperty("--value", `${(selectedVelocity / 127) * 100}%`);

  if (s.step !== lastStep) {
    lastStep = s.step;
  }
  renderPatternGrid();
}

function queueSliderBpm(bpm: number) {
  pendingSliderBpm = bpm;
  els.bpm.textContent = String(bpm);
  els.tempoValue.textContent = `${bpm} BPM`;
  els.tempoSlider.style.setProperty("--value", `${((bpm - 60) / 180) * 100}%`);
  if (sliderFrame) return;
  sliderFrame = requestAnimationFrame(() => {
    sliderFrame = 0;
    if (pendingSliderBpm != null) {
      link.sendBpm(pendingSliderBpm);
      pendingSliderBpm = null;
    }
  });
}

function swingLabel(swing: number): string {
  if (swing <= 50) return "均匀";
  if (swing < 60) return `轻微 ${swing}%`;
  if (swing < 68) return `适中 ${swing}%`;
  return `强摆 ${swing}%`;
}

function mutatePattern(mutator: (pattern: PatternBanks) => PatternBanks) {
  const s = link.getState();
  pushUndo(s.pattern);
  link.setLocalPattern(mutator(s.pattern), editBank);
}

let keyFlashTimer = 0;
link.subscribe((s) => {
  if (s.variation !== prevVariation && editBank < 2 && !recording) {
    editBank = s.variation ? 1 : 0;
  }
  prevVariation = s.variation;

  if (s.running && s.beatInBar !== lastBeatIndex) {
    lastBeatIndex = s.beatInBar;
    const active = els.beats[s.beatInBar];
    active.classList.remove("strike");
    void active.offsetWidth;
    active.classList.add("strike");
  }
  if (!s.running) lastBeatIndex = -1;

  /* Device/UI transport stop → leave REC so states stay aligned. */
  if (prevRunning && !s.running && recording) {
    stopRecording(true);
  }
  prevRunning = s.running;

  /* Physical S1–S6 only — ignore sequencer note echoes. */
  const physicalHits: number[] = [];
  if (recording && editBank < 2) {
    for (let i = 0; i < 6; i++) {
      if (s.keysDown[i] && !prevKeysDown[i]) {
        const meta = HW_PADS[i];
        if (meta.role === "drum" && meta.note != null) {
          physicalHits.push(meta.note);
        }
      }
    }
  }
  prevKeysDown = s.keysDown.slice();
  for (const note of physicalHits) {
    recordHit(note, 110);
  }

  render();
  const soonest = Math.min(...s.keyFlashUntil.filter((t) => t > Date.now()), Number.POSITIVE_INFINITY);
  if (Number.isFinite(soonest)) {
    if (keyFlashTimer) window.clearTimeout(keyFlashTimer);
    keyFlashTimer = window.setTimeout(() => render(), Math.max(16, soonest - Date.now() + 4));
  }
});

els.btnTransport.addEventListener("click", () => {
  toggleTransport();
});

els.metroEnable.addEventListener("change", () => {
  link.sendClick(els.metroEnable.checked);
});
els.drumEnable.addEventListener("change", () => {
  link.sendMode(els.drumEnable.checked);
});

els.tempoSlider.addEventListener("pointerdown", () => {
  sliderDragging = true;
});
els.tempoSlider.addEventListener("input", () => {
  queueSliderBpm(Number(els.tempoSlider.value));
});
const finishSlider = () => {
  sliderDragging = false;
  queueSliderBpm(Number(els.tempoSlider.value));
};
els.tempoSlider.addEventListener("change", finishSlider);
els.tempoSlider.addEventListener("pointerup", finishSlider);

els.swingSlider.addEventListener("pointerdown", () => {
  swingDragging = true;
});
els.swingSlider.addEventListener("input", () => {
  const v = Number(els.swingSlider.value);
  els.swingValue.textContent = swingLabel(v);
  els.swingSlider.style.setProperty("--value", `${((v - 50) / 25) * 100}%`);
  link.sendSwing(v);
});
els.swingSlider.addEventListener("pointerup", () => {
  swingDragging = false;
});

function queueSliderVolume(volume: number) {
  pendingSliderVolume = volume;
  els.volumeValue.textContent = String(volume);
  els.volumeSlider.style.setProperty("--value", `${(volume / 127) * 100}%`);
  if (volumeFrame) return;
  volumeFrame = requestAnimationFrame(() => {
    volumeFrame = 0;
    if (pendingSliderVolume != null) {
      link.sendVolume(pendingSliderVolume);
      pendingSliderVolume = null;
    }
  });
}

els.volumeSlider.addEventListener("pointerdown", () => {
  volumeDragging = true;
});
els.volumeSlider.addEventListener("input", () => {
  queueSliderVolume(Number(els.volumeSlider.value));
});
const finishVolume = () => {
  volumeDragging = false;
  queueSliderVolume(Number(els.volumeSlider.value));
};
els.volumeSlider.addEventListener("change", finishVolume);
els.volumeSlider.addEventListener("pointerup", finishVolume);

function queueSliderBrightness(brightness: number) {
  pendingSliderBrightness = brightness;
  els.brightnessValue.textContent = `${brightness}%`;
  els.brightnessSlider.style.setProperty("--value", `${brightness}%`);
  if (brightnessFrame) return;
  brightnessFrame = requestAnimationFrame(() => {
    brightnessFrame = 0;
    if (pendingSliderBrightness != null) {
      link.sendBrightness(pendingSliderBrightness);
      pendingSliderBrightness = null;
    }
  });
}

els.brightnessSlider.addEventListener("pointerdown", () => {
  brightnessDragging = true;
});
els.brightnessSlider.addEventListener("input", () => {
  queueSliderBrightness(Number(els.brightnessSlider.value));
});
const finishBrightness = () => {
  brightnessDragging = false;
  queueSliderBrightness(Number(els.brightnessSlider.value));
};
els.brightnessSlider.addEventListener("change", finishBrightness);
els.brightnessSlider.addEventListener("pointerup", finishBrightness);

els.btnConnect.addEventListener("click", () => {
  const action = link.getState().connected && link.getState().link === "serial"
    ? link.disconnect()
    : link.requestPort();
  action
    .then(() => {
      els.err.hidden = true;
    })
    .catch((e: Error) => {
      if (e.name === "NotFoundError") return;
      els.err.hidden = false;
      els.err.textContent = e.message;
    });
});

els.btnWifi.addEventListener("click", () => {
  const action = link.getState().connected && link.getState().link === "wifi"
    ? link.disconnect()
    : link.connectWifi(els.wifiUrl.value.trim());
  action
    .then(() => {
      els.err.hidden = true;
    })
    .catch((e: Error) => {
      els.err.hidden = false;
      els.err.textContent = e.message;
    });
});

els.btnBankA.addEventListener("click", () => {
  editBank = 0;
  if (link.getState().connected) {
    link.sendFill(false);
    link.sendVariation(0);
  }
  render();
});
els.btnBankB.addEventListener("click", () => {
  editBank = 1;
  if (link.getState().connected) {
    link.sendFill(false);
    link.sendVariation(1);
  }
  render();
});

let fillPreviewTimer = 0;
let fillPreviewHeld = false;
els.btnRec.addEventListener("click", () => {
  if (editBank > 1 || !link.getState().connected) return;
  if (recording) stopRecording(true, true);
  else startRecording();
  render();
});

els.btnBankFill.addEventListener("pointerdown", (ev) => {
  ev.preventDefault();
  if (recording) return; /* locked during REC */
  editBank = 2;
  render();
  if (!link.getState().connected) return;
  fillPreviewHeld = false;
  if (fillPreviewTimer) window.clearTimeout(fillPreviewTimer);
  fillPreviewTimer = window.setTimeout(() => {
    fillPreviewHeld = true;
    link.sendFill(true);
  }, 280);
});
const endFillPreview = () => {
  if (fillPreviewTimer) {
    window.clearTimeout(fillPreviewTimer);
    fillPreviewTimer = 0;
  }
  if (fillPreviewHeld) {
    link.sendFill(false);
    fillPreviewHeld = false;
  }
};
els.btnBankFill.addEventListener("pointerup", endFillPreview);
els.btnBankFill.addEventListener("pointerleave", endFillPreview);
els.btnBankFill.addEventListener("pointercancel", endFillPreview);

els.btnClearTrack.addEventListener("click", () => {
  mutatePattern((p) => withCurrentTracks(p, clearTrack(currentTracks(p), selectedTrack)));
});
els.btnClearPattern.addEventListener("click", () => {
  mutatePattern((p) => withCurrentTracks(p, clearPattern(currentTracks(p))));
});

els.btnPerformance.addEventListener("click", () => {
  performanceMode = !performanceMode;
  render();
});

els.presetSelect.addEventListener("change", () => {
  const preset = GROOVE_PRESETS.find((item) => item.id === els.presetSelect.value);
  els.presetHint.textContent = preset?.description ?? "";
});

els.btnLoadPreset.addEventListener("click", () => {
  const preset = GROOVE_PRESETS.find((item) => item.id === els.presetSelect.value);
  if (!preset || !link.getState().connected) return;
  pushUndo(link.getState().pattern);
  link.setLocalPatternAll(structuredClone(preset.pattern));
  link.sendBpm(preset.bpm);
  link.sendSwing(preset.swing);
  link.sendMode(true);
  els.presetHint.textContent = `${preset.description} · 已同步 ${preset.bpm} BPM`;
});

els.btnSaveDevice.addEventListener("click", () => {
  link.sendSave();
});

els.btnGenerate.addEventListener("click", () => {
  if (!link.getState().connected) return;
  const generated = generateGroove(els.aiPrompt.value);
  pushUndo(link.getState().pattern);
  link.setLocalPatternAll(generated.pattern);
  link.sendBpm(generated.bpm);
  link.sendSwing(generated.swing);
  link.sendMode(true);
  els.aiResult.textContent =
    `${generated.explanation} 当前设置 ${generated.bpm} BPM / Swing ${generated.swing}%。`;
});

els.aiPrompt.addEventListener("keydown", (event) => {
  if (event.key === "Enter") els.btnGenerate.click();
});

for (const button of els.remixButtons) {
  button.addEventListener("click", () => {
    const mode = button.dataset.remix as RemixMode;
    mutatePattern((pattern) => withCurrentTracks(pattern, remixTracks(currentTracks(pattern), mode)));
    els.aiResult.textContent =
      mode === "humanize"
        ? "已加入可重复的力度微差。"
        : mode === "energy"
          ? "已增强当前段落的 Kick、踩镲与收尾。"
          : "已保留强拍骨架并降低密度。";
  });
}

els.btnMidiExport.addEventListener("click", () => {
  const state = link.getState();
  const stamp = new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-");
  downloadMidiFile(
    `easyinput-beatbox-${stamp}.mid`,
    createMidiFile(state.pattern, state.bpm, state.swing),
  );
});

els.velocitySlider.addEventListener("input", () => {
  selectedVelocity = Number(els.velocitySlider.value);
  els.velocityValue.textContent = String(selectedVelocity);
  const tracks = currentTracks(link.getState().pattern);
  if (tracks[selectedTrack]?.[selectedStep] > 0) {
    mutatePattern((pattern) =>
      withCurrentTracks(
        pattern,
        setStepVelocity(currentTracks(pattern), selectedTrack, selectedStep, selectedVelocity),
      ),
    );
  }
});

els.btnExport.addEventListener("click", () => {
  const s = link.getState();
  const file = exportPatternFile(s.pattern, { bpm: s.bpm, swing: s.swing });
  const stamp = new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-");
  downloadTextFile(`beatbox-pattern-${stamp}.json`, patternFileToJson(file));
});

els.btnImport.addEventListener("click", () => {
  els.importFile.value = "";
  els.importFile.click();
});

els.importFile.addEventListener("change", async () => {
  const file = els.importFile.files?.[0];
  if (!file) return;
  try {
    const text = await file.text();
    const parsed = parsePatternFile(text);
    if (!parsed.ok) {
      els.err.hidden = false;
      els.err.textContent = parsed.error;
      return;
    }
    pushUndo(link.getState().pattern);
    link.setLocalPatternAll(parsed.banks);
    if (parsed.file.bpm != null) link.sendBpm(parsed.file.bpm);
    if (parsed.file.swing != null) link.sendSwing(parsed.file.swing);
    els.err.hidden = true;
  } catch (e) {
    els.err.hidden = false;
    els.err.textContent = e instanceof Error ? e.message : "导入失败";
  }
});

let s7HoldTimer = 0;
let s7FillArmed = false;
for (const pad of els.pads) {
  pad.addEventListener("pointerdown", (ev) => {
    ev.preventDefault();
    const idx = Number(pad.dataset.pad);
    const meta = HW_PADS[idx];
    if (!link.getState().connected || !meta) return;
    pad.classList.add("active", "lit");
    if (meta.role === "drum" && meta.note != null) {
      link.sendNote(meta.note, 127);
      /* UI pad path — physical keys are recorded via key rising-edge. */
      recordHit(meta.note, 110);
    } else if (recording) {
      /* S7 / S8 locked while recording. */
      return;
    } else if (meta.role === "abfill") {
      s7FillArmed = false;
      if (s7HoldTimer) window.clearTimeout(s7HoldTimer);
      s7HoldTimer = window.setTimeout(() => {
        s7FillArmed = true;
        link.sendFill(true);
      }, 280);
    } else if (meta.role === "play") {
      const s = link.getState();
      if (s.running) link.sendStop();
      else if (s.bar === 0 && s.step === 0 && s.tick === 0) link.sendStart();
      else link.sendContinue();
    }
  });
  const endS7 = (commitTap: boolean) => {
    if (s7HoldTimer) {
      window.clearTimeout(s7HoldTimer);
      s7HoldTimer = 0;
    }
    if (s7FillArmed) {
      link.sendFill(false);
      s7FillArmed = false;
    } else if (commitTap) {
      const next = link.getState().variation ? 0 : 1;
      link.sendVariation(next);
      editBank = next === 0 ? 0 : 1;
    }
  };
  pad.addEventListener("pointerup", () => {
    const idx = Number(pad.dataset.pad);
    const meta = HW_PADS[idx];
    pad.classList.remove("active");
    if (meta?.role === "abfill") endS7(true);
  });
  pad.addEventListener("pointerleave", () => {
    const idx = Number(pad.dataset.pad);
    const meta = HW_PADS[idx];
    pad.classList.remove("active");
    if (meta?.role === "abfill") endS7(false);
  });
}

for (const label of els.trackLabels) {
  label.addEventListener("click", () => {
    selectedTrack = Number(label.dataset.track);
    render();
  });
}

seqGrid.addEventListener("click", (ev) => {
  const target = ev.target as HTMLElement;
  if (!target.classList.contains("step-cell")) return;
  const track = Number(target.dataset.track);
  const step = Number(target.dataset.step);
  selectedTrack = track;
  selectedStep = step;
  const current = currentTracks(link.getState().pattern)[track][step];
  if (current > 0) selectedVelocity = current;
  mutatePattern((p) =>
    withCurrentTracks(p, toggleStep(currentTracks(p), track, step, selectedVelocity)),
  );
});

seqGrid.addEventListener("contextmenu", (ev) => {
  const target = ev.target as HTMLElement;
  if (!target.classList.contains("step-cell")) return;
  ev.preventDefault();
  const track = Number(target.dataset.track);
  const step = Number(target.dataset.step);
  selectedTrack = track;
  selectedStep = step;
  const current = currentTracks(link.getState().pattern)[track][step];
  const next = current === 0 ? 40 : current < 60 ? 75 : current < 95 ? 110 : current < 120 ? 127 : 0;
  selectedVelocity = next || 110;
  mutatePattern((pattern) =>
    withCurrentTracks(pattern, setStepVelocity(currentTracks(pattern), track, step, next)),
  );
});

seqGrid.addEventListener(
  "wheel",
  (ev) => {
    const target = ev.target as HTMLElement;
    if (!target.classList.contains("step-cell")) return;
    ev.preventDefault();
    const track = Number(target.dataset.track);
    const step = Number(target.dataset.step);
    const current = currentTracks(link.getState().pattern)[track][step] || selectedVelocity;
    const next = Math.max(1, Math.min(127, current + (ev.deltaY < 0 ? 5 : -5)));
    selectedTrack = track;
    selectedStep = step;
    selectedVelocity = next;
    mutatePattern((pattern) =>
      withCurrentTracks(pattern, setStepVelocity(currentTracks(pattern), track, step, next)),
    );
  },
  { passive: false },
);

window.addEventListener("keydown", (ev) => {
  if (ev.target instanceof HTMLInputElement || ev.target instanceof HTMLTextAreaElement) return;
  if (ev.code === "Space") {
    ev.preventDefault();
    toggleTransport();
  } else if (ev.key === "ArrowLeft") {
    link.sendBpm(link.getState().bpm - 1);
  } else if (ev.key === "ArrowRight") {
    link.sendBpm(link.getState().bpm + 1);
  } else if ((ev.metaKey || ev.ctrlKey) && ev.key === "z") {
    const prev = undoStack.pop();
    if (prev) link.setLocalPattern(prev);
  } else if (ev.key >= "1" && ev.key <= "6") {
    const idx = Number(ev.key) - 1;
    const note = TRACK_NOTES[idx];
    link.sendNote(note, 127);
    recordHit(note, 110);
    const padIdx = HW_PADS.findIndex((p) => p.note === note);
    if (padIdx >= 0) {
      els.pads[padIdx]?.classList.add("active", "lit");
      window.setTimeout(() => els.pads[padIdx]?.classList.remove("active", "lit"), 120);
    }
  } else if (ev.key === "r" || ev.key === "R") {
    if (editBank < 2 && link.getState().connected) {
      if (recording) stopRecording(true, true);
      else startRecording();
      render();
    }
  }
});

link
  .connect()
  .then(() => {
    els.err.hidden = true;
  })
  .catch((e: Error) => {
    els.err.hidden = false;
    els.err.textContent = e.message;
  });
