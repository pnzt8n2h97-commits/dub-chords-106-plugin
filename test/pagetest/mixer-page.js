// 21 Nov 2026: the plugin page (UI/index.html) with a fake JUCE bridge in headless Chromium. Checks the loop MIXER and STEPS:
// strips appear from the plugin's 'loop' event (with the plugin's EQ / FILTER / sends), turning a knob sends 'loopLayer' with eq / flt / fx,
// 'loopMeters' peaks light the strip meters, the first layer opens the mixer in focus, STEPS folding asks for a smaller window ('winH').
// node test/pagetest/mixer-page.js   (needs playwright: NODE_PATH=~/Desktop/DubChords/dub-chords/tests/node_modules)
const {chromium}=require('playwright'), path=require('path');
(async()=>{ const b=await chromium.launch(); const p=await b.newPage({viewport:{width:1600,height:900}}); const errs=[]; p.on('pageerror',e=>errs.push(e.message+' @ '+(e.stack||'').split('\n').slice(1,5).join(' | ')));
 await p.addInitScript(()=>{ const L={}; window.__sent=[]; window.__JUCE__={backend:{ addEventListener(n,f){ (L[n]=L[n]||[]).push(f); }, emitEvent(n,d){ window.__sent.push([n,JSON.parse(JSON.stringify(d||{}))]); } }}; window.__fire=(n,d)=>(L[n]||[]).forEach(f=>f(d)); });
 await p.goto('file://'+path.resolve(__dirname,'../../UI/index.html')); await p.waitForTimeout(2500);
 const out=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)); const o={};
   __fire('initDone',{}); await w(200); { const r=fold.D.find(d=>d.id==='record'); if(!r.open)foldTap(r); } await w(200); o.noFocusBeforeLayers=!focusSt;
   const lay=(n)=>Array.from({length:n},(_,i)=>({vol:1,mute:false,eq:[i?-3:0,0,0],fx:[i?40:0,0],flt:i?-25:0}));
   __fire('loop',{state:0,n:1,msg:5,msgSeq:1,pos:0,playing:true,layer:false,bars:4,bpm:120,layers:lay(1)}); await w(400);
   o.focusAfterFirst=document.documentElement.dataset.focus||null; o.keysFolded=fold.D.find(d=>d.id==='keys').open===false;
   __fire('loop',{state:0,n:2,msg:5,msgSeq:2,pos:0,playing:true,layer:true,bars:4,bpm:120,layers:lay(2)}); await w(400);
   o.strips=document.querySelectorAll('.lmix').length; o.layer2={eq:lp.layers[1].eq,fx:lp.layers[1].fx,flt:lp.layers[1].flt};
   o.layer2Lamps=[...document.querySelectorAll('.lmix')[1].querySelectorAll('.lk.lamp')].map(x=>x.classList.contains('lit')?1:0).join('');
   __sent.length=0; const fk=document.querySelectorAll('.lmix')[0].querySelector('.lflt .rk'); fk._set(-60); await w(50);
   const ll=__sent.filter(x=>x[0]==='loopLayer'); o.sentFilter=ll.length?ll.find(x=>x[1].i===0):null;
   __sent.length=0; const dk=document.querySelectorAll('.lmix')[0].querySelectorAll('.lfx .rk')[1]; dk._set(70); await w(50); o.sentReverb=(__sent.find(x=>x[0]==='loopLayer'&&x[1].i===0)||[])[1]||null;
   for(let k=0;k<10;k++){ __fire('loopMeters',{p:[0.5,1.2]}); await w(40); }
   o.meterLvl=lp.layers.map(l=>l.vu?+l.vu.lvl.toFixed(1):null); o.clip2=lp.layers[1].vu&&performance.now()-lp.layers[1].vu.clip<1500; o.clip1=lp.layers[0].vu&&performance.now()-lp.layers[0].vu.clip<1500;
   document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape'})); await w(300); o.focusAfterEsc=document.documentElement.dataset.focus||null;
   __sent.length=0; const sd=fold.D.find(d=>d.id==='steps'); o.stepsBtn=!!document.getElementById('stepsBtn'); if(sd&&sd.open)foldTap(sd); await w(400);
   o.winH=__sent.filter(x=>x[0]==='winH').map(x=>x[1]); __sent.length=0; foldTap(sd); await w(400); o.winH2=__sent.filter(x=>x[0]==='winH').map(x=>x[1]);
   return o; });
 await p.screenshot({path:__dirname+'/mixer-page.png'});
 console.log(JSON.stringify(out,null,1));
 const s=out.sentFilter&&out.sentFilter[1]||out.sentFilter;
 const ok=out.noFocusBeforeLayers&&out.focusAfterFirst==='record'&&out.keysFolded&&out.strips===2&&JSON.stringify(out.layer2)==='{"eq":[-3,0,0],"fx":[40,0],"flt":-25}'&&out.layer2Lamps==='110'
   &&out.sentFilter&&out.sentFilter[1].flt===-60&&out.sentReverb&&out.sentReverb.fx[1]===70&&out.meterLvl[0]>-8&&out.meterLvl[0]<-4&&out.clip2&&!out.clip1&&!out.focusAfterEsc
   &&out.stepsBtn&&out.winH.length===1&&out.winH[0].h>200&&out.winH2.length===1&&out.winH2[0].restore===true&&!errs.length;
 console.log('errors',errs); console.log(ok?'PASS':'FAIL'); await b.close(); process.exit(ok?0:1); })();
