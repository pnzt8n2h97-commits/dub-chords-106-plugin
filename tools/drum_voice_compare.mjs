import {spawn} from 'child_process';
import fsm from "fs"; const require_fs=f=>fsm.readFileSync(f,"utf8").trim().split("\n");
const B=process.env.HOME+'/Library/Caches/ms-playwright/chromium_headless_shell-1148/chrome-mac/headless_shell';
const idx=process.argv[2];
const port=9500+Math.floor(Math.random()*300);
const p=spawn(B,['--no-sandbox','--remote-debugging-port='+port,'--user-data-dir='+process.cwd()+'/ud'+port,'about:blank'],{stdio:'ignore'});
await new Promise(r=>setTimeout(r,1500));
const tabs=await (await fetch('http://127.0.0.1:'+port+'/json')).json();
const ws=new WebSocket(tabs.find(t=>t.type==='page').webSocketDebuggerUrl); await new Promise(r=>ws.onopen=r);
let id=0; const pend={}; ws.onmessage=m=>{const d=JSON.parse(m.data); if(d.id&&pend[d.id])pend[d.id](d)};
const send=(method,params={})=>new Promise(r=>{pend[++id]=r; ws.send(JSON.stringify({id,method,params}))});
const ev=async e=>{ const r=await send('Runtime.evaluate',{expression:e,awaitPromise:true,returnByValue:true}); if(r.result.exceptionDetails)throw new Error(JSON.stringify(r.result.exceptionDetails).slice(0,400)); return r.result.result.value; };
await send('Page.enable');
await send('Page.addScriptToEvaluateOnNewDocument',{source:`(()=>{window.__s=12345; Math.random=()=>{__s=(__s*1103515245+12345)%2147483648; return __s/2147483648;};const O=window.OfflineAudioContext; window.AudioContext=window.webkitAudioContext=function(){ const c=new O(2,48000*3,48000); window.__oc=c; return c; };})()`});
await send('Page.navigate',{url:'file://'+idx}); await new Promise(r=>setTimeout(r,1500)); await ev('ensureAudio(),1');
const render=async(name,midi)=>{
  return ev(`(async()=>{ ctx=new OfflineAudioContext(2,48000*3,48000); window.__oc=ctx; nodes.drum=ctx.createGain(); nodes.drum.connect(ctx.destination); __s=777; drumHit(${JSON.stringify(name)},${midi},.05,.9); const b=await __oc.startRendering(); const l=b.getChannelData(0), r=b.getChannelData(1), SR=48000, W=480, o=[];
   for(let a=Math.round(.05*SR);a+W<l.length;a+=W){ let e=0,zc=0; for(let i=a;i<a+W;i++){ const v=(l[i]+r[i])/2; e+=v*v; if(i>a&&((l[i]+r[i])>=0)!==((l[i-1]+r[i-1])>=0))zc++; } o.push([10*Math.log10(e/W+1e-14),zc*50]); } return o; })()`); };
const names=process.argv.slice(3).flatMap(a=>a.startsWith("@")?require_fs(a.slice(1)):[a]);
for(const pair of names){ const [old,nw,midi]=pair.split('|'); const a=await render(old,+midi||60), b=await render(nw,+midi||60);
  const pk=Math.max(...a.map(x=>x[0])); let md=0,mi=0,zd=0;
  a.forEach((x,i)=>{ if(x[0]>pk-50||b[i][0]>pk-50){ const d=Math.abs(x[0]-b[i][0]); if(d>md){md=d;mi=i;} if(x[0]>pk-30)zd=Math.max(zd,Math.abs(x[1]-b[i][1])/(x[1]+1)); } });
  console.log(old.padEnd(20),'peak',pk.toFixed(1),'maxdiff',md.toFixed(2),'dB @',mi*10,'ms  zc diff',(zd*100).toFixed(0)+'%','win',a.slice(0,8).map(x=>x[0].toFixed(0)).join(',')); }
p.kill(); process.exit(0);
