'use strict';
const $=s=>document.getElementById(s), all=s=>[...document.querySelectorAll(s)];
const fmt=(x,n=2)=>x==null?'—':x.toFixed(n);
const pad=x=>String(x).padStart(2,'0');
const clock=ms=>[ms/3600000,ms/60000%60,ms/1000%60].map(n=>pad(Math.floor(n))).join(':');
const timeOf=d=>[d.getHours(),d.getMinutes(),d.getSeconds()].map(pad).join(':');
const scale={v:['Voltage','V',3,'#267b50'],i:['Current','mA',1,'#357bb0'],p:['Power','mW',2,'#267b50'],e:['Energy','mWh',3,'#7959a5'],a:['LDR A','',0,'#cb861a'],b:['LDR B','',0,'#3274ad'],angle:['Servo angle','°',0,'#257953']};
let sim=new Tracker(), paused=false,key='p',cursor=null,windowSize=60;
let tick=performance.now(),rem=0;
function toggleMenu(open){
  $('links').classList.toggle('open',open);
  document.querySelector('.menu').setAttribute('aria-expanded',String(open));
}
document.querySelector('.menu').onclick=()=>toggleMenu(!$('links').classList.contains('open'));
document.addEventListener('click',e=>{if(!e.target.closest('.menu'))toggleMenu(false)});
document.addEventListener('keydown',e=>{if(e.key==='Escape')toggleMenu(false)});
function nav(){
  let current='overview';
  for(const id of ['workbench','hardware','plans','team'])if($(id).getBoundingClientRect().top<=125)current=id;
  if(innerHeight+scrollY>=document.documentElement.scrollHeight-30)current='team';
  all('nav a').forEach(link=>link.classList.toggle('selected',link.hash==='#'+current));
}
addEventListener('scroll',nav,{passive:true});nav();
const choose=(list,index)=>list.forEach((b,i)=>b.setAttribute('aria-pressed',String(index===i)));
all('#partTabs button').forEach((btn,i,buttons)=>btn.onclick=()=>{
  choose(buttons,i);all('.part').forEach((p,j)=>p.hidden=i!==j);
});
function setRange(id,out,value,unit){
  const el=$(id);el.value=value;$(out).textContent=value+unit;
  el.style.setProperty('--pct',100*(value-Number(el.min))/(el.max-el.min)+'%');
}
function controls(){
  setRange('light','lightValue',sim.light,'%');
  setRange('direction','directionValue',sim.direction,'°');
  setRange('servo','manualValue',sim.angle,'°');
  $('manualField').hidden=!sim.manual;
  choose([$('auto'),$('manual')],Number(sim.manual));
  $('shade').checked=sim.shade;$('fault').checked=sim.fault;
}
function refresh(){
  for(const k of ['p','v','i','e'])$('m'+k).textContent=fmt(sim[k],k==='v'?3:k==='e'?3:1);
  for(const k of ['a','b']){$(k).textContent=sim[k];$(k+'Bar').value=sim[k]}
  $('deg').textContent=sim.angle+'°';$('angleBar').value=sim.angle;
  $('led').classList.toggle('off',!sim.led);$('out').textContent=sim.output;
  $('status').textContent=sim.status;$('time').textContent=clock(sim.t);
  $('lampGroup').setAttribute('transform','rotate('+(sim.direction-37.5)+' 250 184)');
  $('lampGroup').style.opacity=sim.brightness;
  $('panelGroup').setAttribute('transform','rotate('+(sim.angle-37.5)+' 250 184)');
  $('figureState').textContent=paused?'Paused':sim.manual?'Manual':'Auto';
  $('lampRead').textContent=sim.direction+'°';$('servoRead').textContent=sim.angle+'°';
  $('errorRead').textContent=Math.abs(sim.angle-sim.direction)+'°';
}
function setPause(on){
  paused=on;tick=performance.now();
  $('pause').replaceChildren($(on?'playIcon':'pauseIcon').content.cloneNode(true));
  $('simBadge').innerHTML='<i></i>'+(on?'Simulation paused':'Browser simulation');
  $('simBadge').classList.toggle('off',on);
  refresh();
}
$('pause').onclick=()=>setPause(!paused);
$('reset').onclick=()=>$('resetDialog').showModal();
$('cancel').onclick=()=>$('resetDialog').close();
$('restart').onclick=()=>{
  sim=new Tracker(false);rem=0;cursor=null;setPause(false);controls();renderHistory();$('resetDialog').close();
};
function adjust(){
  controls();
  if(!paused)refresh();
}
for(const k of ['light','direction'])$(k).oninput=()=>{sim[k]=Number($(k).value);adjust()};
for(const k of ['shade','fault'])$(k).onchange=()=>{sim[k]=$(k).checked;adjust()};
$('manual').onclick=()=>{sim.manual=true;adjust()};
$('auto').onclick=()=>{sim.manual=false;adjust()};
$('servo').oninput=()=>{if(sim.manual){sim.angle=Number($('servo').value);adjust()}};
all('#signals button').forEach((btn,i,buttons)=>btn.onclick=()=>{
  choose(buttons,i);key=btn.dataset.key;cursor=null;draw();
});
$('window').onchange=()=>{windowSize=Number($('window').value);cursor=null;draw()};
const canvas=$('plot'),ctx=canvas.getContext('2d');
function draw(){
  const w=canvas.clientWidth,h=canvas.clientHeight;
  if(!w||!h)return;
  const dpr=Math.min(devicePixelRatio||1,3);
  canvas.width=Math.floor(w*dpr);canvas.height=Math.floor(h*dpr);
  ctx.scale(dpr,dpr);
  const rows=sim.log.slice(-windowSize-1),keys=key==='ab'?['a','b']:[key],unit=scale[keys[0]][1];
  const values=rows.flatMap(r=>keys.map(k=>r[k])).filter(v=>v!==null);
  const hi=key==='angle'?75:key==='ab'?4095:Math.max(1,...values)*1.1;
  const lo=key==='angle'||key==='ab'?0:Math.max(0,Math.min(...values,hi)-Math.max(.5,hi*.2));
  const left=w<400?39:49,right=w-14,top=18,base=h-29;
  const x=n=>right+(n-rows.length+1)/windowSize*(right-left),y=v=>base-(v-lo)/(hi-lo)*(base-top);
  ctx.font='11px Digits, monospace';ctx.textAlign='right';ctx.textBaseline='middle';
  for(let n=0;n<=4;n++){
    const v=lo+(hi-lo)*n/4,level=y(v);
    ctx.strokeStyle='#dfe7df';ctx.setLineDash([4,4]);ctx.beginPath();ctx.moveTo(left,level);ctx.lineTo(right,level);ctx.stroke();
    ctx.fillStyle='#5c7065';ctx.fillText(hi>50?String(Math.round(v)):String(+v.toFixed(1)),left-7,level);
  }
  ctx.textAlign='center';
  for(let i=0;i<=4;i++){
    const delta=windowSize*(4-i)/4;
    ctx.fillText(i===4?'now':'−'+Number(delta.toFixed(1))+'s',left+(right-left)*i/4,base+19);
  }
  ctx.setLineDash([]);
  for(const k of keys){
    const color=scale[k][3],grad=ctx.createLinearGradient(0,top,0,base);
    grad.addColorStop(0,color+'38');grad.addColorStop(1,color+'02');
    ctx.lineJoin='round';ctx.lineCap='round';ctx.lineWidth=2.5;ctx.strokeStyle=color;
    let start=null;
    for(let i=0;i<rows.length;i++){
      const v=rows[i][k];if(v===null)continue;
      if(start===null){ctx.beginPath();ctx.moveTo(x(i),y(v));start=i}
      else ctx.lineTo(x(i),y(v));
      if(i===rows.length-1||rows[i+1][k]===null){
        ctx.stroke();ctx.lineTo(x(i),base);ctx.lineTo(x(start),base);ctx.closePath();
        ctx.fillStyle=grad;ctx.fill();
        ctx.beginPath();ctx.arc(x(i),y(v),4.5,0,2*Math.PI);ctx.fillStyle=color;ctx.fill();
        ctx.save();ctx.strokeStyle='white';ctx.lineWidth=2;ctx.stroke();ctx.restore();start=null;
      }
    }
  }
  const tip=$('tip');
  tip.hidden=cursor===null;
  const info=r=>keys.map(k=>scale[k][0]+' '+fmt(r[k],scale[k][2])+(r[k]===null?'':' '+scale[k][1])).join('\n');
  if(cursor!==null){
    const index=Math.max(0,Math.min(rows.length-1,Math.round((cursor-right)/(right-left)*windowSize)+rows.length-1));
    const px=x(index),r=rows[index];
    ctx.strokeStyle='#577a68';ctx.lineWidth=1;ctx.setLineDash([3,3]);ctx.beginPath();ctx.moveTo(px,top);ctx.lineTo(px,base);ctx.stroke();
    tip.textContent=timeOf(r.date)+'\n'+info(r);
    tip.style.left=Math.max(0,px+tip.offsetWidth+12>w?px-tip.offsetWidth-10:px+10)+'px';
  }
  const last=rows[rows.length-1];
  const legend=keys.map(k=>'<i style="background:'+scale[k][3]+'"></i>'+scale[k][0]).join(' ');
  $('legend').innerHTML=legend+(unit?' ('+unit+')':'')+' · 1 Hz';
  canvas.setAttribute('aria-label','Last '+windowSize+' seconds of simulated data. Latest sample '+info(last));
  if(!values.length){
    ctx.fillStyle='#4a6256';ctx.font='14px DM';ctx.fillText('Meter offline',w/2,h/2);
  }
}
canvas.onpointermove=e=>{cursor=e.clientX-canvas.getBoundingClientRect().left;draw()};
canvas.onpointerleave=canvas.onblur=()=>{cursor=null;draw()};
canvas.onkeydown=e=>{
  if(!['ArrowLeft','ArrowRight','Escape'].includes(e.key))return;
  e.preventDefault();
  cursor=e.key==='Escape'?null:Math.min(canvas.clientWidth-14,Math.max(40,(cursor??(canvas.clientWidth-14))+(canvas.clientWidth-60)/windowSize*(e.key==='ArrowLeft'?-1:1)));draw();
};
new ResizeObserver(draw).observe(canvas);
function spark(k){
  const rows=sim.log.slice(-48),vals=rows.map(r=>r[k]).filter(v=>v!==null);
  const max=Math.max(...vals),min=Math.min(...vals);
  let line='',area='',start=null;
  rows.forEach((r,j)=>{
    if(r[k]===null)return;
    const x=j*100/Math.max(1,rows.length-1),y=max===min?18:32-28*(r[k]-min)/(max-min);
    if(start===null){line+='M'+x+','+y;area+='M'+x+',36L'+x+','+y;start=x}
    else{line+='L'+x+','+y;area+='L'+x+','+y}
    if(j===rows.length-1||rows[j+1][k]===null){area+='L'+x+',36Z';start=null}
  });
  $('spark'+k).innerHTML='<defs><linearGradient id="g'+k+'" x2="0" y2="1"><stop stop-color="currentColor" stop-opacity=".23"/><stop offset="1" stop-color="currentColor" stop-opacity="0"/></linearGradient></defs><path d="'+area+'" fill="url(#g'+k+')"/><path d="'+line+'" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linejoin="round" vector-effect="non-scaling-stroke"/>';
}
function renderHistory(){
  draw();['v','i','p','e'].forEach(spark);
  $('count').textContent=sim.log.length+' samples';
  if(!document.querySelector('.data').open)return;
  $('stats').innerHTML=['v','i','p'].map(k=>{
    const vals=sim.log.map(r=>r[k]).filter(v=>v!==null),[name,u]=scale[k];
    return '<div>'+name+'<strong>'+fmt(vals.length?Math.max(...vals):null)+' '+u+' peak</strong><span>'+fmt(vals.length?vals.reduce((a,b)=>a+b,0)/vals.length:null)+' '+u+' avg</span></div>';
  }).join('');
  $('log').innerHTML=sim.log.slice(-20).reverse().map(r=>'<tr>'+[timeOf(r.date),fmt(r.v,3),fmt(r.i,1),fmt(r.p),fmt(r.e,3),r.a,r.b,r.angle+'°',r.status].map(s=>'<td>'+s+'</td>').join('')+'</tr>').join('');
}
document.querySelector('.data').ontoggle=renderHistory;
function download(name,content,type){
  const url=URL.createObjectURL(new Blob([content],{type}));
  const a=document.createElement('a');a.href=url;a.download=name;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),5000);
}
function csv(name,rows){download('Zenthix-'+name+'.csv',rows.map(r=>r.join(',')).join('\r\n'),'text/csv;charset=utf-8')}
$('export').onclick=$('csv2').onclick=()=>csv('simulation',[
  ['Timestamp_UTC','Voltage_V','Current_mA','Power_mW','Energy_mWh','LDR_A','LDR_B','Angle_deg','Tracking','Output','Source'],
  ...sim.log.map(r=>[r.date.toISOString(),...['v','i','p','e'].map(k=>r[k]===null?'':fmt(r[k],scale[k][2])),r.a,r.b,r.angle,r.status,r.output,'Simulated'])
]);
controls();refresh();renderHistory();
document.fonts.ready.then(draw);
setInterval(()=>{
  const now=performance.now();if(paused||document.hidden){tick=now;return}
  rem+=Math.min(1000,now-tick);tick=now;
  const steps=10*Math.floor(rem/10);rem-=steps;
  const last=Math.floor(sim.t/1000);sim.advance(steps);refresh();
  if(Math.floor(sim.t/1000)!==last)renderHistory();
},50);

// A separate, reproducible example of one month of lab sessions.
const dateLabel=d=>d.toLocaleDateString('en-GB',{day:'numeric',month:'short',year:'numeric'});
const days=Array.from({length:30},(_,j)=>{
  const date=new Date();date.setDate(date.getDate()-29+j);
  const avg=+(21+6*Math.sin(j*.83)+3*Math.cos(j*.31)+j*.14).toFixed(2);
  const hours=+(2.6+.8*Math.sin(j*2.13)).toFixed(1);
  return {date:dateLabel(date),hours,avg,energy:+(avg*hours).toFixed(2)};
});
function highlight(n){
  const d=days[n]; choose(all('#bars button'),n);
  $('dayDetail').textContent=d.date+' · '+d.hours+' h · '+d.avg+' mW average · '+d.energy+' mWh';
}
function report(){
  const total=days.reduce((v,d)=>v+d.energy,0),peak=Math.max(...days.map(d=>d.energy));
  $('dateRange').textContent=days[0].date+' – '+days[29].date+' · Simulated lab data';
  $('totals').innerHTML=[['Total energy',total],['Daily average',total/30],['Best day',peak]].map(([s,v])=>'<div>'+s+'<strong>'+fmt(v,1)+' mWh</strong></div>').join('');
  $('bars').innerHTML=days.map(d=>'<button style="height:'+(d.energy/peak*95)+'%" aria-label="'+d.date+' '+d.energy+' mWh" title="'+d.date+' · '+d.energy+' mWh"></button>').join('');
  all('#bars button').forEach((b,j)=>{b.onclick=b.onfocus=b.onpointerenter=()=>highlight(j)});
  highlight(29);$('report').showModal();
}
$('preview').onclick=report;
$('dailyCSV').onclick=()=>csv('example-month',[['Date','Hours','Average_mW','Energy_mWh','Source'],...days.map(d=>[d.date,d.hours,d.avg,d.energy,'Simulated'])]);
$('print').onclick=()=>window.print();
$('closeReport').onclick=()=>$('report').close();
for(const dlg of all('dialog'))dlg.onclick=e=>{if(e.target===dlg)dlg.close()};
