// From the project root run node tests/test_model.js. No ESP32 or network connection is used.
const fs=require('node:fs'), assert=require('node:assert/strict');
const path=require('node:path');
const Tracker=require('node:vm').runInNewContext(fs.readFileSync(path.join(__dirname,'../web/model.js'),'utf8')+'; Tracker');
function run(fixed=false) {
 const s=new Tracker(false);
 s.manual=fixed; s.light=85;s.direction=48;
 let rows=[], first, balanced;
 for(let i=0;i<=2000;i++){
   if(i===800)s.direction=70;
   if(i===1200)s.direction=15;
   if(i===1600)s.direction=90;
   if(i%50===0)rows.push([s.t/1000,s.direction,s.angle,s.a,s.b,+s.v.toFixed(3),+s.i.toFixed(1),s.p==null?'':+s.p.toFixed(4),+s.e.toFixed(7),s.status]);
   if(s.angle&&!first)first=s.t;
   if(s.status==='Balanced'&&!balanced)balanced=s.t;
   if(i<2000)s.advance(10);
 }
 return {rows,first,balanced,total:s.e};
}
const a=run(),m=run(true);
assert.equal(a.first,4020);
assert.equal(a.balanced,5720);
assert.equal(a.rows.length,41);
assert.equal(m.rows.length,41);
assert.equal(a.total.toFixed(5),'0.13957');
assert.equal(m.total.toFixed(5),'0.07209');
assert.equal((a.total-m.total).toFixed(5),'0.06748');
assert.equal(a.rows[28][2],18);
assert.equal(a.rows[36][2],75);
assert.deepEqual(a.rows[12].slice(3,5),[3534,3369]);
for (const [i,row] of a.rows.entries()){
  assert.equal(row[1],m.rows[i][1]);
  assert.equal(m.rows[i][2],0);
  assert(row[2]>=0 && row[2]<=75);
  assert(Math.abs(row[5]*row[6]-row[7])<0.000051);
  if (i) assert(row[8]>=a.rows[i-1][8]);
}
console.log('First command change (ms)',a.first,'First balance (ms)',a.balanced);
console.log('Automatic energy (mWh)',a.total,'Fixed energy (mWh)',m.total);
const head='time_s,lamp_target_deg,servo_command_deg,ldr_a,ldr_b,voltage_V,current_mA,power_mW,energy_mWh,status';
for(const [tag,series] of [['automatic',a],['fixed',m]])fs.writeFileSync(path.join(__dirname,tag+'.csv'),head+'\n'+series.rows.map(r=>r.join(',')).join('\n')+'\n');
console.log(head);console.log(a.rows.filter(r=>r[0]%2===0).map(r=>r.join(',')).join('\n'));
let s=new Tracker(false);s.advance(3900);assert.equal(s.angle,0);
s.advance(4100);const pos=s.angle;s.shade=true;s.advance(2000);assert.equal(s.angle,pos);assert.equal(pos,46);assert.equal(s.p,0);assert.equal(s.status,'Dark - hold');
console.log('shaded',s.t,s.angle,s.status,s.p);
s.shade=false;s.direction=70;s.fault=true;s.advance(3500);
console.log('meter out',s.t,s.angle,s.output,s.p,s.e);assert.equal(s.p,null);assert.equal(s.angle,68);
s.fault=false;s.advance(1000);assert.equal(s.p.toFixed(2),'29.31');console.log('meter back',s.t,s.p,s.e);
s.direction=90;s.advance(3000);assert.equal(s.angle,75);assert.equal(s.status,'Travel limit');
s.direction=-15;s.advance(8000);assert.equal(s.angle,0);assert.equal(s.status,'Travel limit');
s.advance(610000);assert.equal(s.log.length,600);console.log('All checks passed.');
