// node test/pagetest/app-midi.js UI/index.html   (WebKit, fake engine)
// iPhone / iPad app: the website's MIDI section shows, lists the app's keyboards, lights keys without playing them twice, sends input + channel to the engine,
// controllers move the panel, CONNECT BLUETOOTH asks the app to pair. In a DAW (app:false) the section stays hidden.
const {webkit}=require('playwright'); const path=require('path');
(async()=>{ const b=await webkit.launch(); let ok=true; const chk=(n,v,x)=>{ console.log(v?'ok  ':'FAIL',n,x===undefined?'':JSON.stringify(x)); ok=ok&&!!v; };
 for(const [n,v,app] of [['ipad',{width:1180,height:820},true],['iphone',{width:393,height:759},true],['daw',{width:1180,height:820},false]]){
  const c=await b.newContext({viewport:v,hasTouch:true,userAgent:n==='iphone'?'Mozilla/5.0 (iPhone; CPU iPhone OS 26_1 like Mac OS X) AppleWebKit/605.1.15 Mobile/15E148':'Mozilla/5.0 (iPad; CPU OS 26_1 like Mac OS X) AppleWebKit/605.1.15 Mobile/15E148'});
  await c.addInitScript(()=>{const L={};window.__sent=[];window.__fire=(n,v)=>(L[n]||[]).forEach(f=>f(v));window.__JUCE__={initialisationData:{},backend:{addEventListener:(n,f)=>{(L[n]=L[n]||[]).push(f)},removeEventListener(){},emitEvent(n,v){__sent.push([n,v])}}};});
  const p=await c.newPage(); const e=[]; p.on('pageerror',x=>e.push(x.message)); await p.goto('file://'+path.resolve(process.argv[2])); await p.waitForTimeout(2000);
  await p.evaluate(a=>{ __fire('midiDevices',{names:['KeyStep 37']}); __fire('initDone',{app:a}); },app); await p.waitForTimeout(700);
  const r=await p.evaluate(()=>{ const sc=midiBtn.closest('.sec'); return {shown:getComputedStyle(sc).display!=='none', status:midiStatus.textContent, ins:[...midiInSel.options].map(o=>o.value), bt:!!document.getElementById('midiBt'),noOut:getComputedStyle(midiOutSel).display==='none'||!midiOutSel.offsetParent, sel:__sent.filter(s=>s[0]==='midiSel').pop()}; });
  if(!app){ chk(n+': MIDI section hidden in a DAW',!r.shown&&!r.bt,r); }
  else{
   chk(n+': MIDI section shows with CONNECT BLUETOOTH, no MIDI out',r.shown&&r.bt&&r.noOut);
   chk(n+': status and input list from the app',/MIDI on: 1 input/.test(r.status)&&r.ins.includes('KeyStep 37'),r);
   chk(n+': engine told the input + channel',r.sel&&r.sel[1].name===''&&r.sel[1].ch===0,r.sel);
   const k=await p.evaluate(async()=>{ const w=ms=>new Promise(r=>setTimeout(r,ms)); __sent.length=0; const i=60-startMidi(); __fire('midiIn',{m:[['KeyStep 37',0x90,60,100]]}); await w(50); const lit=keyEls[i]&&keyEls[i].classList.contains('act');
     __fire('midiIn',{m:[['KeyStep 37',0x80,60,0]]}); await w(50); const off=keyEls[i]&&!keyEls[i].classList.contains('act'); const notes=__sent.filter(s=>s[0]==='note').length;
     const fc0=P.fc; __fire('midiIn',{m:[['KeyStep 37',0xB0,74,20]]}); await w(100); return {lit,off,notes,fcMoved:P.fc!==fc0}; });
   chk(n+': key lights and goes out, no second note to the engine',k.lit&&k.off&&k.notes===0,k);
   chk(n+': a knob (CC 74) moves the filter',k.fcMoved,k);
   await p.evaluate(()=>{ midiChSel.value='3'; midiChSel.dispatchEvent(new Event('change')); }); const s2=await p.evaluate(()=>__sent.filter(s=>s[0]==='midiSel').pop()[1]); chk(n+': channel choice reaches the engine',s2.ch===3,s2);
   await p.evaluate(()=>document.getElementById('midiBt').click()); chk(n+': CONNECT BLUETOOTH asks the app',await p.evaluate(()=>__sent.some(s=>s[0]==='btMidi')));
   if(process.argv[3]){ await p.evaluate(()=>{ midiChSel.value='0'; const sc=midiBtn.closest('.sec'); try{ fold.D.forEach(d=>{ if(d.id==='keys'||d.id==='effects')foldSet(d,true); }); }catch(x){} const g=sc.closest('.grp'); if(g)g.classList.add('open'); if(sc.classList)sc.classList.add('open'); sc.scrollIntoView({block:'center'}); }); await p.waitForTimeout(400); await p.screenshot({path:process.argv[3]+'-'+n+'.png'}); }
  }
  chk(n+': no page errors',!e.length,e); await c.close(); }
 await b.close(); process.exit(ok?0:1); })();
