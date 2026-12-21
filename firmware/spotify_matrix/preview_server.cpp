#include "preview_server.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "log.h"
#include "record_renderer.h"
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
:root{--w:min(384px,94vw)}
body{margin:0;padding:16px 0 32px;display:flex;flex-direction:column;align-items:center;
gap:14px;background:#111;color:#ddd;font:15px system-ui,sans-serif}
canvas{width:var(--w);height:var(--w);image-rendering:pixelated;background:#000;border-radius:8px}
#track{min-height:1.4em;text-align:center;width:var(--w)}
#perf{color:#777;font-size:12px}
.tabs{display:flex;width:var(--w);border-bottom:1px solid #333}
.tabs button{flex:1;background:none;border:none;border-bottom:2px solid transparent;border-radius:0;padding:10px 0;color:#999}
.tabs button.on{color:#fff;border-bottom-color:#e0a030}
.tab{display:none;width:var(--w);box-sizing:border-box;flex-direction:column;gap:12px}
.tab.on{display:flex}
.presets{display:flex;gap:8px;flex-wrap:wrap;justify-content:center}
button{background:#222;color:#ddd;border:1px solid #444;border-radius:6px;padding:6px 12px;font:inherit;cursor:pointer}
button:hover{background:#333}
.grid{display:grid;grid-template-columns:auto 1fr;gap:10px 12px;align-items:center}
input[type=range]{width:100%}
textarea{box-sizing:border-box;width:100%;font:inherit}
select,input[type=number],input[type=text],input[type=password],textarea{background:#222;color:#ddd;border:1px solid #444;border-radius:4px;padding:6px}
.hint{color:#888;font-size:12px}
</style></head><body>
<canvas id="c"></canvas><div id="track"></div><div id="perf"></div>
<nav class="tabs">
  <button data-tab="playing" class="on">Playing</button><button data-tab="text">Text</button><button data-tab="idle">Idle</button>
  <button data-tab="message">Message</button><button data-tab="wifi">Wi-Fi</button><button data-tab="panel">Panel</button>
</nav>

<section class="tab on" id="tab-playing">
  <label for="rpm">Speed: <b id="rpmValue">-</b> RPM</label>
  <input id="rpm" type="range" min="0" step="0.5">
  <div class="presets" id="presets"></div>
  <div class="grid">
    <label for="showRim">Outer lip</label><input id="showRim" type="checkbox">
  </div>
</section>

<section class="tab" id="tab-text">
  <div class="grid">
    <label for="textMode">Layout</label><select id="textMode">
      <option value="0">Off</option><option value="1">Under the disc</option><option value="2">Around the disc</option><option value="3">Band across the disc</option><option value="4">Box in the middle</option></select>
    <label for="textShow">Show song</label><select id="textShow">
      <option value="0">All the time</option><option value="1">A few seconds after each change</option></select>
    <label for="textContent">Song text</label><select id="textContent">
      <option value="0">Song - Artist</option><option value="1">Song</option><option value="2">Artist</option></select>
    <label for="textFont">Font</label><select id="textFont"></select>
    <label for="textPx">Size <b id="textPxValue"></b> px</label><input id="textPx" type="range" min="3" max="16" step="1">
    <label for="textX">Left / right <b id="textXValue"></b></label><input id="textX" type="range" step="1">
    <label for="textY">Down / up <b id="textYValue"></b></label><input id="textY" type="range" step="1">
    <label for="textDrift">Drift around</label><input id="textDrift" type="checkbox">
    <label for="karaoke">Karaoke</label><input id="karaoke" type="checkbox">
    <label for="karaokeStyle">Karaoke look</label><select id="karaokeStyle">
      <option value="0">Lines over the record</option><option value="1">Full screen</option><option value="2">Full screen, tilted</option></select>
    <label for="karaokeColor">Karaoke colour</label><input id="karaokeColor" type="color">
    <label for="karaokeRandom">Random colour per line</label><input id="karaokeRandom" type="checkbox">
  </div>
  <div class="presets"><button id="centreText">Centre</button></div>
  <div class="hint">Everything here applies to the song and to messages; messages always stay up until cleared. 0, 0 is the middle of the matrix. Text around the disc turns with the record instead of moving. Karaoke shows synced lyrics from LRCLIB when the song has them, else the song name. Over the record: the current line with the next one dimmed. Full screen: lyrics wrap to the width, the sung line lights up and the next lines wait below; tilted puts them on a receding plane. Full screen uses the font and size above.</div>
</section>

<section class="tab" id="tab-idle">
  <div class="grid">
    <label for="idleMode">When nothing is playing</label><select id="idleMode">
      <option value="0">Empty record</option><option value="3">Fish tank</option><option value="4">Orange glow</option>
      <option value="5">My picture</option><option value="6">Hanukkiah</option><option value="1">70s scenes</option><option value="2">Blank screen</option></select>
  </div>
  <div class="grid" id="nightBox"><label for="hanukkahNight">Night of Hanukkah</label><select id="hanukkahNight">
    <option>1</option><option>2</option><option>3</option><option>4</option><option>5</option><option>6</option><option>7</option><option>8</option></select></div>
  <div id="imageBox">
    <div class="grid">
      <label for="imageFile">Picture</label><input id="imageFile" type="file" accept="image/*">
      <label for="imageFit">Fit</label><select id="imageFit">
        <option value="cover">Fill (crop edges)</option><option value="contain">Whole picture (black bars)</option></select>
    </div>
    <div class="hint" id="imageStatus"></div>
  </div>
  <div class="presets"><button id="clearImage">Clear saved picture</button></div>
  <div class="hint">A message from the Message tab shows on top of whichever you pick.</div>
</section>

<section class="tab" id="tab-message">
  <textarea id="message" maxlength="120" rows="3" placeholder="Your own message, shown instead of the song name"></textarea>
  <div class="presets"><button id="showMessage">Show message</button><button id="clearMessage">Clear</button></div>
  <div class="hint">Uses the layout, font and position from the Text tab (a band if the layout is Off or on idle screens). Each line break starts a new line, up to <b id="maxLines"></b> lines; around the disc they join into one. Stays up until cleared.</div>
</section>

<section class="tab" id="tab-wifi">
  <div id="wifiStatus"></div>
  <div><b>Saved networks</b> <span class="hint">(joined automatically when in range)</span></div>
  <div id="wifiSaved"></div>
  <div class="presets"><button id="wifiScan">Find networks</button></div>
  <div id="wifiFound"></div>
  <div class="grid">
    <label for="wifiSsid">Network</label><input id="wifiSsid" type="text" autocapitalize="off">
    <label for="wifiPassword">Password</label><input id="wifiPassword" type="password">
  </div>
  <div class="presets"><button id="wifiSave">Save network</button></div>
  <div class="hint">If no saved network is in range, the board opens its own Wi-Fi called <b id="setupName"></b>: join it from your phone and this page opens to pick a network.</div>
</section>

<section class="tab" id="tab-panel">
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
  <label for="colorDepth">Colour depth *</label><select id="colorDepth">
    <option value="8">8-bit (smoothest)</option><option value="7">7-bit</option><option value="6">6-bit</option><option value="5">5-bit (fastest)</option></select>
</div>
<div class="hint">Changes apply immediately. * Restarts the board (about 5 s).</div>
<div class="presets">
  <button id="resetPanel">Reset panel settings</button>
  <button id="restartBoard">Restart board</button>
</div>
<div class="hint" id="panelStatus"></div>
</section>
<script>
const c=document.getElementById('c'),g=c.getContext('2d'),t=document.getElementById('track');
const rpm=document.getElementById('rpm'),rpmValue=document.getElementById('rpmValue');
const fmt=v=>(+v).toFixed(1).replace(/\.0$/,'');
// The board serves every open page from one small task, so the preview runs
// at a modest rate (preview_fps from /status) and stops while hidden.
let frameMs=100;
const hiddenWaitMs=1000;
async function frame(){
  if(document.hidden){setTimeout(frame,hiddenWaitMs);return;}
  const start=performance.now();
  try{
    const b=new Uint8Array(await (await fetch('/frame')).arrayBuffer());
    const n=Math.round(Math.sqrt(b.length/3));c.width=c.height=n;
    const img=g.createImageData(n,n);
    for(let i=0,j=0;i<b.length;i+=3,j+=4){img.data[j]=b[i];img.data[j+1]=b[i+1];img.data[j+2]=b[i+2];img.data[j+3]=255;}
    g.putImageData(img,0,0);
  }catch(e){}
  setTimeout(frame,Math.max(0,frameMs-(performance.now()-start)));
}
function spotifyText(s){
  const left=x=>{const h=Math.floor(x/3600),m=Math.floor(x%3600/60);return h?`${h}h ${m}m`:`${Math.max(1,m)}m`;};
  switch(s.spotify){
    case 'ok':return 'Nothing playing';
    case 'rate_limited':return `Spotify rate limit, retrying in ${left(s.spotify_retry_s)}`;
    case 'error':return `Spotify error: ${s.spotify_error||'unknown'}`;
    case 'no_wifi':return 'Waiting for Wi-Fi';
    default:return 'Connecting to Spotify…';
  }
}
async function status(){
  if(document.hidden){setTimeout(status,hiddenWaitMs);return;}
  try{
    const s=await (await fetch('/status')).json();
    if(s.preview_fps>0)frameMs=1000/s.preview_fps;
    document.getElementById('perf').textContent=`panel ${s.fps.toFixed(0)} fps · draw ${s.render_ms.toFixed(1)} ms · output ${s.show_ms.toFixed(1)} ms`;
    t.textContent=s.title?`${s.playing?'▶':'⏸'} ${s.artist} — ${s.title}${s.listener?` · ${s.listener}`:''}`:spotifyText(s);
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
const panelFields=['testPattern','brightness','colorOrder','clockMHz','clockPhase','latchBlanking','fm6126a','scanMode','scanSegment','scanSwapHalves','offsetX','offsetY','colorDepth'];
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
const displayFields=['showRim','idleMode','hanukkahNight','textMode','textShow','textContent','textFont','textPx','textX','textY','textDrift','karaoke','karaokeStyle','karaokeColor','karaokeRandom'];
const signed=v=>v>0?`+${v}`:`${v}`;
let displayState={};
function showDisplay(d){
  displayState=d;updateImageBox(d);
  const fonts=document.getElementById('textFont');
  if(!fonts.options.length)d.fonts.forEach((n,i)=>fonts.add(new Option(n,i)));
  document.getElementById('textPxValue').textContent=d.textPx;
  for(const f of ['textX','textY']){const el=document.getElementById(f);el.min=-d.maxTextOffset;el.max=d.maxTextOffset;
    document.getElementById(f+'Value').textContent=signed(d[f]);}
  document.getElementById('maxLines').textContent=d.maxLines;
  const msg=document.getElementById('message');if(document.activeElement!==msg)msg.value=d.message;
  for(const f of displayFields){const el=document.getElementById(f);
    if(el.type==='checkbox')el.checked=!!d[f];else if(el.type==='color')el.value=d[f];else el.value=String(+d[f]);}
}
async function saveDisplay(){
  const body=new URLSearchParams();
  for(const f of displayFields){const el=document.getElementById(f);body.set(f,el.type==='checkbox'?(el.checked?1:0):el.value);}
  showDisplay(await (await fetch('/display',{method:'POST',body})).json());
}
for(const f of displayFields)document.getElementById(f).addEventListener('change',saveDisplay);
document.getElementById('textPx').addEventListener('input',e=>document.getElementById('textPxValue').textContent=e.target.value);
for(const f of ['textX','textY'])document.getElementById(f).addEventListener('input',e=>document.getElementById(f+'Value').textContent=signed(+e.target.value));
document.getElementById('centreText').onclick=()=>{document.getElementById('textX').value=0;document.getElementById('textY').value=0;saveDisplay();};
async function sendMessage(text){
  showDisplay(await (await fetch('/display',{method:'POST',body:new URLSearchParams({message:text})})).json());
}
document.getElementById('showMessage').onclick=()=>sendMessage(document.getElementById('message').value);
document.getElementById('clearMessage').onclick=()=>{document.getElementById('message').value='';sendMessage('');};
// Picture upload: the browser decodes and resizes, the board gets raw RGB pixels.
const imageStatus=document.getElementById('imageStatus');
function updateImageBox(d){
  document.getElementById('imageBox').style.display=d.idleMode==5?'':'none';
  document.getElementById('nightBox').style.display=d.idleMode==6?'':'none';
  document.getElementById('clearImage').disabled=!d.hasImage;
  imageStatus.textContent=d.hasImage?'A picture is saved on the board.':'No picture yet: choose one.';
}
async function uploadImage(){
  const file=document.getElementById('imageFile').files[0];if(!file)return;
  imageStatus.textContent='Uploading…';
  const n=displayState.imagePx,bmp=await createImageBitmap(file);
  const cv=document.createElement('canvas');cv.width=cv.height=n;const cx=cv.getContext('2d');
  const k=(document.getElementById('imageFit').value==='cover'?Math.max:Math.min)(n/bmp.width,n/bmp.height);
  const w=bmp.width*k,h=bmp.height*k;
  cx.fillStyle='#000';cx.fillRect(0,0,n,n);cx.imageSmoothingQuality='high';
  cx.drawImage(bmp,(n-w)/2,(n-h)/2,w,h);
  const px=cx.getImageData(0,0,n,n).data,rgb=new Uint8Array(n*n*3);
  for(let i=0,j=0;i<px.length;i+=4,j+=3){rgb[j]=px[i];rgb[j+1]=px[i+1];rgb[j+2]=px[i+2];}
  const form=new FormData();form.append('image',new Blob([rgb]),'image.rgb');
  const r=await fetch('/image',{method:'POST',body:form});
  if(r.ok){showDisplay(await r.json());imageStatus.textContent='Picture saved.';}
  else imageStatus.textContent='Upload failed: '+await r.text();
}
document.getElementById('imageFile').onchange=uploadImage;
document.getElementById('imageFit').onchange=uploadImage;
document.getElementById('clearImage').onclick=async()=>{
  showDisplay(await (await fetch('/image/clear',{method:'POST'})).json());
  document.getElementById('imageFile').value='';
};
fetch('/display').then(r=>r.json()).then(showDisplay);
rpm.oninput=()=>rpmValue.textContent=fmt(rpm.value);
rpm.onchange=()=>setRpm(rpm.value);  // save on release, not every step
// Tabs: remember the last one so a reload (or phone shortcut) opens it again.
function openTab(name){
  for(const b of document.querySelectorAll('.tabs button'))b.classList.toggle('on',b.dataset.tab===name);
  for(const t of document.querySelectorAll('.tab'))t.classList.toggle('on',t.id==='tab-'+name);
  localStorage.setItem('tab',name);
}
for(const b of document.querySelectorAll('.tabs button'))b.onclick=()=>openTab(b.dataset.tab);
if(document.getElementById('tab-'+localStorage.getItem('tab')))openTab(localStorage.getItem('tab'));
// Wi-Fi tab.
const esc=s=>s.replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
function showWifi(w){
  document.getElementById('setupName').textContent=w.setupSsid;
  document.getElementById('wifiStatus').innerHTML=w.setupMode
    ?'<b>Setup mode:</b> no saved network in range. Pick one below.'
    :w.online?`Connected to <b>${esc(w.ssid)}</b> (${w.ip}, signal ${w.rssi} dBm)`:'Not connected';
  const box=document.getElementById('wifiSaved');box.innerHTML='';
  for(const n of w.saved){
    const row=document.createElement('div');row.className='presets';
    row.innerHTML=`<span>${esc(n)}</span>`;
    const b=document.createElement('button');b.textContent='Forget';
    b.onclick=async()=>{if(confirm('Forget '+n+'?'))showWifi(await (await fetch('/wifi/forget',{method:'POST',body:new URLSearchParams({ssid:n})})).json());};
    row.appendChild(b);box.appendChild(row);
  }
  if(w.defaultSsid){const d=document.createElement('div');d.className='hint';d.textContent='Built in from .env: '+w.defaultSsid;box.appendChild(d);}
  if(w.setupMode)openTab('wifi');
}
async function loadWifi(){try{showWifi(await (await fetch('/wifi')).json());}catch(e){}}
document.getElementById('wifiScan').onclick=async()=>{
  const box=document.getElementById('wifiFound');box.textContent='Searching…';
  const list=await (await fetch('/wifi/scan')).json();box.innerHTML='';
  for(const n of list){
    const b=document.createElement('button');b.textContent=`${n.ssid} (${n.rssi} dBm${n.open?', open':''})`;
    b.onclick=()=>{document.getElementById('wifiSsid').value=n.ssid;document.getElementById('wifiPassword').focus();};
    box.appendChild(b);
  }
  if(!list.length)box.textContent='No networks found.';
};
document.getElementById('wifiSave').onclick=async()=>{
  const ssid=document.getElementById('wifiSsid').value.trim();if(!ssid)return;
  const r=await fetch('/wifi/save',{method:'POST',body:new URLSearchParams({ssid,password:document.getElementById('wifiPassword').value})});
  if(!r.ok){alert(await r.text());return;}
  document.getElementById('wifiPassword').value='';showWifi(await r.json());
};
loadWifi();
frame();status();settings();
</script></body></html>)HTML";

void writePanel(JsonObject out, const PanelConfig& p) {
  out["colorOrder"] = String(p.colorOrder);  // copied: p may be a temporary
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
  out["colorDepth"] = p.colorDepth;
}

// Must match HTTPUpdateServer's list: collectHeaders replaces, not appends.
const char* kOriginHeaders[] = {"Origin", "Host"};

void writeDisplay(JsonObject out, const DisplayConfig& d) {
  out["showRim"] = d.showRim;
  out["textMode"] = d.textMode;
  out["textShow"] = d.textShow;
  out["textContent"] = d.textContent;
  out["textFont"] = d.textFont;
  out["textPx"] = d.textPx;
  out["textX"] = d.textX;
  out["textY"] = d.textY;
  out["textDrift"] = d.textDrift;
  out["karaoke"] = d.karaoke;
  out["karaokeStyle"] = d.karaokeStyle;
  char color[8];
  snprintf(color, sizeof(color), "#%06lX", (unsigned long)d.karaokeColor);
  out["karaokeColor"] = String(color);  // copied: color is a local buffer
  out["karaokeRandom"] = d.karaokeRandom;
  out["maxTextOffset"] = DisplayConfig::kMaxTextOffset;
  out["maxLines"] = RecordText::kMaxLines;
  out["idleMode"] = d.idleMode;
  out["hanukkahNight"] = d.hanukkahNight;
  out["message"] = String(d.message);  // copied: d may be a temporary
  out["imagePx"] = kFrameSize;
  JsonArray fonts = out["fonts"].to<JsonArray>();
  for (int i = 0; i < TextLayer::fontCount(); ++i) fonts.add(TextLayer::fontName(i));
}

}  // namespace

// True if the request is addressed to this board by its .local name or an
// address of its own. Checking Host blocks DNS rebinding, where another
// site's name resolves here.
bool PreviewServer::addressedToUs() {
  String host = server_.header("Host");
  if (host.endsWith(":80")) host.remove(host.length() - 3);
  host.toLowerCase();
  return wifi_.isOwnHost(host);
}

// Setup mode: phones probe some other site to detect a captive portal; send
// them to the setup page instead.
void PreviewServer::redirectToSetup() {
  server_.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
  server_.send(302, "text/plain", "");
}

// A browser sends Origin on cross-site POSTs; tools like curl send none.
bool PreviewServer::sameOrigin() {
  if (!addressedToUs()) return false;
  const String origin = server_.header("Origin");
  return origin.isEmpty() || origin == "http://" + server_.header("Host");
}

// Reads are refused under a foreign Host too, so a rebound site cannot read
// status or Wi-Fi details.
void PreviewServer::onGet(const char* path, std::function<void()> handler) {
  server_.on(path, HTTP_GET, [this, handler] {
    if (addressedToUs()) return handler();
    if (wifi_.setupMode()) return redirectToSetup();
    server_.send(403, "text/plain", "Unknown host");
  });
}

void PreviewServer::onPost(const char* path, std::function<void()> handler) {
  server_.on(path, HTTP_POST, [this, handler] {
    if (!sameOrigin()) {
      server_.send(403, "text/plain", "Cross-site request refused");
      return;
    }
    handler();
  });
}

void PreviewServer::begin() {
  latest_ = static_cast<Frame*>(heap_caps_calloc(1, sizeof(Frame), MALLOC_CAP_SPIRAM));
  sendBuffer_ = static_cast<Frame*>(heap_caps_calloc(1, sizeof(Frame), MALLOC_CAP_SPIRAM));
  if (!latest_ || !sendBuffer_) {
    LOG("preview: no PSRAM for frame buffers, preview disabled");
    return;
  }
  onGet("/wifi", [this] { sendWifi(); });
  onGet("/wifi/scan", [this] { sendWifiScan(); });
  onPost("/wifi/save", [this] {
    if (!wifi_.saveNetwork(server_.arg("ssid"), server_.arg("password"))) {
      server_.send(400, "text/plain", "Could not save: name missing or the list is full (forget one first)");
      return;
    }
    sendWifi();
  });
  onPost("/wifi/forget", [this] {
    wifi_.forgetNetwork(server_.arg("ssid"));
    sendWifi();
  });
  server_.onNotFound([this] {
    if (wifi_.setupMode() && !addressedToUs()) return redirectToSetup();
    server_.send(404, "text/plain", "Not found");
  });
  server_.on("/", HTTP_GET, [this] {
    if (wifi_.setupMode() && !addressedToUs()) return redirectToSetup();
    server_.sendHeader("Cache-Control", "no-store");  // always serve the current UI after OTA
    server_.send(200, "text/html", kPage);
  });
  onGet("/frame", [this] { sendFrame(); });
  onGet("/status", [this] { sendStatus(); });
  onGet("/settings", [this] { sendSettings(); });
  onGet("/panel", [this] { sendPanel(); });
  onGet("/display", [this] { sendDisplay(settings_.display()); });
  // Changes are refused from other sites' pages (CSRF); see sameOrigin().
  server_.collectHeaders(kOriginHeaders, 2);
  onPost("/settings", [this] { updateSettings(); });
  onPost("/panel", [this] { updatePanel(); });
  onPost("/panel/reset", [this] { resetPanel(); });
  onPost("/display", [this] { updateDisplay(); });
  // Picture upload: the chunk handler streams into PSRAM, then the origin is
  // checked before anything is kept.
  server_.on("/image", HTTP_POST, [this] { finishImageUpload(); }, [this] { receiveImageChunk(); });
  onPost("/image/clear", [this] {
    image_.clear();
    sendDisplay(settings_.display());
  });
  onPost("/restart", [this] {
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
    server->wifi_.loop();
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
  if (!snap.listener.isEmpty()) doc["listener"] = snap.listener;
  doc["lyrics_lines"] = snap.lyrics ? snap.lyrics->lines.size() : 0;
  doc["lyrics_word_timed"] = snap.lyrics && snap.lyrics->wordTimed;
  doc["has_art"] = (bool)snap.art;
  const SpotifyHealth health = state_.health();
  doc["spotify"] = spotifyLinkName(health.link);
  if (!health.detail.isEmpty()) doc["spotify_error"] = health.detail;
  doc["spotify_calls"] = health.apiCalls;
  doc["spotify_token_calls"] = health.tokenCalls;
  if (health.link == SpotifyLink::kRateLimited) {
    const int32_t leftMs = (int32_t)(health.retryAtMs - millis());
    doc["spotify_retry_s"] = leftMs > 0 ? leftMs / 1000 : 0;
  }
  doc["rssi_dbm"] = WiFi.RSSI();
  doc["uptime_s"] = millis() / 1000;
  doc["free_heap"] = ESP.getFreeHeap();
  doc["preview_fps"] = MATRIX_PREVIEW_FPS;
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
  if (server_.hasArg("colorDepth")) p.colorDepth = server_.arg("colorDepth").toInt();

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
  doc["hasImage"] = image_.has();
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}

void PreviewServer::updateDisplay() {
  // Missing fields keep their current value.
  DisplayConfig d = settings_.display();
  if (server_.hasArg("showRim")) d.showRim = server_.arg("showRim").toInt();
  if (server_.hasArg("textMode")) d.textMode = server_.arg("textMode").toInt();
  if (server_.hasArg("textShow")) d.textShow = server_.arg("textShow").toInt();
  if (server_.hasArg("textContent")) d.textContent = server_.arg("textContent").toInt();
  if (server_.hasArg("textFont")) d.textFont = server_.arg("textFont").toInt();
  if (server_.hasArg("textPx")) d.textPx = server_.arg("textPx").toInt();
  // Clamp before narrowing to int8_t; sanitize() then applies the real range.
  auto offset = [this](const char* name) {
    return (int8_t)constrain(server_.arg(name).toInt(), -128, 127);
  };
  if (server_.hasArg("textX")) d.textX = offset("textX");
  if (server_.hasArg("textY")) d.textY = offset("textY");
  if (server_.hasArg("textDrift")) d.textDrift = server_.arg("textDrift").toInt();
  if (server_.hasArg("karaoke")) d.karaoke = server_.arg("karaoke").toInt();
  if (server_.hasArg("karaokeStyle")) d.karaokeStyle = server_.arg("karaokeStyle").toInt();
  if (server_.hasArg("karaokeColor")) {
    // "#RRGGBB" from the page's colour picker; the # is optional.
    String hex = server_.arg("karaokeColor");
    if (hex.startsWith("#")) hex.remove(0, 1);
    d.karaokeColor = strtoul(hex.c_str(), nullptr, 16);
  }
  if (server_.hasArg("karaokeRandom")) d.karaokeRandom = server_.arg("karaokeRandom").toInt();
  if (server_.hasArg("idleMode")) d.idleMode = server_.arg("idleMode").toInt();
  if (server_.hasArg("hanukkahNight")) d.hanukkahNight = server_.arg("hanukkahNight").toInt();
  if (server_.hasArg("message")) server_.arg("message").toCharArray(d.message, sizeof(d.message));
  sendDisplay(settings_.setDisplay(d));
}

void PreviewServer::receiveImageChunk() {
  HTTPUpload& up = server_.upload();
  if (up.status == UPLOAD_FILE_START) {
    if (!upload_) upload_ = static_cast<Frame*>(heap_caps_malloc(sizeof(Frame), MALLOC_CAP_SPIRAM));
    uploadBytes_ = 0;
  } else if (up.status == UPLOAD_FILE_WRITE && upload_) {
    // Anything past the frame size is counted but not stored, so it fails the size check.
    if (uploadBytes_ + up.currentSize <= Frame::kBytes) {
      memcpy(upload_->rgb + uploadBytes_, up.buf, up.currentSize);
    }
    uploadBytes_ += up.currentSize;
  }
}

void PreviewServer::finishImageUpload() {
  if (!sameOrigin()) {
    server_.send(403, "text/plain", "Cross-site request refused");
    return;
  }
  if (!upload_ || uploadBytes_ != Frame::kBytes) {
    server_.send(400, "text/plain", "Expected " + String(Frame::kBytes) + " bytes of RGB, got " +
                                        String(uploadBytes_));
    return;
  }
  image_.save(upload_->rgb);
  // Show it straight away.
  DisplayConfig d = settings_.display();
  d.idleMode = 5;
  sendDisplay(settings_.setDisplay(d));
}

void PreviewServer::sendWifi() {
  JsonDocument doc;
  doc["online"] = wifi_.online();
  doc["setupMode"] = wifi_.setupMode();
  doc["setupSsid"] = wifi_.setupSsid();
  doc["defaultSsid"] = WIFI_SSID;
  if (wifi_.online()) {
    doc["ssid"] = WiFi.SSID();
    doc["ip"] = WiFi.localIP().toString();
    doc["rssi"] = WiFi.RSSI();
  }
  JsonArray saved = doc["saved"].to<JsonArray>();
  for (const String& n : wifi_.savedNetworks()) saved.add(n);  // names only, never passwords
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}

void PreviewServer::sendWifiScan() {
  // Blocking scan (a few seconds); fine on the server task.
  const int found = WiFi.scanNetworks();
  JsonDocument doc;
  JsonArray list = doc.to<JsonArray>();
  for (int i = 0; i < found; ++i) {
    const String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;  // hidden networks
    bool duplicate = false;        // same name on several access points: keep the strongest
    for (JsonObject n : list) duplicate |= n["ssid"] == ssid;
    if (duplicate) continue;
    JsonObject n = list.add<JsonObject>();
    n["ssid"] = ssid;
    n["rssi"] = WiFi.RSSI(i);
    n["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}
