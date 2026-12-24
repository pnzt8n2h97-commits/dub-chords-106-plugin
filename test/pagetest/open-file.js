// 24 Dec 2026: OPEN FILE / a double-clicked .dub in the app brings back the file's own sound, tempo, pattern and mixer returns (they were lost: the engine's old sound came back on top).
// node test/pagetest/open-file.js UI/index.html
const {chromium}=require('playwright'), path=require('path');
(async()=>{ const b=await chromium.launch(), c=await b.newContext({viewport:{width:1600,height:868}}), p=await c.newPage(), errs=[]; p.on('pageerror',e=>errs.push(e.message));
 await p.addInitScript(()=>{ const L={}; window.__sent=[]; const fire=window.__fire=(n,d)=>(L[n]||[]).forEach(f=>f(d));
   window.__JUCE__={backend:{addEventListener(n,f){(L[n]=L[n]||[]).push(f)},emitEvent(n,v){ window.__sent.push([n,v]); if(n==='setParam')setTimeout(()=>fire('param',{id:v.id,value:v.value}),33);
     if(n==='ready')setTimeout(()=>{ Object.keys(DEFAULTS).forEach(id=>fire('param',{id,value:DEFAULTS[id]})); fire('initDone',{opening:true,app:true}); },50); }}}; });
 await p.goto('file://'+path.resolve(process.argv[2])); await p.waitForTimeout(2500);
 const text=await p.evaluate(()=>{ applyParams({bpm:97,fc:1234,lfoR:2.5}); seq.steps[2].on=!seq.steps[2].on; lpEcho().fb=77; window.__w={}; const o=projectBundle(); o.loops={bars:1,bpm0:97,period:2,layers:[{sr:48000,L:'AAAA',R:'AAAA',tag:'BASS'}]}; return JSON.stringify(o); }).catch(async e=>{ errs.push(e.message); return '{}'; });
 const want=JSON.parse(JSON.parse(text).session||'{"snap":{}}').snap; await p.evaluate(()=>{ demoLoad('Groove 04'); lpEchoSet('fb',48); });
 await Promise.all([p.waitForNavigation({timeout:9000}),p.evaluate(t=>__fire('pickedText',{b64:btoa(unescape(encodeURIComponent(t)))}),text)]); await p.waitForTimeout(3000);
 const r=await p.evaluate(()=>({s:snapshot(),fb:lpEcho().fb,sent:[...new Set(__sent.filter(x=>x[0]==='setParam').map(x=>x[1].id))],left:localStorage.getItem('dc106open')}));
 const ok={tempo:r.s.bpm===97,filter:Math.abs(r.s.fc-1234)<1,lfo:Math.abs(r.s.lfoR-2.5)<.01,pattern:JSON.stringify(r.s.seq)===JSON.stringify(want.seq),echo:r.fb===77,engineTold:r.sent.includes('fc')&&r.sent.includes('lfoR'),once:r.left===null,errors:!errs.length};
 console.log(ok,errs); console.log(Object.values(ok).every(Boolean)?'PASS':'FAIL '+JSON.stringify([r.s.bpm,r.s.fc,r.s.lfoR,r.fb])); await b.close(); })();
