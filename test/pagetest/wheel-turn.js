// 2 Dec 2026: scroll over a knob or fader turns it (plugin page). One wheel click (40 px) = 4% of the range, Shift = 1%;
// a wheel that starts while the page is scrolling keeps scrolling the page (no accidental sound changes).
// node test/pagetest/wheel-turn.js   (NODE_PATH as mixer-page.js)
const {webkit}=require('playwright'), path=require('path');
(async()=>{ const b=await webkit.launch(); const p=await b.newPage({viewport:{width:1600,height:868}}); const errs=[]; p.on('pageerror',e=>errs.push(e.message));
  await p.addInitScript(()=>{ const L={}; window.__JUCE__={backend:{ addEventListener(n,f){(L[n]=L[n]||[]).push(f)}, emitEvent(n){ if(n==='ready')setTimeout(()=>(L.initDone||[]).forEach(f=>f({})),50);} }}; });
  await p.goto('file://'+path.resolve(__dirname,'../../UI/index.html')); await p.waitForTimeout(2500);
  await p.evaluate(()=>{ fold.D.forEach(d=>{ if(d.id==='effects')foldSet(d,true); }); foldRefit(); scrollTo(0,0); }); await p.waitForTimeout(600);
  const norm=sel=>p.evaluate(sel=>{ const r=document.querySelector(sel); return (parseFloat(r.value)-parseFloat(r.min))/(parseFloat(r.max)-parseFloat(r.min)); },sel);
  const at=async sel=>{ const bx=await p.evaluate(sel=>{ const e=document.querySelector(sel); e.scrollIntoView({block:'center'}); const r=e.getBoundingClientRect(); return [r.left+r.width/2,r.top+r.height/2]; },sel); await p.waitForTimeout(400); await p.mouse.move(bx[0],bx[1]); };
  const wheel=async(dy,n=1)=>{ for(let i=0;i<n;i++){ await p.mouse.wheel(0,dy); await p.waitForTimeout(60); } await p.waitForTimeout(150); };
  const out={}; let ok=true; const chk=(name,cond,val)=>{ out[name]=val; if(!cond){ ok=false; out[name]+=' BAD'; } };
  // a synth fader (VCF freq, a range input)
  await p.evaluate(()=>{ const w=[...document.querySelectorAll('.sl[data-k="fc"]')].find(w=>w.offsetParent); w.querySelector('input[type=range]').id='fcTest'; });      // the shown VCF fader (hidden copies exist)
  const F='#fcTest'; await at(F); await p.waitForTimeout(400);
  const f0=await norm(F); await wheel(-40,3); const f1=await norm(F); await wheel(40,3); const f2=await norm(F); await p.keyboard.down('Shift'); await wheel(-40,1); await p.keyboard.up('Shift'); const f3=await norm(F);
  chk('fader up 3 clicks',Math.abs((f1-f0)-.12)<.02,(f1-f0).toFixed(3)); chk('fader back down',Math.abs(f2-f0)<.01,(f2-f0).toFixed(3)); chk('shift click',Math.abs((f3-f2)-.01)<.006,(f3-f2).toFixed(3));
  // an effects knob (.rk wraps a hidden range)
  const K=await p.evaluate(()=>{ const e=document.querySelector('.rk'); e.id='rkTest'; return '#rkTest'; }); const KR='#rkTest ~ .vs input[type=range], .sl:has(#rkTest) input[type=range]';
  await at(K); const k0=await norm(KR); await wheel(-40,5); const k1=await norm(KR); chk('knob up 5 clicks',Math.abs((k1-k0)-.2)<.03||(k0>.8&&k1>=k0),(k1-k0).toFixed(3));
  // scrolling the page then passing over a fader: the page scrolls on, the fader stays
  await p.evaluate(()=>scrollTo(0,0)); await p.mouse.move(800,50); await wheel(120,2); const y1=await p.evaluate(()=>scrollY);
  const under=await p.evaluate(()=>{ const r=[...document.querySelectorAll('.sl input[type=range]')].find(r=>{ const b=r.getBoundingClientRect(); return b.top>100&&b.bottom<innerHeight-50&&b.width>4; }); r.id='under'; const b=r.getBoundingClientRect(); return [b.left+b.width/2,b.top+b.height/2]; });
  const u0=await norm('#under'); await p.mouse.move(under[0],under[1]); await p.mouse.wheel(0,120); await p.waitForTimeout(200); const u1=await norm('#under'), y2=await p.evaluate(()=>scrollY);
  chk('page scrolled',y1>0,y1); chk('fader passed over unchanged',u1===u0,(u1-u0).toFixed(3)); chk('page kept scrolling',y2>y1,y2);
  console.log(JSON.stringify(out,null,1), errs); ok=ok&&!errs.length; console.log(ok?'PASS':'FAIL'); await b.close(); process.exit(ok?0:1); })();
