// Scattah Studio in the browser: the sounds, the loops and the player. Everything is made here by maths; no samples.
'use strict';
const SR=44100,TAU=Math.PI*2;
const rng=seed=>{let a=seed>>>0;return()=>{a=a+0x6D2B79F5|0;let t=Math.imul(a^a>>>15,1|a);t=t+Math.imul(t^t>>>7,61|t)^t;return((t^t>>>14)>>>0)/4294967296}};
const hz=m=>440*Math.pow(2,(m-69)/12);
const clamp=(v,a,b)=>v<a?a:v>b?b:v;

// ---------------------------------------------------------------- drums
const DRUMS=['Kick','Snare','Clap','Hi-hat','Open hat','Rim','Perc','Tom','Crash','Shaker'];
const KITS={
 trap:{kf:52,kd:.32,kc:1.2,sf:190,sn:.8,sd:.20,hh:9000,hd:.045,cl:1},
 drill:{kf:48,kd:.30,kc:1,sf:210,sn:.7,sd:.17,hh:8200,hd:.05,cl:.9},
 rage:{kf:55,kd:.26,kc:1.6,sf:175,sn:1,sd:.24,hh:10000,hd:.04,cl:1.1},
 boombap:{kf:60,kd:.22,kc:.9,sf:165,sn:.9,sd:.26,hh:6500,hd:.07,cl:.8},
 lofi:{kf:56,kd:.20,kc:.4,sf:170,sn:.5,sd:.18,hh:5200,hd:.05,cl:.6},
 rnb:{kf:50,kd:.28,kc:.7,sf:200,sn:.6,sd:.18,hh:8500,hd:.045,cl:.9},
 afro:{kf:54,kd:.24,kc:.8,sf:240,sn:.5,sd:.12,hh:7600,hd:.05,cl:.7},
 house:{kf:50,kd:.34,kc:1.3,sf:200,sn:.7,sd:.16,hh:9000,hd:.05,cl:1.1},
 jersey:{kf:53,kd:.24,kc:1.4,sf:210,sn:.7,sd:.15,hh:9200,hd:.045,cl:1},
 phonk:{kf:57,kd:.30,kc:1.8,sf:180,sn:.9,sd:.2,hh:7800,hd:.05,cl:1}};
const drumCache={};
function drumBuffer(ctx,kit,i){
 const id=kit+i;if(drumCache[id])return drumCache[id];
 const k=KITS[kit]||KITS.trap,r=rng(77+i*13),len=[.7,.45,.45,.14,.55,.16,.35,.55,2.2,.16][i],n=Math.floor(len*SR),d=new Float32Array(n);
 let ph=0,lp=0,hp=0,b1=0,b2=0,prev=0;
 // a ringing metal tone for the hats: six squares that don't fit together
 const metal=[2.0,3.0,4.16,5.43,6.79,8.21].map(x=>x*(k.hh/24));
 for(let s=0;s<n;s++){const t=s/SR,w=r()*2-1;let v=0;
  if(i===0){const f=k.kf+(k.kf*4.2)*Math.exp(-t*46)+260*k.kc*Math.exp(-t*190);ph+=TAU*f/SR;v=Math.sin(ph)*Math.exp(-t/k.kd*2.4);v+=w*Math.exp(-t*420)*.35*k.kc;v=Math.tanh(v*1.9)*.95}
  else if(i===1){const e=Math.exp(-t/k.sd*2.2);ph+=TAU*(k.sf+90*Math.exp(-t*60))/SR;lp+=(w-lp)*.62;v=Math.sin(ph)*Math.exp(-t*19)*.72+Math.sin(ph*1.62)*Math.exp(-t*30)*.25+(w-lp*.35)*e*.55*k.sn;v=Math.tanh(v*1.7)*.8}
  else if(i===2){let e=0;for(const o of [0,.011,.021,.031])if(t>=o)e=Math.max(e,Math.exp(-(t-o)*(o===.031?17:150)));b1+=.34*(w-b1-.55*b2);b2+=.34*b1;v=Math.tanh(b1*e*2.4*k.cl)*.8}
  else if(i===3||i===4){let m=0;for(const f of metal)m+=((t*f)%1<.5?1:-1);m=m/6*.55+w*.6;hp=.86*(hp+m-prev);prev=m;v=hp*Math.exp(-t/(i===3?k.hd:.17))*.55}
  else if(i===5){v=(Math.sin(TAU*1720*t)*.6+Math.sin(TAU*1130*t)*.5)*Math.exp(-t*62)+w*Math.exp(-t*300)*.3;v*=.75}
  else if(i===6){ph+=TAU*(430+240*Math.exp(-t*38))/SR;v=Math.sin(ph)*Math.exp(-t*15)*.6+w*Math.exp(-t*160)*.12}
  else if(i===7){ph+=TAU*(105+80*Math.exp(-t*16))/SR;v=Math.tanh(Math.sin(ph)*Math.exp(-t*7)*1.4)*.75}
  else if(i===8){let m=0;for(const f of metal)m+=Math.sin(TAU*f*1.33*t+f);hp=.8*(hp+(m*.13+w)-prev);prev=m*.13+w;v=hp*Math.exp(-t*2.1)*.34}
  else{hp=.7*(hp+w-prev);prev=w;v=hp*Math.sin(Math.min(1,t/.09)*Math.PI)*.34}
  d[s]=v*Math.min(1,(n-s)/300);
 }
 const b=ctx.createBuffer(1,n,SR);b.copyToChannel(d,0);return drumCache[id]=b;
}

// ---------------------------------------------------------------- instruments
const INSTS={ // name, group
 piano:['Grand piano','Keys'],epiano:['Electric piano','Keys'],organ:['Organ','Keys'],
 bell:['Glass bell','Mallets'],musicbox:['Music box','Mallets'],marimba:['Marimba','Mallets'],
 guitar:['Nylon guitar','Strings'],strings:['String section','Strings'],pizz:['Pizzicato','Strings'],
 pad:['Warm pad','Pads'],choir:['Choir','Pads'],saw:['Supersaw','Synths'],pluck:['Pluck','Synths'],lead:['Rage lead','Synths'],cowbell:['Phonk cowbell','Synths'],flute:['Flute','Winds'],brass:['Brass','Winds'],
 b808:['808','Bass'],sub:['Round bass','Bass'],reese:['Dark bass','Bass'],organb:['House organ bass','Bass']};
const BUFFERED={piano:1,epiano:1,bell:1,musicbox:1,marimba:1,guitar:1,pizz:1,cowbell:1};
const toneCache={};
function toneBuffer(ctx,inst,m){
 const id=inst+m;if(toneCache[id])return toneCache[id];
 const f=hz(m),len={piano:3.4,epiano:3,bell:3,musicbox:1.8,marimba:1,guitar:2.6,pizz:.7,cowbell:.5}[inst],n=Math.floor(len*SR),L=new Float32Array(n),R=new Float32Array(n),r=rng(m*31+7);
 if(inst==='guitar'||inst==='pizz'){
  const N=Math.max(2,Math.floor(SR/f-.5)),z=new Float32Array(N);let p=0;for(let i=0;i<N;i++){p+=((r()*2-1)-p)*(inst==='pizz'?.4:.55);z[i]=p}
  const frac=SR/f-.5-N;let i=0,last=0;const g=inst==='pizz'?.975:.9972;
  for(let s=0;s<n;s++){const a=z[i],b=z[(i+1)%N];const o=a+(b-a)*frac;z[i]=(a*.5+b*.5)*g;i=(i+1)%N;last+=(o-last)*.75;const w=Math.min(1,s/40)*Math.min(1,(n-s)/2000);L[s]=last*1.15*w;R[s]=o*1.0*w}
 }else{
  const P={piano:[[1,1,1.5],[2.001,.52,2],[3.004,.30,2.8],[4.01,.17,3.6],[5.02,.10,4.6],[6.03,.06,6],[7.05,.035,7.5]],
   bell:[[1,.8,1.1],[2.0,.35,1.7],[2.76,.5,2.2],[5.4,.24,4.2],[8.93,.1,7.5]],musicbox:[[1,1,3],[3.01,.2,6],[6.27,.28,11],[11.1,.07,20]],marimba:[[1,1,6],[3.93,.33,15],[9.2,.1,30]],
   cowbell:[[1,.7,9],[1.504,.6,9],[2.01,.22,14],[3.0,.3,14],[4.5,.16,20]],epiano:[]}[inst];
  const bright=clamp(1.25-(m-60)/70,.4,1.5);
  for(const [q,a,d] of P){const w=TAU*f*q/SR;if(f*q>16000)continue;const dd=d*(inst==='piano'?Math.pow(2,(m-60)/22):1),amp=a*(q>1?bright:1)*.36,off=r()*TAU;
   for(let s=0;s<n;s++){const e=Math.exp(-dd*s/SR);L[s]+=Math.sin(w*s+off)*amp*e;R[s]+=Math.sin(w*1.0006*s+off*.7)*amp*e}}
  if(inst==='epiano')for(let s=0;s<n;s++){const t=s/SR,mod=Math.sin(TAU*f*14*t)*Math.exp(-t*24)*.35*bright+Math.sin(TAU*f*t)*Math.exp(-t*2.6)*1.05;const v=Math.sin(TAU*f*t+mod)*Math.exp(-t*1.5)*.5,tr=Math.sin(TAU*4.6*t)*.16;L[s]=v*(1+tr);R[s]=v*(1-tr)}
  if(inst==='piano'){let p=0;for(let s=0;s<1800;s++){p+=((r()*2-1)-p)*.2;const v=p*Math.exp(-s/330)*.22;L[s]+=v;R[s]+=v}}
  if(inst==='cowbell')for(let s=0;s<n;s++){L[s]=Math.tanh(L[s]*3)*.5;R[s]=Math.tanh(R[s]*3)*.5}
  for(let s=0;s<n;s++){const w=Math.min(1,s/50)*Math.min(1,(n-s)/3000);L[s]*=w;R[s]*=w}
 }
 const b=ctx.createBuffer(2,n,SR);b.copyToChannel(L,0);b.copyToChannel(R,1);return toneCache[id]=b;
}
let shaperCurve;function soft(){if(shaperCurve)return shaperCurve;shaperCurve=new Float32Array(1025);for(let i=0;i<1025;i++){const x=(i-512)/512*3;shaperCurve[i]=Math.tanh(x)}return shaperCurve}

// one note; returns {stop(time)} for keys that are held
function playNote(ctx,out,inst,t,m,dur,vel,kit){
 const g=ctx.createGain();g.connect(out);const nodes=[];
 if(inst==='drums'){const s=ctx.createBufferSource();s.buffer=drumBuffer(ctx,kit,m);g.gain.value=vel;s.connect(g);s.start(t);return{stop(){}}}
 if(BUFFERED[inst]){
  const base=clamp(Math.round(m/3)*3,24,99),s=ctx.createBufferSource();s.buffer=toneBuffer(ctx,inst,base);s.playbackRate.value=Math.pow(2,(m-base)/12);
  const v=vel*({epiano:.9,piano:.8,bell:.5,musicbox:.75,marimba:.95,guitar:.85,pizz:1,cowbell:.75}[inst]);
  g.gain.setValueAtTime(v,t);s.connect(g);s.start(t);
  const end=tt=>{g.gain.cancelScheduledValues(tt);g.gain.setTargetAtTime(0,tt,inst==='guitar'?.12:.09);try{s.stop(tt+.7)}catch(e){}};
  if(dur!=null&&!['bell','musicbox','marimba','pizz','cowbell'].includes(inst))end(t+dur);
  return{stop:end};
 }
 const f=hz(m),osc=(type,freq,gain,det)=>{const o=ctx.createOscillator(),a=ctx.createGain();o.type=type;o.frequency.value=freq;o.detune.value=det||0;a.gain.value=gain;o.connect(a);nodes.push(o);return[o,a]};
 let A=.005,S=1,Rl=.08,V=.3,filt=ctx.createBiquadFilter();filt.type='lowpass';filt.Q.value=.7;filt.frequency.value=8000;filt.connect(g);
 const add=(...x)=>x.forEach(([o,a])=>a.connect(filt));
 if(inst==='b808'){A=.002;V=.70;Rl=.06;const o=osc('sine',f,1);o[0].frequency.setValueAtTime(f*2.6,t);o[0].frequency.exponentialRampToValueAtTime(f,t+.055);const sh=ctx.createWaveShaper();sh.curve=soft();const pre=ctx.createGain();pre.gain.value=.62;o[1].connect(pre);pre.connect(sh);sh.connect(filt);filt.frequency.value=1500;g.gain.setValueAtTime(0,t);g.gain.linearRampToValueAtTime(V*vel,t+A);g.gain.setTargetAtTime(V*vel*.12,t+.12,.95)}
 else{
  if(inst==='sub'){V=.52;add(osc('sine',f,.8),osc('triangle',f,.3));filt.frequency.value=700;Rl=.05}
  else if(inst==='reese'){V=.36;add(osc('sawtooth',f,.6,-11),osc('sawtooth',f,.6,12),osc('sine',f/2,.6));filt.frequency.setValueAtTime(900,t);filt.frequency.linearRampToValueAtTime(420,t+.7);filt.Q.value=3}
  else if(inst==='organb'){V=.52;add(osc('sine',f,.9),osc('sine',f*2,.35),osc('square',f,.10));filt.frequency.value=1700;S=.55}
  else if(inst==='organ'){V=.24;for(const [q,a] of [[.5,.6],[1,1],[1.5,.4],[2,.55],[3,.25],[4,.2]])add(osc('sine',f*q,a));A=.01}
  else if(inst==='strings'){V=.34;for(const d of [-13,-5,6,14])add(osc('sawtooth',f,.5,d));A=.13;Rl=.28;filt.frequency.value=2600+f}
  else if(inst==='pad'){V=.24;add(osc('sawtooth',f,.4,-9),osc('sawtooth',f,.4,9),osc('triangle',f/2,.8));A=.32;Rl=.6;filt.frequency.setValueAtTime(500,t);filt.frequency.linearRampToValueAtTime(1500,t+1.2)}
  else if(inst==='choir'){V=.15;filt.disconnect();const mix=ctx.createGain();for(const[ff,q,a]of[[620,7,1.5],[1080,9,1.0],[2500,8,.45]]){const b=ctx.createBiquadFilter();b.type='bandpass';b.frequency.value=ff;b.Q.value=q;const ga=ctx.createGain();ga.gain.value=a*1.5;filt.connect(b);b.connect(ga);ga.connect(mix)}mix.connect(g);for(const d of [-10,3,11])add(osc('sawtooth',f,.6,d));A=.18;Rl=.4;filt.frequency.value=6000}
  else if(inst==='saw'){V=.30;for(const d of [-19,-11,-4,4,11,19])add(osc('sawtooth',f,.42,d));add(osc('sawtooth',f/2,.3));A=.01;Rl=.16;filt.frequency.setValueAtTime(7500,t);filt.frequency.setTargetAtTime(3600,t,.35)}
  else if(inst==='pluck'){V=.62;add(osc('sawtooth',f,.5,-6),osc('square',f,.35,6));filt.Q.value=3;filt.frequency.setValueAtTime(5200,t);filt.frequency.setTargetAtTime(500,t,.10);S=.0;Rl=.1}
  else if(inst==='lead'){V=.34;add(osc('square',f,.4,-8),osc('sawtooth',f,.6,8),osc('sawtooth',f*2,.2));filt.frequency.value=5200;filt.Q.value=2;A=.004}
  else if(inst==='flute'){V=.30;const o=osc('sine',f,1),v2=osc('sine',f*2,.16),v3=osc('triangle',f,.22);const lfo=ctx.createOscillator(),lg=ctx.createGain();lfo.frequency.value=5.1;lg.gain.setValueAtTime(0,t);lg.gain.linearRampToValueAtTime(f*.007,t+.5);lfo.connect(lg);lg.connect(o[0].frequency);nodes.push(lfo);add(o,v2,v3);A=.06;Rl=.12}
  else{V=.36;add(osc('sawtooth',f,.6,-7),osc('sawtooth',f,.6,7),osc('sawtooth',f*1.002,.4));A=.04;Rl=.12;filt.frequency.setValueAtTime(600,t);filt.frequency.linearRampToValueAtTime(3400,t+.12);filt.frequency.setTargetAtTime(1700,t+.13,.3)}
  g.gain.setValueAtTime(0,t);g.gain.linearRampToValueAtTime(V*vel,t+A);if(S<1)g.gain.setTargetAtTime(V*vel*S,t+A,inst==='pluck'?.16:.25);
 }
 for(const o of nodes)o.start(t);
 const end=tt=>{tt=Math.max(tt,t+A);if(g.gain.cancelAndHoldAtTime)g.gain.cancelAndHoldAtTime(tt);else g.gain.cancelScheduledValues(tt);g.gain.setTargetAtTime(0,tt,Rl/2);for(const o of nodes)try{o.stop(tt+Rl*4)}catch(e){}};
 if(dur!=null)end(t+dur);
 return{stop:end};
}

// ---------------------------------------------------------------- the mixer
function makeGraph(ctx,project){
 const G={ctx,tr:new Map()};
 const sum=ctx.createGain(),comp=ctx.createDynamicsCompressor(),lim=ctx.createDynamicsCompressor(),out=ctx.createGain();
 comp.threshold.value=-14;comp.ratio.value=2.2;comp.attack.value=.02;comp.release.value=.16;comp.knee.value=8;
 lim.threshold.value=-2.5;lim.ratio.value=20;lim.attack.value=.001;lim.release.value=.07;lim.knee.value=0;
 sum.connect(comp);comp.connect(lim);lim.connect(out);out.connect(ctx.destination);out.gain.value=.86;
 G.sum=sum;G.out=out;G.an=ctx.createAnalyser();G.an.fftSize=1024;out.connect(G.an);
 const r=rng(5),n=Math.floor(ctx.sampleRate*2.3),ir=ctx.createBuffer(2,n,ctx.sampleRate);
 for(let c=0;c<2;c++){const d=ir.getChannelData(c);let lp=0;for(let i=0;i<n;i++){const t=i/n;lp+=((r()*2-1)-lp)*(.75-.6*t);d[i]=lp*Math.pow(1-t,2.6)*Math.min(1,i/500)}}
 const rev=ctx.createConvolver();rev.buffer=ir;const rg=ctx.createGain();rg.gain.value=.9;rev.connect(rg);rg.connect(sum);G.rev=rev;
 const dl=ctx.createDelay(2),dr=ctx.createDelay(2),fb=ctx.createGain(),pl=ctx.createStereoPanner(),pr=ctx.createStereoPanner(),df=ctx.createBiquadFilter();
 df.type='lowpass';df.frequency.value=3200;fb.gain.value=.36;pl.pan.value=-.7;pr.pan.value=.7;df.connect(dl);dl.connect(pl);dl.connect(dr);dr.connect(pr);dr.connect(fb);fb.connect(df);pl.connect(sum);pr.connect(sum);G.dl=dl;G.dr=dr;G.echo=df;
 G.tempo=bpm=>{const s=Math.min(1.9,60/bpm*.75);dl.delayTime.value=s;dr.delayTime.value=s};G.tempo(project.bpm);
 G.add=t=>{const x={in:ctx.createGain(),lo:ctx.createBiquadFilter(),mi:ctx.createBiquadFilter(),hi:ctx.createBiquadFilter(),dv:ctx.createWaveShaper(),dg:ctx.createGain(),v:ctx.createGain(),p:ctx.createStereoPanner(),rs:ctx.createGain(),es:ctx.createGain(),an:ctx.createAnalyser()};
  x.lo.type='lowshelf';x.lo.frequency.value=160;x.mi.type='peaking';x.mi.frequency.value=1100;x.mi.Q.value=.7;x.hi.type='highshelf';x.hi.frequency.value=5200;x.an.fftSize=512;
  x.cp=ctx.createDynamicsCompressor();x.sw=ctx.createBiquadFilter();x.sw.type='lowpass';x.sw.frequency.value=20000;x.sw.Q.value=1.2;x.cr=ctx.createWaveShaper();x.mk=ctx.createGain();
  x.ch=ctx.createDelay(.05);x.ch.delayTime.value=.014;x.cw=ctx.createGain();x.cw.gain.value=0;x.lfo=ctx.createOscillator();x.lfo.frequency.value=.9;x.ld=ctx.createGain();x.ld.gain.value=.004;x.lfo.connect(x.ld);x.ld.connect(x.ch.delayTime);x.lfo.start();
  x.hkf=ctx.createBiquadFilter();x.hkf.type='lowpass';x.hkf.frequency.value=20000;x.hkf.Q.value=.5;x.hks=ctx.createWaveShaper();x.hd=ctx.createDelay(.05);x.hd.delayTime.value=.02;x.hg=ctx.createGain();x.hg.gain.value=0;x.hl=ctx.createOscillator();x.hl.frequency.value=.33;x.hld=ctx.createGain();x.hld.gain.value=.0055;x.hl.connect(x.hld);x.hld.connect(x.hd.delayTime);x.hl.start();
  x.in.connect(x.lo);x.lo.connect(x.mi);x.mi.connect(x.hi);x.hi.connect(x.dg);x.dg.connect(x.dv);x.dv.connect(x.cp);x.cp.connect(x.mk);x.mk.connect(x.sw);x.sw.connect(x.cr);x.cr.connect(x.hks);x.hks.connect(x.hkf);x.hkf.connect(x.v);x.hkf.connect(x.ch);x.hkf.connect(x.hd);x.hd.connect(x.hg);x.hg.connect(x.v);x.ch.connect(x.cw);x.cw.connect(x.v);x.v.connect(x.p);x.p.connect(sum);x.p.connect(x.rs);x.p.connect(x.es);x.rs.connect(rev);x.es.connect(df);x.p.connect(x.an);G.tr.set(t.id,x)};
 G.sync=()=>{const solo=project.tracks.some(t=>t.solo),now=ctx.currentTime;for(const t of project.tracks){if(!G.tr.has(t.id))G.add(t);const x=G.tr.get(t.id),f=t.fx,on=!t.mute&&(!solo||t.solo),set=(p,v)=>ctx.state==='running'&&!G.off?p.setTargetAtTime(v,now,.015):p.value=v;
  set(x.v.gain,on?t.vol*t.vol*1.55:0);set(x.p.pan,t.pan);set(x.lo.gain,f.low);set(x.mi.gain,f.mid);set(x.hi.gain,f.high);set(x.rs.gain,f.rev*.8);set(x.es.gain,f.echo*.7);
  if(f.drive>0){x.dv.curve=soft();x.dg.gain.value=.33+f.drive*1.3}else{x.dv.curve=null;x.dg.gain.value=1}
  // the Scattah plugins (unlocked by the fruit in the studio game): Squeeze, Nite Sweep, Crunch and Wide
  const sq=f.sq||0,sw=f.sweep||0,cr=f.crush||0,wd=f.wide||0;set(x.cp.threshold,-34*sq);set(x.cp.ratio,1+7*sq);x.cp.attack.value=.006;x.cp.release.value=.18;set(x.mk.gain,1+sq*1.1);
  set(x.sw.frequency,20000*Math.pow(300/20000,sw));
  // Hookahz (unlocked by the shisha in the majlis): a smoky haze: the highs melt away, a slow drifting wobble, warm saturation, and more room
  const hk=f.hk||0;set(x.hkf.frequency,20000*Math.pow(1800/20000,hk));set(x.hg.gain,hk*.6);if(x.hkN!==Math.round(hk*20)){x.hkN=Math.round(hk*20);if(!x.hkN)x.hks.curve=null;else{const c=new Float32Array(1024),k=1+hk*3;for(let i=0;i<1024;i++){const v=i/511.5-1;c[i]=Math.tanh(v*k)/Math.tanh(k)}x.hks.curve=c}}if(hk>0)set(x.rs.gain,f.rev*.8+hk*.45);set(x.cw.gain,wd*.75);x.lfo.frequency.value=.6+wd*.9;
  const steps=cr>0?Math.round(64-cr*58):0;if(x.crN!==steps){x.crN=steps;if(!steps)x.cr.curve=null;else{const c=new Float32Array(1024);for(let i=0;i<1024;i++){const v=i/511.5-1;c[i]=Math.round(v*steps)/steps}x.cr.curve=c}}}
  G.tempo(project.bpm)};
 G.sync();return G;
}
const swung=(p,beat)=>{const s=p.swing||0;if(!s)return beat;const q=beat*2%1; // the second sixteenth of each pair comes later
 return q>.4&&q<.6?beat+s*.0833*2:beat};
// everything that starts in [a,b) beats; `at(beat)` gives the time. `jump`: the player just landed on a, so sounds that began before it are joined
function scheduleRange(G,project,audio,a,b,at,jump,stopAt,held){
 const spb=60/project.bpm;
 for(const t of project.tracks){const x=G.tr.get(t.id);if(!x)continue;
  for(const c of t.clips){const e=c.start+c.len;if(e<=a||c.start>=b)continue;
   if(c.audio){const buf=audio.get(c.audio);if(!buf)continue;const starts=c.start>=a;if(!starts&&!jump)continue;
    const from=starts?c.start:a,off=(c.off||0)+(from-c.start)*spb,dur=Math.min((Math.min(e,stopAt)-from)*spb,buf.duration-off);if(dur<=0||off<0)continue;
    const s=G.ctx.createBufferSource(),g=G.ctx.createGain(),t0=at(from);s.buffer=buf;s.connect(g);g.connect(x.in);g.gain.setValueAtTime(0,t0);g.gain.linearRampToValueAtTime(1,t0+.004);g.gain.setValueAtTime(1,t0+Math.max(.005,dur-.01));g.gain.linearRampToValueAtTime(0,t0+dur);s.start(t0,off,dur);if(held)held.push(s);continue}
   const span=c.span||c.len;for(let k=Math.max(0,Math.floor((a-c.start)/span)-1);c.start+k*span<Math.min(b,e);k++)
    for(const n of c.notes){let p=c.start+k*span+n[0];if(p>=e)continue;p=swung(project,p);if(p<a||p>=b)continue;
     const d=Math.min(n[1],e-p)*spb*.98;playNote(G.ctx,x.in,t.inst,at(p),n[2],Math.max(.03,d),n[3],t.kit)}
  }}
}
async function renderMix(project,audio,only){
 const end=Math.max(4,...project.tracks.flatMap(t=>t.clips.map(c=>c.start+c.len))),spb=60/project.bpm,len=Math.ceil((end*spb+2.2)*SR);
 const ctx=new OfflineAudioContext(2,len,SR),solo=project.tracks.some(t=>t.solo),p=only?{...project,tracks:project.tracks.filter(t=>t.id===only).map(t=>({...t,solo:false,mute:false}))}:{...project,tracks:project.tracks.filter(t=>t.clips.length&&!t.mute&&(!solo||t.solo))},G=makeGraph(ctx,p);G.off=true;G.sync();
 scheduleRange(G,p,audio,0,end,b=>b*spb,true,end);
 return ctx.startRendering();
}
function wavBytes(buf){const n=buf.length,o=new DataView(new ArrayBuffer(44+n*4)),w=(p,s)=>{for(let i=0;i<s.length;i++)o.setUint8(p+i,s.charCodeAt(i))};
 w(0,'RIFF');o.setUint32(4,36+n*4,true);w(8,'WAVEfmt ');o.setUint32(16,16,true);o.setUint16(20,1,true);o.setUint16(22,2,true);o.setUint32(24,buf.sampleRate,true);o.setUint32(28,buf.sampleRate*4,true);o.setUint16(32,4,true);o.setUint16(34,16,true);w(36,'data');o.setUint32(40,n*4,true);
 const l=buf.getChannelData(0),r=buf.numberOfChannels>1?buf.getChannelData(1):l;for(let i=0,p=44;i<n;i++,p+=4){o.setInt16(p,clamp(l[i],-1,1)*32767,true);o.setInt16(p+2,clamp(r[i],-1,1)*32767,true)}
 return new Uint8Array(o.buffer)}
function midiBytes(project){
 const PP=480,vl=v=>{const b=[v&127];while(v>>=7)b.unshift(v&127|128);return b},chunk=(id,d)=>[...id].map(c=>c.charCodeAt(0)).concat([d.length>>>24&255,d.length>>16&255,d.length>>8&255,d.length&255],d);
 const us=Math.round(6e7/project.bpm),GM=[36,38,39,42,46,37,75,45,49,70],tracks=[[0,255,81,3,us>>16&255,us>>8&255,us&255,0,255,47,0]];let ch=0;
 for(const t of project.tracks){if(t.type==='audio')continue;const dr=t.inst==='drums',c=dr?9:(ch===9?(ch=11,10):ch++)%16,ev=[];
  for(const cl of t.clips){const sp=cl.span||cl.len;for(let k=0;k*sp<cl.len;k++)for(const n of cl.notes){const s=k*sp+n[0];if(s>=cl.len)continue;const m=dr?GM[n[2]]:n[2];ev.push([(cl.start+s)*PP,1,m,Math.round(n[3]*127)]);ev.push([(cl.start+Math.min(cl.len,s+n[1]))*PP,0,m,0])}}
  ev.sort((a,b)=>a[0]-b[0]||a[1]-b[1]);const nm=[...unescape(encodeURIComponent(t.name))].map(x=>x.charCodeAt(0)).slice(0,100),d=[0,255,3,nm.length,...nm];let at=0;
  for(const e of ev){const tt=Math.round(e[0]);d.push(...vl(tt-at),(e[1]?144:128)|c,e[2],e[1]?Math.max(1,e[3]):0);at=tt}d.push(0,255,47,0);tracks.push(d)}
 return new Uint8Array([...chunk('MThd',[0,1,0,tracks.length,PP>>8,PP&255]),...tracks.flatMap(t=>chunk('MTrk',t))])}
let crcT;function crc(d){if(!crcT){crcT=[];for(let n=0;n<256;n++){let c=n;for(let k=0;k<8;k++)c=c&1?0xEDB88320^c>>>1:c>>>1;crcT[n]=c>>>0}}let c=~0;for(let i=0;i<d.length;i++)c=crcT[(c^d[i])&255]^c>>>8;return~c>>>0}
function zipBytes(files){const parts=[],cen=[];let off=0;const h=(sig,f,c,extra)=>{const nm=new TextEncoder().encode(f.name),b=new DataView(new ArrayBuffer((extra?46:30)+nm.length));let p=0;const u2=v=>{b.setUint16(p,v,true);p+=2},u4=v=>{b.setUint32(p,v,true);p+=4};u4(sig);if(extra)u2(20);u2(20);u2(2048);u2(0);u2(0);u2(33);u4(c);u4(f.data.length);u4(f.data.length);u2(nm.length);u2(0);if(extra){u2(0);u2(0);u2(0);u4(0);u4(off)}new Uint8Array(b.buffer).set(nm,p);return new Uint8Array(b.buffer)};
 for(const f of files){const c=crc(f.data);cen.push(h(0x02014b50,f,c,true));const a=h(0x04034b50,f,c,false);parts.push(a,f.data);off+=a.length+f.data.length}
 const cs=cen.reduce((s,x)=>s+x.length,0),e=new DataView(new ArrayBuffer(22));e.setUint32(0,0x06054b50,true);e.setUint16(8,files.length,true);e.setUint16(10,files.length,true);e.setUint32(12,cs,true);e.setUint32(16,off,true);return new Blob([...parts,...cen,e.buffer],{type:'application/zip'})}

// ---------------------------------------------------------------- the loops (written for Scattah Studio; they follow the song's key and tempo)
const MINOR=[0,2,3,5,7,8,10],MAJOR=[0,2,4,5,7,9,11];
const deg=(d,key,minor,base)=>{const s=minor?MINOR:MAJOR,o=Math.floor(d/7);return base+key+o*12+s[(d%7+7)%7]};
// a drum bar: one character a sixteenth. x hit, o softer, r a roll (two), t a triplet roll, X loud
const D=(...rows)=>rows;
const GENRES={
 Trap:{bpm:142,kit:'trap',key:5,minor:1,prog:[[0,5,3,4],[0,0,5,4],[0,3,5,6]],chord:'pad',mel:['bell','flute','piano'],bass:'b808',col:'#ff2d55',
  drums:[D('k:x.......o.x.....x....x..x.......','c:........x...............x.......','h:x.x.x.x.x.x.rrx.x.x.x.t.x.x.x.rr','o:..............x.................'),
         D('k:x..x......x..x..x..x....x.......','c:........x...............x.......','s:........................x.......','h:x.xxx.x.x.t.x.x.x.x.xxx.rrrrx.x.','p:......x...........x.......x.....'),
         D('k:x.........x.x...x.x.......x...x.','c:........x...............x......o','h:xoxoxoxoxoxoxoxoxoxoxoxotttrxoxo','r:...x..x...............x..x......')],
  bassR:['x.........x.....x....x..........','x..x......x..x..x..x....x.......']},
 Drill:{bpm:142,kit:'drill',key:1,minor:1,prog:[[0,5,2,6],[0,3,5,4],[0,5,3,4]],chord:'strings',mel:['piano','strings','choir'],bass:'b808',col:'#7a5cff',slide:1,
  drums:[D('k:x.....x...x.....x..x......x.....','s:........x...................x...','c:........x...................x...','h:x..x..x.x..x..x.x..x..x.x..xttx.','p:....x.......x.......x.......x...'),
         D('k:x..x......x..x..x.....x...x.....','c:........x...................x...','s:........x.....o.............x...','h:x..x..x.x..x..x.x..x..t.x..x..rr','r:..x....x.....x....x....x.....x..'),
         D('k:x.....x...........x...x...x..x..','s:........x...........o.......x...','h:x..x..x.x.rx..x.x..x..x.x..x..x.','o:..........x...............x.....')],
  bassR:['x.....x...x.....x..x......x.....','x..x......x..x..x.....x...x.....']},
 Rage:{bpm:156,kit:'rage',key:9,minor:1,prog:[[0,0,5,5],[0,5,6,4],[0,2,5,3]],chord:'saw',mel:['lead','saw','pluck'],bass:'b808',col:'#ff7a1a',
  drums:[D('k:x...x...x.....x.x...x.....x.....','c:........x...............x.......','h:x.x.x.x.x.x.x.x.x.x.x.x.rrx.x.x.','o:....x.......x.......x.......x...'),
         D('k:x..x..x...x...x.x..x..x...x.x...','s:........x...............x.......','c:........x...............x.....o.','h:xxxxxxxxxxxxrrrrxxxxxxxxxxxxtttt')],
  bassR:['x...x...x.....x.x...x.....x.....','x..x..x...x...x.x..x..x...x.x...']},
 'Boom bap':{bpm:90,kit:'boombap',key:2,minor:1,swing:.55,prog:[[0,3,4,0],[0,5,1,4],[3,4,0,0]],chord:'epiano',mel:['piano','brass','flute'],bass:'sub',col:'#ffb13a',
  drums:[D('k:x......x..x.....x.x....x..x.....','s:....x.......x.......x.......x...','h:x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.','o:..............x...............x.'),
         D('k:x.x.....x.x....xx.x......xx.....','s:....x.......x..o....x.......x...','h:x.xox.x.x.xox.x.x.xox.x.x.xox.xo','r:.......x..............x.........')],
  bassR:['x......x..x...x.x.x....x..x.....','x..x....x.x.....x..x......xx..x.']},
 'Lo-fi':{bpm:78,kit:'lofi',key:0,minor:0,swing:.5,sev:1,prog:[[1,4,0,5],[3,2,1,0],[0,5,1,4]],chord:'epiano',mel:['guitar','musicbox','piano'],bass:'sub',col:'#38d6c0',
  drums:[D('k:x......x..x.....x......x..x.x...','s:....x.......x.......x.......x...','h:x.o.x.o.x.o.x.o.x.o.x.o.x.o.x.oo','S:..x...x...x...x...x...x...x...x.'),
         D('k:x.........x.....x..x......x.....','r:....x.......x.......x.......x..x','h:o.x.o.x.o.x.oxx.o.x.o.x.o.x.o.x.')],
  bassR:['x......x..x.....x......x..x.....','x...........x...x...........x...']},
 'R&B':{bpm:92,kit:'rnb',key:3,minor:0,swing:.25,sev:1,prog:[[3,2,1,4],[0,5,3,4],[5,3,0,4]],chord:'epiano',mel:['guitar','flute','bell'],bass:'sub',col:'#ff5ab0',
  drums:[D('k:x.....x...x.....x.....x..x......','c:....x.......x.......x.......x...','h:x.x.xxx.x.x.x.rrx.x.xxx.x.t.x.x.','p:..........x..x............x.....'),
         D('k:x..x......x.....x..x....x.x.....','r:....x.......x.......x.......x...','c:............x...............x...','h:x.x.x.x.x.xxx.x.x.x.x.x.x.xxrrx.')],
  bassR:['x.....x...x.....x.....x..x......','x..x......x.....x..x....x.x.....']},
 Afrobeats:{bpm:104,kit:'afro',key:7,minor:0,prog:[[0,4,5,3],[3,4,0,5],[5,3,0,4]],chord:'guitar',mel:['marimba','flute','pluck'],bass:'sub',col:'#ffd23a',
  drums:[D('k:x...x...x...x...x...x...x...x...','r:...x..x.....x.....x..x.....x....','s:............x...............x...','S:x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.','p:......x...x...........x...x..x..'),
         D('k:x......xx.......x......xx...x...','r:...x..x...x..x.....x..x...x..x..','c:............x...............x...','h:..x...x...x...x...x...x...x...x.','S:xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo')],
  bassR:['x..x..x.....x...x..x..x.....x.x.','x......x..x.....x......x..x..x..']},
 House:{bpm:124,kit:'house',key:9,minor:1,prog:[[0,5,2,6],[0,3,5,4],[0,0,3,4]],chord:'piano',mel:['pluck','organ','saw'],bass:'organb',col:'#22c8ff',stab:1,
  drums:[D('k:x...x...x...x...x...x...x...x...','c:....x.......x.......x.......x...','o:..x...x...x...x...x...x...x...x.','h:x.xx..xxx.xx..xxx.xx..xxx.xx..xx'),
         D('k:x...x...x...x...x...x...x...x.x.','c:....x.......x.......x.......x..o','h:xoxoxoxoxoxoxoxoxoxoxoxoxoxoxoxo','r:..x..x....x..x....x..x....x.x...','o:..x...x...x...x...x...x...x...x.')],
  bassR:['..x..xx...x..x....x..xx...x.x...','x..x..x.x..x..x.x..x..x.x..x..x.']},
 'Jersey club':{bpm:140,kit:'jersey',key:6,minor:1,prog:[[0,5,3,4],[5,6,0,0]],chord:'saw',mel:['pluck','bell','lead'],bass:'b808',col:'#5a8cff',
  drums:[D('k:x...x...x..x..x.x...x...x..x..x.','c:....x.......x.......x.......x...','h:..x...x...x...x...x...x...x...x.','p:x..x..x...x...x.x..x..x...x...x.'),
         D('k:x...x...x..x..x.x..xx...x..x..x.','s:....x.......x.......x.......x...','c:....x.......x.......x...x...x.x.','o:..x...x...x...x...x...x...x...x.')],
  bassR:['x...x...x..x..x.x...x...x..x..x.','x.......x..x....x.......x..x....']},
 Phonk:{bpm:130,kit:'phonk',key:4,minor:1,prog:[[0,0,5,4],[0,5,0,6]],chord:'choir',mel:['cowbell','cowbell','lead'],bass:'b808',col:'#c04cff',drive:.4,
  drums:[D('k:x..x..x...x..x..x..x..x...x.x...','c:....x.......x.......x.......x...','h:x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.','o:..............x...............x.'),
         D('k:x.x...x.x.x...x.x.x...x.x.x.x.x.','s:....x.......x.......x.......x...','c:....x.......x.......x.......x...','h:xxxxxxxxxxxxxxxxxxxxxxxxxxxxrrrr')],
  bassR:['x..x..x...x..x..x..x..x...x.x...','x.......x.......x.......x...x...']}};
const DL={k:0,s:1,c:2,h:3,o:4,r:5,p:6,t:7,C:8,S:9};
function drumNotes(rows){const out=[];for(const row of rows){const i=DL[row[0]],s=row.slice(2);for(let k=0;k<Math.min(32,s.length);k++){const ch=s[k],t=k/4,base=i===3?.52:i===9?.6:i===4?.5:i===6||i===5?.62:.92,ac=(i===3||i===9)&&k%4===2?1.12:1;
  if(ch==='x')out.push([t,.25,i,base*ac]);else if(ch==='X')out.push([t,.25,i,1]);else if(ch==='o')out.push([t,.25,i,base*.5]);else if(ch==='r'){out.push([t,.125,i,base*.85]);out.push([t+.125,.125,i,base*.62])}else if(ch==='t')for(let q=0;q<3;q++)out.push([t+q/12,.083,i,base*(.55+.15*q)])}}return out.sort((a,b)=>a[0]-b[0])}
function makeLoop(genre,kind,v,key,minor){
 const g=GENRES[genre];if(key==null){key=g.key;minor=g.minor}
 const r=rng([...genre+kind].reduce((a,c)=>a*31+c.charCodeAt(0)|0,7)+v*101),prog=g.prog[v%g.prog.length],N=[];
 if(kind==='Drums')return{inst:'drums',kit:g.kit,span:8,notes:drumNotes(g.drums[v%g.drums.length]),name:genre+' drums '+(v+1)};
 if(kind==='Hats')return{inst:'drums',kit:g.kit,span:8,notes:drumNotes(g.drums[v%g.drums.length].filter(x=>'hoS'.includes(x[0]))),name:genre+' hats '+(v+1)};
 if(kind==='Bass'){const pat=g.bassR[v%g.bassR.length],inst=g.bass,hits=[];for(let k=0;k<64;k++)if(pat[k%32]!=='.')hits.push(k/4);
  hits.forEach((t,i)=>{const ch=prog[Math.floor(t/4)%4],next=i+1<hits.length?hits[i+1]:16;let m=deg(ch,key,minor,24);while(m<28)m+=12;while(m>40)m-=12;const l=Math.min(next-t,inst==='b808'?2.2:1);
   if(g.slide&&next-t>=1&&r()<.4){N.push([t,l*.55,m,.95]);N.push([t+l*.55,l*.45,m+(r()<.5?7:12),.85])}else N.push([t,l*(inst==='b808'?1:.85),m+(r()<.1&&t%4>2?12:0),.95])});
  return{inst,span:16,notes:N,name:genre+(inst==='b808'?' 808 ':' bass ')+(v+1),drive:g.drive}}
 if(kind==='Chords'){const inst=v===1&&g.chord!=='piano'?(g.chord==='epiano'?'pad':'piano'):g.chord,long=['pad','strings','choir'].includes(inst);let last=null;
  prog.forEach((d,b)=>{let c=[0,2,4].concat(g.sev?[6]:[]).map(x=>deg(d+x,key,minor,48));
   if(last){const mid=last.reduce((a,x)=>a+x,0)/last.length;c=c.map(m=>{while(m-mid>7)m-=12;while(mid-m>7)m+=12;return m}).sort((a,b)=>a-b)}last=c;
   const at=long?[[0,3.95]]:g.stab?[[0,.4],[.75,.4],[1.5,.4],[2.5,.4],[3.25,.4]]:inst==='guitar'?[[0,.6],[.75,.5],[1.5,1],[2.75,.5],[3.25,.6]]:g.sev?[[0,1.6],[1.75,.6],[2.5,1.4]]:inst==='saw'?[[0,1.4],[1.5,1.4],[3,.9]]:[[0,1.9],[2,1.9]];
   at.forEach(([t,l],q)=>c.forEach((m,i)=>N.push([b*4+t+(inst==='guitar'?i*.02:g.sev&&!long?i*.012:0),l,m,(q?.62:.72)+r()*.06])))});
  return{inst,span:16,notes:N,name:genre+' chords '+(v+1)}}
 // a melody (1.7.2): a phrase. Bar 1 states a motif, bar 2 answers it, bar 3 brings the motif back over its chord, bar 4
 // lands on a root. Mostly steps; a leap is filled by steps back; strong beats on chord tones; one contour for the phrase
 const inst=g.mel[v%g.mel.length],fast=['Trap','Drill','Phonk','Rage','Jersey club'].includes(genre);
 const RH=[[0,.75,1.5,2,2.75,3.5],[0,.5,1.5,2.5,3],[0,1,1.5,2.5,3,3.5],[0,.75,1.5,2.25,3],[0,.5,1,1.75,2.5,3.25],[.5,1,1.5,2.5,3]],pk=()=>RH[Math.floor(r()*RH.length)];
 const A=pk(),B=pk(),C=A.filter(t=>t<2).concat([2.5]),OFF=[[0,2,3,0],[0,1,2,3],[3,2,1,0],[0,2,0,2],[0,2,3,0]][Math.floor(r()*5)];
 const near=(d,ch)=>{let best=d,bd=99;for(const t of[ch,ch+2,ch+4])for(const o of[-7,0,7]){const x=t+o;if(x>=-2&&x<=13&&Math.abs(x-d)<bd){bd=Math.abs(x-d);best=x}}return best};
 const line=(rh,d0,ch,target)=>{const out=[];let d=d0,ls=0;rh.forEach((t,k)=>{if(k){let s=[1,1,1,-1,-1,2,-2,3,-3,0][Math.floor(r()*10)];if(Math.abs(ls)>=3)s=-Math.sign(ls)*(r()<.7?1:2);
   const left=rh.length-k;if(target!=null&&left<=2)s=Math.sign(target-d)*Math.min(Math.abs(target-d),left===1?4:2);d+=s;ls=s}if(t%1===0)d=near(d,ch);d=clamp(d,-2,13);out.push([t,d])});return out};
 const d0=near(2+Math.floor(r()*3)+OFF[0],prog[0]),motif=line(A,d0,prog[0],null);
 const bars=[motif,line(B,motif[motif.length-1][1]+OFF[1]-OFF[0],prog[1],near(d0+OFF[2],prog[2])),motif.map(([t,d])=>[t,t%1===0?near(d+OFF[2]-OFF[0],prog[2]):clamp(d+OFF[2]-OFF[0],-2,13)]),line(C,motif[0][1]+OFF[3]-OFF[0],prog[3],near(d0+OFF[3],prog[3]))];
 {const end=bars[3],k=end.length-1,prev=k?end[k-1][1]:end[k][1],ch=prog[3],holds=[ch,ch+2,ch+4].some(x=>((x%7)+7)%7===0),goals=(holds?[0,7]:[ch,ch-7,ch+7]).filter(x=>x>=-2&&x<=13);
  end[k][1]=goals.reduce((a,x)=>Math.abs(x-prev)<Math.abs(a-prev)?x:a,goals[0])}
 const base=inst==='bell'||inst==='musicbox'?72:inst==='brass'||inst==='strings'||inst==='choir'?60:60;
 bars.forEach((list,b)=>list.forEach(([t,d],i)=>{const nx=i+1<list.length?list[i+1][0]:4,last=b===3&&i===list.length-1;
   N.push([b*4+t,Math.min(nx-t,last?1.5:1)*.92,clamp(deg(d,key,minor,base),50,98),.66+(t%1===0?.12:0)+(b===0&&i===0?.05:0)+r()*.05]);
   if(fast&&inst!=='choir'&&inst!=='strings'&&r()<.14&&nx-t>=.75)N.push([b*4+t+.5,.22,clamp(deg(d+1,key,minor,base),50,98),.45])}));
 return{inst,span:16,notes:N,name:genre+' '+INSTS[inst][0].replace(/^(Rage|Phonk) /,'').toLowerCase()+' '+(v+1)}}
const KINDS=['Drums','Hats','Bass','Chords','Melody'];
const LIB=[];for(const g in GENRES)for(const k of KINDS){const n=k==='Drums'?GENRES[g].drums.length:k==='Hats'?1:k==='Bass'?2:k==='Chords'?2:6;for(let v=0;v<n;v++)LIB.push({g,k,v,name:makeLoop(g,k,v).name})}

// a finished beat of a genre, laid out as a song
let uid=1;const nid=p=>p+(uid++).toString(36)+Math.random().toString(36).slice(2,6);
const COLORS=['#ff2d55','#22c8ff','#ffb13a','#a06cff','#38d68c','#ff7a1a','#5a8cff','#ff5ab0','#38d6c0','#ffd23a'];
function newTrack(type,inst,name,i,kit){return{id:nid('t'),type,inst,kit:kit||'trap',name,color:COLORS[i%COLORS.length],vol:.75,pan:0,mute:false,solo:false,fx:{low:0,mid:0,high:0,rev:0,echo:0,drive:0},clips:[]}}
const clipOf=(l,start,len)=>({id:nid('c'),name:l.name,start,len:len||l.span,span:l.span,notes:l.notes.map(n=>n.slice())});
function demoBeat(genre){
 const g=GENRES[genre],p={v:1,name:genre+' demo',bpm:g.bpm,key:g.key,minor:!!g.minor,swing:g.swing||0,loop:{on:false,a:0,b:16},tracks:[]};
 const add=(kind,v,name,vol,rev,where,pan,echo)=>{const l=makeLoop(genre,kind,v,g.key,g.minor),t=newTrack(l.inst==='drums'?'drum':'inst',l.inst,name||INSTS[l.inst][0],p.tracks.length,l.kit);t.vol=vol;t.fx.rev=rev;t.fx.echo=echo||0;t.pan=pan||0;t.fx.drive=l.drive||0;for(const[s,n]of where)t.clips.push(clipOf(l,s,n));p.tracks.push(t)};
 // bars 1-4 intro, 5-12 hook, 13-20 verse, 21-28 hook, 29-32 outro
 add('Drums',0,'Drums',.86,.03,[[16,32],[80,32]]);
 add('Drums',1,'Verse drums',.78,.03,[[48,32]]);
 add('Bass',0,null,.80,0,[[16,32],[80,32]]);if(g.bassR.length>1)add('Bass',1,'Verse bass',.76,0,[[48,32]]);
 add('Chords',0,null,.62,.28,[[0,48],[80,48]]);add('Chords',1,null,.52,.3,[[48,32]],-.15);
 add('Melody',0,null,.66,.3,[[0,16],[16,32],[80,32],[112,16]],.12,.28);
 add('Melody',1,null,.52,.35,[[32,16],[56,16],[96,16]],-.3,.22);
 return p}
if(typeof module!=='undefined')module.exports={LIB,GENRES,makeLoop,demoBeat,drumNotes};
