(function(){
const NOTES=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
const SCALE=[11,1,2,4,6,7,9]; // B minor
const ROOT=11, D=2;
const css=`
.tn-wheel{position:absolute;left:18px;top:44px}
.tn-keys{position:absolute;left:482px;top:58px}
.tn-pitch{position:absolute;left:482px;top:268px;border-radius:18px;background:linear-gradient(180deg,rgba(2,8,40,.6),rgba(2,8,40,.38));border:1px solid rgba(255,255,255,.08)}
.tn-row{position:absolute;left:482px;right:26px;bottom:22px;height:104px;display:flex;gap:12px}
.tn-keyname{position:absolute;left:18px;top:476px;width:440px;text-align:center;font-size:11px;letter-spacing:.24em;color:#9fb2f0}`;
const ease=(c,t,r,dt)=>c+(t-c)*(1-Math.exp(-r*dt));
window.buildTune=function(el){
 const st=document.createElement('style');st.textContent=css;document.head.appendChild(st);
 el.innerHTML=`<div class="mdh">TUNE<span>SCALE · SPEED · HUMANIZE</span></div>
 <div class="mchips"><span class="mchip on">B MINOR ▾</span><span class="mchip on">AUTO KEY</span><span class="mchip">VIBRATO</span><span class="mchip on">FORMANT</span></div>
 <canvas class="tn-wheel" id="tw"></canvas><canvas class="tn-keys" id="tk"></canvas><canvas class="tn-pitch" id="tp"></canvas>
 <div class="tn-keyname">CLICK A NOTE TO TURN IT ON / OFF</div>
 <div class="tn-row">${[['SPEED','18 ms',.3],['HUMANIZE','35 %',.35],['AMOUNT','71 %',.71]].map(([n,v,x])=>`<div class="msk">${window.mDial(56,x)}<div><small>${n}</small><b>${v}</b></div></div>`).join('')}</div>`;
 const mk=(id,w,h)=>{const c=document.getElementById(id);c.width=w*D;c.height=h*D;c.style.width=w+'px';c.style.height=h+'px';const x=c.getContext('2d');return x};
 const WW=440,WH=430,KW=704,KH=192,PW=704,PH=110;
 const w=mk('tw',WW,WH),k=mk('tk',KW,KH),p=mk('tp',PW,PH);
 const V=window.VD,P0=V.pitch;const P=P0.map((m,i)=>{if(m==null)return null;const nb=P0.slice(Math.max(0,i-6),i+7).filter(v=>v!=null).sort((a,b)=>a-b);const md=nb[nb.length>>1];let v=m;while(v-md>6)v-=12;while(md-v>6)v+=12;return Math.abs(v-md)>2.5?md:v});
 const glow=new Array(12).fill(0), press=new Array(24).fill(0);
 let fill=0.71,shown=0,t0=null,last=0,curN=-1;
 // corrected pitch (snap to scale, 18 ms glide) for the strip
 const snap=m=>{if(m==null)return null;let best=null,bd=99;for(let o=-1;o<=1;o++)SCALE.forEach(s=>{const c=Math.round((m-s)/12)*12+s+o*12;const d=Math.abs(c-m);if(d<bd){bd=d;best=c}});return best};
 const corr=[];let g=null;P.forEach(m=>{const s=snap(m);if(s==null){g=null;corr.push(null);return}g=g==null?s:g+(s-g)*.6;corr.push(g)});
 function blade(x,cx,cy,i,r0,r1,sw){const a=(i*30-90-15+1.6)*Math.PI/180,b=(i*30-90+15-1.6)*Math.PI/180,s=sw*Math.PI/180;
  x.beginPath();x.arc(cx,cy,r0,a,b);
  x.bezierCurveTo(cx+Math.cos(b+s*.3)*(r0+(r1-r0)*.45),cy+Math.sin(b+s*.3)*(r0+(r1-r0)*.45),cx+Math.cos(b+s*.8)*(r0+(r1-r0)*.8),cy+Math.sin(b+s*.8)*(r0+(r1-r0)*.8),cx+Math.cos(b+s)*r1,cy+Math.sin(b+s)*r1);
  x.arc(cx,cy,r1,b+s,a+s,true);
  x.bezierCurveTo(cx+Math.cos(a+s*.8)*(r0+(r1-r0)*.8),cy+Math.sin(a+s*.8)*(r0+(r1-r0)*.8),cx+Math.cos(a+s*.3)*(r0+(r1-r0)*.45),cy+Math.sin(a+s*.3)*(r0+(r1-r0)*.45),cx+Math.cos(a)*r0,cy+Math.sin(a)*r0);
  x.closePath()}
 function drawWheel(t,dt){const x=w;x.setTransform(D,0,0,D,0,0);x.clearRect(0,0,WW,WH);const cx=WW/2,cy=WH/2,R=196,r1=176,r0=74,sw=16;
  // outer amount ring
  x.lineWidth=3;x.strokeStyle='rgba(255,255,255,.10)';x.beginPath();x.arc(cx,cy,R,0,7);x.stroke();
  shown=ease(shown,fill,3,dt);const a0=-Math.PI/2;const gr=x.createLinearGradient(cx-R,cy-R,cx+R,cy+R);gr.addColorStop(0,'#ffffff');gr.addColorStop(1,'#8fb0ff');
  x.strokeStyle=gr;x.lineCap='round';x.lineWidth=4;x.beginPath();x.arc(cx,cy,R,a0,a0+Math.PI*2*shown);x.stroke();
  const ea=a0+Math.PI*2*shown;x.fillStyle='#fff';x.beginPath();x.arc(cx+Math.cos(ea)*R,cy+Math.sin(ea)*R,6,0,7);x.fill();
  for(let i=0;i<60;i++){const aa=i/60*Math.PI*2-Math.PI/2;x.strokeStyle=i%5?'rgba(255,255,255,.10)':'rgba(255,255,255,.28)';x.lineWidth=1;x.beginPath();x.moveTo(cx+Math.cos(aa)*(R-9),cy+Math.sin(aa)*(R-9));x.lineTo(cx+Math.cos(aa)*(R-(i%5?13:16)),cy+Math.sin(aa)*(R-(i%5?13:16)));x.stroke()}
  // blades
  for(let i=0;i<12;i++){const on=SCALE.includes(i),root=i===ROOT,gl=glow[i];
   blade(x,cx,cy,i,r0+4,r1-6,sw);
   let f;if(root){f=x.createRadialGradient(cx,cy,r0,cx,cy,r1);f.addColorStop(0,'#e9eeff');f.addColorStop(1,'#ffffff')}
   else if(on){f=x.createRadialGradient(cx,cy,r0,cx,cy,r1);f.addColorStop(0,`rgba(${40+80*gl|0},${80+90*gl|0},255,1)`);f.addColorStop(1,`rgba(${70+110*gl|0},${110+100*gl|0},255,1)`)}
   else f='rgba(255,255,255,.045)';
   x.save();if(on&&gl>.02){x.shadowColor=`rgba(120,160,255,${.9*gl})`;x.shadowBlur=26*gl}x.fillStyle=f;x.fill();x.restore();
   x.strokeStyle=on?'rgba(255,255,255,.18)':'rgba(255,255,255,.07)';x.lineWidth=1;x.stroke();
   const am=(i*30-90+sw*.55)*Math.PI/180,lr=(r0+r1)/2+18;x.font=`600 ${root?19:17}px Inter`;x.textAlign='center';x.textBaseline='middle';
   x.fillStyle=root?'#0b1f7a':(on?'#fff':'rgba(160,175,220,.35)');x.fillText(NOTES[i],cx+Math.cos(am)*lr,cy+Math.sin(am)*lr)}
  // centre: liquid amount
  const cr=r0-6;x.save();x.beginPath();x.arc(cx,cy,cr,0,7);x.clip();x.fillStyle='#071450';x.fillRect(cx-cr,cy-cr,cr*2,cr*2);
  const lvl=cy+cr-2*cr*shown;for(let L=0;L<2;L++){x.beginPath();x.moveTo(cx-cr,cy+cr);for(let xx=-cr;xx<=cr;xx+=2){x.lineTo(cx+xx,lvl+Math.sin(xx*.06+t*(L?2.1:1.4)+L*2)*(L?3.5:2.5))}x.lineTo(cx+cr,cy+cr);x.closePath();
   const lg=x.createLinearGradient(0,lvl,0,cy+cr);lg.addColorStop(0,L?'rgba(110,150,255,.95)':'rgba(70,110,255,.6)');lg.addColorStop(1,L?'rgba(30,70,230,.95)':'rgba(30,60,200,.6)');x.fillStyle=lg;x.fill()}
  x.restore();x.lineWidth=2;x.strokeStyle='rgba(255,255,255,.35)';x.beginPath();x.arc(cx,cy,cr,0,7);x.stroke();
  x.fillStyle='#fff';x.textAlign='center';x.font='600 14px Inter';x.fillText('B Minor',cx,cy-10);x.font='300 22px Inter';x.fillText(Math.round(shown*100)+' %',cx,cy+14);x.textAlign='left';x.textBaseline='alphabetic'}
 function roundRect(x,a,b,c,d,r){x.beginPath();x.roundRect(a,b,c,d,r)}
 function drawKeys(dt){const x=k;x.setTransform(D,0,0,D,0,0);x.clearRect(0,0,KW,KH);const whites=[0,2,4,5,7,9,11],nW=14,kw=KW/nW,kh=KH-6;
  for(let o=0;o<2;o++)whites.forEach((n,i)=>{const idx=o*7+i,px=idx*kw+2,on=SCALE.includes(n),pr=press[o*12+n],dy=pr*3;
   x.fillStyle='rgba(0,0,30,.45)';roundRect(x,px+1,6+dy,kw-6,kh-4,10);x.fill();
   const g=x.createLinearGradient(0,dy,0,kh+dy);if(on){g.addColorStop(0,'#ffffff');g.addColorStop(.82,'#eef2ff');g.addColorStop(1,'#c3cffc')}else{g.addColorStop(0,'#2a3462');g.addColorStop(1,'#1b2350')}
   x.fillStyle=g;roundRect(x,px,dy,kw-6,kh-8,10);x.fill();
   if(pr>.01){x.fillStyle=`rgba(77,120,255,${.55*pr})`;roundRect(x,px,dy,kw-6,kh-8,10);x.fill()}
   x.fillStyle=on?'rgba(255,255,255,.9)':'rgba(255,255,255,.06)';roundRect(x,px+4,dy+2,kw-14,6,3);x.fill();
   if(n===ROOT){x.strokeStyle='#4d78ff';x.lineWidth=2.5;roundRect(x,px+1,dy+1,kw-8,kh-10,9);x.stroke()}
   x.textAlign='center';x.font='600 12px Inter';x.fillStyle=on?(pr>.3?'#fff':'#0b1f7a'):'rgba(160,175,220,.45)';x.fillText(NOTES[n],px+(kw-6)/2,kh-22+dy);
   if(on){x.fillStyle=pr>.3?'#fff':'#4d78ff';x.beginPath();x.arc(px+(kw-6)/2,kh-44+dy,3.2,0,7);x.fill()}});
  const blacks=[[1,0],[3,1],[6,3],[8,4],[10,5]];
  for(let o=0;o<2;o++)blacks.forEach(([n,i])=>{const px=(o*7+i+1)*kw-kw*.32,bw=kw*.6,bh=kh*.6,on=SCALE.includes(n),pr=press[o*12+n],dy=pr*3;
   x.fillStyle='rgba(0,0,20,.55)';roundRect(x,px+2,dy+4,bw,bh,8);x.fill();
   const g=x.createLinearGradient(0,dy,0,bh+dy);if(on){g.addColorStop(0,'#3a66ff');g.addColorStop(1,'#1636c9')}else{g.addColorStop(0,'#141a33');g.addColorStop(1,'#0a0e20')}
   x.fillStyle=g;roundRect(x,px,dy,bw,bh,8);x.fill();if(pr>.01){x.fillStyle=`rgba(255,255,255,${.35*pr})`;roundRect(x,px,dy,bw,bh,8);x.fill()}
   x.fillStyle=on?'rgba(255,255,255,.16)':'rgba(255,255,255,.05)';roundRect(x,px+3,dy+3,bw-6,bh*.3,6);x.fill();
   x.font='600 10px Inter';x.textAlign='center';x.fillStyle=on?'#fff':'rgba(160,175,220,.35)';x.fillText(NOTES[n],px+bw/2,bh-12+dy)});
  x.textAlign='left'}
 function drawPitch(t,pos){const x=p;x.setTransform(D,0,0,D,0,0);x.clearRect(0,0,PW,PH);const n=P.length,span=150,c=pos*n;
  const lo=Math.floor(Math.min(...P.filter(v=>v!=null)))-2,hi=Math.ceil(Math.max(...P.filter(v=>v!=null)))+2,Y=m=>PH-10-(m-lo)/(hi-lo)*(PH-20);
  for(let m=lo;m<=hi;m++){if(SCALE.includes(m%12)){x.fillStyle=m%12===ROOT?'rgba(255,255,255,.10)':'rgba(255,255,255,.04)';x.fillRect(0,Y(m)-2,PW,4);if([11,2,6].includes(m%12)){x.fillStyle='rgba(160,180,240,.6)';x.font='9px Inter';x.fillText(NOTES[m%12]+(Math.floor(m/12)-1),PW-28,Y(m)+3)}}}
  const X=i=>(i-(c-span*.75))/span*PW;
  const line=(arr,col,wd)=>{x.strokeStyle=col;x.lineWidth=wd;x.lineCap='round';x.lineJoin='round';x.beginPath();let pen=false;for(let i=Math.floor(c-span*.75);i<c+span*.25;i++){const v=arr[((i%n)+n)%n];if(v==null){pen=false;continue}const px=X(i),py=Y(v);if(!pen){x.moveTo(px,py);pen=true}else x.lineTo(px,py)}x.stroke()};
  line(P,'rgba(255,77,170,.75)',1.6);line(corr,'#ffffff',2.4);
  const cxp=X(c);x.fillStyle='rgba(255,255,255,.6)';x.fillRect(cxp,6,1.5,PH-12);
  x.font='600 10px Inter';x.fillStyle='rgba(255,77,170,.9)';x.fillText('SUNG',12,18);x.fillStyle='#fff';x.fillText('CORRECTED',52,18);
  return corr[Math.floor(c)%n]}
 function frame(now){if(t0==null){t0=now;last=now}const t=(now-t0)/1000,dt=Math.min(.05,(now-last)/1000);last=now;
  const pos=(t/6)%1;drawWheel(t,dt);const m=drawPitch(t,pos);
  const note=m==null?-1:Math.round(m);const pc=note<0?-1:((note%12)+12)%12;
  for(let i=0;i<12;i++)glow[i]=ease(glow[i],i===pc?1:0,i===pc?18:5,dt);
  for(let i=0;i<24;i++){const target=(note>=0&&(i===((note-48)%24+24)%24))?1:0;press[i]=ease(press[i],target,target?22:7,dt)}
  drawKeys(dt);
  const card=document.getElementById('vTune');if(card&&note>=0){const ct=Math.round((P[Math.floor(pos*P.length)]||note)-note)*0;}
  requestAnimationFrame(frame)}
 requestAnimationFrame(frame)};
})();
