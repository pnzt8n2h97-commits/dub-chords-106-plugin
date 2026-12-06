// node test/pagetest/app-vci.js UI/index.html   (WebKit, fake engine)
// iPhone / iPad app + Novation Launchkey: its hello lights go out through 'midiOut'. (from app-vci.js) (owner 5 Dec): the VCI template switches on, a pad plays a note through the page, its LED is lit via 'midiOut'.
const {webkit}=require('playwright'); const path=require('path');
(async()=>{ const b=await webkit.launch(); let ok=true; const chk=(n,v,x)=>{ console.log(v?'ok  ':'FAIL',n,x===undefined?'':JSON.stringify(x)); ok=ok&&!!v; };
  const c=await b.newContext({viewport:{width:393,height:759},hasTouch:true});
  await c.addInitScript(()=>{const L={};window.__sent=[];window.__fire=(n,v)=>(L[n]||[]).forEach(f=>f(v));window.__JUCE__={initialisationData:{},backend:{addEventListener:(n,f)=>{(L[n]=L[n]||[]).push(f)},removeEventListener(){},emitEvent(n,v){__sent.push([n,v])}}};});
  const p=await c.newPage(); const e=[]; p.on('pageerror',x=>e.push(x.message)); await p.goto('file://'+path.resolve(process.argv[2])); await p.waitForTimeout(2000);
  await p.evaluate(()=>{ __fire('midiDevices',{names:['Launchkey MK3 37 LKMK3 MIDI Port'],outs:['Launchkey MK3 37 LKMK3 MIDI Port']}); __fire('initDone',{app:true}); }); await p.waitForTimeout(1500);
  const r=await p.evaluate(()=>({tpl:ccTpl,out:__sent.filter(s=>s[0]==='midiOut').length}));
  chk('Launchkey hello goes out to the device',r.out>0,r);
  chk('no page errors',!e.length,e); await b.close(); process.exit(ok?0:1); })();
