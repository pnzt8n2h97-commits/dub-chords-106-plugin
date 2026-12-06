// node test/pagetest/app-vci.js UI/index.html   (WebKit, fake engine)
// iPhone / iPad app + Vestax VCI-400 (owner 5 Dec): the VCI template switches on, a pad plays a note through the page, its LED is lit via 'midiOut'.
const {webkit}=require('playwright'); const path=require('path');
(async()=>{ const b=await webkit.launch(); let ok=true; const chk=(n,v,x)=>{ console.log(v?'ok  ':'FAIL',n,x===undefined?'':JSON.stringify(x)); ok=ok&&!!v; };
  const c=await b.newContext({viewport:{width:393,height:759},hasTouch:true});
  await c.addInitScript(()=>{const L={};window.__sent=[];window.__fire=(n,v)=>(L[n]||[]).forEach(f=>f(v));window.__JUCE__={initialisationData:{},backend:{addEventListener:(n,f)=>{(L[n]=L[n]||[]).push(f)},removeEventListener(){},emitEvent(n,v){__sent.push([n,v])}}};});
  const p=await c.newPage(); const e=[]; p.on('pageerror',x=>e.push(x.message)); await p.goto('file://'+path.resolve(process.argv[2])); await p.waitForTimeout(2000);
  await p.evaluate(()=>{ __fire('midiDevices',{names:['VCI-400'],outs:['VCI-400']}); __fire('initDone',{app:true}); }); await p.waitForTimeout(1500);
  const r=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)); const hello=__sent.filter(s=>s[0]==='midiOut').length; __sent.length=0;
    __fire('midiIn',{m:[['VCI-400',0x92,7,100]]}); await w(150); const notes=__sent.filter(s=>s[0]==='note'||s[0]==='noteOn').length, leds=__sent.filter(s=>s[0]==='midiOut'&&s[1].b[2]===127);
    __fire('midiIn',{m:[['VCI-400',0x82,7,0]]}); await w(400); return {tpl:ccTpl,hello,notes,leds:leds.map(s=>s[1]),kinds:[...new Set(__sent.map(s=>s[0]))]}; });
  const q=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)); __sent.length=0; __fire('seqnotes',{notes:[48,55]}); await w(150); const on=__sent.filter(s=>s[0]==='midiOut'&&s[1].b[2]===127).length;
    __sent.length=0; __fire('seqnotes',{notes:[]}); await w(150); return {on,off:__sent.filter(s=>s[0]==='midiOut'&&s[1].b[2]===0).length}; });
  chk('sequencer notes light the pads and let go',q.on>0&&q.off>0,q);
  chk('VCI template on',r.tpl==='vci400',r); chk('hello lights sent',r.hello>0,r); chk('pad plays a note through the page',r.notes>0,r); chk('pad LED lit on the VCI',r.leds.length>0&&r.leds[0].name==='VCI-400',r);
  chk('no page errors',!e.length,e); await b.close(); process.exit(ok?0:1); })();
