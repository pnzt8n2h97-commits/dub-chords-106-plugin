// 2 Dec 2026: a reopened plugin window showed a blank patch list and [ ] restarted at Basic stab.
// 1) picking a patch sends 'presetPicked' AFTER the patch's setParams (setParam clears the name in the plugin)
// 2) a 'presetName' on open selects that patch in its tab, without loading anything
// node test/pagetest/preset-reopen.js   (NODE_PATH as mixer-page.js)
const {chromium}=require('playwright'), path=require('path');
const open=async(b,name)=>{ const ctx=await b.newContext({viewport:{width:1600,height:868}}); const p=await ctx.newPage(); const errs=[]; p.on('pageerror',e=>errs.push(e.message));
  await p.addInitScript(name=>{ const L={}; window.__sent=[];
    const fire=(n,d)=>(L[n]||[]).forEach(f=>f(d));      // fake plugin as in preset-page.js: announces every param on 'ready', echoes setParam back
    window.__JUCE__={backend:{ addEventListener(n,f){(L[n]=L[n]||[]).push(f)}, emitEvent(n,v){ window.__sent.push([n,v&&(v.name||v.id)]);
      if(n==='setParam') setTimeout(()=>fire('param',{id:v.id,value:v.value}),33);
      if(n==='ready')setTimeout(()=>{ const D=(()=>{ try{ return DEFAULTS; }catch(e){ return {}; } })(); Object.keys(D).forEach(id=>fire('param',{id,value:D[id]})); if(name)fire('presetName',{name}); fire('initDone',{}); },50); } }}; },name);
  await p.goto('file://'+path.resolve(__dirname,'../../UI/index.html')); await p.waitForTimeout(2500); return {p,ctx,errs}; };
(async()=>{ const b=await chromium.launch(); let ok=true;
  const a=await open(b,'Basic stab');
  for(const step of [1,1,1]){ await a.p.evaluate(()=>{ window.__sent=[]; patchStep(1); }); await a.p.waitForTimeout(1500);
    const r=await a.p.evaluate(()=>({sel:presetSel.value, sent:window.__sent}));
    const lastPick=r.sent.map(x=>x[0]).lastIndexOf('presetPicked'), lastSet=r.sent.map(x=>x[0]).lastIndexOf('setParam'), pick=r.sent[lastPick];
    const good=lastPick>lastSet&&lastSet>=0&&pick[1]===r.sel; ok=ok&&good; console.log('picked',r.sel,'| setParams',r.sent.filter(x=>x[0]==='setParam').length,'| presetPicked last:',lastPick>lastSet,good?'ok':'BAD'); }
  const want=await a.p.evaluate(()=>presetSel.value); await a.ctx.close();
  const c=await open(b,want); const shown=await c.p.evaluate(()=>presetSel.value+' '+document.getElementById('patchCount').textContent+' sent:'+window.__sent.filter(x=>x[0]==='setParam').length);
  const good2=shown.startsWith(want+' 4 / '); ok=ok&&good2&&!a.errs.length&&!c.errs.length;
  console.log('reopened with',want,'-> shows',shown, good2?'ok':'BAD', a.errs, c.errs);
  const d=await open(b,'Some Juno Name That Does Not Exist'); const blank=await d.p.evaluate(()=>presetSel.value); console.log('unknown name -> select stays', JSON.stringify(blank));
  console.log(ok?'PASS':'FAIL'); await b.close(); process.exit(ok?0:1); })();
