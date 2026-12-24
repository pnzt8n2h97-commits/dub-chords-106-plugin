// node test/pagetest/arrange.js UI/index.html [picture.png]   (WebKit, fake engine)
// 0.6.9 ARRANGE in the app: the page sends the song to the engine, the playhead follows the engine, DELETE / UNDO keep the parts, a reopened window shows the engine's song without restarting it.
const {webkit}=require('playwright'), path=require('path');
(async()=>{ const b=await webkit.launch(); let ok=true; const chk=(n,v,x)=>{ console.log(v?'ok  ':'FAIL',n,v||x===undefined?'':JSON.stringify(x)); ok=ok&&!!v; };
 const c=await b.newContext({viewport:{width:1500,height:950}}), p=await c.newPage(), errs=[]; p.setDefaultTimeout(6000); p.on('pageerror',e=>errs.push(e.message));
 await p.addInitScript(()=>{ const L={}; window.__sent=[]; window.__fire=(n,v)=>(L[n]||[]).forEach(f=>f(v)); window.__JUCE__={backend:{addEventListener(n,f){(L[n]=L[n]||[]).push(f)},emitEvent(n,d){__sent.push([n,JSON.parse(JSON.stringify(d||{}))])}}};
  window.__loop=(n,playing)=>{ __fire('loop',{state:0,n,msg:5,msgSeq:1,pos:0,playing,layer:false,bars:2,bpm:120,ph:0,layers:Array.from({length:n},()=>({vol:1,mute:false,eq:[0,0,0],fx:[0,0],flt:0}))}); __fire('loopWave',{w:Array.from({length:n},(_,i)=>Array.from({length:200},(_,k)=>(k*(i+3))%100))}); };
  window.__last=n=>(__sent.filter(x=>x[0]===n).pop()||[])[1]; });
 const url='file://'+path.resolve(process.argv[2]), open=async song=>{ await p.goto(url); await p.waitForTimeout(1500); await p.evaluate(s=>{ __fire('initDone',{app:true}); __fire('song',{json:s}); },song); await p.waitForTimeout(200); };
 await open(''); await p.evaluate(()=>{ { const r=fold.D.find(d=>d.id==='record'); if(!r.open)foldTap(r); } __loop(2,false); }); await p.waitForTimeout(600);
 chk('ARRANGE button shows with loops',await p.locator('#arrOpen').isVisible()); await p.click('#arrOpen'); await p.waitForTimeout(400);
 
 const put=async(l,bar)=>{ const q=await p.evaluate(([l,bar])=>{ const e=document.querySelector('#arr [data-l="'+l+'"] .alane'); e.scrollIntoView({block:'center'}); const r=e.getBoundingClientRect(); return [r.x+r.width*(bar+.4)/ARR.A.len,r.y+r.height/2]; },[l,bar]); await p.mouse.click(...q); await p.waitForTimeout(150); };
 await put(0,0); await put(1,1); let s=await p.evaluate(()=>__last('song'));
 chk('the song goes to the engine bar by bar',s.bars===2&&s.len===32&&s.rows[0].startsWith('1100')&&s.rows[1].startsWith('0110'),s);
 await p.click('#arrPlay'); chk('PLAY SONG starts the engine on bar 1',await p.evaluate(()=>__last('songSeek').bar===0&&__last('loopPlay').on===true));
 await p.evaluate(()=>{ __loop(2,true); __fire('level',{l:0,r:0,song:8}); }); await p.waitForTimeout(200);
 chk('the playhead is where the engine is (bar 9 of 32 = a quarter)',await p.evaluate(()=>{ const h=document.getElementById('arrHead'), w=document.querySelector('#arr .aruler .alane').offsetWidth; return Math.abs(new DOMMatrix(getComputedStyle(h).transform).e/w-.25)<.01&&document.getElementById('arrPlay').textContent==='STOP'; }));
 if(process.argv[3])await p.screenshot({path:process.argv[3]});
 await p.click('#loopWav'); const it=await p.locator('#lpMenu button').allTextContents(); await p.click('#lpMenu button:nth-of-type(1)'); const ex=await p.evaluate(()=>__last('loopExport')); await p.click('#loopWav'); await p.click('#lpMenu button:nth-of-type(2)'); const ex2=await p.evaluate(()=>__last('loopExport'));
 chk('WAV asks WHOLE SONG or LOOPS',it.join('|')==='WHOLE SONG · 3 bars|LOOPS · 2 bars'&&ex.end===3&&ex.bars===2&&ex.rows.join()==='110,011'&&!ex2.rows,[it,ex,ex2]);
 const n0=await p.evaluate(()=>__sent.filter(x=>x[0]==='song').length); await p.waitForTimeout(1500); chk('nothing is sent while it just plays',await p.evaluate(n=>__sent.filter(x=>x[0]==='song').length===n,n0));
 await p.evaluate(()=>{ lpAction(0,'del'); __loop(1,true); }); await p.waitForTimeout(300); s=await p.evaluate(()=>__last('song')); chk('DELETE a loop: the other keeps its bars',s.rows.length===1&&s.rows[0].startsWith('0110'),s);
 await p.evaluate(()=>{ loopUndo.onclick(); __loop(2,true); }); await p.waitForTimeout(300); s=await p.evaluate(()=>__last('song')); chk('UNDO: loop and bars are back',s.rows.length===2&&s.rows[0].startsWith('1100')&&s.rows[1].startsWith('0110'),s);
 const json=s.json; await open(json); await p.evaluate(()=>{ __sent.length=0; { const r=fold.D.find(d=>d.id==='record'); if(!r.open)foldTap(r); } __loop(2,true); }); await p.waitForTimeout(500);
 chk('window reopened: the song is there and keeps playing',await p.evaluate(()=>ARR.A.on&&ARR.A.clips.length===2&&!__sent.some(x=>x[0]==='songSeek')));
 await p.click('#arrClose'); chk('closed: all loops play (no song)',await p.evaluate(()=>__last('song').len===0));
 chk('no page errors',!errs.length,errs); await b.close(); process.exit(ok?0:1); })();
