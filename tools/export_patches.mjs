// usage: node tools/export_patches.mjs [abs path to web index.html]
// Reads the web app's patch banks in headless Chromium and merges them into tools/patches_raw.json:
// existing patches keep their place (program numbers stay put), changed ones are updated in place, new ones are appended to "extra".
import {spawn} from 'child_process'; import fs from 'fs'; import os from 'os';
const here=new URL('.',import.meta.url).pathname, rawPath=here+'patches_raw.json';
const idx=process.argv[2]||os.homedir()+'/Desktop/dub-chords/index.html';
const B=os.homedir()+'/Library/Caches/ms-playwright/chromium_headless_shell-1148/chrome-mac/headless_shell';
const port=9800+Math.floor(Math.random()*150), ud=fs.mkdtempSync(os.tmpdir()+'/ud');
const p=spawn(B,['--no-sandbox','--remote-debugging-port='+port,'--user-data-dir='+ud,'about:blank'],{stdio:'ignore'});
await new Promise(r=>setTimeout(r,1500));
const tabs=await (await fetch('http://127.0.0.1:'+port+'/json')).json();
const ws=new WebSocket(tabs.find(t=>t.type==='page').webSocketDebuggerUrl); await new Promise(r=>ws.onopen=r);
let id=0; const pend={}; ws.onmessage=m=>{const d=JSON.parse(m.data); if(d.id&&pend[d.id])pend[d.id](d)};
const send=(method,params={})=>new Promise(r=>{pend[++id]=r; ws.send(JSON.stringify({id,method,params}))});
await send('Page.enable'); await send('Page.navigate',{url:'file://'+idx}); await new Promise(r=>setTimeout(r,2500));
const r=await send('Runtime.evaluate',{expression:`JSON.stringify({PRESETS,JUNO_BANK,DUB_STABS,DUB_PADS,DUB_BASSES,DUB_KEYS,DUB_MOTION,stabOrder:(typeof stabOrder!=='undefined'?stabOrder:null)})`,returnByValue:true});
if(r.result.exceptionDetails){ console.error(JSON.stringify(r.result.exceptionDetails).slice(0,500)); p.kill(); process.exit(1); }
const W=JSON.parse(r.result.result.value); p.kill(); fs.rmSync(ud,{recursive:true,force:true});
const raw=JSON.parse(fs.readFileSync(rawPath,'utf8')); raw.extra=raw.extra||{};
const same=(a,b)=>JSON.stringify(Object.entries(a).sort())===JSON.stringify(Object.entries(b).sort());
const rep={added:[],changed:[]};
function merge(tab,name,p,getOld){            // getOld(): where the old patch lives; null = new
  const old=getOld(); if(old){ if(!same(old.o,p)){ old.set(p); rep.changed.push(tab+': '+name); } return; }
  const ex=(raw.extra[tab]=raw.extra[tab]||{}); if(ex[name]){ if(!same(ex[name],p)){ ex[name]=p; rep.changed.push(tab+': '+name+' (extra)'); } return; }
  ex[name]=p; rep.added.push(tab+': '+name);
}
const flat=(tab,bank)=>{ for(const [n,p] of Object.entries(bank)) merge(tab,n,p,()=>{ const b=raw.banks[tab]; return b[n]?{o:b[n],set:v=>b[n]=v}:null; }); };
flat('Presets',W.PRESETS); flat('Dub Stabs',W.DUB_STABS); flat('Dub Pads',W.DUB_PADS); flat('Bass',W.DUB_BASSES); flat('Keys',W.DUB_KEYS); flat('Motion',W.DUB_MOTION);
for(const [g,list] of Object.entries(W.JUNO_BANK)) for(const [n,p] of Object.entries(list)){
  merge('Juno',g+' / '+n,p,()=>{ const b=raw.banks.Juno[g]; return b&&b[n]?{o:b[n],set:v=>b[n]=v}:null; }); }
// extra entries are keyed "Group / name" for Juno: fix the lookup above (new Juno groups go to extra with the prefixed name)
fs.writeFileSync(rawPath,JSON.stringify(raw)); console.log('added',rep.added.length,rep.added.join(' | ')); console.log('changed',rep.changed.length,rep.changed.slice(0,40).join(' | ')); process.exit(0);
