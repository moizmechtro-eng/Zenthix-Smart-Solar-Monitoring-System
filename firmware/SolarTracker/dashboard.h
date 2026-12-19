#pragma once
// Complete offline dashboard, served from flash.
// Keep this header in the same folder as SolarTracker.ino.
const char DASHBOARD[] PROGMEM = R"TRACKER(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#f3f5f4">
<title>Solar Tracker Dashboard</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#f3f5f4;color:#142f25;font:16px/1.4 "Segoe UI",system-ui,sans-serif}
main{max-width:900px;margin:0 auto;padding:16px 12px 28px}
header,.log-head,.actions{display:flex;justify-content:space-between;align-items:center;gap:8px}
h1,h2,p,figure{margin:0}
h1{font-size:20px;line-height:27px;font-weight:700}
#clock{display:block;line-height:22px;margin-top:4px}
#connection{background:#e9edea;color:#42574c;border-radius:18px;padding:4px 10px;font-size:13px;white-space:nowrap}
#connection.online{background:#dcf4e4;color:#166534}
#connection.offline{background:#ffe5de;color:#943729}
h2{font-size:16px;line-height:22px;margin:18px 0 8px}
.grid{display:grid;grid-template-columns:repeat(5,minmax(0,1fr));gap:10px}
.card{min-width:0;background:#fff;border-radius:12px;padding:12px;box-shadow:0 1px 5px #142f250d}
.grid article{min-height:80px;overflow-wrap:anywhere}
.label,figcaption{display:block;font-size:13px;line-height:22px;color:#60646e}
strong{display:block;margin-top:4px;font-size:23px;font-weight:700;line-height:30px}
.sensors label{display:block;line-height:23px}
progress{width:100%;height:16px;display:block;margin:4px 0 0;accent-color:#0877ee}
.graphs{grid-template-columns:repeat(3,minmax(0,1fr))}
.plot{display:block;width:100%;height:150px}
.log-head{margin:7px 0 6px;align-items:flex-end;flex-wrap:wrap}
.log-head h2{margin:0}
.actions{gap:5px}
button{font:13px "Segoe UI",sans-serif;border:none;border-radius:8px;background:#166832;color:white;padding:8px 14px;min-height:34px;cursor:pointer}
button:disabled{opacity:.55;cursor:default}
button:enabled:hover{background:#105527}
button:focus-visible,.table-wrap:focus-visible{outline:3px solid #247be8;outline-offset:2px}
.table-wrap{overflow-x:auto}
table{border-collapse:collapse;text-align:right;font-size:12px;line-height:17.5px;width:100%;white-space:nowrap}
th,td{padding:6px;border-bottom:1px solid #e5e8e6}



@media(max-width:820px){
  .grid{grid-template-columns:repeat(3,minmax(0,1fr))}
  .graphs{grid-template-columns:repeat(2,minmax(0,1fr))}
  strong{font-size:21px}
}
@media(max-width:560px){
  main{padding:12px 10px 22px}
  header{align-items:flex-start}
  h1{font-size:18px;line-height:24px}
  #clock{font-size:13px;line-height:19px}
  #connection{padding:4px 8px;font-size:12px}
  .grid{grid-template-columns:repeat(2,minmax(0,1fr));gap:8px}
  .graphs{grid-template-columns:minmax(0,1fr)}
  .card{padding:10px}
  .grid article{min-height:72px}
  strong{font-size:clamp(17px,5vw,21px);line-height:1.25}

  .log-head{margin-top:14px;align-items:center}
  button{padding:8px 11px;min-height:38px}
  .table-wrap{padding:6px}
}
@media(max-width:340px){header{flex-wrap:wrap}.label{font-size:12px}button{padding:7px 9px}}
@media(orientation:landscape) and (max-height:500px){.payment img{max-width:78vh}}
</style>
</head>
<body>
<main>
  <header>
    <div><h1><span aria-hidden="true">&#9728;&#65038;</span> Solar Tracker Dashboard</h1><time id="clock"></time></div>
    <span id="connection" role="status">Connecting…</span>
  </header>
  <section>
    <h2>Live readings</h2>
    <div class="grid">
      <article class="card"><span class="label">Panel voltage</span><strong id="volts">--</strong></article>
      <article class="card"><span class="label">Panel current</span><strong id="mA">--</strong></article>
      <article class="card"><span class="label">Generated power</span><strong id="mW">--</strong></article>
      <article class="card"><span class="label">Energy</span><strong id="mWh">--</strong></article>
      <article class="card"><span class="label">Panel angle</span><strong id="angle">--</strong></article>
      <article class="card"><span class="label">Tracking status</span><strong id="tracking">--</strong></article>
      <article class="card"><span class="label">If A is brighter</span><strong id="towardA">--</strong></article>
      <article class="card"><span class="label">Output</span><strong id="output">--</strong></article>
      <article class="card"><span class="label">ESP32 uptime</span><strong id="uptime">--</strong></article>
    </div>
  </section>
  <section>
    <h2>Light sensors and servo</h2>
    <div class="card sensors">
      <label for="barA">LDR A: <span id="a">--</span></label><progress id="barA" max="4095" value="0"></progress>
      <label for="barB">LDR B: <span id="b">--</span></label><progress id="barB" max="4095" value="0"></progress>
      <label for="barAngle">Servo angle: <span id="servo">--</span></label><progress id="barAngle" max="75" value="0"></progress>
    </div>
  </section>
  <section>
    <h2>Graphs (last 2 minutes)</h2>
    <div class="grid graphs">
      <figure class="card"><figcaption>Voltage (V)</figcaption><canvas class="plot" id="gV" role="img"></canvas></figure>
      <figure class="card"><figcaption>Current (mA)</figcaption><canvas class="plot" id="gI" role="img"></canvas></figure>
      <figure class="card"><figcaption>Power (mW)</figcaption><canvas class="plot" id="gP" role="img"></canvas></figure>
      <figure class="card"><figcaption>LDR A (orange) / B (blue)</figcaption><canvas class="plot" id="gLight" role="img"></canvas></figure>
      <figure class="card"><figcaption>Servo angle</figcaption><canvas class="plot" id="gAngle" role="img"></canvas></figure>
    </div>
  </section>
  <section>
    <h2>Session statistics</h2>
    <div class="grid">
      <article class="card"><span class="label">Peak voltage</span><strong id="peakV">--</strong></article>
      <article class="card"><span class="label">Average voltage</span><strong id="avgV">--</strong></article>
      <article class="card"><span class="label">Peak current</span><strong id="peakI">--</strong></article>
      <article class="card"><span class="label">Average current</span><strong id="avgI">--</strong></article>
      <article class="card"><span class="label">Peak power</span><strong id="peakP">--</strong></article>
      <article class="card"><span class="label">Average power</span><strong id="avgP">--</strong></article>
      <article class="card"><span class="label">Samples</span><strong id="count">0</strong></article>
    </div>
  </section>
  <section>
    <div class="log-head">
      <h2 id="logHeading">Data log</h2>
      <div class="actions">
        <button type="button" id="download" disabled>Download CSV</button>
        <button type="button" id="clear" disabled>Clear</button>
      </div>
    </div>
    <div class="card table-wrap" role="region" tabindex="0" aria-labelledby="logHeading">
      <table>
        <thead><tr><th>Date and time</th><th>V</th><th>mA</th><th>mW</th><th>LDR A</th><th>LDR B</th><th>Angle</th></tr></thead>
        <tbody id="log"></tbody>
      </table>
    </div>
  </section>
  <!-- Payment section omitted in the academic copy. -->
</main>
<script>
'use strict';
const el = id => document.getElementById(id);
const put = (id, value) => { el(id).textContent = value; };
const LIMIT = 600, WINDOW_MS = 120000;
const MAX_ANGLE = Number(el('barAngle').max);
const readings = [];
const metrics = [['volts','V',' V'], ['mA','I',' mA'], ['mW','P',' mW']];
const charts = [['gV','volts'], ['gI','mA'], ['gP','mW'], ['gLight','a','b'], ['gAngle','angle']];
const fields = ['volts','mA','mW','a','b','angle'];
const stamp = new Intl.DateTimeFormat('en-US', {weekday:'long', month:'long', day:'numeric',year:'numeric',hour:'numeric',minute:'2-digit',second:'2-digit',hour12:true});
const localTime = new Intl.DateTimeFormat('en-US', {year:'numeric',month:'numeric',day:'numeric',hour:'numeric',minute:'2-digit',second:'2-digit',hour12:true});
const pad = n => String(n).padStart(2,'0');
const number = Number.isFinite;
function uptime(s) {
  return [Math.floor(s/3600),Math.floor(s/60)%60,s%60].map(pad).join(':');
}
function clock(t) {
  el('clock').dateTime = new Date(t).toISOString();
  put('clock',stamp.format(t));
}
function connection(label, style) {
  if (el('connection').textContent !== label) put('connection',label);
  el('connection').className = style;
}
function validSample(d) {
  return d && [d.a,d.b].every(n => Number.isInteger(n) && n>=0 && n<=4095)
    && Number.isInteger(d.angle) && d.angle>=0 && d.angle<=MAX_ANGLE
    && metrics.every(([key]) => d[key] === null || number(d[key]));
}
function display(d) {
  const last = readings[readings.length-1];
  for (const [key,,unit] of metrics) put(key,number(d[key]) ? d[key]+unit : '--');
  put('mWh',number(d.mWh) ? d.mWh+' mWh' : '--');
  put('angle',d.angle+'°');
  put('tracking',d.tracking);
  put('output',d.output);
  put('uptime',uptime(d.uptime));
  // Only infer the direction when a move toward A was observed.
  const moved = last && d.tracking==='Toward A' && d.angle!==last.angle;
  put('towardA',moved ? (d.angle>last.angle ? 'Increases' : 'Decreases') : '--');
  put('a',d.a); put('b',d.b); put('servo',d.angle);
  el('barA').value = d.a; el('barB').value = d.b; el('barAngle').value = d.angle;
}
function clearLive() {
  for (const id of ['volts','mA','mW','mWh','angle','tracking','towardA','output','uptime','a','b','servo']) put(id,'--');
  for (const id of ['barA','barB','barAngle']) el(id).value = 0;
}
function plot(canvas, keys, recent, now) {
  const width = canvas.clientWidth, height = canvas.clientHeight;
  if (!width || !height) return;
  const ratio = Math.min(window.devicePixelRatio||1,3);
  canvas.width = Math.round(width*ratio);
  canvas.height = Math.round(height*ratio);
  const ctx = canvas.getContext('2d');
  ctx.scale(canvas.width/width,canvas.height/height);
  ctx.font = '11px "Segoe UI",sans-serif';
  ctx.fillStyle = '#535860';
  const data = [];
  for (const r of recent) for (const key of keys) if (number(r[key])) data.push(r[key]);
  const title = canvas.previousElementSibling.textContent;
  if (!data.length) {
    ctx.fillText('Waiting for readings',2,17);
    canvas.setAttribute('aria-label',title+' — waiting for readings');
    return;
  }
  const lo = Math.min(...data), hi = Math.max(...data);
  const minLabel = 'min '+lo.toFixed(1), maxLabel = 'max '+hi.toFixed(1);
  canvas.setAttribute('aria-label',title+', '+maxLabel+', '+minLabel);
  ctx.fillText(maxLabel,2,10);
  ctx.fillText(minLabel,2,height-3);
  const start = now-WINDOW_MS;
  const scaleX = t => 1+(width-2)*(t-start)/WINDOW_MS;
  const scaleY = v => hi===lo ? height/2 : 16+(height-34)*(hi-v)/(hi-lo);
  keys.forEach((key,i) => {
    ctx.strokeStyle = i===0 ? '#df851f' : '#2563d7';
    ctx.lineWidth = 1.8;
    ctx.lineJoin = 'round'; ctx.lineCap = 'round';
    ctx.beginPath();
    let last = null;
    for (const r of recent) {
      if (!number(r[key])) {last=null; continue;}
      const x = scaleX(r.t), y = scaleY(r[key]);
      if (!last || r.t-last.t>2500) {ctx.moveTo(x,y);ctx.lineTo(x+0.01,y);}
      else ctx.lineTo(x,y);
      last = r;
    }
    ctx.stroke();
  });
}
function drawCharts(now) {
  const recent = readings.filter(r => r.t>=now-WINDOW_MS && r.t<=now);
  for (const [id,...keys] of charts) plot(el(id),keys,recent,now);
}
function statistics() {
  for (const [key,suffix,unit] of metrics) {
    const data = readings.map(r => r[key]).filter(number);
    const avg = data.reduce((a,b) => a+b,0)/data.length;
    put('peak'+suffix,data.length ? Math.max(...data).toFixed(2)+unit : '--');
    put('avg'+suffix,data.length ? (Math.abs(avg)<0.005?0:avg).toFixed(2)+unit : '--');
  }
  put('count',readings.length);
}
function logRows() {
  const body = el('log');
  body.textContent = '';
  for (const r of readings.slice(-20).reverse()) {
    const row = body.insertRow();
    row.insertCell().textContent = localTime.format(r.t);
    for (const key of fields) row.insertCell().textContent = r[key]===null ? '--' : r[key];
  }
  el('download').disabled = el('clear').disabled = !readings.length;
}
function drawHistory(now) {
  drawCharts(now);
  statistics();
  logRows();
}
function addSample(d,t) {
  const row = {t};
  for (const key of fields) row[key] = d[key];
  readings.push(row);
  if (readings.length>LIMIT) readings.shift();
}
function csv() {
  const lines = ['Date and time,V,mA,mW,LDR A,LDR B,Angle'];
  for (const r of readings) {
    const date = new Date(r.t);
    const dt = date.getFullYear()+'-'+pad(date.getMonth()+1)+'-'+pad(date.getDate())+' '+
               pad(date.getHours())+':'+pad(date.getMinutes())+':'+pad(date.getSeconds());
    lines.push([dt,...fields.map(key => r[key])].join(','));
  }
  return lines.join('\r\n')+'\r\n';
}
function controls(filename, onClear, getTime) {
  el('download').onclick = () => {
    if (!readings.length) return;
    const url = URL.createObjectURL(new Blob([csv()],{type:'text/csv;charset=utf-8'}));
    const link = document.createElement('a');
    link.href = url; link.download = filename;
    document.body.appendChild(link); link.click(); link.remove();
    setTimeout(()=>URL.revokeObjectURL(url),30000);
  };
  el('clear').onclick = () => {
    if (!readings.length || !confirm('Clear the graphs, statistics and data log in this tab?')) return;
    readings.length = 0; onClear(); drawHistory(getTime());
  };
  window.addEventListener('resize',()=>drawCharts(getTime()));
}
// History stays in this tab. The tracker continues to operate even if nobody has the page open.
const storageKey = 'SolarTracker.log.75.v1';
function save() {
  try {
    if (readings.length) sessionStorage.setItem(storageKey,JSON.stringify(readings));
    else sessionStorage.removeItem(storageKey);
  } catch (_) { /* Storage may be disabled. In-memory logging still works. */ }
}
function restore() {
  try {
    const saved = JSON.parse(sessionStorage.getItem(storageKey));
    if (Array.isArray(saved)) {
      const now = Date.now();
      for (const r of saved.slice(-LIMIT)) if (validSample(r) && number(r.t) && r.t>0 && r.t<=now) addSample(r,r.t);
    }
  } catch (_) {}
}
async function refresh() {
  const started = Date.now();
  const controller = new AbortController();
  const timer = setTimeout(()=>controller.abort(),2500);
  try {
    const response = await fetch('/api/status',{cache:'no-store',signal:controller.signal});
    if (!response.ok) throw new Error('Status request failed');
    const d = await response.json();
    if (!validSample(d) || !number(d.mWh) || !Number.isInteger(d.uptime) ||
        typeof d.tracking!=='string' || typeof d.output!=='string') throw new Error('Invalid reading');
    const now = Date.now();
    display(d);
    connection('Live','online');
    addSample(d,now);
    save();
    drawHistory(now);
  } catch (_) {
    connection('Offline','offline');
    clearLive();
    drawCharts(Date.now());
  } finally {
    clearTimeout(timer);
    setTimeout(refresh,Math.max(200,1000-(Date.now()-started)));
  }
}
controls('solar-tracker.csv',save,Date.now);
restore();
drawHistory(Date.now());
clock(Date.now());
setInterval(()=>clock(Date.now()),1000);
refresh();

</script>
</body>
</html>
)TRACKER";
