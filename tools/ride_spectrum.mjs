// usage: node ride.mjs <index.html> name1 name2 ...   ("@file.json" = voice JSON file to test as 'TEST')
import {spawn} from 'child_process'; import fs from 'fs';
const B=process.env.HOME+'/Library/Caches/ms-playwright/chromium_headless_shell-1148/chrome-mac/headless_shell';
const idx=process.argv[2], names=process.argv.slice(3);
const port=9800+Math.floor(Math.random()*150);
const p=spawn(B,['--no-sandbox','--remote-debugging-port='+port,'--user-data-dir='+process.cwd()+'/ud'+port,'about:blank'],{stdio:'ignore'});
await new Promise(r=>setTimeout(r,1500));
const tabs=await (await fetch('http://127.0.0.1:'+port+'/json')).json();
const ws=new WebSocket(tabs.find(t=>t.type==='page').webSocketDebuggerUrl); await new Promise(r=>ws.onopen=r);
let id=0; const pend={}; ws.onmessage=m=>{const d=JSON.parse(m.data); if(d.id&&pend[d.id])pend[d.id](d)};
const send=(method,params={})=>new Promise(r=>{pend[++id]=r; ws.send(JSON.stringify({id,method,params}))});
const ev=async e=>{ const r=await send('Runtime.evaluate',{expression:e,awaitPromise:true,returnByValue:true}); if(r.result.exceptionDetails)throw new Error(JSON.stringify(r.result.exceptionDetails).slice(0,500)); return r.result.result.value; };
await send('Page.enable');
await send('Page.addScriptToEvaluateOnNewDocument',{source:`(()=>{const O=window.OfflineAudioContext; window.AudioContext=window.webkitAudioContext=function(){ const c=new O(2,48000*6,48000); window.__oc=c; return c; };})()`});
await send('Page.navigate',{url:'file://'+idx}); await new Promise(r=>setTimeout(r,2000));
const ana=`(async(name,vjson)=>{ ensureAudio(); await dvLoadSamples(); const v=vjson?JSON.parse(vjson):DRUM_VOICE[name]; if(!v)return name+': none';
 voiceHit(v,60,.05,1); const b=await __oc.startRendering(); const l=b.getChannelData(0),r=b.getChannelData(1),SR=48000,on=Math.round(.05*SR);
 const m=new Float32Array(l.length); let pk=0; for(let i=0;i<m.length;i++){m[i]=(l[i]+r[i])/2; pk=Math.max(pk,Math.abs(m[i]));}
 const fft=(re,im)=>{const n=re.length;for(let i=1,j=0;i<n;i++){let bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j){[re[i],re[j]]=[re[j],re[i]];[im[i],im[j]]=[im[j],im[i]];}}
  for(let len=2;len<=n;len<<=1){const a=-2*Math.PI/len;for(let i=0;i<n;i+=len)for(let k=0;k<len/2;k++){const c=Math.cos(a*k),s=Math.sin(a*k),xr=re[i+k+len/2]*c-im[i+k+len/2]*s,xi=re[i+k+len/2]*s+im[i+k+len/2]*c;re[i+k+len/2]=re[i+k]-xr;im[i+k+len/2]=im[i+k]-xi;re[i+k]+=xr;im[i+k]+=xi;}}};
 const bands=[[150,1000],[1000,3000],[3000,6000],[6000,10000],[10000,16000]]; const wins=[[0,.02],[.02,.1],[.1,.3],[.3,.7],[.7,1.5],[1.5,3]];
 const rows=wins.map(([a,z])=>{ const N=8192,re=new Float32Array(N),im=new Float32Array(N); const s0=on+Math.round(a*SR); const len=Math.min(N,Math.round((z-a)*SR)); for(let i=0;i<len;i++){const w=.5-.5*Math.cos(2*Math.PI*i/Math.max(1,len-1)); re[i]=(m[s0+i]||0)*w;} fft(re,im);
   const e=bands.map(([f1,f2])=>{let s=0;for(let k=Math.floor(f1/SR*N);k<Math.floor(f2/SR*N);k++)s+=re[k]*re[k]+im[k]*im[k]; return s;}); const tot=e.reduce((x,y)=>x+y,0)+1e-20; let rm=0;for(let i=0;i<len;i++)rm+=(m[s0+i]||0)**2; rm=rm/len;
   return (10*Math.log10(rm+1e-14)).toFixed(0).padStart(4)+' |'+e.map(x=>(100*x/tot).toFixed(0).padStart(3)).join(''); });
 // decay: time from 20ms RMS peak to -30 dB and -50 dB
 const W=Math.round(.02*SR); const rms=[]; for(let i=on;i+W<m.length;i+=W){let s=0;for(let j=0;j<W;j++)s+=m[i+j]**2;rms.push(10*Math.log10(s/W+1e-14));} const mx=Math.max(...rms), i0=rms.indexOf(mx); const t30=(rms.findIndex((x,i)=>i>i0&&x<mx-30)-i0)*.02, t50=(rms.findIndex((x,i)=>i>i0&&x<mx-50)-i0)*.02;
 return name.slice(0,26).padEnd(26)+' pk '+(20*Math.log10(pk+1e-9)).toFixed(1)+' t-30 '+t30.toFixed(2)+' t-50 '+(t50>0?t50.toFixed(2):'>5')+'\\n   dB | %: .15-1k 1-3k 3-6k 6-10k 10-16k\\n'+rows.map((x,i)=>'   '+wins[i][0]+'-'+wins[i][1]+'s '+x).join('\\n'); })`;
for(const n of names){ await send('Page.navigate',{url:'file://'+idx}); await new Promise(r=>setTimeout(r,1800));
  const vj=n.startsWith('@')?JSON.stringify(fs.readFileSync(n.slice(1),'utf8')):'null'; const nm=n.startsWith('@')?'TEST':n;
  console.log(await ev(`(${ana})(${JSON.stringify(nm)},${n.startsWith('@')?vj:'null'})`)); }
p.kill(); process.exit(0);
