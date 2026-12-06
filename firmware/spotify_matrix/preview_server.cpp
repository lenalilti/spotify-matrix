#include "preview_server.h"

#include <ArduinoJson.h>
#include <WiFi.h>

#include "log.h"

namespace {

constexpr const char kPage[] = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Spotify Matrix</title>
<style>
body{margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;
justify-content:center;gap:16px;background:#111;color:#ddd;font:15px system-ui,sans-serif}
canvas{width:384px;height:384px;image-rendering:pixelated;background:#000;border-radius:8px}
#track{min-height:1.4em;text-align:center}
</style></head><body>
<canvas id="c"></canvas><div id="track"></div>
<script>
const c=document.getElementById('c'),g=c.getContext('2d'),t=document.getElementById('track');
async function frame(){
  try{
    const b=new Uint8Array(await (await fetch('/frame')).arrayBuffer());
    const n=Math.round(Math.sqrt(b.length/3));c.width=c.height=n;
    const img=g.createImageData(n,n);
    for(let i=0,j=0;i<b.length;i+=3,j+=4){img.data[j]=b[i];img.data[j+1]=b[i+1];img.data[j+2]=b[i+2];img.data[j+3]=255;}
    g.putImageData(img,0,0);
  }catch(e){}
  setTimeout(frame,100);
}
async function status(){
  try{
    const s=await (await fetch('/status')).json();
    t.textContent=s.title?`${s.playing?'▶':'⏸'} ${s.artist} — ${s.title}`:'Nothing playing';
  }catch(e){t.textContent='offline';}
  setTimeout(status,2000);
}
frame();status();
</script></body></html>)HTML";

}  // namespace

void PreviewServer::begin() {
  server_.on("/", HTTP_GET, [this] { server_.send(200, "text/html", kPage); });
  server_.on("/frame", HTTP_GET, [this] {
    server_.sendHeader("Cache-Control", "no-store");
    // send_P takes an explicit length, so it is safe for binary data.
    server_.send_P(200, "application/octet-stream", reinterpret_cast<const char*>(frame_.rgb),
                   Frame::kBytes);
  });
  server_.on("/status", HTTP_GET, [this] { sendStatus(); });
  server_.begin();
  started_ = true;
  LOG("preview: http://%s/", WiFi.localIP().toString().c_str());
}

void PreviewServer::handle() {
  if (started_) server_.handleClient();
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
  String body;
  serializeJson(doc, body);
  server_.send(200, "application/json", body);
}
