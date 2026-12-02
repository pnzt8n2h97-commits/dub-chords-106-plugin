// 2 Dec 2026: a user zoomed the plugin page to 175% (= key / ZOOM +); the level was saved, so every reopen was HUGE.
// The plugin now opens at ZOOM 100% every time. node test/pagetest/zoom-reset.js   (NODE_PATH as mixer-page.js)
const {webkit}=require('playwright'), path=require('path');
(async()=>{ const b=await webkit.launch(); const ctx=await b.newContext({viewport:{width:1600,height:868}}); const p=await ctx.newPage();
  await p.addInitScript(()=>{ const L={}; window.__JUCE__={backend:{ addEventListener(n,f){(L[n]=L[n]||[]).push(f)}, emitEvent(n){ if(n==='ready')setTimeout(()=>(L.initDone||[]).forEach(f=>f({})),50);} }}; });
  const url='file://'+path.resolve(__dirname,'../../UI/index.html'), st=()=>p.evaluate(()=>({h:document.documentElement.scrollHeight, z:document.getElementById('szLbl').textContent}));
  await p.goto(url); await p.waitForTimeout(2500); const a=await st();
  for(let i=0;i<4;i++) await p.keyboard.press('Equal'); await p.waitForTimeout(800); const big=await st();
  await p.goto(url); await p.waitForTimeout(2500); const c=await st();
  console.log('open',a,'| zoomed',big,'| reopened',c); const ok=big.z==='175%'&&big.h>a.h*1.5&&c.z==='100%'&&Math.abs(c.h-a.h)<40;
  console.log(ok?'PASS':'FAIL'); await b.close(); process.exit(ok?0:1); })();
