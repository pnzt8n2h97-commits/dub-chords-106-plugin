// 2 Dec 2026: a user (Ableton, M1, AU + VST3) can only get one preset. The plugin page in headless Chromium with a fake plugin
// that answers 'ready' with every param (like pushChanged) and echoes setParam values back. Picks presets from the PRESETS list
// and checks each pick sends setParam for the changed values. node test/pagetest/preset-page.js (NODE_PATH as mixer-page.js)
const {chromium}=require('playwright'), path=require('path');
(async()=>{ const b=await chromium.launch(); const p=await b.newPage({viewport:{width:1600,height:900}}); const errs=[]; p.on('pageerror',e=>errs.push(e.message));
 await p.addInitScript(()=>{ const L={}; window.__sent=[]; window.__plug={};
   const fire=(n,d)=>(L[n]||[]).forEach(f=>f(d)); window.__fire=fire;
   window.__JUCE__={backend:{ addEventListener(n,f){ (L[n]=L[n]||[]).push(f); }, emitEvent(n,d){ d=JSON.parse(JSON.stringify(d||{})); window.__sent.push([n,d]);
     if(n==='ready') setTimeout(()=>{ Object.keys(window.__plugInit||{}).forEach(id=>{ __plug[id]=__plugInit[id]; fire('param',{id,value:__plug[id]}); }); fire('initDone',{}); },50);
     if(n==='setParam') { __plug[d.id]=d.value; setTimeout(()=>fire('param',{id:d.id,value:d.value}),33); } } }}; });
 // the plugin's param ids are the page's own keys (PORT_MAP: param ids = JS keys): seed from the page's DEFAULTS before 'ready' goes out
 await p.addInitScript(()=>{ Object.defineProperty(window,'__plugInit',{get(){ try{ return Object.assign({},DEFAULTS); }catch(e){ return {}; } }}); });
 await p.goto('file://'+path.resolve(__dirname,'../../UI/index.html')); await p.waitForTimeout(2500);
 const out=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)); const o={live:window.__LIVE, known:Object.keys(window.__KNOWN).length, picks:[]};
   const sel=document.getElementById('preset'); const names=[...sel.options].map(x=>x.value);
   for(const n of names.slice(1,6)){ __sent.length=0; sel.value=n; sel.onchange(); await w(300);
     const sp=__sent.filter(x=>x[0]==='setParam'); const want=PRESETS[n]; let diff=0; Object.keys(want).forEach(k=>{ if(k in __plug && __plug[k]!==want[k] && typeof want[k]!=='object')diff++; });
     o.picks.push({n, setParams:sp.length, pluginDiffersFromPreset:diff, pageSel:sel.value}); }
   return o; });
 console.log(JSON.stringify(out,null,1)); console.log('errors',errs.slice(0,5));
 const ok=out.live&&out.picks.every(x=>x.setParams>0&&x.pluginDiffersFromPreset===0)&&!errs.length; console.log(ok?'PASS':'FAIL'); await b.close(); process.exit(ok?0:1); })();
