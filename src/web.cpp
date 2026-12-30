#include "web.h"

#include <ArduinoJson.h>
#include <WebServer.h>
#include <WiFiManager.h>

#include <algorithm>

#include "app.h"
#include "config.h"
#include "ota.h"

static WebServer server(80);

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>TrainDisplay</title>
<style>
:root{--bg:#0d1017;--card:#171c28;--text:#e8eaf0;--dim:#8b90a0;--acc:#2f7bff;--ok:#50dc6e;--bad:#ff5050}
*{box-sizing:border-box}body{margin:0;font:15px system-ui,sans-serif;background:var(--bg);color:var(--text)}
main{max-width:560px;margin:auto;padding:16px}h1{font-size:22px}h2{font-size:16px;margin:0 0 12px}h3{font-size:14px;margin:18px 0 6px}
section{background:var(--card);border-radius:12px;padding:16px;margin-bottom:16px}
input,button{font:inherit;border-radius:8px;border:1px solid #2a3142;background:#0d1017;color:var(--text);padding:8px 10px}
input[type=text],input[type=url]{width:100%}input[type=number]{width:80px}
button{background:var(--acc);border:0;cursor:pointer;padding:10px 16px}button.ghost{background:#2a3142}
ul{list-style:none;margin:8px 0 0;padding:0}li{padding:8px 10px;border-radius:8px;cursor:pointer}li:hover{background:#232a3a}
.row{display:flex;gap:12px;align-items:center;flex-wrap:wrap;margin:8px 0}.dim{color:var(--dim)}
.chips label{display:inline-flex;gap:6px;align-items:center;margin:4px 12px 4px 0}
table{width:100%;border-collapse:collapse}td{padding:4px 6px;border-bottom:1px solid #232a3a}
#msg{margin-left:8px}
.line{margin:10px 0}.line>label{display:flex;gap:8px;align-items:center}
.badge{min-width:48px;text-align:center;border-radius:6px;padding:2px 6px;font-weight:600}
.dirs label{display:block;margin:6px 0 6px 28px}
#stations li{display:flex;gap:8px;align-items:center;cursor:default}#stations li span{flex:1}
#stations button{padding:4px 10px}.cur{color:var(--ok);font-size:13px}
.add{display:flex;gap:8px}.add input{flex:1;min-width:0}.add input#addLine,.add input#exLine{flex:0 0 90px}
#excludes li{display:flex;gap:8px;align-items:center;cursor:default;padding:4px 10px}#excludes li span{flex:1}#excludes button{padding:4px 10px}
</style></head><body><main>
<h1>TrainDisplay</h1>
<section><h2>Stations</h2>
<div class="dim">Switch with the buttons on the display (long press: screen on/off).</div>
<ul id="stations"></ul>
<div class="row"><input type="text" id="q" placeholder="Add a station, e.g. Berlin Alexanderplatz" autocomplete="off"></div>
<ul id="results"></ul></section>
<section id="filters"><h2>Filters <span class="dim" id="filtersFor"></span></h2>
<h3>Transport types</h3><div class="chips" id="products"></div>
<h3>Platforms</h3>
<div class="row"><input type="text" id="platforms" placeholder="e.g. 1,2 — empty = all platforms"></div>
<h3>Walking time</h3>
<div class="row"><label><input type="number" id="walk" min="0" max="60"> min</label><span class="dim">Departures you can't reach in time are hidden.</span></div>
<h3>Lines &amp; directions</h3>
<div class="dim">Tick what you want to see. Nothing ticked = all lines.</div>
<div id="lines"></div>
<div class="dim" style="margin-top:12px">Add a line that isn't running right now (direction optional, part of the name is enough):</div>
<div class="add row"><input type="text" id="addLine" placeholder="RE19"><input type="text" id="addDir" placeholder="Direction, e.g. Arnhem" list="dirList"><button class="ghost" onclick="addLine()">Add</button></div>
<h3>Exclude</h3>
<div class="dim">Hide a line, a destination, or a line to a specific destination (part of the name is enough).</div>
<ul id="excludes"></ul>
<div class="add row"><input type="text" id="exLine" placeholder="Line (any)"><input type="text" id="exDir" placeholder="Destination (any)" list="dirList"><button class="ghost" onclick="addExclude()">Exclude</button></div>
<datalist id="dirList"></datalist></section>
<section><h2>Display</h2>
<div class="row"><label>Brightness <input type="range" id="bright" min="10" max="255"></label></div>
<div class="row"><label><input type="checkbox" id="night"> Night mode (screen off)</label>
<label>from <input type="number" id="nStart" min="0" max="23"></label>
<label>to <input type="number" id="nEnd" min="0" max="23"></label> h</div></section>
<section><h2>Advanced</h2>
<label class="dim">Your contact (e-mail or website), sent to Transitous with each request as their usage policy asks</label>
<div class="row"><input type="text" id="contact" placeholder="you@example.org"></div>
<label class="dim">API base URL (Transitous / MOTIS 2)</label>
<div class="row"><input type="url" id="api"></div>
<div class="row"><button class="ghost" onclick="resetWifi()">Reset Wi-Fi</button></div></section>
<section><h2>Firmware updates</h2>
<div class="dim" id="fw"></div>
<label class="dim" id="uHelp">Update URL: a folder containing the .txt version file and .bin firmware. Leave empty to turn updates off.</label>
<div class="row"><input type="url" id="uUrl" placeholder="https://example.org/traindisplay"></div>
<div class="add row"><input type="text" id="uUser" placeholder="User" autocomplete="off"><input type="password" id="uPass" autocomplete="new-password"></div>
<div class="dim">Checks daily after 03:00. Holding both buttons for 2 s also checks.
Use https:// with a Let's Encrypt certificate; the device verifies it.</div>
<div class="row"><button class="ghost" onclick="checkUpdate()">Save &amp; check now</button><span id="uStatus" class="dim"></span></div></section>
<div class="row"><button onclick="save()">Save</button><span id="msg" class="dim"></span></div>
<section><h2>Now on the display</h2><table id="deps"></table><div id="err" style="color:var(--bad)"></div></section>
<p class="dim">Departure data: <a style="color:inherit" href="https://transitous.org/sources/" target="_blank">Transitous and its data sources</a>, © OpenStreetMap contributors.</p>
</main><script>
const $=id=>document.getElementById(id);
let cfg={},editing=-1,linesFor=-1,lastCombos=[],lastDeps=[];
// Transport types ticked in the form (falls back to the saved value)
function typeMask(){const b=[...document.querySelectorAll('#products input')];
  return b.length?b.reduce((m,c)=>c.checked?m|(1<<c.dataset.bit):m,0):(cur()?cur().products:-1)}
const typeOn=p=>p==null||p<0||!!(typeMask()&(1<<p));
function renderDeps(){const t=$('deps');t.innerHTML='';
  lastDeps.filter(d=>typeOn(d.product)).forEach(d=>{const tr=t.insertRow();tr.style.opacity=d.visible?1:.35;
    [d.time,d.line,d.direction,d.platform,d.cancelled?'cancelled':(d.delay>0?'+'+d.delay:'')].forEach(v=>tr.insertCell().textContent=v)})}
const cur=()=>cfg.stations[cfg.current];
async function load(){
  cfg=await (await fetch('/api/config')).json();editing=-1;linesFor=-1;
  $('bright').value=cfg.brightness;$('night').checked=cfg.nightEnabled;
  $('nStart').value=cfg.nightStart;$('nEnd').value=cfg.nightEnd;$('api').value=cfg.apiBase;$('contact').value=cfg.contact;
  $('uUrl').value=cfg.updateUrl;$('uUser').value=cfg.updateUser;$('uPass').value='';
  $('uPass').placeholder=cfg.updatePassSet?'Password (saved, unchanged)':'Password';
  $('uHelp').textContent='Update URL: a folder containing '+cfg.board+'.txt (version) and '+cfg.board+'.bin (firmware). Leave empty to turn updates off.';
  renderStations();status(true);
}
function btn(text,cls,fn){const b=document.createElement('button');b.textContent=text;if(cls)b.className=cls;b.onclick=fn;return b}
function renderStations(){
  const ul=$('stations');ul.innerHTML='';
  if(!cfg.stations.length){const li=document.createElement('li');li.className='dim';li.textContent='No stations yet – search below to add one.';ul.append(li)}
  cfg.stations.forEach((s,i)=>{const li=document.createElement('li'),n=document.createElement('span');
    n.textContent=(i+1)+'. '+s.name;li.append(n);
    if(i===cfg.current){const c=document.createElement('span');c.className='cur';c.style.flex='0';c.textContent='● on display';li.append(c)}
    else li.append(btn('Show','ghost',()=>show(i)));
    li.append(btn('✕','ghost',()=>removeStation(i)));ul.append(li)});
  renderStationSettings();
}
// Per-station settings (types, platforms, walking time) for the station on display
function renderStationSettings(){
  const s=cur();$('filters').style.display=s?'':'none';editing=s?cfg.current:-1;
  if(!s)return;
  $('filtersFor').textContent='– '+s.name;
  const p=$('products');p.innerHTML='';
  cfg.productLabels.forEach((label,i)=>{const l=document.createElement('label'),c=document.createElement('input');
    c.type='checkbox';c.checked=!!(s.products&(1<<i));c.dataset.bit=i;
    c.onchange=()=>{if(linesFor>=0){collect();renderLines(lastCombos)}renderDeps()};l.append(c,label);p.append(l)});
  $('platforms').value=s.platforms||'';$('walk').value=s.walk||0;
  renderExcludes();
}
function renderExcludes(){
  const ul=$('excludes'),s=cur();ul.innerHTML='';if(!s)return;
  (s.excludes||[]).forEach((f,i)=>{const li=document.createElement('li'),t=document.createElement('span');
    t.textContent='✕ '+(f.line||'any line')+(f.direction?' → '+f.direction:' (all destinations)');
    li.append(t,btn('Remove','ghost',()=>{s.excludes.splice(i,1);renderExcludes()}));ul.append(li)});
}
function addExclude(){
  const line=$('exLine').value.trim(),dir=$('exDir').value.trim(),s=cur();
  if((!line&&!dir)||!s)return;
  s.excludes=s.excludes||[];
  if(!s.excludes.some(f=>f.line===line&&f.direction===dir))s.excludes.push({line,direction:dir});
  $('exLine').value='';$('exDir').value='';renderExcludes();
}
function collect(){
  if(editing>=0&&cfg.stations[editing]){const s=cfg.stations[editing];
    s.products=[...document.querySelectorAll('#products input')].reduce((m,c)=>c.checked?m|(1<<c.dataset.bit):m,0);
    s.platforms=$('platforms').value.trim();s.walk=+$('walk').value||0}
  if(linesFor>=0&&cfg.stations[linesFor])
    cfg.stations[linesFor].lines=[...document.querySelectorAll('#lines input:checked')].map(c=>({line:c.dataset.line,direction:c.dataset.dir,product:+c.dataset.prod}));
}
function switchTo(i){linesFor=-1;cfg.current=i;$('lines').textContent='Loading…';renderStations();save()}
function show(i){collect();switchTo(i)}
function removeStation(i){
  if(!confirm('Remove '+cfg.stations[i].name+'?'))return;
  collect();editing=-1;cfg.stations.splice(i,1);
  let c=cfg.current;if(i<c)c--;if(c>=cfg.stations.length)c=Math.max(0,cfg.stations.length-1);
  switchTo(c);
}
function renderLines(combos){
  lastCombos=combos;
  const sel=cur()?cur().lines:[],groups=new Map(),allDirs=new Set();
  const add=(line,dir,bg,fg,prod)=>{if(!groups.has(line))groups.set(line,{dirs:new Set(),prod:-1});
    const g=groups.get(line);if(dir)g.dirs.add(dir);if(bg&&!g.bg){g.bg=bg;g.fg=fg}if(prod!=null&&prod>=0)g.prod=prod};
  const selected=line=>sel.some(f=>f.line===line);
  combos.forEach(c=>{if(!typeOn(c.product)&&!selected(c.line))return;
    add(c.line,c.direction,c.bg,c.fg,c.product);allDirs.add(c.direction)});
  sel.forEach(f=>add(f.line,f.direction,null,null,f.product));
  const dl=$('dirList');dl.innerHTML='';
  [...allDirs].sort().forEach(d=>{const o=document.createElement('option');o.value=d;dl.append(o)});
  const box=$('lines');box.innerHTML='';linesFor=cfg.current;
  if(!groups.size){box.textContent=cur()?'No departures right now.':'Add a station first.';return}
  [...groups.keys()].sort((a,b)=>a.localeCompare(b,undefined,{numeric:true})).forEach(line=>{
    const g=groups.get(line),div=document.createElement('div'),head=document.createElement('label'),
      all=document.createElement('input'),badge=document.createElement('span'),dirs=document.createElement('div');
    div.className='line';dirs.className='dirs';
    if(!typeOn(g.prod)){div.style.opacity=.4;div.title='Transport type not ticked above – hidden on the display'}
    all.type='checkbox';all.dataset.line=line;all.dataset.dir='';all.dataset.prod=g.prod;
    all.checked=sel.some(f=>f.line===line&&!f.direction);
    badge.className='badge';badge.textContent=line;
    badge.style.background='#'+(g.bg||'3a4152');badge.style.color='#'+(g.fg||'ffffff');
    head.append(all,badge,'all directions');
    [...g.dirs].sort().forEach(d=>{const l=document.createElement('label'),c=document.createElement('input');
      c.type='checkbox';c.dataset.line=line;c.dataset.dir=d;c.dataset.prod=g.prod;
      c.checked=!all.checked&&sel.some(f=>f.line===line&&f.direction===d);c.disabled=all.checked;
      l.append(c,' → '+d);dirs.append(l)});
    all.onchange=()=>dirs.querySelectorAll('input').forEach(c=>{c.disabled=all.checked;if(all.checked)c.checked=false});
    div.append(head,dirs);box.append(div)});
}
function addLine(){
  const line=$('addLine').value.trim(),dir=$('addDir').value.trim();
  if(!line||!cur())return;
  collect();
  const l=cur().lines;
  if(!l.some(f=>f.line===line&&f.direction===dir))l.push({line,direction:dir});
  $('addLine').value='';$('addDir').value='';renderLines(lastCombos);
}
let timer;$('q').oninput=()=>{clearTimeout(timer);timer=setTimeout(search,400)};
async function search(){
  const q=$('q').value.trim(),ul=$('results');ul.innerHTML='';
  if(q.length<2)return;
  const li=document.createElement('li');li.className='dim';li.textContent='Searching…';ul.append(li);
  const r=await fetch('/api/search?q='+encodeURIComponent(q));
  if(!r.ok){li.textContent='Search failed: '+await r.text();return}
  const list=await r.json();ul.innerHTML='';
  if(!list.length){li.textContent='No stations found';ul.append(li)}
  list.forEach(s=>{const e=document.createElement('li'),sub=document.createElement('div');
    sub.className='dim';sub.textContent=[s.area,s.modes].filter(Boolean).join(' · ');
    e.append(s.name,sub);
    e.onclick=()=>{
      if(cfg.stations.length>=cfg.maxStations){alert('Maximum of '+cfg.maxStations+' stations reached.');return}
      collect();cfg.stations.push({id:s.id,name:s.name,lines:[],excludes:[],products:(1<<cfg.productLabels.length)-1,walk:0,platforms:''});
      ul.innerHTML='';$('q').value='';switchTo(cfg.stations.length-1)};
    ul.append(e)});
}
async function save(){
  collect();
  const body={stations:cfg.stations,current:cfg.current,
    brightness:+$('bright').value,nightEnabled:$('night').checked,nightStart:+$('nStart').value,
    nightEnd:+$('nEnd').value,apiBase:$('api').value.trim(),contact:$('contact').value.trim(),
    updateUrl:$('uUrl').value.trim(),updateUser:$('uUser').value.trim(),updatePass:$('uPass').value};
  const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
  $('msg').textContent=r.ok?'Saved ✓':'Error: '+await r.text();
  setTimeout(()=>{$('msg').textContent=''},4000);
  setTimeout(()=>status(linesFor<0),2000);
}
async function status(withLines,tries=0){
  const s=await (await fetch('/api/status')).json();
  if(s.current!==cfg.current||s.stationCount!==cfg.stations.length){load();return}  // switched on the device
  if(withLines&&cur()&&s.stationId!==cur().id){if(tries<8)setTimeout(()=>status(true,tries+1),1500);return}
  $('err').textContent=s.error||'';
  $('fw').textContent='Installed: '+s.firmware;$('uStatus').textContent=s.update;
  if(withLines)renderLines(s.combos);
  lastDeps=s.departures;renderDeps();
}
setInterval(()=>status(false),20000);
async function checkUpdate(){
  await save();await fetch('/api/update-check',{method:'POST'});$('uStatus').textContent='Checking…';
  let n=0;const poll=async()=>{try{const s=await (await fetch('/api/status')).json();
    $('fw').textContent='Installed: '+s.firmware;$('uStatus').textContent=s.update}
    catch(e){$('uStatus').textContent='Installing, device restarts…'}
    if(++n<20)setTimeout(poll,3000)};setTimeout(poll,3000)}
async function resetWifi(){if(confirm('Forget Wi-Fi and restart into setup mode?'))await fetch('/api/reset-wifi',{method:'POST'})}
load();
</script></body></html>)HTML";

static void handleConfigGet() {
  JsonDocument d;
  d["current"] = config.current;
  d["maxStations"] = MAX_STATIONS;
  JsonArray stations = d["stations"].to<JsonArray>();
  for (const auto& st : config.stations) {
    JsonObject o = stations.add<JsonObject>();
    o["id"] = st.id;
    o["name"] = st.name;
    o["products"] = st.products;
    o["walk"] = st.walkMinutes;
    o["platforms"] = st.platforms;
    JsonArray lines = o["lines"].to<JsonArray>();
    for (const auto& f : st.lines) {
      JsonObject l = lines.add<JsonObject>();
      l["line"] = f.line;
      l["direction"] = f.direction;
      if (f.product >= 0) l["product"] = f.product;
    }
    JsonArray excl = o["excludes"].to<JsonArray>();
    for (const auto& f : st.excludes) {
      JsonObject l = excl.add<JsonObject>();
      l["line"] = f.line;
      l["direction"] = f.direction;
    }
  }
  d["apiBase"] = config.apiBase;
  d["contact"] = config.contact;
  d["brightness"] = config.brightness;
  d["nightEnabled"] = config.nightEnabled;
  d["nightStart"] = config.nightStart;
  d["nightEnd"] = config.nightEnd;
  d["updateUrl"] = config.updateUrl;
  d["updateUser"] = config.updateUser;
  d["updatePassSet"] = config.updatePass.length() > 0;  // never sent back
  d["board"] = firmwareBoard();
  JsonArray labels = d["productLabels"].to<JsonArray>();  // index = bit in Station::products
  for (int i = 0; i < NUM_PRODUCTS; i++) labels.add(PRODUCT_LABELS[i]);
  String out;
  serializeJson(d, out);
  server.send(200, "application/json", out);
}

static void handleConfigPost() {
  JsonDocument d;
  if (deserializeJson(d, server.arg("plain"))) {
    server.send(400, "text/plain", "invalid JSON");
    return;
  }
  if (d["stations"].is<JsonArray>()) {
    config.stations.clear();
    for (JsonObject o : d["stations"].as<JsonArray>()) {
      if (config.stations.size() >= MAX_STATIONS) break;
      Station st;
      st.id = o["id"] | "";
      st.name = o["name"] | "";
      if (st.id.isEmpty()) continue;
      if (o["products"].is<int>()) st.products = o["products"].as<int>() & Station().products;
      if (o["walk"].is<int>()) st.walkMinutes = constrain(o["walk"].as<int>(), 0, 60);
      st.platforms = o["platforms"] | "";
      st.platforms.trim();
      for (JsonObject f : o["lines"].as<JsonArray>()) {
        if (st.lines.size() >= MAX_LINE_FILTERS) break;
        String line = f["line"] | "";
        int product = f["product"] | -1;
        if (product < -1 || product >= NUM_PRODUCTS) product = -1;
        if (line.length()) st.lines.push_back({line, f["direction"] | "", (int8_t)product});
      }
      for (JsonObject f : o["excludes"].as<JsonArray>()) {
        if (st.excludes.size() >= MAX_LINE_FILTERS) break;
        String line = f["line"] | "", dir = f["direction"] | "";
        line.trim();
        dir.trim();
        if (line.length() || dir.length()) st.excludes.push_back({line, dir, -1});
      }
      config.stations.push_back(st);
    }
  }
  if (d["current"].is<int>()) config.current = d["current"].as<int>();
  if (config.current >= config.stations.size()) config.current = 0;
  if (d["apiBase"].is<const char*>()) {
    String api = d["apiBase"].as<const char*>();
    while (api.endsWith("/")) api.remove(api.length() - 1);
    if (api.length()) config.apiBase = api;
  }
  if (d["contact"].is<const char*>()) {
    config.contact = d["contact"].as<const char*>();
    config.contact.replace("\r", "");  // keep the User-Agent header well-formed
    config.contact.replace("\n", "");
  }
  if (d["updateUrl"].is<const char*>()) {
    config.updateUrl = d["updateUrl"].as<const char*>();
    config.updateUrl.trim();
    while (config.updateUrl.endsWith("/")) config.updateUrl.remove(config.updateUrl.length() - 1);
  }
  if (d["updateUser"].is<const char*>()) {
    config.updateUser = d["updateUser"].as<const char*>();
    config.updateUser.trim();
    if (config.updateUser.isEmpty()) config.updatePass = "";  // clearing the user removes the login
  }
  if (d["updatePass"].is<const char*>() && strlen(d["updatePass"]) > 0) {
    config.updatePass = d["updatePass"].as<const char*>();  // empty = keep the saved one
  }
  if (d["brightness"].is<int>()) config.brightness = constrain(d["brightness"].as<int>(), 10, 255);
  if (d["nightEnabled"].is<bool>()) config.nightEnabled = d["nightEnabled"];
  if (d["nightStart"].is<int>()) config.nightStart = constrain(d["nightStart"].as<int>(), 0, 23);
  if (d["nightEnd"].is<int>()) config.nightEnd = constrain(d["nightEnd"].as<int>(), 0, 23);
  saveConfig();
  requestRefresh();
  server.send(200, "text/plain", "ok");
}

static void handleSearch() {
  String q = server.arg("q");
  q.trim();
  if (q.length() < 2) {
    server.send(200, "application/json", "[]");
    return;
  }
  String json, error;
  if (!searchStations(q, json, error)) {
    server.send(502, "text/plain", error);
    return;
  }
  server.send(200, "application/json", json);
}

static String hex565(uint16_t c) {
  char b[7];
  snprintf(b, sizeof(b), "%02x%02x%02x", (c >> 11) << 3, ((c >> 5) & 0x3F) << 2, (c & 0x1F) << 3);
  return b;
}

static void handleStatus() {
  JsonDocument d;
  d["error"] = currentError();
  d["current"] = config.current;
  d["stationCount"] = config.stations.size();
  d["stationId"] = departuresStationId();
  d["firmware"] = firmwareVersion();
  d["update"] = otaStatus();  // which station the departures below belong to
  JsonArray arr = d["departures"].to<JsonArray>();
  JsonArray combos = d["combos"].to<JsonArray>();  // unique line+direction pairs
  std::vector<String> seen;
  for (const auto& dep : currentDepartures()) {
    String key = dep.line + '\t' + dep.direction;
    if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
      seen.push_back(key);
      JsonObject c = combos.add<JsonObject>();
      c["line"] = dep.line;
      c["direction"] = dep.direction;
      c["product"] = dep.product;
      if (dep.hasColor) {
        c["bg"] = hex565(dep.bgColor);
        c["fg"] = hex565(dep.fgColor);
      }
    }
    JsonObject o = arr.add<JsonObject>();
    o["visible"] = isVisible(dep);
    o["product"] = dep.product;
    char buf[6];
    struct tm t;
    localtime_r(&dep.when, &t);
    strftime(buf, sizeof(buf), "%H:%M", &t);
    o["time"] = buf;
    o["line"] = dep.line;
    o["direction"] = dep.direction;
    o["platform"] = dep.platform;
    o["delay"] = dep.delayMin;
    o["cancelled"] = dep.cancelled;
  }
  String out;
  serializeJson(d, out);
  server.send(200, "application/json", out);
}

static void handleResetWifi() {
  server.send(200, "text/plain", "restarting");
  delay(500);
  WiFiManager wm;
  wm.resetSettings();
  ESP.restart();
}

void webBegin() {
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", PAGE); });
  server.on("/api/config", HTTP_GET, handleConfigGet);
  server.on("/api/config", HTTP_POST, handleConfigPost);
  server.on("/api/search", HTTP_GET, handleSearch);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/reset-wifi", HTTP_POST, handleResetWifi);
  server.on("/api/update-check", HTTP_POST, [] {
    otaRequest();
    server.send(200, "text/plain", "ok");
  });
  server.onNotFound([] { server.send(404, "text/plain", "not found"); });
  server.begin();
}

void webLoop() { server.handleClient(); }
