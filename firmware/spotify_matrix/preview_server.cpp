#include "preview_server.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "log.h"
#include "text_layer.h"

namespace {

constexpr uint32_t kTaskStackBytes = 8 * 1024;
constexpr UBaseType_t kTaskPriority = 1;
constexpr BaseType_t kTaskCore = 0;
constexpr uint32_t kStatsWindowMs = 1000;

constexpr const char kPage[] = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Spotify Matrix</title>
<style>
body{margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;
justify-content:center;gap:16px;background:#111;color:#ddd;font:15px system-ui,sans-serif}
canvas{width:384px;height:384px;image-rendering:pixelated;background:#000;border-radius:8px}
#track{min-height:1.4em;text-align:center}
#perf{color:#777;font-size:12px}
.speed{display:flex;flex-direction:column;align-items:center;gap:8px;width:384px}
.speed input{width:100%}
.presets{display:flex;gap:8px;flex-wrap:wrap;justify-content:center}
button{background:#222;color:#ddd;border:1px solid #444;border-radius:6px;padding:6px 12px;font:inherit;cursor:pointer}
button:hover{background:#333}
details{width:384px;background:#1a1a1a;border:1px solid #333;border-radius:8px;padding:8px 12px}
summary{cursor:pointer}
.grid{display:grid;grid-template-columns:auto 1fr;gap:8px 12px;align-items:center;margin-top:10px}
select,input[type=number]{background:#222;color:#ddd;border:1px solid #444;border-radius:4px;padding:4px}
.hint{color:#888;font-size:12px;margin-top:8px}
</style></head><body>
<canvas id="c"></canvas><div id="track"></div><div id="perf"></div>
<div class="speed">
  <label for="rpm">Speed: <b id="rpmValue">-</b> RPM</label>
  <input id="rpm" type="range" min="0" step="0.5">
  <div class="presets" id="presets"></div>
</div>
<details id="displayBox" open><summary>Display</summary>
<div class="grid">
  <label for="showRim">Outer lip</label><input id="showRim" type="checkbox">
  <label for="textMode">Song name</label><select id="textMode">
    <option value="0">Off</option><option value="1">Strip below</option><option value="2">Around the disc</option><option value="3">Band over the disc</option><option value="4">Pop-up on song change</option></select>
  <label for="textContent">Text</label><select id="textContent">
    <option value="0">Song - Artist</option><option value="1">Song</option><option value="2">Artist</option></select>
  <label for="textFont">Font</label><select id="textFont"></select>
  <label for="textPx">Size <b id="textPxValue"></b> px</label><input id="textPx" type="range" min="3" max="16" step="1">
</div>
</details>
<details id="panelBox"><summary>Panel</summary>
<div class="grid">
  <label for="testPattern">Test pattern</label><input id="testPattern" type="checkbox">
  <label for="brightness">Brightness <b id="brightValue"></b>%</label><input id="brightness" type="range" min="0" max="100">
  <label for="colorOrder">Colour order</label><select id="colorOrder">
    <option>RGB</option><option>RBG</option><option>GRB</option><option>GBR</option><option>BRG</option><option>BGR</option></select>
  <label for="clockMHz">Clock speed *</label><select id="clockMHz">
    <option value="8">8 MHz</option><option value="10">10 MHz</option><option value="16">16 MHz</option><option value="20">20 MHz</option></select>
  <label for="clockPhase">Clock phase *</label><select id="clockPhase">
    <option value="1">Normal</option><option value="0">Inverted</option></select>
  <label for="latchBlanking">Latch blanking *</label><select id="latchBlanking">
    <option value="0">Auto</option><option>1</option><option>2</option><option>3</option><option>4</option></select>
  <label for="fm6126a">Driver *</label><select id="fm6126a">
    <option value="0">Standard shift register</option><option value="1">FM6126A</option></select>
  <label for="scanMode">Scan type *</label><select id="scanMode">
    <option value="0">Standard (1/32)</option><option value="1">1/16 scan</option><option value="2">1/16 scan, bit-swapped</option></select>
  <label for="scanSegment">1/16 segment width</label><select id="scanSegment">
    <option value="0">Full width</option><option value="8">8 px</option><option value="16">16 px</option><option value="32">32 px</option></select>
  <label for="scanSwapHalves">1/16 swap halves</label><input id="scanSwapHalves" type="checkbox">
  <label for="offsetX">Shift left/right</label><input id="offsetX" type="number" min="-8" max="8" step="1">
  <label for="offsetY">Shift up/down</label><input id="offsetY" type="number" min="-8" max="8" step="1">
</div>
<div class="hint">Changes apply immediately. * Restarts the board (about 5 s).</div>
<div class="presets" style="margin-top:10px">
  <button id="resetPanel">Reset panel settings</button>
  <button id="restartBoard">Restart board</button>
</div>
<div class="hint" id="panelStatus"></div>
</details>
<script>
const c=document.getElementById('c'),g=c.getContext('2d'),t=document.getElementById('track');
const rpm=document.getElementById('rpm'),rpmValue=document.getElementById('rpmValue');
const fmt=v=>(+v).toFixed(1).replace(/\.0$/,'');
async function frame(){
  const start=performance.now();
  try{
    const b=new Uint8Array(await (await fetch('/frame')).arrayBuffer());
    const n=Math.round(Math.sqrt(b.length/3));c.width=c.height=n;
    const img=g.createImageData(n,n);
    for(let i=0,j=0;i<b.length;i+=3,j+=4){img.data[j]=b[i];img.data[j+1]=b[i+1];img.data[j+2]=b[i+2];img.data[j+3]=255;}
    g.putImageData(img,0,0);
  }catch(e){}
  setTimeout(frame,Math.max(0,33-(performance.now()-start)));
}
async function status(){
  try{
    const s=await (await fetch('/status')).json();
    document.getElementById('perf').textContent=`panel ${s.fps.toFixed(0)} fps · draw ${s.render_ms.toFixed(1)} ms · output ${s.show_ms.toFixed(1)} ms`;
    t.textContent=s.title?`${s.playing?'▶':'⏸'} ${s.artist} — ${s.title}`:'Nothing playing';
  }catch(e){t.textContent='offline';}
  setTimeout(status,2000);
}
async function setRpm(v){
  const r=await fetch('/settings',{method:'POST',body:new URLSearchParams({rpm:v})});
  const s=await r.json();rpm.value=s.rpm;rpmValue.textContent=fmt(s.rpm);
}
async function settings(){
  const s=await (await fetch('/settings')).json();
  rpm.max=s.rpm_max;rpm.value=s.rpm;rpmValue.textContent=fmt(s.rpm);
  const presets=[['Stop',0],['33⅓',33.33],['45',45],['78',78],[`Default (${fmt(s.rpm_default)})`,s.rpm_default]];
  const box=document.getElementById('presets');
  for(const [label,v] of presets){const b=document.createElement('button');b.textContent=label;b.onclick=()=>setRpm(v);box.appendChild(b);}
}
const panelFields=['testPattern','brightness','colorOrder','clockMHz','clockPhase','latchBlanking','fm6126a','scanMode','scanSegment','scanSwapHalves','offsetX','offsetY'];
const panelStatus=document.getElementById('panelStatus');
function showPanel(p){
  for(const f of panelFields){const el=document.getElementById(f);
    if(el.type==='checkbox')el.checked=!!p[f];else el.value=typeof p[f]==='boolean'?(+p[f]):p[f];}
  document.getElementById('brightValue').textContent=p.brightness;
}
async function loadPanel(){showPanel(await (await fetch('/panel')).json());}
function afterPanelResponse(r){
  if(r.rebooting){waitForRestart();}else{showPanel(r.panel);panelStatus.textContent='Saved.';}
}
function waitForRestart(){
  panelStatus.textContent='Restarting board…';
  setTimeout(async function retry(){
    try{await loadPanel();panelStatus.textContent='Board restarted.';}catch(e){setTimeout(retry,1000);}
  },4000);
}
async function savePanel(){
  const body=new URLSearchParams();
  for(const f of panelFields){const el=document.getElementById(f);body.set(f,el.type==='checkbox'?(el.checked?1:0):el.value);}
  afterPanelResponse(await (await fetch('/panel',{method:'POST',body})).json());
}
document.getElementById('resetPanel').onclick=async()=>{
  if(!confirm('Reset all panel settings to their defaults?'))return;
  afterPanelResponse(await (await fetch('/panel/reset',{method:'POST'})).json());
};
document.getElementById('restartBoard').onclick=async()=>{
  await fetch('/restart',{method:'POST'});waitForRestart();
};
for(const f of panelFields){const el=document.getElementById(f);el.addEventListener('change',savePanel);}
document.getElementById('brightness').addEventListener('input',e=>document.getElementById('brightValue').textContent=e.target.value);
loadPanel();
const displayFields=['showRim','textMode','textContent','textFont','textPx'];
function showDisplay(d){
  const fonts=document.getElementById('textFont');
  if(!fonts.options.length)d.fonts.forEach((n,i)=>fonts.add(new Option(n,i)));
  document.getElementById('textPxValue').textContent=d.textPx;
  for(const f of displayFields){const el=document.getElementById(f);
    if(el.type==='checkbox')el.checked=!!d[f];else el.value=String(+d[f]);}
}
async function saveDisplay(){
  const body=new URLSearchParams();
  for(const f of displayFields){const el=document.getElementById(f);body.set(f,el.type==='checkbox'?(el.checked?1:0):el.value);}
  showDisplay(await (await fetch('/display',{method:'POST',body})).json());
}
for(const f of displayFields)document.getElementById(f).addEventListener('change',saveDisplay);
document.getElementById('textPx').addEventListener('input',e=>document.getElementById('textPxValue').textContent=e.target.value);
fetch('/display').then(r=>r.json()).then(showDisplay);
rpm.oninput=()=>rpmValue.textContent=fmt(rpm.value);
rpm.onchange=()=>setRpm(rpm.value);  // save on release, not every step
frame();status();settings();
</script></body></html>)HTML";

void writePanel(JsonObject out, const PanelConfig& p) {
  out["colorOrder"] = p.colorOrder;
  out["brightness"] = p.brightness;
  out["testPattern"] = p.testPattern;
  out["clockPhase"] = p.clockPhase;
  out["clockMHz"] = p.clockMHz;
  out["latchBlanking"] = p.latchBlanking;
  out["fm6126a"] = p.fm6126a;
  out["scanMode"] = p.scanMode;
  out["scanSegment"] = p.scanSegment;
  out["scanSwapHalves"] = p.scanSwapHalves;
  out["offsetX"] = p.offsetX;
  out["offsetY"] = p.offsetY;
}

void writeDisplay(JsonObject out, const DisplayConfig& d) {
  out["showRim"] = d.showRim;
  out["textMode"] = d.textMode;
  out["textContent"] = d.textContent;
  out["textFont"] = d.textFont;
  out["textPx"] = d.textPx;
  JsonArray fonts = out["fonts"].to<JsonArray>();
  for (int i = 0; i < TextLayer::fontCount(); ++i) fonts.add(TextLayer::fontName(i));
}

}  // namespace

void PreviewServer::begin() {
  latest_ = static_cast<Frame*>(heap_caps_calloc(1, sizeof(Frame), MALLOC_CAP_SPIRAM));
  sendBuffer_ = static_cast<Frame*>(heap_caps_calloc(1, sizeof(Frame), MALLOC_CAP_SPIRAM));
  if (!latest_ || !sendBuffer_) {
    LOG("preview: no PSRAM for frame buffers, preview disabled");
    return;
  }
  server_.on("/", HTTP_GET, [this] {
    server_.sendHeader("Cache-Control", "no-store");  // always serve the current UI after OTA
    server_.send(200, "text/html", kPage);
  });
  server_.on("/frame", HTTP_GET, [this] { sendFrame(); });
  server_.on("/status", HTTP_GET, [this] { sendStatus(); });
  server_.on("/settings", HTTP_GET, [this] { sendSettings(); });
  server_.on("/settings", HTTP_POST, [this] { updateSettings(); });
  server_.on("/panel", HTTP_GET, [this] { sendPanel(); });
  server_.on("/panel", HTTP_POST, [this] { updatePanel(); });
  server_.on("/panel/reset", HTTP_POST, [this] { resetPanel(); });
  server_.on("/display", HTTP_GET, [this] { sendDisplay(settings_.display()); });
  server_.on("/display", HTTP_POST, [this] { updateDisplay(); });
  server_.on("/restart", HTTP_POST, [this] {
    server_.send(200, "application/json", "{\"rebooting\":true}");
    rebootRequested_ = true;
  });
  if (*MATRIX_OTA_PASSWORD) {
    updater_.setup(&server_, "/update", "admin", MATRIX_OTA_PASSWORD);
    LOG("preview: firmware updates over Wi-Fi enabled at /update");
  } else {
    LOG("preview: MATRIX_OTA_PASSWORD not set, Wi-Fi updates disabled");
  }
  server_.begin();
  started_ = true;
  xTaskCreatePinnedToCore(taskEntry, "preview_http", kTaskStackBytes, this, kTaskPriority,
                          nullptr, kTaskCore);
  LOG("preview: http://%s/", WiFi.localIP().toString().c_str());
}

void PreviewServer::taskEntry(void* self) {
  auto* server = static_cast<PreviewServer*>(self);
  for (;;) {
    server->server_.handleClient();
    if (server->rebootRequested_) {
      delay(300);  // let the HTTP response reach the browser
      ESP.restart();
    }
    vTaskDelay(1);
  }
}

void PreviewServer::publish(const Frame& frame, uint32_t renderMicros, uint32_t showMicros) {
  renderMicros_ = renderMicros;
  showMicros_ = showMicros;
  frameCount_++;
  if (!started_) return;
  std::lock_guard<std::mutex> lock(frameMutex_);
  memcpy(latest_->rgb, frame.rgb, Frame::kBytes);
}

void PreviewServer::sendFrame() {
  {
    std::lock_guard<std::mutex> lock(frameMutex_);
    memcpy(sendBuffer_->rgb, latest_->rgb, Frame::kBytes);
  }
  server_.sendHeader("Cache-Control", "no-store");
  // send_P takes an explicit length, so it is safe for binary data.
  server_.send_P(200, "application/octet-stream", reinterpret_cast<const char*>(sendBuffer_->rgb),
                 Frame::kBytes);
}

void PreviewServer::sendStatus() {
  const PlaybackSnapshot snap = state_.get();
  JsonDocument doc;
  doc["playing"] = snap.isPlaying;
  doc["title"] = snap.title;
  doc["artist"] = snap.artist;
  doc["has_art"] = (bool)snap.art;
  doc["rssi_dbm"] = WiFi.RSSI();
  doc["uptime_s"] = millis() / 1000;
  doc["free_heap"] = ESP.getFreeHeap();
  doc["free_psram"] = ESP.getFreePsram();

  // Panel frame rate over the time since the previous /status call.
  static uint32_t lastMs = 0, lastCount = 0;
  static float fps = 0;
  const uint32_t nowMs = millis(), count = frameCount_;
  if (nowMs - lastMs >= kStatsWindowMs) {
    fps = (count - lastCount) * 1000.0f / (nowMs - lastMs);
    lastMs = nowMs;
    lastCount = count;
  }
  doc["fps"] = fps;
  doc["render_ms"] = renderMicros_ / 1000.0f;
  doc["show_ms"] = showMicros_ / 1000.0f;
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}

void PreviewServer::sendSettings() {
  JsonDocument doc;
  doc["rpm"] = settings_.rpm();
  doc["rpm_default"] = MATRIX_RPM;
  doc["rpm_max"] = MATRIX_RPM_MAX;
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}

void PreviewServer::updateSettings() {
  if (!server_.hasArg("rpm")) {
    server_.send(400, "text/plain", "missing rpm");
    return;
  }
  settings_.setRpm(server_.arg("rpm").toFloat());
  sendSettings();
}

void PreviewServer::sendPanel() {
  const PanelConfig p = settings_.panel();
  JsonDocument doc;
  writePanel(doc.to<JsonObject>(), p);
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}

void PreviewServer::updatePanel() {
  // Missing fields keep their current value, so clients can send just one.
  PanelConfig p = settings_.panel();
  if (server_.hasArg("colorOrder")) server_.arg("colorOrder").toCharArray(p.colorOrder, sizeof(p.colorOrder));
  if (server_.hasArg("brightness")) p.brightness = server_.arg("brightness").toInt();
  if (server_.hasArg("testPattern")) p.testPattern = server_.arg("testPattern").toInt();
  if (server_.hasArg("clockPhase")) p.clockPhase = server_.arg("clockPhase").toInt();
  if (server_.hasArg("clockMHz")) p.clockMHz = server_.arg("clockMHz").toInt();
  if (server_.hasArg("latchBlanking")) p.latchBlanking = server_.arg("latchBlanking").toInt();
  if (server_.hasArg("fm6126a")) p.fm6126a = server_.arg("fm6126a").toInt();
  if (server_.hasArg("scanMode")) p.scanMode = server_.arg("scanMode").toInt();
  if (server_.hasArg("scanSegment")) p.scanSegment = server_.arg("scanSegment").toInt();
  if (server_.hasArg("scanSwapHalves")) p.scanSwapHalves = server_.arg("scanSwapHalves").toInt();
  if (server_.hasArg("offsetX")) p.offsetX = constrain(server_.arg("offsetX").toInt(), -8, 8);
  if (server_.hasArg("offsetY")) p.offsetY = constrain(server_.arg("offsetY").toInt(), -8, 8);

  sendPanelResult(settings_.setPanel(p));
}

void PreviewServer::resetPanel() { sendPanelResult(settings_.resetPanel()); }

void PreviewServer::sendPanelResult(bool rebooting) {
  JsonDocument doc;
  doc["rebooting"] = rebooting;
  writePanel(doc["panel"].to<JsonObject>(), settings_.panel());
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
  if (rebooting) rebootRequested_ = true;
}

void PreviewServer::sendDisplay(const DisplayConfig& d) {
  JsonDocument doc;
  writeDisplay(doc.to<JsonObject>(), d);
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}

void PreviewServer::updateDisplay() {
  // Missing fields keep their current value.
  DisplayConfig d = settings_.display();
  if (server_.hasArg("showRim")) d.showRim = server_.arg("showRim").toInt();
  if (server_.hasArg("textMode")) d.textMode = server_.arg("textMode").toInt();
  if (server_.hasArg("textContent")) d.textContent = server_.arg("textContent").toInt();
  if (server_.hasArg("textFont")) d.textFont = server_.arg("textFont").toInt();
  if (server_.hasArg("textPx")) d.textPx = server_.arg("textPx").toInt();
  sendDisplay(settings_.setDisplay(d));
}
