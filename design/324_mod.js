(function(){
const M={
 tone:{t:'TONE',s:'MATCH EQ',chips:['LEARN','REF · Vocal 1','LIVE'],on:1,big:[['MATCH','60 %',.6],['SMOOTH','40 %',.4]],
  row:[['LOW CUT','140 Hz',.35],['MUD','−1.8 dB',.4],['BODY','+0.6 dB',.55],['PRESENCE','+1.7 dB',.65],['AIR','+2.4 dB',.7]]},
 dyn:{t:'DYNAMICS',s:'COMPRESS · LEVEL',chips:['FET','OPTO','PARALLEL'],on:1,big:[['AMOUNT','45 %',.45],['MIX','80 %',.8]],
  row:[['THRESHOLD','−21 dB',.5],['RATIO','3 : 1',.4],['ATTACK','12 ms',.3],['RELEASE','120 ms',.45],['MAKEUP','+3.0 dB',.6]]},
 color:{t:'COLOR',s:'SATURATE',chips:['TUBE','TAPE','CONSOLE'],on:0,big:[['DRIVE','2.4',.35],['MIX','60 %',.6]],
  row:[['WARMTH','30 %',.3],['EVEN / ODD','70 / 30',.65],['TONE','+0.8',.55],['FOCUS','1.2 kHz',.5],['OUTPUT','−0.6 dB',.45]]},
 tame:{t:'TAME',s:'RESONANCE · DE-ESS',chips:['WIDE','SPLIT','Δ LISTEN'],on:-1,big:[['SMOOTH','35 %',.35],['DE-ESS','24 %',.24]],
  row:[['SENSITIVITY','−18 dB',.5],['FOCUS','6.8 kHz',.62],['RANGE','−6 dB',.4],['SPEED','fast',.7],['HARSH','−2.0 dB',.35]]},
 air:{t:'AIR',s:'SHINE · WIDTH',chips:['NATURAL','SILK','DOUBLE'],on:0,big:[['AIR','+4.2 dB',.65],['WIDTH','120 %',.6]],
  row:[['FREQ','12 kHz',.7],['DOUBLER','20 %',.2],['MONO BELOW','160 Hz',.35],['SPREAD','8 ms',.3],['OUTPUT','0.0 dB',.5]]},
 space:{t:'SPACE',s:'ECHO · REVERB',chips:['1/4','1/8 D','1/8','SYNC'],on:1,big:[['ECHO','−22 dB',.35],['REVERB','−26 dB',.3]],
  row:[['FEEDBACK','28 %',.28],['DECAY','1.8 s',.45],['PRE-DELAY','24 ms',.3],['SIZE','hall',.6],['DUCK','on',.7]]},
};
const css=`
.mdh{position:absolute;left:26px;top:20px;font-size:12px;letter-spacing:.28em;color:#fff}.mdh span{color:#8ea3e6;margin-left:12px;letter-spacing:.2em}
.mchips{position:absolute;right:26px;top:14px;display:flex;gap:6px}
.mchip{padding:6px 12px;border-radius:14px;background:rgba(0,0,0,.28);border:1px solid rgba(255,255,255,.10);font-size:10.5px;letter-spacing:.14em;color:#b8c6f4}
.mchip.on{background:#fff;color:#0b1f7a;border-color:#fff;font-weight:600}
.mviz{position:absolute;left:26px;top:56px;border-radius:18px;background:linear-gradient(180deg,rgba(2,8,40,.62),rgba(2,8,40,.42));border:1px solid rgba(255,255,255,.08)}
.mbig{position:absolute;left:740px;right:26px;top:56px;height:304px;display:flex;gap:14px}
.mbk{flex:1;border-radius:18px;background:rgba(0,0,0,.25);border:1px solid rgba(255,255,255,.08);display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px}
.mbk small{font-size:10.5px;letter-spacing:.22em;color:#a9baf2}.mbk b{font-size:28px;font-weight:300}
.mrow{position:absolute;left:26px;right:26px;bottom:22px;height:104px;display:flex;gap:12px}
.msk{flex:1;border-radius:18px;background:rgba(0,0,0,.28);border:1px solid rgba(255,255,255,.08);display:flex;align-items:center;gap:14px;padding:0 16px}
.msk small{display:block;font-size:10px;letter-spacing:.2em;color:#9fb2f0}.msk b{display:block;font-size:22px;font-weight:300;margin-top:3px;white-space:nowrap}
.mdial{position:relative;flex:none;border-radius:50%;background:radial-gradient(circle at 35% 30%,#fff,#e2e8ff 45%,#9fb3ff);box-shadow:0 8px 18px rgba(0,0,30,.55),inset 0 -5px 10px rgba(30,60,180,.35)}
.mdial i{position:absolute;left:50%;top:9%;width:4px;height:26%;margin-left:-2px;border-radius:2px;background:#0b1f7a;transform-origin:2px 160%}
.mdial svg{position:absolute;left:0;top:0;overflow:visible}`;
function dial(sz,v){const a=-135+270*v,r=sz/2+7,c=sz/2;const arc=(v0,v1)=>{const p=t=>{const g=(-135+270*t-90)*Math.PI/180;return [c+r*Math.cos(g),c+r*Math.sin(g)]};const [x0,y0]=p(v0),[x1,y1]=p(v1);return `M${x0} ${y0} A${r} ${r} 0 ${(v1-v0)*270>180?1:0} 1 ${x1} ${y1}`};
 return `<div class="mdial" style="width:${sz}px;height:${sz}px"><svg width="${sz}" height="${sz}"><path d="${arc(0,1)}" stroke="rgba(255,255,255,.12)" stroke-width="3" fill="none" stroke-linecap="round"/><path d="${arc(0,Math.max(.001,v))}" stroke="#fff" stroke-width="3" fill="none" stroke-linecap="round"/></svg><i style="transform:rotate(${a}deg)"></i></div>`}
const TF=u=>{const f=v=>Math.tanh(2.4*v+.35)-Math.tanh(.35);return u>=0?f(u)/f(1):-f(u)/f(-1)};
window.buildModule=function(id,el){
 const p=M[id];const st=document.createElement('style');st.textContent=css;document.head.appendChild(st);
 el.innerHTML=`<div class="mdh">${p.t}<span>${p.s}</span></div><div class="mchips">${p.chips.map((c,i)=>`<span class="mchip ${i===p.on?'on':''}">${c}</span>`).join('')}</div>
 <canvas class="mviz" id="mv"></canvas>
 <div class="mbig">${p.big.map(([n,v,x])=>`<div class="mbk">${dial(112,x)}<small>${n}</small><b>${v}</b></div>`).join('')}</div>
 <div class="mrow">${p.row.map(([n,v,x])=>`<div class="msk">${dial(56,x)}<div><small>${n}</small><b>${v}</b></div></div>`).join('')}</div>`;
 const W=700,H=304,D=2,c=document.getElementById('mv');c.width=W*D;c.height=H*D;c.style.width=W+'px';c.style.height=H+'px';
 const x=c.getContext('2d');const V=window.VD,fb=V.fb,NB=fb.length;
 const fx=f=>Math.log(f/30)/Math.log(20000/30)*W;
 const dbY=(db,top=-6,bot=-78)=>16+(top-db)/(top-bot)*(H-40);
 const sm=(a,k)=>a.map((_,i)=>{let s=0,n=0;for(let j=-k;j<=k;j++){const q=a[i+j];if(q!==undefined){s+=q;n++}}return s/n});
 function path(xs,ys){x.beginPath();x.moveTo(xs[0],ys[0]);for(let i=1;i<xs.length-1;i++){const mx=(xs[i]+xs[i+1])/2,my=(ys[i]+ys[i+1])/2;x.quadraticCurveTo(xs[i],ys[i],mx,my)}x.lineTo(xs[xs.length-1],ys[ys.length-1])}
 function fgrid(){x.lineWidth=1;[100,1000,10000].forEach(f=>{x.strokeStyle='rgba(255,255,255,.07)';x.beginPath();x.moveTo(fx(f),10);x.lineTo(fx(f),H-24);x.stroke()});
  [50,200,500,2000,5000].forEach(f=>{x.strokeStyle='rgba(255,255,255,.035)';x.beginPath();x.moveTo(fx(f),10);x.lineTo(fx(f),H-24);x.stroke()});
  [-12,-24,-36,-48,-60].forEach(d=>{x.strokeStyle='rgba(255,255,255,.05)';x.beginPath();x.moveTo(0,dbY(d));x.lineTo(W,dbY(d));x.stroke();x.fillStyle='rgba(160,180,240,.45)';x.font='9.5px Inter';x.fillText(d,W-24,dbY(d)-3)});
  x.fillStyle='rgba(160,180,240,.6)';x.font='10px Inter';[[50,'50'],[100,'100'],[200,'200'],[500,'500'],[1000,'1k'],[2000,'2k'],[5000,'5k'],[10000,'10k']].forEach(([f,l])=>x.fillText(l,fx(f)-8,H-8))}
 function analyzer(fr,alpha){const xs=fb.map(fx),ys=fr.map(d=>Math.min(H-24,dbY(d)));const g=x.createLinearGradient(0,10,0,H-24);g.addColorStop(0,`rgba(140,170,255,${.55*alpha})`);g.addColorStop(1,'rgba(60,100,255,0)');
  path(xs,ys);x.lineTo(W,H-24);x.lineTo(0,H-24);x.closePath();x.fillStyle=g;x.fill();path(xs,ys);x.strokeStyle=`rgba(190,210,255,${.7*alpha})`;x.lineWidth=1;x.stroke()}
 function line(arr,col,w,dash){path(fb.map(fx),arr.map(d=>dbY(d)));x.strokeStyle=col;x.lineWidth=w;x.setLineDash(dash||[]);x.stroke();x.setLineDash([])}
 function label(t,px,py,col){x.font='600 10px Inter';x.fillStyle=col||'#c9d5ff';x.fillText(t,px,py)}
 const peak=V.frames[0].map(()=>-200);
 // waveform helpers
 function wave(x0,y0,w,h,scale,colTop,colBot,played,grArr){const n=V.wmax.length;const cy=y0+h/2;
  const g=x.createLinearGradient(0,y0,0,y0+h);g.addColorStop(0,colTop);g.addColorStop(.5,colBot);g.addColorStop(1,colTop);
  x.beginPath();for(let i=0;i<n;i++){let s=scale;if(grArr)s*=Math.pow(10,-grArr[i]/20);x.lineTo(x0+i*w/n,cy-V.wmax[i]*h/2*s)}for(let i=n-1;i>=0;i--){let s=scale;if(grArr)s*=Math.pow(10,-grArr[i]/20);x.lineTo(x0+i*w/n,cy-V.wmin[i]*h/2*s)}x.closePath();x.fillStyle=g;x.fill();
  x.beginPath();for(let i=0;i<n;i++){let s=scale;if(grArr)s*=Math.pow(10,-grArr[i]/20);x.lineTo(x0+i*w/n,cy-V.wrms[i]*h*.9*s)}for(let i=n-1;i>=0;i--){let s=scale;if(grArr)s*=Math.pow(10,-grArr[i]/20);x.lineTo(x0+i*w/n,cy+V.wrms[i]*h*.9*s)}x.closePath();x.fillStyle='rgba(255,255,255,.55)';x.fill()}
 let t0=performance.now();
 function frame(now){const t=Math.max(0,(now-t0)/1000);x.setTransform(D,0,0,D,0,0);x.clearRect(0,0,W,H);
  const fi=Math.floor(t*10)%V.frames.length,fr=sm(sm(V.frames[fi],4),3);for(let i=0;i<NB;i++)peak[i]=Math.max(fr[i],peak[i]-0.6);
  const ph=(t%6)/6;
  if(id==='tone'){fgrid();analyzer(fr,1);path(fb.map(fx),peak.map(d=>Math.min(H-24,dbY(d))));x.strokeStyle='rgba(255,255,255,.25)';x.lineWidth=1;x.stroke();
   const lv=sm(V.lv,4).map(v=>v-14),lr=sm(V.lr,4).map(v=>v-14);line(lv,'rgba(200,215,255,.85)',1.4,[4,4]);line(lr,'#ff4daa',1.6);
   const corr=lv.map((v,i)=>{const f=fb[i];const j=fb[i]>11000?fb.findIndex(q=>q>=11000):i;let d=(lr[j]-lv[j])*.6;d=Math.max(-9,Math.min(9,d));if(f<140)d=-24*(1-Math.log(f/30)/Math.log(140/30));return d});const med=corr.filter((_,i)=>fb[i]>300&&fb[i]<8000).sort((a,b)=>a-b);const mm=med[med.length>>1];const cs=sm(corr.map((d,i)=>fb[i]<140?d:Math.max(-9,Math.min(9,d-mm))),10);
   const cy=dbY(-30);path(fb.map(fx),cs.map(d=>cy-d*5));x.strokeStyle='#fff';x.lineWidth=2.6;x.stroke();
   [140,300,800,3000,10000].forEach(f=>{let i=fb.findIndex(q=>q>=f);x.beginPath();x.arc(fx(fb[i]),cy-cs[i]*5,6.5,0,7);x.fillStyle='#fff';x.fill();x.strokeStyle='#2a5bff';x.lineWidth=2.5;x.stroke()});
   x.fillStyle='rgba(2,8,40,.8)';x.beginPath();x.roundRect(10,10,330,26,13);x.fill();label('┄ YOUR VOICE',22,27,'rgba(200,215,255,.9)');label('━ TARGET',128,27,'#ff4daa');label('━ CORRECTION',214,27,'#fff')}
  if(id==='dyn'){const n=V.gr.length,top=40,h=H-70;
   x.strokeStyle='rgba(255,255,255,.05)';for(let k=1;k<4;k++){x.beginPath();x.moveTo(0,top+k*h/4);x.lineTo(W,top+k*h/4);x.stroke()}
   wave(0,top,W,h,.72,'rgba(90,120,230,.15)','rgba(120,150,255,.45)');
   wave(0,top,W,h,.72*1.4,'rgba(120,150,255,.0)','rgba(255,255,255,.0)',0,V.gr);
   const thr=Math.pow(10,-21/20)*h/2*.72*2.2;x.setLineDash([5,5]);x.strokeStyle='rgba(255,255,255,.45)';[top+h/2-thr,top+h/2+thr].forEach(y=>{x.beginPath();x.moveTo(0,y);x.lineTo(W,y);x.stroke()});x.setLineDash([]);
   const g=x.createLinearGradient(0,10,0,60);g.addColorStop(0,'rgba(255,255,255,.0)');g.addColorStop(1,'rgba(255,255,255,.35)');
   x.beginPath();x.moveTo(0,12);V.gr.forEach((v,i)=>x.lineTo(i*W/n,12+v*7));x.lineTo(W,12);x.closePath();x.fillStyle=g;x.fill();
   x.beginPath();V.gr.forEach((v,i)=>i?x.lineTo(i*W/n,12+v*7):x.moveTo(0,12+v*7));x.strokeStyle='#fff';x.lineWidth=1.8;x.stroke();
   const pi=Math.floor(ph*n);x.fillStyle='rgba(255,255,255,.9)';x.fillRect(pi*W/n,10,1.5,H-20);
   x.fillStyle='rgba(2,8,40,.75)';x.beginPath();x.roundRect(W-150,H-56,136,40,10);x.fill();label('GAIN REDUCTION',W-138,H-40,'#9fb2f0');x.font='300 17px Inter';x.fillStyle='#fff';x.fillText((V.gr[pi]>.05?'−'+V.gr[pi].toFixed(1):'0.0')+' dB',W-138,H-22);
   x.fillStyle='rgba(2,8,40,.8)';x.beginPath();x.roundRect(10,top+h/2-thr-24,128,20,10);x.fill();label('THRESHOLD −21 dB',20,top+h/2-thr-10,'rgba(255,255,255,.85)')}
  if(id==='color'){const hs=V.harm,bw=34,gap=12,bx=24,base=H-34;label('HARMONICS · measured on a 100 Hz sine',bx,24);
   hs.forEach((d,i)=>{const live=d+(i?2*Math.sin(t*3+i):0),hh=Math.max(4,(live+60)/60*(H-80)),px=bx+i*(bw+gap);const g=x.createLinearGradient(0,base-hh,0,base);g.addColorStop(0,i?'#8fb0ff':'#ffffff');g.addColorStop(1,i?'rgba(42,91,255,.35)':'rgba(255,255,255,.25)');
    x.fillStyle=g;x.beginPath();x.roundRect(px,base-hh,bw,hh,8);x.fill();x.fillStyle='rgba(160,180,240,.7)';x.font='10px Inter';x.fillText(i?('H'+(i+1)):'F',px+(i?9:13),H-14);if(i){x.fillStyle='#fff';x.font='9.5px Inter';x.fillText(Math.round(live),px+6,base-hh-6)}});
   const ox=575,oy=150,s=100;x.strokeStyle='rgba(255,255,255,.08)';x.strokeRect(ox-s,oy-s,2*s,2*s);x.beginPath();x.moveTo(ox-s,oy);x.lineTo(ox+s,oy);x.moveTo(ox,oy-s);x.lineTo(ox,oy+s);x.stroke();
   x.setLineDash([3,4]);x.strokeStyle='rgba(255,255,255,.25)';x.beginPath();x.moveTo(ox-s,oy+s);x.lineTo(ox+s,oy-s);x.stroke();x.setLineDash([]);
   x.beginPath();for(let i=-s;i<=s;i++){const u=i/s,y=TF(u);i===-s?x.moveTo(ox+i,oy-y*s):x.lineTo(ox+i,oy-Math.max(-1.1,y)*s)}x.strokeStyle='#fff';x.lineWidth=2.6;x.stroke();
   const u=Math.sin(t*2.2),y=TF(u);x.beginPath();x.arc(ox+u*s,oy-Math.max(-1.1,y)*s,6,0,7);x.fillStyle='#fff';x.fill();x.strokeStyle='#2a5bff';x.lineWidth=2.5;x.stroke();label('TRANSFER',ox-s,24)}
  if(id==='tame'){fgrid();analyzer(fr,.9);const lv=V.lv,ls=sm(lv,14);const cut=lv.map((v,i)=>{const f=fb[i];let e=Math.max(0,v-ls[i]-1.5);if(f<900||f>12000)e=0;return e});
   let bands=[];cut.forEach((e,i)=>{if(e>1.2&&(i===0||cut[i-1]<=1.2))bands.push(i)});bands.forEach(i=>{x.fillStyle='rgba(255,77,170,.16)';x.fillRect(fx(fb[i])-7,14,14,H-40);label(fb[i]>=1000?(fb[i]/1000).toFixed(1)+'k':Math.round(fb[i]),fx(fb[i])-10,H-30,'#ff7fc0')});
   const bi=Math.floor(ph*V.band.length),act=Math.max(0,(V.band[bi]+18)/18);x.fillStyle=`rgba(255,77,170,${.08+.25*act})`;x.fillRect(fx(5000),14,fx(9500)-fx(5000),H-40);label('DE-ESS',fx(5000)+8,30,'#ff7fc0');
   const cs=sm(cut,1);path(fb.map(fx),cs.map((e,i)=>{const f=fb[i];return 40+e*9+(f>5000&&f<9500?act*26*Math.sin(Math.PI*Math.log(f/5000)/Math.log(1.9)):0)}));x.strokeStyle='#fff';x.lineWidth=2.4;x.stroke();label('CUT NOW',16,30,'#fff')}
  if(id==='air'){const cx=180,cy=H/2+10,R=118;x.strokeStyle='rgba(255,255,255,.08)';x.beginPath();x.arc(cx,cy,R,0,7);x.stroke();x.beginPath();x.arc(cx,cy,R*.5,0,7);x.stroke();
   x.beginPath();x.moveTo(cx-R,cy);x.lineTo(cx+R,cy);x.moveTo(cx,cy-R);x.lineTo(cx,cy+R);x.stroke();
   const ms=V.ms,k=Math.floor(t*120)%ms.length;for(let i=0;i<ms.length;i++){const [m,sd]=ms[(i+k)%ms.length];const age=i/ms.length;x.fillStyle=`rgba(${age>.85?'255,255,255':'130,160,255'},${.15+.6*age})`;x.fillRect(cx+sd*R*4.2,cy-m*R*1.2,2,2)}
   x.fillStyle='rgba(160,180,240,.7)';x.font='10px Inter';x.fillText('L',cx-R-14,cy+4);x.fillText('R',cx+R+6,cy+4);x.fillText('M',cx-4,cy-R-6);label('STEREO FIELD',16,24);
   const sx=fx,ox=0;x.save();x.translate(330,0);const ww=W-350;const fx2=f=>Math.log(f/30)/Math.log(20000/30)*ww;
   const xs=fb.map(fx2),ys=fr.map(d=>Math.min(H-24,dbY(d)));const g=x.createLinearGradient(0,10,0,H-24);g.addColorStop(0,'rgba(140,170,255,.45)');g.addColorStop(1,'rgba(60,100,255,0)');path(xs,ys);x.lineTo(ww,H-24);x.lineTo(0,H-24);x.closePath();x.fillStyle=g;x.fill();
   path(xs,fb.map(f=>dbY(-30)-4.2*7/(1+Math.pow(12000/f,2.2))));x.strokeStyle='#fff';x.lineWidth=2.6;x.stroke();const fi2=fb.findIndex(q=>q>=12000);x.beginPath();x.arc(fx2(fb[fi2]),dbY(-30)-4.2*7/2,6.5,0,7);x.fillStyle='#fff';x.fill();x.strokeStyle='#2a5bff';x.lineWidth=2.5;x.stroke();
   x.fillStyle='rgba(160,180,240,.6)';x.font='10px Inter';[[100,'100'],[1000,'1k'],[10000,'10k']].forEach(([f,l])=>x.fillText(l,fx2(f)-8,H-8));x.font='600 10px Inter';x.fillStyle='#c9d5ff';x.fillText('SHINE · 12 kHz',4,24);x.restore()}
  if(id==='space'){const top=36,h=H-70,n=V.wmax.length;label('ECHO · 1/8 D',16,24);label('REVERB · HALL 1.8 s',W-150,24);
   [[0,1],[60,.4],[120,.22],[180,.12]].forEach(([dx,a],j)=>{x.save();x.globalAlpha=a;x.translate(dx,0);wave(0,top,W,h,j?.8:1,j?'rgba(70,110,255,.2)':'rgba(255,255,255,.18)',j?'rgba(110,145,255,.8)':'rgba(255,255,255,.75)');x.restore()});
   x.save();x.globalCompositeOperation='lighter';for(let i=0;i<n;i+=1){const tail=Math.pow(V.wrms[Math.max(0,i-30)],.8)*.5;x.fillStyle='rgba(90,120,255,.05)';x.fillRect(i*W/n,top+h/2-tail*h,W/n+1,2*tail*h)}x.restore();
   const pi=Math.floor(ph*n);x.fillStyle='rgba(255,255,255,.9)';x.fillRect(pi*W/n,10,1.5,H-20)}
  requestAnimationFrame(frame)}
 requestAnimationFrame(frame)};
})();
