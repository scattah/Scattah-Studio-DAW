// Scattah Studio, Producer Mode: the tuner. Finds the sung pitch (YIN), moves it to the nearest note of the key and rebuilds the voice
// period by period (pitch-synchronous overlap-add), so the words, the breath and the timing stay yours. Runs in a worker.
'use strict';
function trackPitch(x,sr){
 const D=4,n=Math.floor(x.length/D),y=new Float32Array(n);for(let i=0;i<n;i++){let s=0;for(let k=0;k<D;k++)s+=x[i*D+k];y[i]=s/D}
 const r=sr/D,hop=Math.round(r*.0058),W=Math.round(r*.024),lo=Math.floor(r/900),hi=Math.ceil(r/68),F=Math.max(0,Math.floor((n-W-hi)/hop)),f0=new Float32Array(F),d=new Float32Array(hi+2);
 for(let f=0;f<F;f++){const o=f*hop;let e=0;for(let i=0;i<W;i++)e+=y[o+i]*y[o+i];if(e/W<2e-5)continue;
  let run=0,best=-1;d[0]=1;for(let L=1;L<=hi+1;L++){let s=0;for(let i=0;i<W;i++){const q=y[o+i]-y[o+i+L];s+=q*q}run+=s;d[L]=run>0?s*L/run:1}
  for(let L=lo;L<=hi;L++)if(d[L]<.16){while(L+1<=hi&&d[L+1]<d[L])L++;best=L;break}
  if(best<0){let m=.34;for(let L=lo;L<=hi;L++)if(d[L]<m){m=d[L];best=L}if(best<0)continue;if(f&&f0[f-1]&&Math.abs(Math.log2(r/best/f0[f-1]))>.2)continue}
  const a=d[best-1],b=d[best],c=d[best+1],q=a-2*b+c;f0[f]=r/(best+(q?clampT((a-c)/(2*q),-.5,.5):0))}
 // one stray frame is not a note: the middle of five
 const g=new Float32Array(F);for(let f=0;f<F;f++){const w=[];for(let k=-2;k<=2;k++)if(f0[f+k]>0)w.push(f0[f+k]);if(w.length<3)continue;w.sort((a,b)=>a-b);g[f]=w[w.length>>1]}
 return{f0:g,hop:hop*D,off:(W/2+r/300)*D|0}}
function clampT(v,a,b){return v<a?a:v>b?b:v}
// strength 0..1: how far to the note. speed 0..1: how quickly it gets there (1 = the instant snap)
function tuneVoice(x,sr,opt){
 const {f0,hop,off}=trackPitch(x,sr),N=x.length,F=f0.length,ratio=new Float32Array(F).fill(1),notes=opt.notes,strength=opt.strength,a=opt.speed>=.98?1:1-Math.exp(-(hop/sr)/(.004+.16*(1-opt.speed)*(1-opt.speed)));
 let cur=null,held=null;
 for(let f=0;f<F;f++){if(!f0[f]){cur=null;held=null;continue}
  const m=69+12*Math.log2(f0[f]/440);let t=null,bd=99;const c=Math.round(m);for(let k=c-3;k<=c+3;k++)if(notes.includes(((k%12)+12)%12)){const q=Math.abs(k-m);if(q<bd){bd=q;t=k}}
  if(held!==null&&t!==held&&Math.abs(held-m)<bd+.18&&Math.abs(held-m)<1.6)t=held;held=t; // (it doesn't flicker between two notes)
  const want=(t-m)*strength;cur=cur===null?want*(a===1?1:.35):cur+(want-cur)*a;ratio[f]=Math.pow(2,cur/12)}
 const at=(s,ar)=>{const f=clampT(Math.round((s-off)/hop),0,F-1);return F?ar[f]:0};
 // the marks: one a period, each on the strongest point of its cycle
 const marks=[],per=[],vo=[];let p=0;const U=Math.round(sr*.008);
 while(p<N){const f=at(p,f0);if(!f){marks.push(p);per.push(U);vo.push(0);p+=U;continue}
  const T=sr/f;let c=p;if(!vo.length||!vo[vo.length-1]){let m=-1;for(let i=p;i<Math.min(N,p+T);i++)if(x[i]>m){m=x[i];c=i}}
  else{const l=marks[marks.length-1],e=l+T,w=Math.round(T*.16),h=Math.round(T*.3);let m=-1e9;for(let i=Math.round(e-w);i<=e+w;i++){if(i+h>=N||l-h<0)break;let s=0;for(let k=-h;k<=h;k+=2)s+=x[l+k]*x[i+k];if(s>m){m=s;c=i}}if(m===-1e9)c=Math.round(e)}
  if(marks.length&&c<=marks[marks.length-1])c=marks[marks.length-1]+Math.round(T);marks.push(c);per.push(T);vo.push(1);p=c+(vo.length>1&&vo[vo.length-2]?T*.9:T*.5)}
 const y=new Float32Array(N),w=new Float32Array(N);let t=marks[0]||0,j=0;
 while(t<N&&marks.length){while(j+1<marks.length&&Math.abs(marks[j+1]-t)<=Math.abs(marks[j]-t))j++;
  const c=marks[j],T=per[j],h=Math.round(T),o=Math.round(t);for(let k=-h;k<=h;k++){const i=c+k,q=o+k;if(i<0||i>=N||q<0||q>=N)continue;const g=.5+.5*Math.cos(Math.PI*k/(h+1));y[q]+=x[i]*g;w[q]+=g}
  t+=vo[j]?T/at(t,ratio):T}
 for(let i=0;i<N;i++)y[i]=w[i]>.05?y[i]/Math.max(.6,w[i]):x[i];
 return y}
if(typeof module!=='undefined')module.exports={trackPitch,tuneVoice};
if(typeof importScripts==='function')onmessage=e=>{const o=e.data,y=tuneVoice(o.x,o.sr,o.opt);postMessage({id:o.id,y},[y.buffer])};
