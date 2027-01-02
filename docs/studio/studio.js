// Scattah Studio in the browser: the window. (engine.js makes the sound.)
'use strict';
const $=s=>document.querySelector(s),el=(t,c,x)=>{const e=document.createElement(t);if(c)e.className=c;if(x!=null)e.textContent=x;return e};
const KEYN=['C','C#','D','Eb','E','F','F#','G','Ab','A','Bb','B'];
let P=null,audio=new Map(),ctx=null,G=null,sel=null,selT=null,ppb=22,tab='edit',playing=false,rec=null,metro=false,songId=null;
const store={get(k){try{return localStorage.getItem(k)}catch(e){return null}},set(k,v){try{localStorage.setItem(k,v);return true}catch(e){return false}},del(k){try{localStorage.removeItem(k)}catch(e){}}};
const toast=m=>{const t=$('#toast');t.textContent=m;t.classList.add('on');clearTimeout(toast.t);toast.t=setTimeout(()=>t.classList.remove('on'),2600)};

// ---- recordings stay on this device (IndexedDB)
const idb=()=>new Promise((ok,no)=>{try{const r=indexedDB.open('scattah-studio',1);r.onupgradeneeded=()=>r.result.createObjectStore('audio');r.onsuccess=()=>ok(r.result);r.onerror=()=>no(r.error)}catch(e){no(e)}});
const putAudio=async(id,b)=>{const d=await idb(),ch=[];for(let c=0;c<Math.min(2,b.numberOfChannels);c++)ch.push(b.getChannelData(c).slice());return new Promise((ok,no)=>{const t=d.transaction('audio','readwrite');t.objectStore('audio').put({sr:b.sampleRate,ch},id);t.oncomplete=ok;t.onerror=()=>no(t.error)})};
const getAudio=async id=>{const d=await idb();return new Promise((ok,no)=>{const q=d.transaction('audio').objectStore('audio').get(id);q.onsuccess=()=>ok(q.result);q.onerror=()=>no(q.error)})};

// ---- the project, saved by itself, with undo
let undoS=[],redoS=[],saveT;
const snap=()=>JSON.stringify(P);
let lastSnap='';
function changed(quiet){const now=snap();if(now!==lastSnap&&!quiet){undoS.push(lastSnap);if(undoS.length>80)undoS.shift();redoS=[]}lastSnap=now;if(G)G.sync();$('#undo').disabled=!undoS.length;$('#redo').disabled=!redoS.length;clearTimeout(saveT);saveT=setTimeout(save,500)}
function save(){if(!P)return;if(!P.tracks.some(t=>t.clips.length))return;if(!songId)songId='s'+Date.now();const ix=JSON.parse(store.get('scst-index')||'[]').filter(x=>x.id!==songId);ix.unshift({id:songId,name:P.name,at:Date.now()});const ok=store.set('scst-'+songId,snap())&&store.set('scst-index',JSON.stringify(ix.slice(0,60)));$('#saved').textContent=ok?'Saved here':'Not saved: storage is off'}
function step(from,to){if(!from.length)return;to.push(snap());P=JSON.parse(from.pop());lastSnap=snap();rebuildGraph();if(!find(sel))sel=null;if(!P.tracks.find(t=>t.id===selT))selT=P.tracks[0]?.id;changed(true);draw()}
const find=id=>{for(const t of P.tracks)for(const c of t.clips)if(c.id===id)return{t,c};return null};
const track=id=>P.tracks.find(t=>t.id===id);
const songEnd=()=>Math.max(0,...P.tracks.flatMap(t=>t.clips.map(c=>c.start+c.len)));
async function load(p,id){stop();P=p;songId=id||null;sel=null;selT=P.tracks[0]?.id||null;undoS=[];redoS=[];lastSnap=snap();audio=new Map();rebuildGraph();seek(0);draw();changed(true);
 for(const c of P.tracks.flatMap(t=>t.clips))if(c.audio&&!audio.has(c.audio)){try{const a=await getAudio(c.audio);if(a){ready();const b=ctx.createBuffer(a.ch.length,a.ch[0].length,a.sr);a.ch.forEach((d,i)=>b.copyToChannel(d,i));audio.set(c.audio,b)}}catch(e){}}drawLanes()}
const blank=()=>({v:1,name:'New song',bpm:140,key:5,minor:true,swing:0,loop:{on:false,a:0,b:16},tracks:[]});

// ---- sound
function ready(){if(!ctx){ctx=new (window.AudioContext||window.webkitAudioContext)({latencyHint:'interactive'});if(navigator.audioSession)try{navigator.audioSession.type='playback'}catch(e){}rebuildGraph()}if(ctx.state!=='running')ctx.resume();return ctx}
function rebuildGraph(){if(!ctx||!P)return;if(G)G.out.disconnect();G=makeGraph(ctx,P)}
let nextB=0,nextT=0,jump=false,held=[],timer,marks=[],playPos=0,lastTick=0;
function play(){ready();if(playing)return stop();playing=true;if(!P.loop.on&&playPos>=songEnd()&&!rec)playPos=0;if(P.loop.on&&(playPos<P.loop.a||playPos>=P.loop.b))playPos=P.loop.a;nextB=playPos;nextT=ctx.currentTime+.09;jump=true;marks=[{t:nextT,b:nextB}];pump();timer=setInterval(pump,25);icon();warm()}
function stop(){if(rec)finishRec();if(!playing)return;playing=false;clearInterval(timer);held.forEach(s=>{try{s.stop()}catch(e){}});held=[];
 // what is already on its way is let go softly: a new mixer, the old one fades
 if(G){const old=G;old.out.gain.setTargetAtTime(0,ctx.currentTime,.03);setTimeout(()=>old.out.disconnect(),300);G=makeGraph(ctx,P)}icon();drawPos()}
function pump(){const spb=60/P.bpm,ahead=document.hidden?1.2:.18;while(nextT<ctx.currentTime+ahead){const L=P.loop;let e=nextB+.25;const lim=L.on&&nextB<L.b?L.b:1e9;e=Math.min(e,lim);const b0=nextB,t0=nextT;
  scheduleRange(G,P,audio,b0,e,b=>t0+(b-b0)*spb,jump,lim,held);jump=false;
  if(metro||rec)for(let k=Math.ceil(b0-1e-6);k<e;k++)click(t0+(k-b0)*spb,k%4===0);
  nextB=e;nextT+=(e-b0)*spb;if(nextB>=lim-1e-9){nextB=L.a;jump=true;marks.push({t:nextT,b:nextB})}
  if(!L.on&&!rec&&nextB>=songEnd()+1){const at=nextT;setTimeout(()=>{if(playing&&!rec&&!P.loop.on){stop();seek(0)}},(at-ctx.currentTime)*1000);clearInterval(timer);break}}
 held=held.length>60?held.slice(-30):held}
function click(t,hi){const o=ctx.createOscillator(),g=ctx.createGain();o.frequency.value=hi?1760:1180;g.gain.setValueAtTime(.18,t);g.gain.exponentialRampToValueAtTime(.001,t+.05);o.connect(g);g.connect(ctx.destination);o.start(t);o.stop(t+.06)}
function warm(){ // the sounds the song needs, made ahead in small pieces so that nothing stutters
 const jobs=[];for(const t of P.tracks){if(t.inst==='drums')for(let i=0;i<10;i++)jobs.push(()=>drumBuffer(ctx,t.kit,i));else if(BUFFERED[t.inst])for(const m of new Set(t.clips.flatMap(c=>(c.notes||[]).map(n=>clamp(Math.round(n[2]/3)*3,24,99)))))jobs.push(()=>toneBuffer(ctx,t.inst,m))}
 const go=()=>{const j=jobs.shift();if(j){j();setTimeout(go,4)}};go()}
function seek(b){playPos=Math.max(0,b);if(playing){held.forEach(s=>{try{s.stop()}catch(e){}});held=[];nextB=playPos;nextT=ctx.currentTime+.06;jump=true;marks=[{t:nextT,b:nextB}]}drawPos()}
function where(){if(!playing)return playPos;const t=ctx.currentTime-(ctx.outputLatency||0);while(marks.length>1&&marks[1].t<=t)marks.shift();const m=marks[0];return Math.max(m.b,m.b+(t-m.t)*P.bpm/60)}
const icon=()=>{$('#play').classList.toggle('on',playing);$('#playicon').setAttribute('d',playing?'M6 5h12v14H6z':'M7 4l13 8-13 8z');$('#rec').classList.toggle('on',!!rec)};

// ---- recording: your voice on a voice track, the keys on any other
async function record(){ready();if(rec){stop();return}
 let t=track(selT);if(!t){t=addTrack('audio');}
 if(t.type==='audio'){let s;try{s=await navigator.mediaDevices.getUserMedia({audio:{echoCancellation:false,noiseSuppression:false,autoGainControl:false}})}catch(e){toast('Allow the microphone to record your voice');return}
  if(playing)stop();const src=ctx.createMediaStreamSource(s),pr=ctx.createScriptProcessor(4096,1,1),z=ctx.createGain();z.gain.value=0;const chunks=[];pr.onaudioprocess=e=>chunks.push({t:e.playbackTime,d:e.inputBuffer.getChannelData(0).slice()});src.connect(pr);pr.connect(z);z.connect(ctx.destination);
  rec={kind:'voice',t:t.id,from:playPos,s,src,pr,chunks};toast('Recording. Headphones on, press stop when done')}
 else{rec={kind:'keys',t:t.id,from:playPos,notes:[]};setTab('keys');toast('Recording the keys. Play!')}
 const wasLoop=P.loop.on;rec.loop=wasLoop;P.loop.on=false;if(!playing)play();rec.t0=marks[0].t;rec.b0=marks[0].b;icon()}
async function finishRec(){const r=rec;rec=null;P.loop.on=r.loop;const spb=60/P.bpm,t=track(r.t);icon();if(!t)return;
 if(r.kind==='voice'){r.src.disconnect();r.pr.disconnect();r.s.getTracks().forEach(x=>x.stop());if(!r.chunks.length)return;
  // the sound that came in belongs to what was heard then: both latencies are taken off
  const lat=(ctx.outputLatency||.01)+(ctx.baseLatency||.005)+4096*2/ctx.sampleRate,skip=Math.max(0,Math.round((r.t0+lat-r.chunks[0].t)*ctx.sampleRate)),n=r.chunks.length*4096-skip;if(n<ctx.sampleRate*.2){toast('Too short to keep');return}
  const b=ctx.createBuffer(1,n,ctx.sampleRate),d=b.getChannelData(0);let p=-skip,pk=0;for(const c of r.chunks){for(let i=0;i<4096;i++,p++)if(p>=0&&p<n){d[p]=c.d[i];pk=Math.max(pk,Math.abs(c.d[i]))}}
  if(pk>.001){const g=Math.min(6,.8/pk);for(let i=0;i<n;i++)d[i]*=g}
  const id=nid('a');audio.set(id,b);t.clips.push({id:nid('c'),name:'Take '+(t.clips.length+1),start:r.b0,len:n/ctx.sampleRate/spb,off:0,audio:id});putAudio(id,b).catch(()=>toast('This take could not be stored; export before you leave'));toast(pk>.001?'Take saved':'The microphone was silent')}
 else if(r.notes.length){const a=Math.floor(r.b0/4)*4,end=Math.ceil(Math.max(...r.notes.map(n=>n[0]+n[1]))/4)*4;t.clips.push({id:nid('c'),name:'Played',start:a,len:Math.max(4,end-a),span:Math.max(4,end-a),notes:r.notes.map(n=>[Math.round((n[0]-a)*4)/4,Math.max(.25,Math.round(n[1]*4)/4),n[2],n[3]])})}
 changed();draw()}

// ---- keys
const down=new Map();
function noteOn(m,vel=.85){const t=track(selT);if(!t||t.type==='audio')return;ready();if(down.has(m))return;const v=playNote(ctx,G.tr.get(t.id).in,t.inst,ctx.currentTime,m,null,vel,t.kit);down.set(m,{v,b:where()});document.querySelectorAll(`[data-m="${m}"]`).forEach(x=>x.classList.add('on'))}
function noteOff(m){const n=down.get(m);if(!n)return;down.delete(m);n.v.stop(ctx.currentTime);if(rec&&rec.kind==='keys')rec.notes.push([n.b,Math.max(.1,where()-n.b),m,.85]);document.querySelectorAll(`[data-m="${m}"]`).forEach(x=>x.classList.remove('on'))}

// ---- the timeline
const LW=()=>Math.max(64,Math.ceil((songEnd()+32)/16)*16)*ppb;
function addTrack(type,inst,name,kit){const t=newTrack(type,inst||(type==='audio'?'voice':type==='drum'?'drums':'piano'),name||(type==='audio'?'Voice':type==='drum'?'Drums':INSTS[inst||'piano'][0]),P.tracks.length,kit);if(type==='audio')t.fx={low:-3,mid:1,high:3,rev:.18,echo:.08,drive:0};P.tracks.push(t);selT=t.id;if(G)G.sync();return t}
function draw(){$('#pname').value=P.name;$('#bpm').value=P.bpm;$('#key').value=P.key+(P.minor?'m':'');$('#loop').classList.toggle('on',P.loop.on);drawHeads();drawLanes();drawPanel()}
function drawHeads(){const h=$('#heads'),y=$('#lanesw').scrollTop;h.textContent='';for(const t of P.tracks){const d=el('div','hd'+(t.id===selT?' sel':''));d.style.setProperty('--c',t.color);const b=el('b',0,t.name);b.title='Double-click to rename';const ms=el('div','ms');
  for(const[k,x]of[['mute','m'],['solo','s']]){const q=el('button',x+(t[k]?' on':''),x.toUpperCase());q.title=k==='mute'?'Mute':'Solo';q.onclick=e=>{e.stopPropagation();t[k]=!t[k];changed();drawHeads()};ms.append(q)}
  const v=el('input');v.type='range';v.min=0;v.max=1;v.step=.01;v.value=t.vol;v.setAttribute('aria-label',t.name+' volume');v.oninput=()=>{t.vol=+v.value;if(G)G.sync()};v.onchange=()=>changed();v.onclick=e=>e.stopPropagation();
  d.onclick=()=>{selT=t.id;sel=null;draw()};b.ondblclick=()=>{const n=prompt('Track name',t.name);if(n){t.name=n.slice(0,40);changed();drawHeads()}};d.append(b,ms,v);h.append(d)}
 const pad=el('div');pad.style.height='200px';h.append(pad);h.scrollTop=y}
function drawLanes(){const L=$('#lanes');L.textContent='';const w=LW();L.style.width=w+'px';const bar=ppb*4;L.style.backgroundImage=`repeating-linear-gradient(90deg,#ffffff22 0 1px,#0000 1px ${bar}px),repeating-linear-gradient(90deg,#ffffff0b 0 1px,#0000 1px ${ppb}px),repeating-linear-gradient(90deg,#0000 0 ${bar*4}px,#ffffff07 ${bar*4}px ${bar*8}px)`;
 for(const t of P.tracks){const l=el('div','lane');l.dataset.t=t.id;for(const c of t.clips)l.append(clipEl(t,c));L.append(l)}
 if(!P.tracks.length){const e=el('div');e.id='empty';e.innerHTML='<b>The floor is your canvas.</b>Drag a loop here, or start from a finished beat and change it.<br>';const a=el('button','gold','Start from a beat'),b=el('button','glass','Record my voice');b.style.display='inline-block';a.onclick=starter;b.onclick=()=>{addTrack('audio');changed();draw();record()};e.append(a,b);L.append(e)}
 $('#ph').style.height=Math.max(L.scrollHeight,$('#lanesw').clientHeight)+'px';drawRuler();drawPos();clipBar()}
function clipEl(t,c){const d=el('div','clip'+(c.id===sel?' sel':''));d.style.cssText=`left:${c.start*ppb}px;width:${Math.max(8,c.len*ppb-1)}px;--c:${t.color}`;d.dataset.c=c.id;d.append(el('span',0,c.name));const k=el('canvas');d.append(k,el('i'));paintClip(k,t,c);return d}
function paintClip(k,t,c){const W=Math.min(3000,Math.max(8,c.len*ppb)),H=46;k.width=W;k.height=H;const g=k.getContext('2d');g.fillStyle='#ffffffd9';
 if(c.audio){const b=audio.get(c.audio);if(!b)return;const d=b.getChannelData(0),spp=60/P.bpm/ppb*b.sampleRate*(c.len*ppb/W),o=(c.off||0)*b.sampleRate;for(let x=0;x<W;x+=2){let m=0;const a=Math.floor(o+x*spp),e=Math.floor(o+(x+2)*spp),st=Math.max(1,Math.floor((e-a)/40));for(let i=a;i<e&&i<d.length;i+=st)m=Math.max(m,Math.abs(d[i]));const h=Math.max(1,m*H*.95);g.fillRect(x,(H-h)/2,1.4,h)}return}
 const sp=c.span||c.len,s=W/c.len;let lo=127,hi=0;for(const n of c.notes){lo=Math.min(lo,n[2]);hi=Math.max(hi,n[2])}if(t.type==='drum'){lo=0;hi=9}const r=Math.max(8,hi-lo+1);
 for(let q=0;q*sp<c.len;q++){if(q){g.fillStyle='#ffffff55';g.fillRect(q*sp*s,0,1,H);g.fillStyle='#ffffffd9'}for(const n of c.notes){const x=(q*sp+n[0])*s;if(x<W)g.fillRect(x,t.type==='drum'?H-4-n[2]/9*(H-6):H-3-(n[2]-lo+.5)/r*(H-4),Math.max(1.6,Math.min(n[1]*s-1,W-x)),2.6)}}}
function drawRuler(){const c=$('#ruler'),w=$('#rulerw').clientWidth,r=devicePixelRatio||1,x0=$('#lanesw').scrollLeft;c.width=w*r;c.height=31*r;c.style.width=w+'px';const g=c.getContext('2d');g.scale(r,r);
 const L=P.loop;g.fillStyle=L.on?'#ffb22e66':'#ffffff1a';g.fillRect(L.a*ppb-x0,0,(L.b-L.a)*ppb,9);g.fillStyle=L.on?'#ffb22e':'#ffffff55';g.fillRect(L.a*ppb-x0,0,3,14);g.fillRect(L.b*ppb-x0-3,0,3,14);
 g.font='600 11px system-ui';const every=ppb*4<26?4:ppb*4<50?2:1;for(let b=Math.floor(x0/ppb/4);b*4*ppb-x0<w;b++){const x=b*4*ppb-x0;g.fillStyle='#ffffff30';g.fillRect(x,b%every?22:14,1,20);if(b%every===0){g.fillStyle='#cfc4e2';g.fillText(b+1,x+4,26)}}}
function drawPos(){const b=where();$('#ph').style.transform=`translateX(${b*ppb-1}px)`;$('#pos').textContent=Math.floor(b/4+1e-6)+1+'.'+(Math.floor(b%4+1e-6)+1);return b}
let mtr=new Float32Array(1024),lvl=0;
function frame(){requestAnimationFrame(frame);if(!P)return;if(playing){const b=drawPos();playPos=b;const w=$('#lanesw'),x=b*ppb;if(!drag&&(x>w.scrollLeft+w.clientWidth*.86||x<w.scrollLeft))w.scrollLeft=Math.max(0,x-w.clientWidth*.12);if(tab==='edit')gridNow(b)}
 const c=$('#meter');if(c.offsetParent){let p=0;if(G){G.an.getFloatTimeDomainData(mtr);for(const v of mtr)p=Math.max(p,Math.abs(v))}lvl=Math.max(p,lvl*.9);const g=c.getContext('2d');g.clearRect(0,0,120,26);for(let i=0;i<24;i++){g.fillStyle=i/24<lvl?`hsl(${220-Math.pow(i/24,.6)*0},0%,0%)`:'#ffffff14';if(i/24<lvl)g.fillStyle=i<9?'#0a5cff':i<14?'#d01a44':i<18?'#ff4a1a':i<21?'#ff9a1a':'#ffe14a';g.fillRect(i*5,4,3.6,18)}}}
// moving, copying and stretching clips
let drag=null;const snapTo=b=>Math.round(b*(ppb>40?4:1))/(ppb>40?4:1);
$('#lanes').addEventListener('pointerdown',e=>{const d=e.target.closest('.clip');if(e.button)return;if(!d){const l=e.target.closest('.lane');if(l){drag={bg:1,x:e.clientX,y:e.clientY,t:l.dataset.t}}return}
 const f=find(d.dataset.c);sel=f.c.id;selT=f.t.id;let c=f.c;if(e.altKey){c=JSON.parse(JSON.stringify(c));c.id=nid('c');f.t.clips.push(c);sel=c.id;drawLanes()}else{document.querySelectorAll('.clip.sel').forEach(x=>x.classList.remove('sel'));d.classList.add('sel')}
 const node=document.querySelector(`[data-c="${sel}"]`);drag={c,t:f.t,node,x:e.clientX,y:e.clientY,s:c.start,l:c.len,size:e.target.tagName==='I',moved:false};try{node.setPointerCapture(e.pointerId)}catch(x){}clipBar();drawHeads();drawPanel()});
addEventListener('pointermove',e=>{if(!drag||drag.bg)return;const dx=(e.clientX-drag.x)/ppb;if(!drag.moved&&Math.hypot(e.clientX-drag.x,e.clientY-drag.y)<5)return;drag.moved=true;const c=drag.c;
 if(drag.size){let l=Math.max(ppb>40?.25:1,snapTo(drag.l+dx));if(c.audio){const b=audio.get(c.audio);if(b)l=Math.min(l,(b.duration-(c.off||0))*P.bpm/60)}c.len=l;drag.node.style.width=c.len*ppb-1+'px'}
 else{c.start=Math.max(0,snapTo(drag.s+dx));drag.node.style.left=c.start*ppb+'px';document.querySelectorAll('.lane').forEach(l=>{const r=l.getBoundingClientRect(),ov=e.clientY>=r.top&&e.clientY<r.bottom,t=track(l.dataset.t);l.classList.toggle('over',ov);if(ov&&t!==drag.t&&fits(c,drag.t,t)){drag.t.clips=drag.t.clips.filter(x=>x!==c);t.clips.push(c);drag.t=t;selT=t.id;drag.node.style.setProperty('--c',t.color);l.append(drag.node)}})}});
const fits=(c,a,b)=>c.audio?b.type==='audio':b.type===a.type;
addEventListener('pointerup',e=>{const d=drag;drag=null;if(!d)return;if(d.bg){if(Math.hypot(e.clientX-d.x,e.clientY-d.y)<6){sel=null;selT=d.t;seek(snapTo((e.clientX-$('#lanes').getBoundingClientRect().left)/ppb));draw()}return}document.querySelectorAll('.lane.over').forEach(l=>l.classList.remove('over'));if(d.moved){changed();drawLanes();drawHeads()}});
addEventListener('pointercancel',()=>{if(drag&&!drag.bg&&drag.moved){changed();drawLanes()}drag=null});
$('#lanes').addEventListener('dblclick',e=>{const d=e.target.closest('.clip');if(d){setTab('edit',true);return}const l=e.target.closest('.lane'),t=l&&track(l.dataset.t);if(!t||t.type==='audio')return;const s=Math.floor((e.clientX-$('#lanes').getBoundingClientRect().left)/ppb/4)*4,c={id:nid('c'),name:'New part',start:s,len:8,span:8,notes:[]};t.clips.push(c);sel=c.id;selT=t.id;changed();draw();setTab('edit',true)});
$('#lanesw').addEventListener('scroll',()=>{$('#heads').scrollTop=$('#lanesw').scrollTop;drawRuler()});
$('#heads').addEventListener('wheel',e=>{$('#lanesw').scrollTop+=e.deltaY},{passive:true});
$('#lanesw').addEventListener('wheel',e=>{if(e.ctrlKey||e.metaKey){e.preventDefault();zoom(e.deltaY<0?1.15:1/1.15,e.clientX)}},{passive:false});
function zoom(k,cx){const w=$('#lanesw'),r=w.getBoundingClientRect(),x=(cx??r.left+w.clientWidth/2)-r.left,b=(w.scrollLeft+x)/ppb;ppb=clamp(ppb*k,5,120);drawLanes();w.scrollLeft=b*ppb-x;drawRuler()}
let rd=null;$('#rulerw').addEventListener('pointerdown',e=>{const r=$('#rulerw').getBoundingClientRect(),b=(e.clientX-r.left+$('#lanesw').scrollLeft)/ppb,L=P.loop,near=x=>Math.abs(x-b)*ppb<12;rd=e.clientY-r.top<15?(near(L.a)?'a':near(L.b)?'b':'new'):'seek';if(rd==='seek')seek(snapTo(b));if(rd==='new')rd={from:Math.max(0,Math.floor(b/4)*4),x:e.clientX};$('#rulerw').setPointerCapture(e.pointerId)});
$('#rulerw').addEventListener('pointermove',e=>{if(!rd)return;const b=Math.max(0,(e.clientX-$('#rulerw').getBoundingClientRect().left+$('#lanesw').scrollLeft)/ppb),s=Math.round(b/4)*4,L=P.loop;if(rd==='seek')seek(snapTo(b));else if(rd==='a')L.a=Math.min(s,L.b-4);else if(rd==='b')L.b=Math.max(s,L.a+4);else if(Math.abs(e.clientX-rd.x)>8){L.a=Math.min(rd.from,s);L.b=Math.max(rd.from+4,s);L.on=true;$('#loop').classList.add('on')}drawRuler()});
$('#rulerw').addEventListener('pointerup',()=>{if(rd&&rd!=='seek')changed();rd=null});

// ---- what can be done to a clip
function clipBar(){const f=sel&&find(sel),b=$('#clipbar');b.hidden=!f;if(!f)return;$('#cbname').textContent=f.c.name;b.querySelectorAll('.nt').forEach(x=>x.hidden=f.t.type!=='inst');b.querySelector('[data-a=edit]').hidden=!!f.c.audio;document.body.style.setProperty('--dock',$('#dock').offsetHeight+'px')}
function act(a){const f=sel&&find(sel);if(!f)return;const{t,c}=f,cp=()=>{const n=JSON.parse(JSON.stringify(c));n.id=nid('c');return n};
 if(a==='edit')return setTab('edit',true);
 if(a==='dup'){const n=cp();n.start=c.start+c.len;t.clips.push(n);sel=n.id}
 if(a==='del'){t.clips=t.clips.filter(x=>x!==c);sel=null}
 if(a==='split'){let p=snapTo(where());if(p<=c.start||p>=c.start+c.len)p=c.start+Math.max(1,Math.round(c.len/2));const n=cp(),d=p-c.start;n.start=p;n.len=c.len-d;c.len=d;if(c.audio)n.off=(c.off||0)+d*60/P.bpm;else{const sp=c.span||(d+n.len);c.span=sp;n.span=sp;n.notes=c.notes.map(x=>[((x[0]-d)%sp+sp)%sp,...x.slice(1)]).sort((x,y)=>x[0]-y[0])}t.clips.push(n)}
 const tr={up:1,down:-1,oct:12}[a];if(tr){let k=tr;if(a==='oct'&&Math.max(...c.notes.map(n=>n[2]))>84)k=-24;c.notes.forEach(n=>n[2]=clamp(n[2]+k,20,108))}
 changed();draw()}
$('#clipbar').onclick=e=>{const a=e.target.dataset.a;if(a)act(a)};

// ---- the lower panel
function setTab(t,open){if(t==='loops'){$('#lib').classList.toggle('open');return}if(!open&&t===tab&&$('#dock').classList.contains('open')&&!rec){$('#dock').classList.remove('open')}else{tab=t;$('#dock').classList.add('open')}drawPanel();drawLanes()}
$('#tabs').onclick=e=>{const t=e.target.dataset.t;if(t)setTab(t);if(e.target.id==='dockx'){$('#dock').classList.remove('open');drawPanel();drawLanes()}};
let gridCells=[];
function drawPanel(){const p=$('#panel'),op=$('#dock').classList.contains('open');$('#tabs').querySelectorAll('[data-t]').forEach(b=>b.classList.toggle('on',op&&b.dataset.t===tab));document.body.style.setProperty('--dock',$('#dock').offsetHeight+'px');const keep=$('#rollw')?.scrollTop,kl=$('#rollw')?.scrollLeft;p.textContent='';gridCells=[];if(!op)return;
 const t=track(selT);if(!t){p.append(el('p',0,'Pick a track first, or drag in a loop.'));return}
 if(tab==='mix')return mixPanel(p,t);if(tab==='keys')return keysPanel(p,t);
 let f=sel&&find(sel);if(!f&&t.clips.length){const b=playPos;f={t,c:t.clips.find(c=>c.start<=b&&c.start+c.len>b)||t.clips[0]}}
 if(!f||f.c.audio){p.append(el('p',0,f?'This is a recording: drag its right edge to trim it, or use Split.':'Double-click the lane to make an empty part, or drag in a loop.'));return}
 const c=f.c,sp=c.span||c.len,bar=el('div','pbar');bar.append(el('b',0,c.name));
 const same=el('button',0,'Only this one');const shared=t.clips.filter(x=>x!==c&&x.name===c.name&&!x.audio);same.onclick=()=>{c.name+=' *';changed();draw()};if(shared.length){bar.append(el('span',0,`Edits reach all ${shared.length+1} copies on this track`),same)}
 const len=el('button',0,sp/4+(sp===4?' bar':' bars'));len.title='Length of the loop';len.onclick=()=>{const n={4:8,8:16,16:4}[sp]||8;for(const x of [c,...shared]){if(n>sp)x.notes=[...x.notes,...x.notes.map(q=>[q[0]+sp,...q.slice(1)])].filter(q=>q[0]<n);else x.notes=x.notes.filter(q=>q[0]<n);x.span=n}changed();drawLanes();drawPanel()};
 const clr=el('button',0,'Clear');clr.onclick=()=>{apply(()=>[]);drawPanel()};bar.append(len,clr);{const lb=LIB.find(l=>l.k==='Melody'&&c.name.replace(/ \*$/,'')===l.name);if(lb){const nm=el('button',0,'New melody');nm.title='Another melody in key, over the same chords';nm.onclick=()=>{c.mv=(c.mv||0)+1;const L=makeLoop(lb.g,'Melody',lb.v+GENRES[lb.g].mel.length*(c.mv+1),P.key,P.minor);apply(()=>L.notes.filter(q=>q[0]<sp).map(q=>q.slice()));drawPanel()};bar.append(nm)}}p.append(bar);
 const apply=fn=>{const n=fn(c.notes);n.sort((a,b)=>a[0]-b[0]);for(const x of [c,...shared])x.notes=n.map(q=>q.slice());changed();for(const x of [c,...shared]){const k=document.querySelector(`[data-c="${x.id}"] canvas`);if(k)paintClip(k,t,x)}};
 if(t.type==='drum'){const n=Math.min(64,Math.round(sp*4)),g=el('div','grid');g.style.setProperty('--n',n);g.style.setProperty('--c',t.color);if(innerWidth<900)g.style.width=74+n*24+'px';
  DRUMS.forEach((nm,i)=>{const s=el('span',0,nm);s.onclick=()=>{ready();playNote(ctx,G.tr.get(t.id).in,'drums',ctx.currentTime,i,.2,.9,t.kit)};g.append(s);for(let k=0;k<n;k++){const b=el('button',Math.floor(k/4)%2?'b':''),hit=()=>c.notes.filter(q=>q[2]===i&&Math.floor(q[0]*4+1e-6)===k),pt=()=>{const h=hit();b.classList.toggle('on',!!h.length);b.classList.toggle('lo',!!h.length&&h[0][3]<.4)};pt();b.setAttribute('aria-label',nm+' step '+(k+1));
    b.onclick=()=>{const h=hit();apply(N=>{const r=N.filter(q=>!h.includes(q));if(!h.length)r.push([k/4,.25,i,i===3||i===9?.55:.9]);else if(h[0][3]>=.4)r.push([k/4,.25,i,.3]);return r});pt();if(hit().length&&!playing)s.onclick()};(gridCells[k]=gridCells[k]||[]).push(b);g.append(b)}});gridCells.f=c;p.append(g);return}
 // the piano roll
 const w=el('div');w.id='rollw';const k=el('canvas');k.id='roll';w.append(k);p.append(w);const RH=14,hi=104,lo=24,X0=44,bw=Math.max(26,Math.min(70,(w.clientWidth-X0-8)/sp)),W=X0+sp*bw,H=(hi-lo+1)*RH,r=devicePixelRatio||1;k.width=W*r;k.height=H*r;k.style.width=W+'px';k.style.height=H+'px';const g=k.getContext('2d');g.scale(r,r);const sc=(P.minor?MINOR:MAJOR).map(x=>(x+P.key)%12),yOf=m=>(hi-m)*RH;
 const paint=()=>{for(let m=lo;m<=hi;m++){const inK=sc.includes(m%12);g.fillStyle=m%12===P.key?'#2d2448':inK?'#1c1730':'#110e1b';g.fillRect(X0,yOf(m),W,RH-1);const bl=[1,3,6,8,10].includes(m%12);g.fillStyle=bl?'#1a1524':'#d8d2e2';g.fillRect(0,yOf(m),X0-3,RH-1);if(m%12===0){g.fillStyle='#463d5c';g.font='600 10px system-ui';g.fillText('C'+(m/12-1),20,yOf(m)+10)}}
  for(let b=0;b<=sp*4;b++){g.fillStyle=b%16===0?'#ffffff44':b%4===0?'#ffffff1f':'#ffffff0b';g.fillRect(X0+b*bw/4,0,1,H)}
  for(const n of c.notes){g.fillStyle=t.color;g.globalAlpha=.45+.55*n[3];g.beginPath();g.roundRect(X0+n[0]*bw+.5,yOf(n[2])+.5,Math.max(4,n[1]*bw-1.5),RH-2,3);g.fill();g.globalAlpha=1;g.strokeStyle='#ffffff88';g.stroke()}};paint();
 const nt=c.notes.map(n=>n[2]);w.scrollTop=keep??yOf(nt.length?(Math.max(...nt)+Math.min(...nt))/2:60)-w.clientHeight/2;if(kl)w.scrollLeft=kl;bar.append(el('span',0,'Click: add · drag: move · right end: length · click a note: remove'));
 let q=null;k.onpointerdown=e=>{const R=k.getBoundingClientRect(),x=(e.clientX-R.left-X0)/bw,m=hi-Math.floor((e.clientY-R.top)/RH);if(x<0){noteOn(m);setTimeout(()=>noteOff(m),220);return}k.setPointerCapture(e.pointerId);const n=[...c.notes].reverse().find(n=>n[2]===m&&x>=n[0]&&x<n[0]+n[1]);
   if(n)q={n,x,m,o:n.slice(),end:n[0]+n[1]-x<Math.min(.2,n[1]*.35),mv:false};else{const nn=[Math.floor(x*4)/4,lastLen,m,.8];nn[1]=Math.min(nn[1],sp-nn[0]);c.notes.push(nn);q={n:nn,x,m,o:nn.slice(),add:true,end:true,mv:false};noteOn(m);setTimeout(()=>noteOff(m),200);paint()}};
 k.onpointermove=e=>{if(!q)return;const R=k.getBoundingClientRect(),x=(e.clientX-R.left-X0)/bw,m=hi-Math.floor((e.clientY-R.top)/RH),dx=Math.round((x-q.x)*4)/4;if(q.end){const l=clamp(q.o[1]+dx,.25,sp-q.n[0]);if(l!==q.n[1]){q.n[1]=l;q.mv=true;lastLen=l}}else{const s=clamp(q.o[0]+dx,0,sp-.25),mm=clamp(q.o[2]+m-q.m,lo,hi);if(s!==q.n[0]||mm!==q.n[2]){if(mm!==q.n[2]&&!playing){noteOn(mm);setTimeout(()=>noteOff(mm),140)}q.n[0]=s;q.n[2]=mm;q.mv=true}}paint()};
 k.onpointerup=()=>{if(!q)return;const d=q;q=null;apply(N=>!d.mv&&!d.add?N.filter(z=>z!==d.n):N.slice());paint()}}
let lastLen=.5,lastCol=-1;
function gridNow(b){const c=gridCells.f;if(!c)return;const k=b>=c.start&&b<c.start+c.len?Math.floor(((b-c.start)%(c.span||c.len))*4):-1;if(k===lastCol)return;(gridCells[lastCol]||[]).forEach(x=>x.classList.remove('now'));(gridCells[k]||[]).forEach(x=>x.classList.add('now'));lastCol=k}
function knob(name,get,set,min,max,fmt,def){const w=el('div','kn'),o=el('output'),s=document.createElementNS('http://www.w3.org/2000/svg','svg');s.setAttribute('viewBox','0 0 56 56');s.setAttribute('role','slider');s.setAttribute('tabindex','0');s.setAttribute('aria-label',name);
 const arc=(a,b,c,wd)=>{const p=x=>{const r=(x*270-225)*Math.PI/180;return[28+23*Math.cos(r),28+23*Math.sin(r)]},[x1,y1]=p(a),[x2,y2]=p(b);return`<path d="M${x1} ${y1}A23 23 0 ${Math.abs(b-a)*270>180?1:0} ${b>a?1:0} ${x2} ${y2}" fill="none" stroke="${c}" stroke-width="${wd}" stroke-linecap="round"/>`};
 const pt=()=>{const v=(get()-min)/(max-min),z=min<0?-min/(max-min):0,r=(v*270-225)*Math.PI/180;s.innerHTML=arc(0,1,'#ffffff1f',4)+(Math.abs(v-z)>.004?arc(Math.min(z,v),Math.max(z,v),'#ff8a1a',4):'')+`<circle cx="28" cy="28" r="17" fill="#2b2542" stroke="#ffffff33"/><path d="M28 28L${28+14*Math.cos(r)} ${28+14*Math.sin(r)}" stroke="#fff" stroke-width="2.6" stroke-linecap="round"/>`;o.textContent=fmt(get());s.setAttribute('aria-valuenow',get().toFixed(2));if(G)G.sync()};
 let y=null,v0;s.onpointerdown=e=>{y=e.clientY;v0=get();s.setPointerCapture(e.pointerId)};s.onpointermove=e=>{if(y===null)return;set(clamp(v0+(y-e.clientY)/140*(max-min),min,max));pt()};s.onpointerup=()=>{y=null;changed()};s.ondblclick=()=>{set(def);pt();changed()};s.onkeydown=e=>{const d={ArrowUp:1,ArrowRight:1,ArrowDown:-1,ArrowLeft:-1}[e.key];if(d){e.preventDefault();e.stopPropagation();set(clamp(get()+d*(max-min)/40,min,max));pt();changed()}};pt();w.append(s,o,el('span',0,name));return w}
function mixPanel(p,t){const f=t.fx,db=v=>(v>0?'+':'')+v.toFixed(1)+' dB',pc=v=>Math.round(v*100)+'%',w=el('div','fx'),grp=(n,...k)=>{const g=el('div','grp'),r=el('div','row');r.append(...k);g.append(el('b',0,n),r);w.append(g)};
 if(t.type!=='audio'){const s=el('select');s.setAttribute('aria-label','Sound');if(t.type==='drum')for(const k in KITS){const o=el('option',0,{trap:'Trap kit',drill:'Drill kit',rage:'Rage kit',boombap:'Boom bap kit',lofi:'Lo-fi kit',rnb:'R&B kit',afro:'Afro kit',house:'House kit',jersey:'Jersey kit',phonk:'Phonk kit'}[k]);o.value=k;s.append(o)}else{const by={};for(const k in INSTS){const[n,g]=INSTS[k];if(!by[g]){by[g]=el('optgroup');by[g].label=g;s.append(by[g])}const o=el('option',0,n);o.value=k;by[g].append(o)}}
  s.value=t.type==='drum'?t.kit:t.inst;s.onchange=()=>{if(t.type==='drum')t.kit=s.value;else{if(t.name===INSTS[t.inst][0])t.name=INSTS[s.value][0];t.inst=s.value}changed();drawHeads();if(!playing){const m=t.type==='drum'?1:(INSTS[t.inst][1]==='Bass'?33:60)+P.key%12;noteOn(m);setTimeout(()=>noteOff(m),400)}};const r=el('div');r.append(s);grp('Sound',r)}
 grp('Tone',knob('Low',()=>f.low,v=>f.low=v,-15,15,db,0),knob('Mid',()=>f.mid,v=>f.mid=v,-15,15,db,0),knob('High',()=>f.high,v=>f.high=v,-15,15,db,0));
 grp('Space and heat',knob('Reverb',()=>f.rev,v=>f.rev=v,0,1,pc,0),knob('Echo',()=>f.echo,v=>f.echo=v,0,1,pc,0),knob('Drive',()=>f.drive,v=>f.drive=v,0,1,pc,0));
 if(pluginsOpen())grp('Scattah plugins',knob('Squeeze',()=>f.sq||0,v=>f.sq=v,0,1,pc,0),knob('Nite Sweep',()=>f.sweep||0,v=>f.sweep=v,0,1,pc,0),knob('Crunch',()=>f.crush||0,v=>f.crush=v,0,1,pc,0),knob('Wide',()=>f.wide||0,v=>f.wide=v,0,1,pc,0));
 else{const g=el('div','grp locked');g.append(el('b',0,'🔒 Scattah plugins'));const r=el('div','row');r.append(el('span',0,'Squeeze · Nite Sweep · Crunch · Wide. Eat the fruit in Scattah Simulation to unlock them.'));const a=el('a','glass','Step inside');a.href='game.html';a.target='_blank';r.append(a);g.append(r);w.append(g)}
 if(hookahsOpen())grp('Hookahz',knob('Hookahz',()=>f.hk||0,v=>f.hk=v,0,1,pc,0));
 else{const g=el('div','grp locked');g.append(el('b',0,'🔒 Hookahz'));const r=el('div','row');r.append(el('span',0,'A smoky haze for any track. Sit in the majlis in Scattah Simulation and take a puff of the shisha to unlock it.'));const a=el('a','glass','Step inside');a.href='game.html';a.target='_blank';r.append(a);g.append(r);w.append(g)}
 grp('Place',knob('Volume',()=>t.vol,v=>t.vol=v,0,1,pc,.75),knob('Left / right',()=>t.pan,v=>t.pan=v,-1,1,v=>Math.abs(v)<.02?'Centre':(v<0?'L ':'R ')+Math.round(Math.abs(v)*100),0));
 if(t.type!=='drum'&&t.type!=='audio'||true)grp('Groove',knob('Swing (song)',()=>P.swing,v=>P.swing=v,0,1,pc,0));
 const g=el('div','grp');g.append(el('b',0,t.name));const r=el('div','row');const x=el('button','glass','Delete track');x.onclick=()=>{P.tracks=P.tracks.filter(q=>q!==t);selT=P.tracks[0]?.id||null;sel=null;changed();rebuildGraph();draw()};const u=el('button','glass','Copy track');u.onclick=()=>{const n=JSON.parse(JSON.stringify(t));n.id=nid('t');n.name+=' 2';n.clips.forEach(c=>c.id=nid('c'));P.tracks.splice(P.tracks.indexOf(t)+1,0,n);selT=n.id;changed();draw()};r.append(u,x);g.append(r);w.append(g);p.append(w)}
function hookahsOpen(){try{return localStorage.getItem('scattah-hookahs')==='1'}catch(e){return false}}
function pluginsOpen(){try{return localStorage.getItem('scattah-plugins')==='1'}catch(e){return false}}
addEventListener('storage',e=>{if((e.key==='scattah-plugins'||e.key==='scattah-hookahs')&&typeof drawPanel==='function')drawPanel()});
let oct=4;const QK='awsedftgyhujkolp;';
function keysPanel(p,t){if(t.type==='audio'){p.append(el('p',0,'A voice track: press the red button and sing or rap. Pick another track to play its sound here.'));return}
 const bar=el('div','pbar');bar.append(el('b',0,t.name),el('span',0,t.type==='drum'?'Tap the pads (keys 1 to 0). Red button records them.':'Play with your mouse, fingers or the A to ; keys. Notes in the song’s key are marked. Red button records.'));p.append(bar);
 if(t.type==='drum'){const g=el('div','pads');DRUMS.forEach((n,i)=>{const b=el('button',0,n);b.dataset.m=i;b.style.setProperty('--c',COLORS[i]);b.onpointerdown=e=>{e.preventDefault();noteOn(i);noteOff(i);b.classList.add('on');setTimeout(()=>b.classList.remove('on'),110)};g.append(b)});p.append(g);return}
 const bs=INSTS[t.inst][1]==='Bass'?-2:0;for(const[n,d]of[['Octave −',-1],['Octave +',1]]){const b=el('button',0,n);b.onclick=()=>{oct=clamp(oct+d,1,6);drawPanel()};bar.append(b)}
 const kb=el('div');kb.id='kb';const base=(oct+1+bs)*12,octs=innerWidth<860?1:2,whites=[0,2,4,5,7,9,11],N=octs*7+1,sc=(P.minor?MINOR:MAJOR).map(x=>(x+P.key)%12);kb.dataset.base=base;
 for(let i=0;i<N;i++){const s=Math.floor(i/7)*12+whites[i%7],k=el('div','wk',(QK[s]||'').toUpperCase()+(sc.includes((base+s)%12)?' •':''));k.dataset.m=base+s;kb.append(k)}
 for(let i=0;i<N-1;i++)if(![2,6].includes(i%7)){const s=Math.floor(i/7)*12+whites[i%7]+1,k=el('div','bk',(QK[s]||'').toUpperCase());k.dataset.m=base+s;k.style.left=(i+1)*100/N-2.1*15/N+'%';k.style.width=63/N+'%';kb.append(k)}
 const fingers=new Map(),at=e=>{const k=document.elementFromPoint(e.clientX,e.clientY)?.closest?.('#kb [data-m]');return k?+k.dataset.m:null};kb.onpointerdown=e=>{e.preventDefault();const m=at(e);if(m!=null){noteOn(m);fingers.set(e.pointerId,m)}};kb.onpointermove=e=>{if(!fingers.has(e.pointerId))return;const m=at(e),o=fingers.get(e.pointerId);if(m!==o){noteOff(o);if(m!=null)noteOn(m);fingers.set(e.pointerId,m)}};const up=e=>{noteOff(fingers.get(e.pointerId));fingers.delete(e.pointerId)};kb.onpointerup=up;kb.onpointercancel=up;kb.onpointerleave=e=>{if(e.pointerType==='mouse')up(e)};p.append(kb)}

// ---- the loop library
let lg='',lk='',prev=null;
function drawLib(){const G1=$('#libg'),K=$('#libk'),L=$('#libl'),q=$('#libq').value.toLowerCase().trim().split(/\s+/).filter(Boolean),chip=(b,x,cur,set)=>{const e=el('button',cur===x?'on':'',x||'All');e.onclick=()=>{set(cur===x?'':x);drawLib()};b.append(e)};G1.textContent=K.textContent=L.textContent='';
 for(const g in GENRES)chip(G1,g,lg,v=>lg=v);for(const k of KINDS)chip(K,k,lk,v=>lk=v);
 const mood={dark:/Drill|Trap|Phonk/,sad:/Lo-fi|R&B|Drill/,happy:/Afro|House/,chill:/Lo-fi|R&B/,hard:/Rage|Phonk|Drill/,808:/808/};const hit=LIB.filter(l=>(!lg||l.g===lg)&&(!lk||l.k===lk)&&q.every(w=>{const s=(l.name+' '+l.k+' '+l.g).toLowerCase();return s.includes(w)||s.includes(w.replace(/s$/,''))||(mood[w]&&mood[w].test(l.g+l.name))}));$('#libn').textContent=hit.length+' loops';
 if(!hit.length)L.append(el('p',0,'Nothing by that name. Try a style, or a sound such as bell, flute or 808.'));
 for(const l of hit){const d=el('div','lp'),b=el('button',prev&&prev.name===l.name?'on':'',prev&&prev.name===l.name?'■':'▶'),i=el('div','bar'),a=el('button',0,'+');b.setAttribute('aria-label','Hear '+l.name);a.setAttribute('aria-label','Add '+l.name);i.style.setProperty('--c',GENRES[l.g].col);i.append(el('b',0,l.name),el('small',0,l.k+' · '+(l.k==='Drums'||l.k==='Hats'?2:4)+' bars'));b.onclick=()=>hear(l);a.onclick=()=>{drop(l,null,null);if(innerWidth<860)$('#lib').classList.remove('open')};d.append(b,i,a);
  d.addEventListener('pointerdown',e=>{if(e.target.closest('button')||e.button||e.pointerType==='touch')return;const s={x:e.clientX,y:e.clientY};let gh=null;const mv=e=>{if(!gh&&Math.hypot(e.clientX-s.x,e.clientY-s.y)>6){gh=el('div','ghost',l.name);gh.style.setProperty('--c',GENRES[l.g].col);document.body.append(gh)}if(gh){gh.style.left=e.clientX+10+'px';gh.style.top=e.clientY+8+'px'}},up=e=>{removeEventListener('pointermove',mv);removeEventListener('pointerup',up);if(!gh)return;gh.remove();const r=$('#lanesw').getBoundingClientRect();if(e.clientX>r.left&&e.clientX<r.right&&e.clientY>r.top&&e.clientY<r.bottom){const y=e.clientY-r.top+$('#lanesw').scrollTop,row=Math.floor(y/($('.lane')?.offsetHeight||72)),b=Math.max(0,Math.floor((e.clientX-r.left+$('#lanesw').scrollLeft)/ppb/4)*4);drop(l,P.tracks[row],b)}};addEventListener('pointermove',mv);addEventListener('pointerup',up)});
  L.append(d)}}
function hear(l){ready();const was=prev;if(prev){prev.stop();prev=null}if(!was||was.name!==l.name){const L=makeLoop(l.g,l.k,l.v,P.key,P.minor),pp={...blank(),bpm:P.bpm,swing:GENRES[l.g].swing||0,key:P.key,tracks:[newTrack('inst',L.inst,'p',0,L.kit)]};pp.tracks[0].clips=[clipOf(L,0)];if(L.inst!=='drums')pp.tracks[0].fx.rev=.2;const g=makeGraph(ctx,pp);let b=0,t=ctx.currentTime+.05;const spb=60/pp.bpm,iv=setInterval(()=>{while(t<ctx.currentTime+.25){const t0=t,b0=b;scheduleRange(g,pp,audio,b,b+.25,x=>t0+(x-b0)*spb,false,1e9);b+=.25;t+=.25*spb;if(b>=L.span)b=0}},30);prev={name:l.name,stop(){clearInterval(iv);g.out.gain.setTargetAtTime(0,ctx.currentTime,.03);setTimeout(()=>g.out.disconnect(),250)}}}drawLib()}
function drop(l,t,at){ready();if(prev){prev.stop();prev=null;drawLib()}if(!P.tracks.length){const g=GENRES[l.g];P.bpm=g.bpm;P.key=g.key;P.minor=!!g.minor;P.swing=g.swing||0}
 const L=makeLoop(l.g,l.k,l.v,P.key,P.minor),type=L.inst==='drums'?'drum':'inst';if(at==null)at=Math.floor(playPos/4)*4;const free=(t,a)=>!t.clips.some(c=>c.start<a+L.span&&c.start+c.len>a);
 if(!t||t.type!==type||(type==='inst'&&t.inst!==L.inst&&t.clips.length))t=P.tracks.find(x=>x.type===type&&(type==='drum'?x.kit===L.kit:x.inst===L.inst)&&free(x,at))||addTrack(type,L.inst,type==='drum'?(l.k==='Hats'?'Hats':'Drums'):INSTS[L.inst][0],L.kit);
 if(L.drive&&!t.fx.drive)t.fx.drive=L.drive;if(!free(t,at))at=Math.max(...t.clips.map(c=>c.start+c.len));const c=clipOf(L,at);t.clips.push(c);sel=c.id;selT=t.id;changed();draw();warm()}
$('#libq').oninput=()=>{if($('#libq').value.trim())lg=lk='';drawLib()};$('#libx').onclick=()=>$('#lib').classList.remove('open');
// your own audio
async function addFiles(files,t,at){ready();for(const f of files){try{const b=await ctx.decodeAudioData(await f.arrayBuffer());if(!t||t.type!=='audio')t=addTrack('audio',null,f.name.replace(/\.[^.]+$/,'').slice(0,30));t.fx={low:0,mid:0,high:0,rev:0,echo:0,drive:0};const id=nid('a');audio.set(id,b);t.clips.push({id:nid('c'),name:f.name.replace(/\.[^.]+$/,''),start:at??Math.floor(playPos/4)*4,len:b.duration*P.bpm/60,off:0,audio:id});putAudio(id,b).catch(()=>{});t=null}catch(e){toast(f.name+' is not a sound this browser can read')}}changed();draw()}
addEventListener('dragover',e=>e.preventDefault());addEventListener('drop',e=>{e.preventDefault();if(e.dataTransfer.files.length)addFiles([...e.dataTransfer.files])});$('#file').onchange=e=>{addFiles([...e.target.files]);e.target.value=''};

// ---- cards
function card(fn){const m=$('#modal'),c=$('#card');c.textContent='';fn(c);m.hidden=false;c.querySelector('button')?.focus({preventScroll:true})}const shut=()=>$('#modal').hidden=true;$('#modal').onclick=e=>{if(e.target.id==='modal'&&P)shut()};
const btn=(c,t,f)=>{const b=el('button',c,t);b.onclick=f;return b};
function starter(){card(c=>{c.append(el('h2',0,'What are we cooking?'),el('p',0,'Each one is a finished beat you can take apart: every drum, note and knob is yours to change. Nothing to install, no account.'));const t=el('div','tiles');for(const g in GENRES){const b=el('button');b.style.setProperty('--c',GENRES[g].col);b.append(el('b',0,g),el('small',0,GENRES[g].bpm+' BPM · '+KEYN[GENRES[g].key]+(GENRES[g].minor?' minor':' major')));b.onclick=()=>{shut();ready();load(demoBeat(g)).then(()=>{lg=g;drawLib();play()})};t.append(b)}
  const r=el('div','rowb');r.append(btn('glass','Empty song',()=>{shut();load(blank())}),btn('glass','Record my voice first',()=>{shut();load(blank());addTrack('audio');changed();draw();record()}));if(JSON.parse(store.get('scst-index')||'[]').length)r.append(btn('glass','My songs',songs));c.append(t,r)})}
function songs(){save();card(c=>{c.append(el('h2',0,'My songs'),el('p',0,'They are kept in this browser, on this device. Export a song to keep it anywhere else.'));for(const s of JSON.parse(store.get('scst-index')||'[]')){const d=el('div','song');d.append(el('b',0,s.name),el('small',0,new Date(s.at).toLocaleDateString()),btn('','Open',()=>{const j=store.get('scst-'+s.id);if(j){shut();load(JSON.parse(j),s.id)}}));let sure=false;const x=btn('','Delete',()=>{if(!sure){sure=true;x.textContent='Sure?';return}store.del('scst-'+s.id);store.set('scst-index',JSON.stringify(JSON.parse(store.get('scst-index')||'[]').filter(q=>q.id!==s.id)));if(songId===s.id)songId=null;d.remove()});d.append(x);c.append(d)}const r=el('div','rowb');r.append(btn('gold','New song',starter),btn('glass','Close',shut));c.append(r)})}
function give(data,name,type){const a=el('a');a.href=URL.createObjectURL(data instanceof Blob?data:new Blob([data],{type}));a.download=name;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(a.href),60000)}
function exportCard(){if(!songEnd()){toast('Add something to the timeline first');return}card(c=>{const nm=P.name.replace(/[^\w\- ]+/g,'').trim()||'Scattah beat',s=el('p',0,'');c.append(el('h2',0,'Export'),el('p',0,'Yours to use anywhere, free. Take the MIDI and stems into Scattah Studio on your Mac and finish the song there.'));const r=el('div','rowb'),busy=async(b,f)=>{const o=b.textContent;b.disabled=true;s.textContent='Mixing…';try{await f();s.textContent='Done. Check your downloads.'}catch(e){console.error(e);s.textContent='That did not work in this browser. Try a shorter song.'}b.disabled=false;b.textContent=o};
  const w=btn('gold','Song (WAV)',()=>busy(w,async()=>give(wavBytes(await renderMix(P,audio)),nm+'.wav','audio/wav'))),z=btn('glass','Every track (ZIP)',()=>busy(z,async()=>{const fs=[];let i=0;for(const t of P.tracks)if(t.clips.length){s.textContent='Mixing '+t.name+'…';fs.push({name:String(++i).padStart(2,'0')+' '+t.name.replace(/[^\w\- ]+/g,'')+'.wav',data:wavBytes(await renderMix(P,audio,t.id))})}fs.push({name:nm+'.mid',data:midiBytes(P)});give(zipBytes(fs),nm+' stems.zip')})),m=btn('glass','Notes (MIDI)',()=>give(midiBytes(P),nm+'.mid','audio/midi'));r.append(w,z,m,btn('glass','Get Scattah Studio for Mac',()=>location.href='index.html#download'),btn('glass','Close',shut));c.append(r,s)})}
function trackCard(){card(c=>{c.append(el('h2',0,'Add a track'));const t=el('div','tiles'),opt=(n,d,col,f)=>{const b=el('button');b.style.setProperty('--c',col);b.append(el('b',0,n),el('small',0,d));b.onclick=()=>{shut();f();changed();draw()};t.append(b)};opt('Voice','Record with your microphone','#ff2d55',()=>addTrack('audio'));opt('Drums','Pads and a step grid','#ff7a1a',()=>{addTrack('drum');empty(8)});
  const empty=()=>{const x=track(selT),k={id:nid('c'),name:'New part',start:Math.floor(playPos/4)*4,len:8,span:8,notes:[]};x.clips.push(k);sel=k.id;tab='edit';$('#dock').classList.add('open')};
  for(const[k,col]of[['piano','#22c8ff'],['b808','#c3103a'],['saw','#a06cff'],['guitar','#ffb13a'],['bell','#38d6c0'],['strings','#ff5ab0'],['pad','#5a8cff'],['pluck','#38d68c']])opt(INSTS[k][0],INSTS[k][1],col,()=>{addTrack('inst',k);empty()});opt('Your audio','A file from your computer or phone','#8a7fa8',()=>$('#file').click());c.append(t);const r=el('div','rowb');r.append(btn('glass','Close',shut));c.append(r)})}

// ---- the top bar and the computer keys
$('#play').onclick=play;$('#tostart').onclick=()=>{seek(0);$('#lanesw').scrollLeft=0};$('#rec').onclick=record;$('#loop').onclick=()=>{P.loop.on=!P.loop.on;changed();draw()};$('#metro').onclick=()=>{metro=!metro;$('#metro').classList.toggle('on',metro)};
$('#undo').onclick=()=>step(undoS,redoS);$('#redo').onclick=()=>step(redoS,undoS);$('#zin').onclick=()=>zoom(1.35);$('#zout').onclick=()=>zoom(1/1.35);$('#addtrack').onclick=trackCard;$('#songs').onclick=songs;$('#export').onclick=exportCard;
$('#pname').onchange=e=>{P.name=e.target.value.slice(0,60)||'New song';changed()};
$('#bpm').onchange=e=>{const o=P.bpm,n=clamp(Math.round(+e.target.value)||o,50,200),pos=where();P.bpm=n;for(const c of P.tracks.flatMap(t=>t.clips))if(c.audio)c.len*=n/o;if(playing)seek(pos);changed();draw()};
for(const m of ['m',''])for(let i=0;i<12;i++){const o=el('option',0,KEYN[i]+(m?' minor':' major'));o.value=i+m;$('#key').append(o)}
$('#key').onchange=e=>{const k=parseInt(e.target.value),mi=e.target.value.endsWith('m');let d=(k-P.key+12)%12;if(d>6)d-=12;const a=P.minor?MINOR:MAJOR,b=mi?MINOR:MAJOR;for(const t of P.tracks)if(t.type==='inst')for(const c of t.clips)for(const n of c.notes){const r=((n[2]-P.key)%12+12)%12,i=a.indexOf(r);n[2]=clamp(n[2]+d+(i>=0?b[i]-a[i]:0),20,108)}P.key=k;P.minor=mi;changed();draw()};
const heldKeys=new Set();
addEventListener('keydown',e=>{if(!P||/INPUT|SELECT|TEXTAREA/.test(e.target.tagName)&&e.target.type!=='range')return;if(!$('#modal').hidden){if(e.key==='Escape')shut();return}const c=e.metaKey||e.ctrlKey,k=e.key.toLowerCase();
 if(c&&k==='z'){e.preventDefault();e.shiftKey?step(redoS,undoS):step(undoS,redoS);return}if(c&&k==='d'){e.preventDefault();act('dup');return}if(c&&k==='e'){e.preventDefault();act('split');return}if(c)return;
 if(e.code==='Space'){e.preventDefault();e.target.blur?.();play();return}if(k==='delete'||k==='backspace'){act('del');return}
 if(tab==='keys'&&$('#dock').classList.contains('open')){const t=track(selT);if(!t||e.repeat)return;if(t.type==='drum'){const i='1234567890'.indexOf(k);if(i>=0){noteOn(i);noteOff(i)}return}const i=QK.indexOf(k),b=$('#kb');if(i>=0&&b){const m=+b.dataset.base+i;heldKeys.add(k+':'+m);noteOn(m)}return}
 if(k==='r')record();if(k==='l')$('#loop').click();if(k==='m')$('#metro').click();if(k==='home')seek(0)});
addEventListener('keyup',e=>{for(const h of heldKeys)if(h.startsWith(e.key.toLowerCase()+':')){noteOff(+h.split(':')[1]);heldKeys.delete(h)}});
addEventListener('blur',()=>{for(const m of [...down.keys()])noteOff(m);heldKeys.clear()});addEventListener('resize',()=>{if(P){drawLanes();drawPanel()}});addEventListener('pagehide',()=>{if(P)save()});
if(innerWidth<860)ppb=14;
(async()=>{const h=decodeURIComponent(location.hash.slice(1)),ix=JSON.parse(store.get('scst-index')||'[]');const g=Object.keys(GENRES).find(x=>x.toLowerCase()===h.toLowerCase());drawLib();requestAnimationFrame(frame);if(g){await load(demoBeat(g));lg=g;drawLib();return}if(h.startsWith('song=')){const id=h.slice(5),p=store.get('scst-'+id);if(p){await load(JSON.parse(p),id);toast('Your song from the booth is open. Press play.');return}} // (Producer Mode sends its songs here)
 if(h==='record'){await load(demoBeat('Trap'));lg='Trap';drawLib();addTrack('audio');changed();draw();toast('The studio mic is plugged in: record over the beat');setTimeout(()=>{try{record()}catch(e){}},700);return}await load(blank());starter()})(); // (studio.html#record: the mic in the game, recording over a beat)
// the tour: studio.html#tour shows the DAW off by itself (the laptop in the studio game opens it). Touch anything and it's yours.
if(location.hash==='#tour'){let on=true;const wait=ms=>new Promise(r=>setTimeout(r,ms)),off=()=>{if(!on)return;on=false;toast('All yours now: change anything')};
 ['pointerdown','keydown','wheel'].forEach(e=>addEventListener(e,off,{once:true,capture:true}));
 (async()=>{await wait(700);const gs=Object.keys(GENRES);for(let i=0;on;i++){const g=gs[i%gs.length];shut();await load(demoBeat(g));lg=g;drawLib();if(!playing)play();
  toast('Sk@H cooks a '+g+' beat, '+GENRES[g].bpm+' BPM');await wait(4500);if(!on)break;
  setTab('edit',true);toast('The editor: every drum step and note is yours');await wait(4000);if(!on)break;
  setTab('mix',true);toast('Track sound: EQ, drive, reverb, delay');await wait(4000);if(!on)break;
  setTab('keys',true);toast('Keys: play it on your computer keyboard');await wait(4000);if(!on)break;
  setTab('loops');toast('Loops that follow your key and tempo');await wait(4000);setTab('loops');if(!on)break;
  zoom(1.8);toast('Zoom in on the song');await wait(2500);zoom(1/1.8);if(!on)break;
  toast('Next: another genre');await wait(1200)}})()}
