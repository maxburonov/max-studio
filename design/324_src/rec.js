const {chromium}=require('playwright');const {spawn}=require('child_process');
(async()=>{const [dir,out,secs]=process.argv.slice(2);const b=await chromium.launch();const p=await b.newPage({viewport:{width:1320,height:878},deviceScaleFactor:1});
await p.addInitScript(()=>{let T=0,Q=[];window.requestAnimationFrame=cb=>{Q.push(cb);return Q.length};performance.now=()=>T;window.__tick=dt=>{T+=dt;const c=Q;Q=[];c.forEach(f=>f(T))}});
const ff=spawn('ffmpeg',['-loglevel','error','-y','-f','image2pipe','-framerate','60','-i','-','-vf','crop=1272:830:24:24','-c:v','libx264','-pix_fmt','yuv420p','-crf','20','-preset','veryfast',out]);
for(const k of ['tune','tone','dyn','color','tame','air','space']){await p.goto('file://'+dir+'/324_mod_'+k+'.html');await p.waitForTimeout(400);for(let i=0;i<30;i++)await p.evaluate(()=>__tick(1000/60));
 for(let i=0;i<secs*60;i++){await p.evaluate(()=>__tick(1000/60));const buf=await p.screenshot({type:'png'});ff.stdin.write(buf)}}
ff.stdin.end();await new Promise(r=>ff.on('close',r));await b.close();})();
