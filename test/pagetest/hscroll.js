// 2 Dec 2026: a user with a mouse "can't scroll left/right". At plugin window sizes, list what sticks out past the right edge
// (clipped: body is overflow-x:hidden) and inner panels that only scroll sideways (a mouse wheel can't, without Shift).
// node test/pagetest/hscroll.js   (NODE_PATH as mixer-page.js)
const {webkit}=require('playwright'), path=require('path');
const SIZES=[[960,560],[1128,630],[1272,723],[1456,839],[1600,868],[1600,1050],[1920,1000]];
(async()=>{ const b=await webkit.launch(); let bad=0;
  for(const [w,h] of SIZES){ const ctx=await b.newContext({viewport:{width:w,height:h}}); const p=await ctx.newPage();
    await p.addInitScript(()=>{ const L={}; window.__JUCE__={backend:{ addEventListener(n,f){(L[n]=L[n]||[]).push(f)}, emitEvent(n){ if(n==='ready')setTimeout(()=>{(L.initDone||[]).forEach(f=>f({}))},50);} }}; });
    await p.goto('file://'+path.resolve(__dirname,'../../UI/index.html')); await p.waitForTimeout(2500);
    for(const z of [0,1,2]){ if(z) await p.evaluate(()=>document.getElementById('szUp')&&document.getElementById('szUp').click()); else await p.evaluate(()=>{ fold.D.forEach(d=>foldSet(d,true)); foldRefit(); document.querySelectorAll('details').forEach(d=>d.open=true); }); await p.waitForTimeout(800);
    const r=await p.evaluate(()=>{ const W=document.documentElement.clientWidth, out=[], scr=[];
      const nm=e=>e.tagName.toLowerCase()+(e.id?'#'+e.id:'')+(e.className&&typeof e.className==='string'?'.'+e.className.trim().split(/\s+/).slice(0,2).join('.'):'');
      for(const e of document.querySelectorAll('body *')){ if(!e.offsetParent&&getComputedStyle(e).position!=='fixed')continue; const b=e.getBoundingClientRect(); if(b.width<4||b.height<4)continue;
        if(b.right>W+2 && !(e.parentElement&&e.parentElement.getBoundingClientRect().right>W+2)) out.push(nm(e)+' right='+Math.round(b.right));
        const ox=getComputedStyle(e).overflowX; if((ox==='auto'||ox==='scroll')&&e.scrollWidth>e.clientWidth+2) scr.push(nm(e)+' '+e.clientWidth+'/'+e.scrollWidth); }
      return {W, docW:document.documentElement.scrollWidth, bodyZoom:document.body.style.zoom, out:out.slice(0,12), scr}; });
    r.zoomUp=z; if(r.out.length||r.scr.length)bad++; console.log(`${w}x${h}`, JSON.stringify(r)); } await ctx.close(); }
  await b.close(); console.log(bad?'FAIL':'PASS'); process.exit(bad?1:0); })();
