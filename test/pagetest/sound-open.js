// 2 Dec 2026: SOUND (with the PATCHES list) opens when the plugin opens, unless the person folded it before (remembered per screen);
// a new instance's 'presetName' event shows Basic stab in the preset list.
// node test/pagetest/sound-open.js   (NODE_PATH as mixer-page.js)
const {chromium}=require('playwright'), path=require('path');
const run=async(b,mem)=>{ const ctx=await b.newContext({viewport:{width:1600,height:868}}); const p=await ctx.newPage(); const errs=[]; p.on('pageerror',e=>errs.push(e.message));
  await p.addInitScript(mem=>{ if(mem)for(const k of Object.keys(localStorage))0; window.__mem=mem; const L={};
    window.__JUCE__={backend:{ addEventListener(n,f){(L[n]=L[n]||[]).push(f)}, emitEvent(n){ if(n==='ready')setTimeout(()=>{ if(window.__mem)localStorage.setItem(fold.key,JSON.stringify(window.__mem)), fold.mem=window.__mem; (L.presetName||[]).forEach(f=>f({name:'Basic stab'})); (L.initDone||[]).forEach(f=>f({})); },50); } }}; },mem);
  await p.goto('file://'+path.resolve(__dirname,'../../UI/index.html')); await p.waitForTimeout(2500);
  const open=await p.evaluate(()=>fold.D.find(x=>x.id==='sound').open), shown=await p.evaluate(()=>presetSel.value+' '+document.getElementById('patchCount').textContent); await ctx.close(); return {open,shown,errs}; };
(async()=>{ const b=await chromium.launch();
  const fresh=await run(b,null), folded=await run(b,{sound:false});
  console.log('fresh start: SOUND open =',fresh.open,'shows',fresh.shown,'| folded before: SOUND open =',folded.open, fresh.errs, folded.errs);
  const ok=fresh.open===true&&/^Basic stab 1 \/ \d+$/.test(fresh.shown)&&folded.open===false&&!fresh.errs.length&&!folded.errs.length; console.log(ok?'PASS':'FAIL'); await b.close(); process.exit(ok?0:1); })();
