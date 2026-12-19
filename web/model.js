/* Zenthix virtual ESP32. All state is local. No device requests. */
class Tracker {
  constructor(history=true){
    this.t=0; this.nextTrack=0; this.angle=0; this.status='Starting';
    this.a=0;this.b=0;this.v=null;this.i=null;this.p=null;this.e=0;
    this.light=85; this.direction=48; this.manual=false;
    this.shade=false;this.fault=false;this.led=false;this.previous=null;
    this.log=[]; this.origin=Date.now()-(history?120000:0);
    this.track();this.meter();this.save();
    if(history){
      // A recorded-style 120 second experiment, run through the same model.
      for(let sec=1;sec<=120;sec++){
        this.light=80+7*Math.sin(sec*.21)+4*Math.sin(sec*.72)-29*Math.exp(-(((sec-85)/6)**2))-14*Math.exp(-(((sec-24)/5)**2));
        this.direction=sec<27?22:sec<52?65:sec<82?37:sec<103?20:48;
        if(sec>=118)this.light=85;
        this.advance(1000);
      }
    }
  }
  get output(){return this.fault?'Meter offline':this.i < -1.5?'Check polarity':this.led?'Generating':'Low output'}
  get brightness(){return this.shade?0:this.light/100}
  track(){
    const L=this.brightness, delta=(this.direction-this.angle)*Math.PI/180;
    const base=12+L*(2300+1750*Math.max(0,Math.cos(delta)));
    const bias=1980*L*Math.sin(delta);
    const adc=x=>Math.max(0,Math.min(4095,Math.round(x)));
    this.a=adc(base+bias+L*10*Math.sin(this.t/357));
    this.b=adc(base-bias+L*8*Math.cos(this.t/228));
    // Same 12-bit tolerance, startup hold and travel limits as SolarTracker.ino.
    const d=this.a-this.b, tolerance=Math.max(90,Math.floor((this.a+this.b)/40));
    this.nextTrack=this.t+(Math.abs(d)>3*tolerance?30:100);
    if(this.manual)this.status='Manual';
    else if(this.t<4000)this.status='Starting';
    else if(Math.max(this.a,this.b)<300)this.status='Dark - hold';
    else if(Math.min(this.a,this.b)>4000)this.status='Sensors saturated';
    else if(Math.abs(d)<=tolerance)this.status='Balanced';
    else{
      const next=Math.min(75,Math.max(0,this.angle+Math.sign(d)));
      this.status=next===this.angle?'Travel limit':d>0?'Toward A':'Toward B';
      this.angle=next;
    }
  }
  meter(){
    if(this.fault){
      this.v=this.i=this.p=this.previous=null; this.led=false; return;
    }
    // Synthetic 6 V panel with small LED load. The hardware measures these inputs.
    const t=this.t/1000, irr=this.brightness*Math.max(0,Math.cos((this.direction-this.angle)*Math.PI/180));
    const flux=Math.max(0,irr*(.98+.012*Math.sin(1.68*t)+.007*Math.sin(4.83*t)+.014*Math.sin(.33*t)));
    this.v=Math.round(1500*Math.sqrt(flux))*.004;
    this.i=Math.round(68*Math.pow(flux,1.16))/10;
    this.p=this.v*this.i;
    if(this.i>=2.5)this.led=true;
    if(this.i<=1.5)this.led=false;
    const forward=this.i>=1.2?Math.max(0,this.p):0;
    if(this.previous!==null)this.e+=(this.previous+forward)*.5*250/3600000;
    this.previous=forward;
  }
  save(){
    const {v,i,p,e,a,b,angle,status,output,t}=this;
    this.log.push({t,date:new Date(this.origin+t),v,i,p,e,a,b,angle,status,output});
    if(this.log.length>600)this.log.shift();
  }
  advance(ms){
    // Advance on a 10 ms clock so 30, 100, 250 and 1000 ms events align.
    for(let x=0;x<ms;x+=10){
      this.t+=10;
      if(this.t>=this.nextTrack)this.track();
      if(this.t%250===0)this.meter();
      if(this.t%1000===0)this.save();
    }
  }
}
