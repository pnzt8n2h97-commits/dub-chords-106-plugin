// node test/pagetest/in-scale.js UI/index.html   (Chromium, fake engine)
// 0.6.9: REC writes the HOLD; IN SCALE goes to the engine and the engine's saved setting wins; what the app's engine cannot do yet (SONGS, MASTER) is not on the page.
const {chromium}=require('playwright'), path=require('path');
(async()=>{ const b=await chromium.launch(); let ok=true; const chk=(n,v,x)=>{ console.log(v?'ok  ':'FAIL',n,x===undefined?'':JSON.stringify(x)); ok=ok&&!!v; };
 const p=await b.newPage({viewport:{width:1600,height:900}}), errs=[]; p.on('pageerror',e=>errs.push(e.message));
 await p.addInitScript(()=>{ const L={}; window.__sent=[]; window.__fire=(n,v)=>(L[n]||[]).forEach(f=>f(v)); window.__JUCE__={backend:{addEventListener(n,f){(L[n]=L[n]||[]).push(f)},emitEvent(n,d){__sent.push([n,JSON.parse(JSON.stringify(d||{}))])}}}; });
 await p.goto('file://'+path.resolve(process.argv[2])); await p.waitForTimeout(2000);
 const r=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)), o={}, btn=document.getElementById('inScaleBtn'), vis=e=>!!e&&e.offsetWidth>0;
  __fire('initDone',{app:true}); await w(300); __sent.length=0; btn.click(); await w(50); o.sent=__sent.filter(x=>x[0]==='inScale');
  __sent.length=0; __fire('inScale',{on:false}); await w(50); o.off=!inScale.on&&!btn.classList.contains('on'); __fire('inScale',{on:true}); await w(50); o.on=inScale.on&&btn.classList.contains('on'); o.noEcho=!__sent.some(x=>x[0]==='inScale');
  { const r=fold.D.find(d=>d.id==='record'); if(!r.open)foldTap(r); } 
  __fire('loop',{state:0,n:2,msg:5,msgSeq:1,pos:0,playing:true,layer:false,bars:4,bpm:120,layers:[0,1].map(()=>({vol:1,mute:false,eq:[0,0,0],fx:[0,0],flt:0}))}); await w(500);
  o.strips=document.querySelectorAll('.lmix').length; o.arrange=vis(document.getElementById('arrOpen')); o.songs=vis(document.getElementById('songsBtn')); o.master=[...document.querySelectorAll('.lname')].some(x=>/MASTER/.test(x.textContent)); o.lcd=(document.getElementById('lcd3d')||{}).textContent; return o; });
 const h=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)); __fire('inScale',{on:false}); setters.bpm(120); const sd=60/P.bpm*ARP_RATES[seq.rate]*1000;
  __fire('param',{id:'seqOn',value:true}); document.getElementById('seqRec').click(); __fire('seqrec',{go:1}); __fire('seqpos',{pos:2,abs:2}); const rec=seq.rec;
  press('t1',60,null); await w(sd*3); release('t1'); const long=seq.steps[2].l; __fire('seqpos',{pos:8,abs:8}); press('t2',62,null); await w(30); release('t2'); return {rec,long,short:seq.steps[8].l||1,n:!!seq.steps[8].n}; });
 chk('REC keeps how long a key was held: 3 steps = HOLD 3, a tap = 1',h.rec&&h.long===3&&h.short===1&&h.n,h);
 const names=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)), out=[]; __fire('param',{id:'seqOn',value:false});
  for(const n of [[36],[72],[60,64,67]]){ seq.steps.forEach((x,i)=>{ x.s=i%4===0?1:0; x.n=n.slice(); }); document.getElementById('seqFreeze').click(); await w(100); __fire('loopFrozen',{ok:true,at:0,ms:5}); await w(50); out.push(lp.layers[0]&&lp.layers[0].tag); } return out; });
 chk('FREEZE names the loops: BASS, LEAD, CHORDS',names.join()==='BASS,LEAD,CHORDS',names);
 chk('IN SCALE button tells the engine',r.sent.length===1&&r.sent[0][1].on===true,r.sent); chk('the engine\'s setting shows on the page, not sent back',r.off&&r.on&&r.noEcho,r); chk('mixer works, ARRANGE is there, no SONGS / MASTER in the app',r.strips===5&&r.arrange&&!r.songs&&!r.master,r); chk('LED screen is there',!!r.lcd,r.lcd); chk('no page errors',!errs.length,errs);
 await p.screenshot({path:process.argv[3]||'/dev/null',type:'png'}).catch(()=>{}); await b.close(); process.exit(ok?0:1); })();
