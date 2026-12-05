// node test/pagetest/app-stack.js UI/index.html   (WebKit, fake engine)
// 5 Dec 2026: the stacked loop waveforms in the app / plugin page. The engine sends 3 layers ('loop'), their peaks ('loopWave') and the playhead (ph):
// 3 rows, each with ink, the white line where ph says (same as the mixer strip), no page errors. Checked as iPhone app and as a DAW plugin.
const {webkit}=require('playwright'); const path=require('path');
(async()=>{ const b=await webkit.launch(); let ok=true; const chk=(n,v,x)=>{ console.log(v?'ok  ':'FAIL',n,x===undefined?'':JSON.stringify(x)); ok=ok&&!!v; };
 for(const [n,v,app] of [['iphone',{width:393,height:759},true],['daw',{width:1180,height:820},false]]){
  const c=await b.newContext({viewport:v,hasTouch:true,userAgent:n==='iphone'?'Mozilla/5.0 (iPhone; CPU iPhone OS 26_1 like Mac OS X) AppleWebKit/605.1.15 Mobile/15E148':undefined});
  await c.addInitScript(()=>{const L={};window.__sent=[];window.__fire=(n,v)=>(L[n]||[]).forEach(f=>f(v));window.__JUCE__={initialisationData:{},backend:{addEventListener:(n,f)=>{(L[n]=L[n]||[]).push(f)},removeEventListener(){},emitEvent(n,v){__sent.push([n,v])}}};});
  const p=await c.newPage(); const e=[]; p.on('pageerror',x=>e.push(x.message)); await p.goto('file://'+path.resolve(process.argv[2])); await p.waitForTimeout(2000);
  await p.evaluate(a=>{ __fire('initDone',{app:a}); const L=[0,1,2].map(()=>({vol:1,eq:[0,0,0],fx:[0,0],flt:0}));
    __fire('loop',{state:0,n:3,layer:0,playing:true,bars:4,bpm:120,ph:.5,pos:0,layers:L});
    __fire('loopWave',{w:[0,1,2].map(k=>Array.from({length:200},(_,i)=>Math.round(100*Math.abs(Math.sin(i*(k+1)/9)))))});
    const r=fold.D.find(d=>d.id==='record'); if(r&&!r.open)foldTap(r); },app); await p.waitForTimeout(800);
  const r=await p.evaluate(()=>{ const ink=c=>{ const d=c.getContext('2d').getImageData(0,0,c.width,c.height).data; let k=0; for(let i=3;i<d.length;i+=4)if(d[i]>100)k++; return k/(c.width*c.height); };
    const white=c=>{ const d=c.getContext('2d').getImageData(0,0,c.width,c.height).data, W=c.width; for(let i=0;i<d.length;i+=4)if(d[i]>245&&d[i+1]>245&&d[i+2]>245&&d[i+3]>240)return ((i/4)%W)/W; return -1; };
    const rows=document.querySelectorAll('#lpStack .lprow'); return {rows:rows.length, ink:lp.layers.map(l=>l.wc2&&+ink(l.wc2).toFixed(2)), line:lp.layers.map(l=>l.wc2&&+white(l.wc2).toFixed(2)), strip:+white(lp.layers[0].wc).toFixed(2)}; });
  chk(n+': 3 rows with waveforms',r.rows===3&&r.ink.every(x=>x>0),r);
  chk(n+': white line at the playhead, same as the strip',r.line.every(x=>Math.abs(x-.5)<.03)&&Math.abs(r.strip-.5)<.03,r);
  chk(n+': no page errors',!e.length,e); await c.close(); }
 await b.close(); console.log(ok?'PASS':'FAIL'); process.exit(ok?0:1); })();
