// usage: node h.mjs <indexPath> '<setupJS>' ['<setupJS2>' ...]   -> metrics per setup
import {spawn} from 'child_process'; import fs from 'fs';
const B=process.env.HOME+'/Library/Caches/ms-playwright/chromium_headless_shell-1148/chrome-mac/headless_shell';
const idx=process.argv[2], setups=process.argv.slice(3);
const port=9500+Math.floor(Math.random()*300);
const p=spawn(B,['--no-sandbox','--remote-debugging-port='+port,'--user-data-dir='+process.cwd()+'/ud'+port,'about:blank'],{stdio:'ignore'});
await new Promise(r=>setTimeout(r,1500));
const tabs=await (await fetch('http://127.0.0.1:'+port+'/json')).json();
const ws=new WebSocket(tabs.find(t=>t.type==='page').webSocketDebuggerUrl); await new Promise(r=>ws.onopen=r);
let id=0; const pend={}; ws.onmessage=m=>{const d=JSON.parse(m.data); if(d.id&&pend[d.id])pend[d.id](d)};
const send=(method,params={})=>new Promise(r=>{pend[++id]=r; ws.send(JSON.stringify({id,method,params}))});
const ev=async e=>{ const r=await send('Runtime.evaluate',{expression:e,awaitPromise:true,returnByValue:true}); if(r.result.exceptionDetails)throw new Error(JSON.stringify(r.result.exceptionDetails).slice(0,400)); return r.result.result.value; };
await send('Page.enable');
await send('Page.addScriptToEvaluateOnNewDocument',{source:`(()=>{const O=window.OfflineAudioContext; window.AudioContext=window.webkitAudioContext=function(){ const c=new O(2,48000*3,48000); window.__oc=c; return c; };})()`});
for(const s of setups){
  await send('Page.navigate',{url:'file://'+idx}); await new Promise(r=>setTimeout(r,1800));
  const out=await ev(`(async()=>{ ensureAudio(); ${s}; const b=await __oc.startRendering(); const l=b.getChannelData(0), r=b.getChannelData(1); const SR=48000, on=Math.round(.05*SR);
    const win=(a,z)=>{ let e=0,pk=0,zc=0; for(let i=a;i<z;i++){ const v=(l[i]+r[i])/2; e+=v*v; if(Math.abs(v)>pk)pk=Math.abs(v); if(i>a&&((l[i]+r[i])>=0)!==((l[i-1]+r[i-1])>=0))zc++; } return {db:10*Math.log10(e/(z-a)+1e-14), hz:zc/2/((z-a)/SR)}; };
    const T=[0,10,20,40,80,160,320,640,1280], res=T.map(t=>{ const a=on+Math.round(t/1000*SR), w=win(a,a+Math.round(.01*SR)); return t+'ms:'+w.db.toFixed(1)+'dB/'+Math.round(w.hz)+'Hz'; });
    let pk=0; for(let i=0;i<l.length;i++)pk=Math.max(pk,Math.abs(l[i]),Math.abs(r[i]));
    return 'peak '+(20*Math.log10(pk+1e-9)).toFixed(1)+'dB  '+res.join(' '); })()`);
  console.log(out);
}
p.kill(); process.exit(0);
