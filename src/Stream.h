#pragma once
// included from Main.cpp

//==============================================================================
// Master → phones / tablets on the same Wi-Fi.
//  * Listen   : the master mix plays on the device (WebSocket + Web Audio, no app to install)
//  * Analyzer : the detailed master spectrum on the device (every frequency, exact Hz / note / dB on touch)
// A small web server inside Max Studio serves one page; the QR codes open it. Nothing leaves the network.

#include <csignal>
#if JUCE_MAC || JUCE_LINUX
 #include <sys/socket.h>
 #include <sys/time.h>
#endif
#include "qr/qrcodegen.hpp"
#include "qr/qrcodegen.cpp"
#include "Dash.h"

namespace StreamNet
{
    //==========================================================================
    // SHA-1 (only for the WebSocket handshake)
    inline std::array<uint8, 20> sha1 (const std::string& msg)
    {
        uint32 h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476, h4 = 0xC3D2E1F0;
        std::vector<uint8> m (msg.begin(), msg.end());
        uint64 bitLen = (uint64) m.size() * 8;
        m.push_back (0x80);
        while (m.size() % 64 != 56) m.push_back (0);
        for (int i = 7; i >= 0; --i) m.push_back ((uint8) (bitLen >> (i * 8)));
        auto rol = [] (uint32 x, int n) { return (x << n) | (x >> (32 - n)); };
        for (size_t chunk = 0; chunk < m.size(); chunk += 64)
        {
            uint32 w[80];
            for (int i = 0; i < 16; ++i)
                w[i] = (uint32) m[chunk + (size_t) i * 4] << 24 | (uint32) m[chunk + (size_t) i * 4 + 1] << 16
                     | (uint32) m[chunk + (size_t) i * 4 + 2] << 8 | (uint32) m[chunk + (size_t) i * 4 + 3];
            for (int i = 16; i < 80; ++i) w[i] = rol (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            uint32 a = h0, b = h1, c = h2, d = h3, e = h4;
            for (int i = 0; i < 80; ++i)
            {
                uint32 f, k;
                if (i < 20)      { f = (b & c) | (~b & d);            k = 0x5A827999; }
                else if (i < 40) { f = b ^ c ^ d;                     k = 0x6ED9EBA1; }
                else if (i < 60) { f = (b & c) | (b & d) | (c & d);   k = 0x8F1BBCDC; }
                else             { f = b ^ c ^ d;                     k = 0xCA62C1D6; }
                auto t = rol (a, 5) + f + e + k + w[i];
                e = d; d = c; c = rol (b, 30); b = a; a = t;
            }
            h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
        }
        std::array<uint8, 20> out;
        uint32 hs[] = { h0, h1, h2, h3, h4 };
        for (int i = 0; i < 5; ++i) for (int j = 0; j < 4; ++j) out[(size_t) (i * 4 + j)] = (uint8) (hs[i] >> (24 - j * 8));
        return out;
    }

    inline String wsAccept (const String& key)
    {
        auto h = sha1 ((key.trim() + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").toStdString());
        return Base64::toBase64 (h.data(), h.size());
    }

    // the address other devices reach this Mac on (Wi-Fi / Ethernet, private range)
    inline String localAddress()
    {
        String best;
        for (auto& a : IPAddress::getAllAddresses (false))
        {
            auto s = a.toString();
            if (s.startsWith ("127.") || s.startsWith ("169.254.")) continue;
            if (s.startsWith ("192.168.") || s.startsWith ("10.") || s.startsWith ("172.")) return s;
            if (best.isEmpty()) best = s;
        }
        return best.isNotEmpty() ? best : String ("127.0.0.1");
    }

    //==========================================================================
    // the page the phone opens
    inline const char* page()
    {
        return R"HTML(<!doctype html>
<html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<meta name="apple-mobile-web-app-capable" content="yes">
<title>Max Studio</title>
<style>
:root{--bg:#0f1013;--card:#17191e;--line:#262a33;--text:#eceef3;--dim:#7d8292}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;background:var(--bg);color:var(--text);font:15px -apple-system,BlinkMacSystemFont,"SF Pro Text","Helvetica Neue",sans-serif}
header{position:sticky;top:0;z-index:5;background:var(--bg);display:flex;align-items:center;gap:10px;padding:12px 14px 8px}
header b{font-size:15px;letter-spacing:.4px}
.tabs{margin-left:auto;display:flex;background:var(--card);border:1px solid var(--line);border-radius:10px;padding:3px}
.tabs button{background:none;border:0;color:var(--dim);font:inherit;font-size:13px;padding:6px 12px;border-radius:7px}
.tabs button.on{background:#2b2f39;color:var(--text)}
#listen{display:flex;flex-direction:column;align-items:center;justify-content:center;gap:18px;padding:40px 20px;text-align:center;min-height:80vh}
#play{width:150px;height:150px;border-radius:50%;border:1px solid var(--line);background:radial-gradient(circle at 50% 35%,#2b2f39,#17191e);color:var(--text);font:600 17px inherit}
#play.on{box-shadow:0 0 0 6px rgba(111,168,255,.12),0 0 40px rgba(111,168,255,.25)}
.meter{width:240px;height:8px;border-radius:4px;background:var(--card);overflow:hidden;border:1px solid var(--line)}
.meter i{display:block;height:100%;width:0;background:linear-gradient(90deg,#4cd964,#ffd166 75%,#ff5a5f)}
.small{color:var(--dim);font-size:13px}
input[type=range]{width:240px}
#spec{padding:0 10px 16px;display:grid;gap:10px;grid-template-columns:1fr}
@media (min-width:900px){#spec{grid-template-columns:30% 1fr 30%;grid-template-areas:"loud spec lev" "radar sgram field"}
 .a-loud{grid-area:loud}.a-radar{grid-area:radar}.a-spec{grid-area:spec}.a-sgram{grid-area:sgram}.a-lev{grid-area:lev}.a-field{grid-area:field}}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:10px 12px;position:relative}
.card h3{margin:0 0 6px;font-size:10.5px;letter-spacing:.6px;color:var(--dim);font-weight:700;text-transform:uppercase;display:flex;gap:8px;align-items:center}
.card h3 select,.card h3 button{margin-left:auto;background:#23262e;color:var(--text);border:1px solid var(--line);border-radius:7px;font:12px inherit;padding:4px 8px}
.nums{display:grid;grid-template-columns:repeat(3,1fr);gap:4px}
.nums2{display:grid;grid-template-columns:repeat(4,1fr);gap:4px;margin-top:10px}
.n small{display:block;font-size:9.5px;color:var(--dim);font-weight:700;letter-spacing:.4px}
.n b{display:block;font-size:28px;font-variant-numeric:tabular-nums}
.nums2 .n b{font-size:17px}
canvas{width:100%;display:block;touch-action:none}
.bar{display:flex;gap:6px;flex-wrap:wrap;align-items:center;margin-top:6px}
.bar button{background:#23262e;border:1px solid var(--line);color:var(--dim);font:inherit;font-size:12px;padding:6px 10px;border-radius:8px}
.bar button.on{color:var(--text);border-color:#4b5262}
#read{margin-left:auto;font-variant-numeric:tabular-nums;font-size:13px}
#state{font-size:12px;color:var(--dim)}
.views{display:flex;gap:4px;overflow-x:auto;padding:0 10px 8px;scrollbar-width:none}
.views button{flex:0 0 auto;background:var(--card);border:1px solid var(--line);color:var(--dim);font:inherit;font-size:12.5px;padding:6px 11px;border-radius:9px}
.views button.on{color:var(--text);border-color:#4b5262;background:#23262e}
#fs{background:var(--card);border:1px solid var(--line);color:var(--text);border-radius:9px;font-size:15px;padding:4px 9px}
#spec.solo{grid-template-columns:1fr!important;grid-template-areas:none!important}
#spec.solo .card{grid-area:auto!important}
#spec.solo canvas.main{height:calc(100vh - 210px)!important}
body.focus header,body.focus .views{display:none!important}
body.focus #spec.solo canvas.main{height:calc(100vh - 120px)!important}
#exitF{display:none;position:fixed;right:10px;top:10px;z-index:9;background:rgba(23,25,30,.85);border:1px solid var(--line);color:var(--text);border-radius:9px;padding:6px 10px;font-size:13px}
body.focus #exitF{display:block}
.lights{display:flex;gap:6px;margin:4px 0 8px}
.lights span{font-size:10px;font-weight:700;letter-spacing:.4px;padding:4px 8px;border-radius:6px;background:#1f2229;color:var(--dim)}
.lights span.on{background:#ff5a5f;color:#fff}
.ctl{display:flex;gap:6px;flex-wrap:wrap;margin-top:8px}
.ctl button,.ctl select{background:#23262e;border:1px solid var(--line);color:var(--text);font:12px inherit;padding:6px 10px;border-radius:8px}
.ctl button.on{border-color:#4b5262;background:#2b2f39}
.hm{margin-top:8px}.hm small{display:flex;justify-content:space-between;font-size:9.5px;color:var(--dim);font-weight:700;letter-spacing:.4px}
.hm div{height:8px;border-radius:4px;background:#101115;position:relative;margin-top:3px}
.hm i{position:absolute;top:0;bottom:0;border-radius:4px}
.hm div:after{content:"";position:absolute;top:-2px;bottom:-2px;width:1px;background:rgba(255,255,255,.5)}
#hmC div:after{left:50%}#hmD div:after{left:80%}
</style></head><body>
<header><b>MAX STUDIO</b><span id="state">connecting…</span>
<div class="tabs"><button id="tL">Listen</button><button id="tS">Analyzer</button></div><button id="fs" title="Full screen">&#x2922;</button></header>
<div class="views" id="views"></div><button id="exitF">Exit full screen</button>
<div id="listen">
 <button id="play">Tap to listen</button>
 <div class="meter"><i id="lv"></i></div>
 <div class="small" id="lat">The master of Max Studio plays here.</div>
 <input id="vol" type="range" min="0" max="1" step="0.01" value="1">
 <div class="small">Volume on this device</div>
</div>
<div id="spec">
 <div class="card a-loud" data-v="loud"><h3>Loudness <span id="tm" style="font-weight:400;letter-spacing:0"></span><select id="pre"></select></h3>
  <div class="lights"><span id="lT">TRUE PEAK OVER</span><span id="lL">LOUDNESS OVER</span><span id="lP" style="margin-left:auto">MEASURING</span></div>
  <div class="nums"><div class="n"><small>MOMENTARY</small><b id="vM">-</b></div><div class="n"><small>SHORT-TERM</small><b id="vS">-</b></div><div class="n"><small>INTEGRATED</small><b id="vI">-</b></div></div>
  <div class="nums2"><div class="n"><small>LRA LU</small><b id="vL">-</b></div><div class="n"><small>TRUE PEAK</small><b id="vT">-</b></div><div class="n"><small>PLR dB</small><b id="vP">-</b></div><div class="n"><small>M MAX</small><b id="vX">-</b></div></div>
  <div class="nums2"><div class="n"><small>S MAX</small><b id="vSx">-</b></div><div class="n"><small>TP L</small><b id="vTl">-</b></div><div class="n"><small>TP R</small><b id="vTr">-</b></div><div class="n"><small>DOWNMIX LU</small><b id="vD">-</b></div></div>
  <div class="hm" id="hmC"><small><span>PHASE CORRELATION</span><span id="tC">0.00</span></small><div><i id="iC"></i></div></div>
  <div class="hm" id="hmD"><small><span>MONO DOWNMIX</span><span id="tD">0.0 LU</span></small><div><i id="iD"></i></div></div>
  <div class="ctl"><button id="bRun">Pause</button><button id="bRes">Reset</button><button id="bFol">Follow play</button></div>
  <canvas id="cHist" class="main" style="height:90px;margin-top:10px"></canvas></div>
 <div class="card a-radar" data-v="radar"><h3>Loudness radar · 4 min</h3><canvas id="cRadar" class="main" style="height:300px"></canvas></div>
 <div class="card a-spec" data-v="spec"><h3>Spectrum <button id="bMode">FFT curve</button></h3><canvas id="cv" class="main" style="height:300px"></canvas>
  <div class="bar"><button id="bHold" class="on">Hold</button><button id="bSm">Smooth 1/12</button><button id="bFr">Freeze</button><span id="read">touch the curve</span></div></div>
 <div class="card a-sgram" data-v="sgram"><h3>Spectrogram</h3><canvas id="cSg" class="main" style="height:200px"></canvas></div>
 <div class="card a-lev" data-v="lev"><h3>Levels L / R</h3><canvas id="cLev" class="main" style="height:260px"></canvas></div>
 <div class="card a-field" data-v="field"><h3>Sound field</h3><canvas id="cField" class="main" style="height:280px"></canvas></div>
</div>
<script>
const q=new URLSearchParams(location.search);let mode=q.get('m')==='listen'?'listen':'spec';
const $=id=>document.getElementById(id);
let info={rate:48000,points:1024,fmin:20,fmax:20000},db=null,hold=null,peaks=[],dash=null,hist=[],histN=0,frozen=false,showHold=true,smoothIdx=1,rta=false;
let target=-14,presetsFilled=false;
const send=c=>{if(ws&&ws.readyState===1)ws.send(c);};
$('pre').onchange=e=>send('preset:'+e.target.value);
$('bRun').onclick=()=>send('toggle');$('bRes').onclick=()=>send('reset');$('bFol').onclick=()=>send(dash&&dash.fo?'follow:0':'follow:1');
// which analyzer: all of them, or one big
const VIEWS=[['all','All'],['loud','Loudness'],['radar','Radar'],['spec','Spectrum'],['sgram','Spectrogram'],['lev','Levels'],['field','Sound field']];
let view=localStorage.getItem('view')||'all';
VIEWS.forEach(([k,n])=>{const b=document.createElement('button');b.textContent=n;b.dataset.k=k;b.onclick=()=>setView(k);$('views').appendChild(b);});
function setView(k){view=k;localStorage.setItem('view',k);document.querySelectorAll('#views button').forEach(b=>b.className=b.dataset.k===k?'on':'');
 document.querySelectorAll('#spec .card').forEach(c=>c.style.display=(k==='all'||c.dataset.v===k)?'':'none');$('spec').classList.toggle('solo',k!=='all');}
// full screen (the browser's, and a focus mode that hides everything but the analyzer)
function fullOn(){const d=document.documentElement;(d.requestFullscreen||d.webkitRequestFullscreen||function(){}).call(d);document.body.classList.add('focus');}
function fullOff(){if(document.fullscreenElement||document.webkitFullscreenElement)(document.exitFullscreen||document.webkitExitFullscreen).call(document);document.body.classList.remove('focus');}
$('fs').onclick=()=>document.body.classList.contains('focus')?fullOff():fullOn();$('exitF').onclick=fullOff;
document.addEventListener('fullscreenchange',()=>{if(!document.fullscreenElement)document.body.classList.remove('focus');});
const smooths=[0,1/12,1/6,1/3],smoothNames=['Smooth off','Smooth 1/12','Smooth 1/6','Smooth 1/3'];
let ws,ctx,node,ring,rW=0,playing=false,gain,levelPeak=0,pos=0;
function newRing(){const N=info.rate*4;ring=[new Float32Array(N),new Float32Array(N)];rW=0;pos=0;}
function fillPresets(){if(presetsFilled||!info.presets)return;presetsFilled=true;info.presets.forEach((p,i)=>{const o=document.createElement('option');o.value=i;o.textContent=p.n;$('pre').appendChild(o);});}
function setMode(m){mode=m;$('listen').style.display=m==='listen'?'flex':'none';$('spec').style.display=m==='spec'?'grid':'none';$('views').style.display=m==='spec'?'flex':'none';
 $('tL').className=m==='listen'?'on':'';$('tS').className=m==='spec'?'on':'';history.replaceState(null,'','?m='+m);connect();}
$('tL').onclick=()=>setMode('listen');$('tS').onclick=()=>setMode('spec');
function connect(){ if(ws){ws.onclose=null;ws.close();}
 ws=new WebSocket('ws://'+location.host+'/ws?'+(mode==='listen'?'audio=1&spec=0':'audio=0&spec=1'));ws.binaryType='arraybuffer';
 ws.onopen=()=>$('state').textContent='connected';
 ws.onclose=()=>{$('state').textContent='reconnecting…';setTimeout(connect,1500);};
 ws.onmessage=e=>{ if(typeof e.data==='string'){const o=JSON.parse(e.data);if(o.t==='d'){if(!frozen){dash=o;if(o.h){hist=o.h;histN=o.hn||0;}}}else{const nr=ring&&info.rate!==o.rate;info=o;fillPresets();if(nr)newRing();}return;}
  const t=new Uint16Array(e.data,0,1)[0];
  if(t===2&&!frozen){const n=info.points,a=new Int16Array(e.data,2,n*2);db=new Float32Array(n);hold=new Float32Array(n);
   for(let i=0;i<n;i++){db[i]=a[i]/100;hold[i]=a[n+i]/100;}
   const dv=new DataView(e.data,2+n*4);peaks=[];for(let k=0;k<3;k++){const hz=dv.getFloat32(k*8,true),d=dv.getFloat32(k*8+4,true);if(hz>0)peaks.push([hz,d]);}
   sgColumn();}
  if(t===1&&playing){const a=new Int16Array(e.data,2);for(let i=0;i<a.length;i+=2){ring[0][rW]=a[i]/32768;ring[1][rW]=a[i+1]/32768;rW=(rW+1)%ring[0].length;}}
 };}
// ---- listen
$('play').onclick=()=>{ if(playing){playing=false;ctx&&ctx.suspend();$('play').textContent='Tap to listen';$('play').className='';return;}
 if(!ctx){ctx=new (window.AudioContext||window.webkitAudioContext)();gain=ctx.createGain();gain.connect(ctx.destination);
  node=ctx.createScriptProcessor(2048,0,2);node.connect(gain);
  newRing();
  node.onaudioprocess=ev=>{const L=ev.outputBuffer.getChannelData(0),R=ev.outputBuffer.getChannelData(1),N=ring[0].length;
   const step=info.rate/ctx.sampleRate;let avail=(rW-Math.floor(pos)+N)%N;const target=info.rate*0.25;
   if(avail>info.rate*1.0){pos=(rW-target+N)%N;avail=target;}
   let pk=0;for(let i=0;i<L.length;i++){ if(avail<4){L[i]=R[i]=0;continue;}
    const i0=Math.floor(pos),f=pos-i0,i1=(i0+1)%N;L[i]=ring[0][i0]*(1-f)+ring[0][i1]*f;R[i]=ring[1][i0]*(1-f)+ring[1][i1]*f;
    pk=Math.max(pk,Math.abs(L[i]),Math.abs(R[i]));pos=(pos+step)%N;avail-=step;}
   levelPeak=Math.max(pk,levelPeak*0.9);$('lat').textContent='Delay about '+Math.round(avail/info.rate*1000+(ctx.baseLatency||0)*1000)+' ms';};}
 ctx.resume();playing=true;rW=0;$('play').textContent='Listening';$('play').className='on';};
$('vol').oninput=e=>{if(gain)gain.gain.value=e.target.value;};
setInterval(()=>{$('lv').style.width=Math.min(100,levelPeak*100)+'%';},50);
// ---- helpers
function fit(c){const r=c.getBoundingClientRect(),d=window.devicePixelRatio||1;if(c.width!==Math.round(r.width*d)||c.height!==Math.round(r.height*d)){c.width=Math.round(r.width*d);c.height=Math.round(r.height*d);}const g=c.getContext('2d');g.setTransform(d,0,0,d,0,0);return [g,r.width,r.height];}
const names=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
function note(f){const m=69+12*Math.log2(f/440),n=Math.round(m),c=Math.round((m-n)*100);return names[(n%12+12)%12]+(Math.floor(n/12)-1)+(c?(c>0?' +':' ')+c+'c':'');}
function fmtHz(f){return f>=1000?(f/1000).toFixed(f>=10000?2:3)+' kHz':f.toFixed(1)+' Hz';}
const fmt=v=>v>-99?v.toFixed(1):'-inf';
function lcol(v){const d=v-target;return d<-6?'#5b8cff':d<1?'#48c25a':d<3?'#ff7a1a':'#ff5a5f';}
function smooth(a){const o=smooths[smoothIdx];if(!o||!a)return a;const n=a.length,w=Math.max(1,Math.round(o*(n-1)/Math.log2(info.fmax/info.fmin)/2));
 const out=new Float32Array(n);for(let i=0;i<n;i++){let s=0,c=0;for(let k=i-w;k<=i+w;k++){if(k<0||k>=n)continue;s+=Math.pow(10,a[k]/10);c++;}out[i]=10*Math.log10(s/c);}return out;}
// ---- controls
const cv=$('cv');let touchX=null;
$('bHold').onclick=e=>{showHold=!showHold;e.target.className=showHold?'on':'';};
$('bSm').onclick=e=>{smoothIdx=(smoothIdx+1)%4;e.target.textContent=smoothNames[smoothIdx];};
$('bFr').onclick=e=>{frozen=!frozen;e.target.className=frozen?'on':'';};
$('bMode').onclick=e=>{rta=!rta;e.target.textContent=rta?'1/3 octave':'FFT curve';};
const px=e=>{const r=cv.getBoundingClientRect();return (e.touches?e.touches[0].clientX:e.clientX)-r.left;};
cv.addEventListener('pointerdown',e=>{touchX=px(e);});cv.addEventListener('pointermove',e=>{if(e.pointerType==='mouse'||e.buttons)touchX=px(e);});
cv.addEventListener('pointerleave',()=>{touchX=null;});
// ---- loudness numbers + history
function drawLoud(){ if(!dash)return; const set=(id,v,c)=>{const el=$(id);el.textContent=v;el.style.color=c||'#eceef3';};
 if(info.presets&&info.presets[dash.pre]){target=info.presets[dash.pre].t;if($('pre').value!==String(dash.pre))$('pre').value=String(dash.pre);}
 const pr=info.presets?info.presets[dash.pre]:{tp:-1,ms:-99};
 $('lT').className=dash.oT?'on':'';$('lL').className=dash.oL?'on':'';$('lP').textContent=dash.pz?'PAUSED':'MEASURING';
 $('bRun').textContent=dash.pz?'Start':'Pause';$('bFol').className=dash.fo?'on':'';
 $('tm').textContent=Math.floor(dash.secs/60)+':'+String(Math.floor(dash.secs%60)).padStart(2,'0');
 set('vSx',fmt(dash.sMax),pr.ms>-90&&dash.sMax>pr.ms?'#ff5a5f':null);set('vTl',fmt(dash.tp[0]),dash.tp[0]>pr.tp?'#ff5a5f':null);set('vTr',fmt(dash.tp[1]),dash.tp[1]>pr.tp?'#ff5a5f':null);
 set('vD',dash.dm.toFixed(1),dash.dm<-6?'#ff5a5f':dash.dm<-3?'#ffd166':null);
 const bar=(id,v,lo,hi,mid,col)=>{const el=$(id),a=(mid-lo)/(hi-lo)*100,b=(Math.max(lo,Math.min(hi,v))-lo)/(hi-lo)*100;el.style.left=Math.min(a,b)+'%';el.style.width=Math.max(1,Math.abs(b-a))+'%';el.style.background=col;};
 bar('iC',dash.corr,-1,1,0,dash.corr<0?'#ff5a5f':'#3ddc84');$('tC').textContent=dash.corr.toFixed(2);
 bar('iD',dash.dm,-12,3,0,dash.dm<-6?'#ff5a5f':dash.dm<-3?'#ffd166':'#3ddc84');$('tD').textContent=dash.dm.toFixed(1)+' LU';
 set('vM',fmt(dash.M),lcol(dash.M));set('vS',fmt(dash.S),lcol(dash.S));set('vI',fmt(dash.I),lcol(dash.I));
 set('vL',fmt(dash.LRA));set('vT',fmt(dash.TP),dash.oT?'#ff5a5f':null);set('vP',dash.TP>-99&&dash.I>-99?(dash.TP-dash.I).toFixed(1):'-');set('vX',fmt(dash.mMax));
 const [g,W,H]=fit($('cHist'));g.clearRect(0,0,W,H);g.fillStyle='#101115';g.fillRect(0,0,W,H);const lo=target-24,hi=target+6,y=v=>H-H*Math.min(1,Math.max(0,(v-lo)/(hi-lo)));
 g.fillStyle='rgba(255,255,255,.35)';g.fillRect(0,y(target),W,1);g.fillStyle='#7d8292';g.font='10px -apple-system';g.fillText('last 60 s',6,12);
 const n=hist.length,from=Math.max(0,n-600);let pen=false;g.beginPath();for(let i=from;i<n;i++){if(hist[i]<-99){pen=false;continue;}const x=W-W*(n-1-i)/600,yy=y(hist[i]);pen?g.lineTo(x,yy):g.moveTo(x,yy);pen=true;}g.strokeStyle=lcol(dash.S);g.lineWidth=1.6;g.stroke();}
function drawRadar(){ const [g,W,H]=fit($('cRadar'));g.clearRect(0,0,W,H);const sz=Math.min(W,H),cx=W/2,cy=H/2,R=sz/2-4,inner=R*.18,outer=R*.88,lo=target-24,hi=target+6;
 const rad=v=>inner+(outer-inner)*Math.min(1,Math.max(0,(v-lo)/(hi-lo)));
 for(let d=-24;d<=6;d+=6){g.strokeStyle=d===0?'rgba(255,255,255,.25)':'rgba(255,255,255,.07)';g.beginPath();g.arc(cx,cy,rad(target+d),0,7);g.stroke();}
 const per=2400,n=hist.length,start=Math.max(0,n-per),gone=Math.max(0,histN-n);
 for(let i=start;i<n;i++){const v=hist[i];if(v<-99)continue;const a0=2*Math.PI*((gone+i)%per)/per-Math.PI/2,a1=a0+2*Math.PI/per*1.6;g.beginPath();g.arc(cx,cy,rad(v),a0,a1);g.arc(cx,cy,inner,a1,a0,true);g.closePath();g.fillStyle=lcol(v);g.globalAlpha=.85;g.fill();g.globalAlpha=1;}
 const now=2*Math.PI*((gone+n)%per)/per-Math.PI/2;g.strokeStyle='rgba(255,255,255,.5)';g.beginPath();g.moveTo(cx,cy);g.lineTo(cx+R*.9*Math.cos(now),cy+R*.9*Math.sin(now));g.stroke();
 if(dash&&dash.M>-99){g.strokeStyle=lcol(dash.M);g.lineWidth=4;g.lineCap='round';g.beginPath();g.arc(cx,cy,R-2,-Math.PI/2,-Math.PI/2+2*Math.PI*Math.min(1,Math.max(0,(dash.M-lo)/(hi-lo))));g.stroke();g.lineWidth=1;}
 g.fillStyle='#fff';g.textAlign='center';g.textBaseline='middle';g.font='700 '+Math.round(sz*.11)+'px -apple-system';g.fillText(dash?fmt(dash.I):'-',cx,cy-sz*.03);
 g.fillStyle='#7d8292';g.font='700 10px -apple-system';g.fillText('I  LUFS',cx,cy+sz*.07);}
function drawLev(){ if(!dash)return; const [g,W,H]=fit($('cLev'));g.clearRect(0,0,W,H);const B=H-92,y=d=>B-B*Math.min(1,Math.max(0,(d+60)/60));
 g.font='10px -apple-system';g.textAlign='right';g.textBaseline='middle';for(let d=0;d>=-60;d-=6){g.fillStyle='#7d8292';g.fillText(d,22,y(d));g.fillStyle='rgba(255,255,255,.05)';g.fillRect(26,y(d),W-26,1);}
 const bw=(W-26)/2;for(let c=0;c<2;c++){const x=26+c*bw+4,w=bw-8;g.fillStyle='#101115';g.fillRect(x,0,w,B);const gr=g.createLinearGradient(0,y(0),0,y(-60));gr.addColorStop(0,'#ff5a5f');gr.addColorStop(.1,'#ffd166');gr.addColorStop(.25,'#3ddc84');gr.addColorStop(1,'#3ddc84');g.fillStyle=gr;
  g.fillRect(x+w*.3,y(dash.pk[c]),w*.4,B-y(dash.pk[c]));g.globalAlpha=.85;g.fillRect(x,y(dash.rms[c]),w,B-y(dash.rms[c]));g.globalAlpha=1;g.fillStyle='#fff';g.fillRect(x,y(dash.hold[c])-1,w,2);
  g.fillStyle='#7d8292';g.textAlign='center';g.fillText(c?'R':'L',x+w/2,B+10);}
 const row=(i,a,b)=>{g.textAlign='left';g.fillStyle='#7d8292';g.font='700 10px -apple-system';g.fillText(a,0,B+30+i*16);g.textAlign='right';g.fillStyle='#fff';g.font='700 12px -apple-system';g.fillText(b,W,B+30+i*16);};
 row(0,'PEAK HOLD',fmt(dash.hold[0])+'  /  '+fmt(dash.hold[1])+' dB');row(1,'RMS',fmt(dash.rms[0])+'  /  '+fmt(dash.rms[1])+' dB');
 row(2,'BALANCE',(Math.abs(dash.bal)<.05?'C':(dash.bal>0?'R ':'L ')+Math.abs(dash.bal).toFixed(1))+' dB    width '+Math.round(dash.w*100)+' %');row(3,'CORRELATION',dash.corr.toFixed(2));
 const cb=B+84;g.fillStyle='#101115';g.fillRect(0,cb,W,6);const x=W/2+W/2*Math.max(-1,Math.min(1,dash.corr));g.fillStyle=dash.corr<0?'#ff5a5f':'#3ddc84';g.fillRect(Math.min(x,W/2),cb,Math.abs(x-W/2),6);g.fillStyle='rgba(255,255,255,.5)';g.fillRect(W/2,cb-2,1,10);}
function drawField(){ if(!dash)return; const [g,W,H]=fit($('cField'));g.clearRect(0,0,W,H);const sz=Math.min(W,H),cx=W/2,cy=H/2;
 g.strokeStyle='rgba(255,255,255,.07)';g.beginPath();g.arc(cx,cy,sz/2-2,0,7);g.stroke();g.beginPath();g.moveTo(cx,cy-sz/2);g.lineTo(cx,cy+sz/2);g.moveTo(cx-sz/2,cy);g.lineTo(cx+sz/2,cy);
 g.moveTo(cx-sz*.35,cy-sz*.35);g.lineTo(cx+sz*.35,cy+sz*.35);g.moveTo(cx+sz*.35,cy-sz*.35);g.lineTo(cx-sz*.35,cy+sz*.35);g.stroke();
 g.fillStyle='#7d8292';g.font='700 10px -apple-system';g.textAlign='center';g.fillText('M',cx,cy-sz/2+10);g.fillText('L',cx-sz*.33,cy-sz*.37);g.fillText('R',cx+sz*.33,cy-sz*.37);
 const n=dash.sx.length;for(let i=0;i<n;i++){g.fillStyle='rgba(134,220,198,'+(.15+.85*i/n)+')';g.fillRect(cx+dash.sx[i]/1000*sz*.45-1.2,cy-dash.sy[i]/1000*sz*.45-1.2,2.4,2.4);}}
// ---- spectrogram (one column per spectrum frame)
const sg=document.createElement('canvas');sg.width=600;sg.height=256;const sgx=sg.getContext('2d');sgx.fillStyle='#101115';sgx.fillRect(0,0,600,256);
function sgColumn(){ if(!db)return; sgx.drawImage(sg,-1,0);const img=sgx.createImageData(1,256);
 const stops=[[16,17,21],[35,64,142],[45,183,160],[255,209,102],[255,255,255]];
 for(let y=0;y<256;y++){const i=Math.round((255-y)/255*(info.points-1));const v=Math.min(1,Math.max(0,(db[i]+96)/90))*4,k=Math.min(3,Math.floor(v)),f=v-k;
  for(let c=0;c<3;c++)img.data[y*4+c]=stops[k][c]*(1-f)+stops[k+1][c]*f;img.data[y*4+3]=255;}sgx.putImageData(img,599,0);}
function drawSg(){const [g,W,H]=fit($('cSg'));g.imageSmoothingEnabled=true;g.drawImage(sg,0,0,W,H);}
// ---- spectrum
function drawSpec(){const [g,W,H]=fit(cv),top=-6,bot=-96,padL=34,padB=20;g.clearRect(0,0,W,H);
 const X=f=>padL+(W-padL-6)*Math.log(f/info.fmin)/Math.log(info.fmax/info.fmin),Y=d=>6+(H-padB-6)*(top-d)/(top-bot);
 g.font='10px -apple-system';g.textBaseline='middle';
 for(let d=-6;d>=bot;d-=6){g.fillStyle=d%12===0?'rgba(255,255,255,.08)':'rgba(255,255,255,.04)';g.fillRect(padL,Y(d),W-padL,1);if(d%12===0){g.fillStyle='#6b7080';g.textAlign='right';g.fillText(d,padL-6,Y(d));}}
 const majors=[20,50,100,200,500,1000,2000,5000,10000,20000];g.textAlign='center';
 for(let dec=10;dec<=10000;dec*=10)for(let k=1;k<10;k++){const f=dec*k;if(f<info.fmin||f>info.fmax)continue;const x=X(f),maj=majors.includes(f);g.fillStyle=maj?'rgba(255,255,255,.10)':'rgba(255,255,255,.035)';g.fillRect(x,6,1,H-padB-6);if(maj){g.fillStyle='#8d91a0';g.fillText(f>=1000?(f/1000)+'k':f,x,H-padB/2);}}
 if(!db)return;const n=info.points,fAt=i=>info.fmin*Math.pow(info.fmax/info.fmin,i/(n-1));
 if(rta){for(let b=0;b<31;b++){const fc=20*Math.pow(2,b/3),i0=Math.round((n-1)*Math.log(fc/Math.pow(2,1/6)/info.fmin)/Math.log(info.fmax/info.fmin)),i1=Math.round((n-1)*Math.log(fc*Math.pow(2,1/6)/info.fmin)/Math.log(info.fmax/info.fmin));
   let e=0,c=0;for(let i=Math.max(0,i0);i<=Math.min(n-1,i1);i++){e+=Math.pow(10,db[i]/10);c++;}const v=c?10*Math.log10(e/c):-120,bw=(W-padL-6)/31,x=padL+b*bw;
   const gr=g.createLinearGradient(0,Y(bot),0,Y(top));gr.addColorStop(0,'#86dcc6');gr.addColorStop(.5,'#86b4f2');gr.addColorStop(1,'#eea3c4');g.fillStyle=gr;g.fillRect(x+1.5,Y(Math.max(bot,v)),bw-3,Y(bot)-Y(Math.max(bot,v)));}return;}
 const s=smooth(db),h=smooth(hold);
 const gr=g.createLinearGradient(0,Y(top),0,Y(bot));gr.addColorStop(0,'rgba(238,163,196,.55)');gr.addColorStop(.45,'rgba(134,180,242,.40)');gr.addColorStop(1,'rgba(134,220,198,.08)');
 g.beginPath();g.moveTo(X(fAt(0)),Y(bot));for(let i=0;i<n;i++)g.lineTo(X(fAt(i)),Y(Math.max(bot,s[i])));g.lineTo(X(fAt(n-1)),Y(bot));g.closePath();g.fillStyle=gr;g.fill();
 g.beginPath();for(let i=0;i<n;i++){const x=X(fAt(i)),y=Y(Math.max(bot,s[i]));i?g.lineTo(x,y):g.moveTo(x,y);}g.strokeStyle='#cfe0ff';g.lineWidth=1.4;g.stroke();
 if(showHold&&h){g.beginPath();for(let i=0;i<n;i++){const x=X(fAt(i)),y=Y(Math.max(bot,h[i]));i?g.lineTo(x,y):g.moveTo(x,y);}g.strokeStyle='rgba(244,230,193,.55)';g.lineWidth=1;g.stroke();}
 g.textAlign='center';for(const [hz,d] of peaks){if(d<bot+20)continue;const i=Math.round((n-1)*Math.log(hz/info.fmin)/Math.log(info.fmax/info.fmin));if(i<0||i>=n)continue;
  const x=X(hz),y=Y(Math.max(bot,s[i]));g.fillStyle='#fff';g.beginPath();g.arc(x,y,2.5,0,7);g.fill();
  g.fillStyle='rgba(18,19,22,.85)';const t=fmtHz(hz)+' · '+note(hz)+' · '+d.toFixed(1)+' dB';const tw=g.measureText(t).width+10;g.fillRect(x-tw/2,y-22,tw,15);g.fillStyle='#eceef3';g.fillText(t,x,y-14.5);}
 if(touchX!==null){const f=info.fmin*Math.pow(info.fmax/info.fmin,(touchX-padL)/(W-padL-6));if(f>=info.fmin&&f<=info.fmax){
  const i=Math.round((n-1)*Math.log(f/info.fmin)/Math.log(info.fmax/info.fmin));g.fillStyle='rgba(255,255,255,.5)';g.fillRect(touchX,6,1,H-padB-6);
  g.fillStyle='#fff';g.beginPath();g.arc(touchX,Y(Math.max(bot,s[i])),3,0,7);g.fill();$('read').textContent=fmtHz(f)+'   '+note(f)+'   '+s[i].toFixed(1)+' dB';}}}
// each panel draws only when it is on screen; one failing panel never stops the others
const vis=id=>{const c=$(id);return c&&c.offsetParent!==null&&c.clientWidth>40&&c.clientHeight>40;};
function safe(f){try{f();}catch(e){}}
function frame(){ if(mode==='spec'){safe(drawLoud);if(vis('cRadar'))safe(drawRadar);if(vis('cv'))safe(drawSpec);if(vis('cSg'))safe(drawSg);if(vis('cLev'))safe(drawLev);if(vis('cField'))safe(drawField);} requestAnimationFrame(frame);}
setMode(mode);setView(view);requestAnimationFrame(frame);
</script></body></html>)HTML";
    }

    //==========================================================================
    class Server : private Thread
    {
    public:
        static Server& get() { static Server s; return s; }

        bool start()
        {
            // a phone that closes the page must not take the app down: writing to a closed
            // connection raises SIGPIPE, which would end the process
           #if JUCE_MAC || JUCE_LINUX
            ::signal (SIGPIPE, SIG_IGN);
           #endif
            if (listener != nullptr) return true;
            for (int p = 47800; p < 47830; ++p)
            {
                auto l = std::make_unique<StreamingSocket>();
                if (l->createListener (p)) { listener = std::move (l); port = p; break; }
            }
            if (listener == nullptr) return false;
            startThread();
            pump.startThread();
            return true;
        }

        void stop()
        {
            if (listener == nullptr) return;
            signalThreadShouldExit();
            stopThread (3000);            // the accept loop wakes every 200 ms to see this
            listener->close();
            pump.signalThreadShouldExit();
            if (! pump.waitForThreadToExit (300))
                for (auto& c : clients) if (c->s != nullptr) c->s->close();      // it hangs in a write (the list is only changed by that thread now): the write ends
            pump.stopThread (4000);
            {
                const std::scoped_lock sl (clientsLock);
                clients.clear();
            }
            listener.reset();
            updateUsers();
        }

        bool isRunning() const      { return listener != nullptr; }
        int getPort() const         { return port; }
        String url (bool listen) const { return "http://" + localAddress() + ":" + String (port) + "/?m=" + (listen ? "listen" : "spec"); }
        int numListening() const    { return nAudio.load(); }
        int numWatching() const     { return nSpec.load(); }

        ~Server() override { stop(); }

    private:
        Server() : Thread ("Max Studio stream") {}

        struct Client { std::unique_ptr<StreamingSocket> s; bool audio = false, spec = false, dead = false, newRate = false; uint32 stuckSince = 0; };
        std::unique_ptr<StreamingSocket> listener;
        int port = 0;
        std::mutex clientsLock;
        std::vector<std::unique_ptr<Client>> clients;
        std::atomic<int> nAudio { 0 }, nSpec { 0 };

        void updateUsers()
        {
            int a = 0, sp = 0;
            {
                const std::scoped_lock sl (clientsLock);
                for (auto& c : clients) if (! c->dead) { a += c->audio; sp += c->spec; }
            }
            // the audio thread only copies when someone is listening / watching
            auto& tap = AudioTap::get();
            if (a > 0 && tap.listeners.load() == 0) tap.clear();
            tap.listeners = a;
            MasterDash::get().setPhoneWatchers (sp);
            nAudio = a; nSpec = sp;
        }

    public:


    private:
        // (2026-12-26, main-35) a device that takes nothing for 1.5 s ends the write (it had no limit)
        static void limitWrites (StreamingSocket& s)
        {
           #if JUCE_MAC || JUCE_LINUX
            timeval t {}; t.tv_sec = 1; t.tv_usec = 500000;
            ::setsockopt (s.getRawSocketHandle(), SOL_SOCKET, SO_SNDTIMEO, &t, sizeof (t));
           #else
            ignoreUnused (s);
           #endif
        }
        static bool sendAll (StreamingSocket& s, const void* d, int n)
        {
            auto* p = static_cast<const char*> (d);
            const auto t0 = Time::getMillisecondCounter();
            while (n > 0)
            {
                if (Time::getMillisecondCounter() - t0 > 3000) return false;
                auto w = s.write (p, n);
                if (w <= 0) return false;
                p += w; n -= w;
            }
            return true;
        }

        static bool sendFrame (StreamingSocket& s, const void* data, size_t len, bool binary)
        {
            uint8 h[10]; int hl = 0;
            h[hl++] = (uint8) (binary ? 0x82 : 0x81);
            if (len < 126) h[hl++] = (uint8) len;
            else if (len < 65536) { h[hl++] = 126; h[hl++] = (uint8) (len >> 8); h[hl++] = (uint8) len; }
            else { h[hl++] = 127; for (int i = 7; i >= 0; --i) h[hl++] = (uint8) ((uint64) len >> (i * 8)); }
            return sendAll (s, h, hl) && sendAll (s, data, (int) len);
        }

        // what a phone must know first: the rate, the spectrum's axis, the presets
        static String infoJson()
        {
            auto json = "{\"rate\":" + String ((int) AudioTap::get().sampleRate.load()) + ",\"points\":" + String (HQSpectrum::points)
                      + ",\"fmin\":" + String (HQSpectrum::fMin) + ",\"fmax\":" + String (HQSpectrum::fMax) + ",\"presets\":[";
            for (size_t k = 0; k < MasterDash::presets().size(); ++k)
            {
                auto& pr = MasterDash::presets()[k];
                json << (k ? "," : "") << "{\"n\":\"" << pr.name << "\",\"t\":" << pr.target << ",\"tp\":" << pr.tpLimit << ",\"ms\":" << pr.maxShort << "}";
            }
            json << "]}";
            return json;
        }

        // accepts connections; plain HTTP gets the page, /ws becomes a stream client
        void run() override
        {
            // (2026-12-26, main-35) a connection that says nothing yet (browsers open spare ones) waits beside the door, not in it
            struct Waiting { std::unique_ptr<StreamingSocket> s; String req; uint32 since; };
            std::vector<Waiting> waiting;
            while (! threadShouldExit())
            {
                if (listener->waitUntilReady (true, waiting.empty() ? 200 : 15) > 0)
                    if (std::unique_ptr<StreamingSocket> fresh (listener->waitForNextConnection()); fresh != nullptr)
                    {
                        limitWrites (*fresh);
                        waiting.push_back ({ std::move (fresh), {}, Time::getMillisecondCounter() });
                        if (waiting.size() > 32) waiting.erase (waiting.begin());
                    }
                std::unique_ptr<StreamingSocket> s;
                String req;
                for (size_t i = 0; i < waiting.size() && s == nullptr;)
                {
                    auto& w = waiting[i];
                    char buf[2048];
                    bool gone = Time::getMillisecondCounter() - w.since > 3000;
                    if (const int ready = w.s->waitUntilReady (true, 0); ready > 0)
                    {
                        const auto n = w.s->read (buf, sizeof (buf), false);
                        if (n > 0) w.req += String::fromUTF8 (buf, n);
                        else gone = true;
                    }
                    else if (ready < 0) gone = true;
                    if (w.req.contains ("\r\n\r\n") || w.req.length() >= 16000) { s = std::move (w.s); req = w.req; gone = true; }
                    if (gone) waiting.erase (waiting.begin() + (std::ptrdiff_t) i); else ++i;
                }
                if (s == nullptr) continue;
                auto line = req.upToFirstOccurrenceOf ("\r\n", false, false);
                auto path = line.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
                String key;
                for (auto& h : StringArray::fromLines (req))
                    if (h.startsWithIgnoreCase ("Sec-WebSocket-Key:")) key = h.fromFirstOccurrenceOf (":", false, false).trim();

                if (path.startsWith ("/ws") && key.isNotEmpty())
                {
                    String resp = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "
                                + wsAccept (key) + "\r\n\r\n";
                    if (! sendAll (*s, resp.toRawUTF8(), (int) resp.getNumBytesAsUTF8())) continue;
                    const auto json = infoJson();
                    sendFrame (*s, json.toRawUTF8(), json.getNumBytesAsUTF8(), false);
                    auto c = std::make_unique<Client>();
                    c->audio = path.contains ("audio=1");
                    c->spec = path.contains ("spec=1");
                    c->s = std::move (s);
                    {
                        const std::scoped_lock sl (clientsLock);
                        clients.push_back (std::move (c));
                    }
                    updateUsers();
                }
                else if (path == "/" || path.startsWith ("/?"))
                {
                    auto body = std::string (page());
                    String head = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: "
                                + String ((int) body.size()) + "\r\nConnection: close\r\n\r\n";
                    sendAll (*s, head.toRawUTF8(), (int) head.getNumBytesAsUTF8());
                    sendAll (*s, body.data(), (int) body.size());
                }
                else
                {
                    String resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    sendAll (*s, resp.toRawUTF8(), (int) resp.getNumBytesAsUTF8());
                }
            }
        }

        // sends the audio (every 10 ms) and the spectrum (30 times a second) to everybody
        struct Pump : public Thread
        {
            Pump (Server& o) : Thread ("Max Studio stream pump"), owner (o) {}
            Server& owner;
            void run() override
            {
                std::vector<int16> pcm;
                std::vector<float> db, hold;
                std::vector<int16> specMsg;
                std::vector<uint8> audioMsg;
                double lastSpec = 0;
                int lastFrame = -1, dashTick = 0;
                std::string dashMsg;
                int lastRate = (int) AudioTap::get().sampleRate.load();
                while (! threadShouldExit())
                {
                    // (2026-12-26, render-settings-37) the device plays at another rate now: the phones are told (they went on at the old one, at a wrong pitch)
                    bool newRate = false;
                    if (const int r = (int) AudioTap::get().sampleRate.load(); r != lastRate) { lastRate = r; newRate = true; }
                    wait (owner.nAudio.load() > 0 || owner.nSpec.load() > 0 ? 10 : 250);   // (nobody listening: a slow tick)
                    bool anyAudio = owner.nAudio.load() > 0, anySpec = owner.nSpec.load() > 0;
                    int frames = anyAudio ? AudioTap::get().read (pcm, 4096) : 0;
                    bool sendSpec = false;
                    auto now = Time::getMillisecondCounterHiRes();
                    if (anySpec && now - lastSpec > 33.0)
                    {
                        lastSpec = now;
                        auto snap = MasterDash::get().snapshot();
                        db = snap.db; hold = snap.dbHold;
                        if (db.size() != (size_t) HQSpectrum::points) { db.assign (HQSpectrum::points, -120.0f); hold = db; }
                        lastFrame = snap.frame;
                        // the dashboard numbers 15 times a second, the loudness history once a second
                        dashMsg.clear();
                        if ((++dashTick & 1) == 0)
                        {
                            String j;
                            auto f1 = [] (float v) { return String (v, 1); };
                            j << "{\"t\":\"d\",\"M\":" << f1 (snap.M) << ",\"S\":" << f1 (snap.S) << ",\"I\":" << f1 (snap.I) << ",\"LRA\":" << f1 (snap.LRA)
                              << ",\"TP\":" << f1 (snap.TP) << ",\"mMax\":" << f1 (snap.mMax) << ",\"secs\":" << String (snap.secs, 1)
                              << ",\"pk\":[" << f1 (snap.pk[0]) << "," << f1 (snap.pk[1]) << "],\"rms\":[" << f1 (snap.rms[0]) << "," << f1 (snap.rms[1])
                              << "],\"hold\":[" << f1 (snap.hold[0]) << "," << f1 (snap.hold[1]) << "],\"corr\":" << String (snap.corr, 3)
                              << ",\"w\":" << String (snap.width, 3) << ",\"bal\":" << String (snap.bal, 2)
                              << ",\"tp\":[" << f1 (snap.tp[0]) << "," << f1 (snap.tp[1]) << "],\"tpH\":[" << f1 (snap.tpHold[0]) << "," << f1 (snap.tpHold[1])
                              << "],\"dm\":" << f1 (snap.downmix) << ",\"sMax\":" << f1 (snap.sMax) << ",\"pz\":" << (snap.paused ? 1 : 0)
                              << ",\"fo\":" << (snap.follow ? 1 : 0) << ",\"pre\":" << snap.preset << ",\"oT\":" << (snap.overTP ? 1 : 0)
                              << ",\"oL\":" << (snap.overLoud ? 1 : 0) << ",\"sx\":[";
                            for (size_t i = 0; i < snap.sx.size(); ++i) j << (i ? "," : "") << roundToInt (snap.sx[i] * 1000);
                            j << "],\"sy\":[";
                            for (size_t i = 0; i < snap.sy.size(); ++i) j << (i ? "," : "") << roundToInt (snap.sy[i] * 1000);
                            j << "]";
                            if (dashTick % 30 == 0)
                            {
                                j << ",\"h\":[";
                                auto from = (int) snap.hist.size() - jmin ((int) snap.hist.size(), 2400);
                                for (int i = from; i < (int) snap.hist.size(); ++i) j << (i > from ? "," : "") << String (snap.hist[(size_t) i], 1);
                                j << "],\"hn\":" << jmax (snap.histTotal, (int) snap.hist.size());        // (2026-12-26, ui-27: all since the reset)
                            }
                            j << "}";
                            dashMsg = j.toStdString();
                        }
                        specMsg.assign ((size_t) HQSpectrum::points * 2 + 1 + 12, 0);      // + 3 peaks x (Hz, dB) as float32
                        specMsg[0] = 2;
                        for (int i = 0; i < HQSpectrum::points; ++i)
                        {
                            specMsg[(size_t) i + 1] = (int16) jlimit (-32000, 32000, (int) std::lround (db[(size_t) i] * 100.0f));
                            specMsg[(size_t) (i + HQSpectrum::points) + 1] = (int16) jlimit (-32000, 32000, (int) std::lround (hold[(size_t) i] * 100.0f));
                        }
                        auto pk = snap.peaks;
                        auto* f = reinterpret_cast<uint8*> (specMsg.data() + 1 + HQSpectrum::points * 2);
                        for (int k = 0; k < 3; ++k)
                        {
                            float v[2] = { pk[(size_t) k].hz, pk[(size_t) k].db };
                            std::memcpy (f + k * 8, v, 8);
                        }
                        sendSpec = true;
                    }
                    if (frames > 0)
                    {
                        audioMsg.resize (2 + (size_t) frames * 4);
                        uint16 type = 1;
                        std::memcpy (audioMsg.data(), &type, 2);
                        std::memcpy (audioMsg.data() + 2, pcm.data(), (size_t) frames * 4);
                    }
                    bool changed = false;
                    {
                        const std::scoped_lock sl (owner.clientsLock);
                        for (auto& c : owner.clients)
                        {
                            if (c->dead) continue;
                            if (newRate) c->newRate = true;
                            // anything from the device (a close, a ping): read it; nothing = still there
                            if (c->s->waitUntilReady (true, 0) > 0)
                            {
                                char tmp[512];
                                auto n = c->s->read (tmp, sizeof (tmp), false);
                                if (n <= 0 || ((uint8) tmp[0] & 0x0f) == 0x8) { c->dead = true; changed = true; continue; }
                                // a short text frame from the phone = a command (reset, toggle, preset:N, follow:0/1)
                                if (((uint8) tmp[0] & 0x0f) == 0x1 && n >= 6)
                                {
                                    auto len = (int) ((uint8) tmp[1] & 0x7f);
                                    bool masked = ((uint8) tmp[1] & 0x80) != 0;
                                    if (len < 126 && n >= 2 + (masked ? 4 : 0) + len)
                                    {
                                        auto* mask = reinterpret_cast<uint8*> (tmp + 2);
                                        auto* data = reinterpret_cast<uint8*> (tmp + 2 + (masked ? 4 : 0));
                                        std::string cmd ((size_t) len, ' ');
                                        for (int k = 0; k < len; ++k) cmd[(size_t) k] = (char) (masked ? (data[k] ^ mask[k % 4]) : data[k]);
                                        auto cs = String (cmd);
                                        MessageManager::callAsync ([cs] { MasterDash::get().command (cs); });
                                    }
                                }
                            }
                            // (2026-12-24) a phone that left the Wi-Fi takes nothing any more: writing to it held everything up
                            if (c->s->waitUntilReady (false, 0) <= 0)
                            {
                                const auto now = Time::getMillisecondCounter();
                                if (c->stuckSince == 0) c->stuckSince = now;
                                else if (now - c->stuckSince > 1500) { c->dead = true; changed = true; }
                                continue;
                            }
                            c->stuckSince = 0;
                            bool ok = true;
                            if (c->newRate) { const auto info = infoJson(); ok = sendFrame (*c->s, info.toRawUTF8(), info.getNumBytesAsUTF8(), false); c->newRate = false; }
                            if (ok && c->audio && frames > 0) ok = sendFrame (*c->s, audioMsg.data(), audioMsg.size(), true);
                            if (ok && c->spec && sendSpec) ok = sendFrame (*c->s, specMsg.data(), specMsg.size() * 2, true);
                            if (ok && c->spec && sendSpec && ! dashMsg.empty()) ok = sendFrame (*c->s, dashMsg.data(), dashMsg.size(), false);
                            if (! ok) { c->dead = true; changed = true; }
                        }
                        if (changed)
                            owner.clients.erase (std::remove_if (owner.clients.begin(), owner.clients.end(), [] (auto& c) { return c->dead; }), owner.clients.end());
                    }
                    if (changed) owner.updateUsers();
                    (void) lastFrame;
                }
            }
        };
        Pump pump { *this };
    };

    //==========================================================================
    inline Image qrImage (const String& text, int moduleSize = 6)
    {
        auto qr = qrcodegen::QrCode::encodeText (text.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
        auto n = qr.getSize(), border = 3;
        Image img (Image::RGB, (n + border * 2) * moduleSize, (n + border * 2) * moduleSize, true);
        Graphics g (img);
        g.fillAll (Colours::white);
        g.setColour (Colour (0xff131313));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (qr.getModule (x, y)) g.fillRect ((x + border) * moduleSize, (y + border) * moduleSize, moduleSize, moduleSize);
        return img;
    }
}

//==============================================================================
// The detailed analyzer, drawn the same way in the app (double-click the master analyzer) and on the phone:
// every frequency from 20 Hz to 20 kHz, a grid at every 10 / 100 / 1000 Hz step, the three loudest peaks
// named (Hz and note), and the exact Hz · note · dB under the mouse.
inline void drawHQSpectrum (Graphics& g, Rectangle<float> r, const std::vector<float>& db, const std::vector<float>& hold,
                            const std::array<HQSpectrum::Peak, 3>& peaks, float mouseX, int smoothSteps, bool showHold)
{
    auto& c = P();
    const float top = -6.0f, bot = -96.0f;
    auto plot = r.withTrimmedLeft (40.0f).withTrimmedBottom (22.0f).withTrimmedRight (8.0f);
    auto X = [&] (float hz) { return plot.getX() + plot.getWidth() * std::log (hz / HQSpectrum::fMin) / std::log (HQSpectrum::fMax / HQSpectrum::fMin); };
    auto Y = [&] (float d) { return plot.getY() + plot.getHeight() * (top - jlimit (bot, top, d)) / (top - bot); };
    g.setFont (FontOptions (UI::fs (11.0f)));
    for (float d = top; d >= bot; d -= 6.0f)
    {
        bool major = std::fmod (-d, 12.0f) < 0.1f;
        g.setColour (Colours::white.withAlpha (major ? 0.08f : 0.035f));
        g.fillRect (plot.getX(), Y (d), plot.getWidth(), 1.0f);
        if (major) { g.setColour (c.text3); g.drawText (String ((int) d), Rectangle<float> (r.getX(), Y (d) - 7.0f, 34.0f, 14.0f), Justification::centredRight); }
    }
    const float majors[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    for (float dec = 10; dec <= 10000; dec *= 10)
        for (int k = 1; k < 10; ++k)
        {
            auto f = dec * (float) k;
            if (f < HQSpectrum::fMin || f > HQSpectrum::fMax) continue;
            bool maj = std::find (std::begin (majors), std::end (majors), f) != std::end (majors);
            g.setColour (Colours::white.withAlpha (maj ? 0.10f : 0.035f));
            g.fillRect (X (f), plot.getY(), 1.0f, plot.getHeight());
            if (maj)
            {
                g.setColour (c.text2);
                g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (X (f) - 20.0f, plot.getBottom() + 4.0f, 40.0f, 14.0f), Justification::centred);
            }
        }
    if (db.size() != (size_t) HQSpectrum::points) return;

    auto smoothed = [&] (const std::vector<float>& a)
    {
        if (smoothSteps <= 0) return a;
        std::vector<float> o (a.size());
        for (int i = 0; i < (int) a.size(); ++i)
        {
            double s = 0; int n = 0;
            for (int k = i - smoothSteps; k <= i + smoothSteps; ++k)
                if (k >= 0 && k < (int) a.size()) { s += std::pow (10.0, a[(size_t) k] / 10.0); ++n; }
            o[(size_t) i] = (float) (10.0 * std::log10 (s / jmax (1, n)));
        }
        return o;
    };
    auto s = smoothed (db);
    const int n = HQSpectrum::points;
    Path line, fill;
    for (int i = 0; i < n; ++i)
    {
        auto pt = Point<float> (X (HQSpectrum::freqAt ((float) i)), Y (s[(size_t) i]));
        if (i == 0) { line.startNewSubPath (pt); fill.startNewSubPath (pt.x, plot.getBottom()); }
        else line.lineTo (pt);
        fill.lineTo (pt);
    }
    fill.lineTo (plot.getRight(), plot.getBottom()); fill.closeSubPath();
    ColourGradient grad (Colour (0xffeea3c4).withAlpha (0.55f), 0, plot.getY(), Colour (0xff86dcc6).withAlpha (0.08f), 0, plot.getBottom(), false);
    grad.addColour (0.45, Colour (0xff86b4f2).withAlpha (0.40f));
    g.setGradientFill (grad); g.fillPath (fill);
    g.setColour (Colour (0xffcfe0ff)); g.strokePath (line, PathStrokeType (1.4f));
    if (showHold)
    {
        auto h = smoothed (hold);
        Path hp;
        for (int i = 0; i < n; ++i) { auto pt = Point<float> (X (HQSpectrum::freqAt ((float) i)), Y (h[(size_t) i])); if (i == 0) hp.startNewSubPath (pt); else hp.lineTo (pt); }
        g.setColour (Colour (0xfff4e6c1).withAlpha (0.5f)); g.strokePath (hp, PathStrokeType (1.0f));
    }
    auto fmt = [] (float f) { return f >= 1000 ? String (f / 1000.0f, f >= 10000 ? 2 : 3) + " kHz" : String (f, 1) + " Hz"; };
    // the three loudest peaks (exact frequency, measured between the FFT bins)
    g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
    for (auto& pk : peaks)              // (2026-12-26, main-34: the snapshot's, so Freeze holds them too)
    {
        if (pk.hz <= 0 || pk.db < bot + 20.0f) continue;
        auto f = pk.hz;
        auto i = jlimit (0, n - 1, (int) std::lround (HQSpectrum::indexOf (f)));
        auto pt = Point<float> (X (f), Y (s[(size_t) i]));
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (5.0f, 5.0f).withCentre (pt));
        auto t = fmt (f) + "  " + HQSpectrum::noteName (f) + "  " + String (pk.db, 1) + " dB";
        auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f), Font::bold), t) + 12.0f;
        auto box = Rectangle<float> (pt.x - w / 2, pt.y - 24.0f, w, 16.0f);
        g.setColour (Colour (0xff141414).withAlpha (0.85f)); g.fillRoundedRectangle (box, 4.0f);
        g.setColour (Colours::white); g.drawText (t, box, Justification::centred);
    }
    if (mouseX >= plot.getX() && mouseX <= plot.getRight())
    {
        auto f = HQSpectrum::fMin * std::pow (HQSpectrum::fMax / HQSpectrum::fMin, (mouseX - plot.getX()) / plot.getWidth());
        auto i = jlimit (0, n - 1, (int) std::lround (HQSpectrum::indexOf (f)));
        g.setColour (Colours::white.withAlpha (0.5f)); g.fillRect (mouseX, plot.getY(), 1.0f, plot.getHeight());
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre ({ mouseX, Y (s[(size_t) i]) }));
        auto t = fmt (f) + "    " + HQSpectrum::noteName (f) + "    " + String (s[(size_t) i], 1) + " dB";
        auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (13.0f), Font::bold), t) + 16.0f;
        auto box = Rectangle<float> (jlimit (plot.getX(), plot.getRight() - w, mouseX + 10.0f), plot.getY() + 6.0f, w, 22.0f);
        g.setColour (Colour (0xff141414).withAlpha (0.9f)); g.fillRoundedRectangle (box, 5.0f);
        g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (13.0f), Font::bold)); g.drawText (t, box, Justification::centred);
    }
}

//==============================================================================
// The STREAM window: two QR codes (Listen, Analyzer), the address, who is connected, Stop.
class StreamWindow : public DocumentWindow, private Timer
{
public:
    static void show()
    {
        auto& w = instance();
        if (w == nullptr) w = std::make_unique<StreamWindow>();
        StreamNet::Server::get().start();
        w->content->refresh();
        w->setVisible (true);
        w->toFront (true);
    }
    static std::unique_ptr<StreamWindow>& instance() { static std::unique_ptr<StreamWindow> w; return w; }

    StreamWindow() : DocumentWindow ("Stream to devices", P().bg1, DocumentWindow::closeButton, true)
    {
        setUsingNativeTitleBar (true);
        content = new Content();
        setContentOwned (content, true);
        centreWithSize (getWidth(), getHeight());
        startTimerHz (4);
    }
    void closeButtonPressed() override { setVisible (false); }

private:
    struct Content : public Component
    {
        Content()
        {
            for (auto* b : { &stopB, &copyL, &copyS }) addAndMakeVisible (b);
            stopB.onClick = [this] { auto& s = StreamNet::Server::get(); if (s.isRunning()) s.stop(); else s.start(); refresh(); };
            copyL.onClick = [] { SystemClipboard::copyTextToClipboard (StreamNet::Server::get().url (true)); };
            copyS.onClick = [] { SystemClipboard::copyTextToClipboard (StreamNet::Server::get().url (false)); };
            setSize (620, 420);
        }
        void refresh()
        {
            auto& s = StreamNet::Server::get();
            if (s.isRunning())
            {
                qrL = StreamNet::qrImage (s.url (true));
                qrS = StreamNet::qrImage (s.url (false));
            }
            stopB.setButtonText (s.isRunning() ? "Stop sharing" : "Start sharing");
            repaint();
        }
        void paint (Graphics& g) override
        {
            auto& c = P();
            g.fillAll (c.bg1);
            auto& s = StreamNet::Server::get();
            auto r = getLocalBounds().reduced (20);
            auto head = r.removeFromTop (44);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (16.0f), Font::bold));
            g.drawText ("Scan with the phone's camera", head.removeFromTop (22), Justification::centredLeft);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("The phone must be on the same Wi-Fi as this Mac. Nothing leaves your network.", head, Justification::centredLeft);
            r.removeFromBottom (44);
            auto left = r.removeFromLeft (r.getWidth() / 2).reduced (8, 0), right = r.reduced (8, 0);
            auto card = [&] (Rectangle<int> a, const Image& img, const String& title, const String& sub, const String& url)
            {
                g.setColour (c.bg2); g.fillRoundedRectangle (a.toFloat(), 10.0f);
                auto in = a.reduced (14);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
                g.drawText (title, in.removeFromTop (20), Justification::centred);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.5f)));
                g.drawText (sub, in.removeFromTop (16), Justification::centred);
                auto urlArea = in.removeFromBottom (36);
                if (img.isValid() && s.isRunning())
                {
                    auto q = in.reduced (4).withSizeKeepingCentre (jmin (in.getWidth(), in.getHeight()) - 8, jmin (in.getWidth(), in.getHeight()) - 8);
                    g.drawImage (img, q.toFloat(), RectanglePlacement::centred);
                }
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (s.isRunning() ? url : String ("sharing is off"), urlArea.removeFromTop (16), Justification::centred, true);
            };
            card (left, qrL, "Listen", "the master mix plays on the device", s.url (true));
            card (right, qrS, "Analyzer", "every frequency, touch for Hz / note / dB", s.url (false));
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (s.isRunning() ? String (s.numListening()) + " listening   " + String (s.numWatching()) + " watching the analyzer"
                                      : String ("Not sharing"), getLocalBounds().reduced (20).removeFromBottom (32), Justification::centredLeft);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (20);
            auto bottom = r.removeFromBottom (32);
            stopB.setBounds (bottom.removeFromRight (130));
            bottom.removeFromRight (8);
            copyS.setBounds (bottom.removeFromRight (138));       // (2026-12-26, design-26: the words were cut)
            bottom.removeFromRight (8);
            copyL.setBounds (bottom.removeFromRight (120));
        }
        Image qrL, qrS;
        UI::FlatButton stopB { "Stop sharing" }, copyL { "Copy Listen link" }, copyS { "Copy Analyzer link" };
    };
    Content* content = nullptr;
    void timerCallback() override { if (isVisible()) content->repaint(); }
};

//==============================================================================
// The measuring dashboard (double-click the master's analyzer), modelled on TC Electronic Clarity M Stereo.
// Views: All · Loudness (Clarity panel) · Radar · Spectrum · Spectrogram · Levels · Sound field (keys 1-7).
// Preset (EBU R128, ATSC A/85, Spotify...), Start / Pause, Reset, Follow play. Double-click / F = full screen, Esc closes.
class HQSpectrumWindow : public DocumentWindow, private Timer
{
public:
    static void show()
    {
        static std::unique_ptr<HQSpectrumWindow> w;
        if (w == nullptr) w = std::make_unique<HQSpectrumWindow>();
        w->setVisible (true);
        w->toFront (true);
    }
    HQSpectrumWindow() : DocumentWindow ("Master meters", Colour (0xff111111), DocumentWindow::closeButton | DocumentWindow::maximiseButton, true)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (view = new View(), false);
        setResizable (true, true);
        setResizeLimits (700, 480, 10000, 10000);
        auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay();
        setBounds ((d != nullptr ? d->userArea : Rectangle<int> (0, 0, 1400, 900)).reduced (30));
    }
    void visibilityChanged() override
    {
        if (isVisible() == watching) return;
        watching = isVisible();
        MasterDash::get().addAppWatcher (watching ? 1 : -1);
        if (watching) startTimerHz (30); else stopTimer();
    }
    void closeButtonPressed() override { setVisible (false); }

private:
    struct View : public Component
    {
        enum { all, loud, radar, spec, sgram, levels, field, numViews };
        View()
        {
            setWantsKeyboardFocus (true);
            const char* names[] = { "All", "Loudness", "Radar", "Spectrum", "Spectrogram", "Levels", "Sound field" };
            for (int i = 0; i < numViews; ++i)
            {
                auto* b = viewB.add (new UI::FlatButton (names[i]));
                b->onClick = [this, i] { setMode (i); };
                addAndMakeVisible (b);
            }
            for (auto* b : { &holdB, &smoothB, &freezeB, &modeB, &runB, &resetB, &followB, &fullB }) addAndMakeVisible (b);
            holdB.setClickingTogglesState (true); freezeB.setClickingTogglesState (true);
            holdB.setToggleState (true, dontSendNotification);
            smoothB.onClick = [this] { smoothIdx = (smoothIdx + 1) % 4; const char* t[] = { "Smooth off", "Smooth 1/12", "Smooth 1/6", "Smooth 1/3" }; smoothB.setButtonText (t[smoothIdx]); };
            modeB.onClick = [this] { rtaMode = ! rtaMode; modeB.setButtonText (rtaMode ? "1/3 octave" : "FFT curve"); };
            runB.onClick = [] { MasterDash::get().command ("toggle"); };
            resetB.onClick = [] { MasterDash::get().command ("reset"); };
            followB.onClick = [] { MasterDash::get().command (MasterDash::followsPlay() ? "follow:0" : "follow:1"); };
            fullB.onClick = [this] { toggleFull(); };
            runB.setTooltip ("Start / pause the measurement (integrated, LRA, maxima, time)");
            followB.setTooltip ("Follow play: play starts a new measurement, stop pauses it");
            addAndMakeVisible (presetBox);
            for (int k = 0; k < (int) MasterDash::presets().size(); ++k) presetBox.addItem (MasterDash::presets()[(size_t) k].name, k + 1);
            presetBox.setSelectedId (MasterDash::presetIndex() + 1, dontSendNotification);
            presetBox.onChange = [this] { MasterDash::get().command ("preset:" + String (presetBox.getSelectedId() - 1)); };
            mode = jlimit (0, numViews - 1, Settings::get().getIntValue ("dash.view", 0));
            setMode (mode);
        }
        void setMode (int m)
        {
            mode = m;
            Settings::get().setValue ("dash.view", m);
            for (int i = 0; i < viewB.size(); ++i) viewB[i]->setToggleState (i == m, dontSendNotification);
            bool specShown = m == all || m == spec;
            for (auto* b : { &holdB, &smoothB, &freezeB, &modeB }) b->setVisible (specShown);
            resized(); repaint();
        }
        void toggleFull()
        {
            if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->setFullScreen (! w->isFullScreen());
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            auto row1 = r.removeFromTop (28);
            for (auto* b : viewB) { b->setBounds (row1.removeFromLeft (jmax (64, b->getButtonText().length() * 8 + 18))); row1.removeFromLeft (4); }
            fullB.setBounds (row1.removeFromRight (90));
            r.removeFromTop (6);
            auto row2 = r.removeFromTop (26);
            presetBox.setBounds (row2.removeFromLeft (200)); row2.removeFromLeft (6);
            runB.setBounds (row2.removeFromLeft (70)); row2.removeFromLeft (4);
            resetB.setBounds (row2.removeFromLeft (64)); row2.removeFromLeft (4);
            followB.setBounds (row2.removeFromLeft (96));
            freezeB.setBounds (row2.removeFromRight (70)); row2.removeFromRight (4);
            smoothB.setBounds (row2.removeFromRight (100)); row2.removeFromRight (4);
            holdB.setBounds (row2.removeFromRight (56)); row2.removeFromRight (4);
            modeB.setBounds (row2.removeFromRight (90));
        }
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff111111));
            auto r = getLocalBounds().reduced (12).withTrimmedTop (72).toFloat();
            auto target = MasterDash::target();
            const int steps[] = { 0, 4, 9, 17 };
            auto spectrum = [&] (Rectangle<float> a)
            {
                auto in = DashDraw::card (g, a, rtaMode ? "Spectrum  1/3 octave" : "Spectrum  (mouse: Hz / note / dB)");
                specArea = in;
                if (rtaMode) DashDraw::rta (g, in, snap.db);
                else drawHQSpectrum (g, in, snap.db, snap.dbHold, snap.peaks, mouseX, steps[smoothIdx], holdB.getToggleState());
            };
            auto sgramPanel = [&] (Rectangle<float> a)
            {
                auto in = DashDraw::card (g, a, "Spectrogram  (20 Hz bottom - 20 kHz top, newest on the right)");
                if (spectrogram.isValid())
                {
                    g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
                    g.drawImage (spectrogram, in, RectanglePlacement::stretchToFit);
                }
            };
            specArea = {};
            switch (mode)
            {
                case loud:   DashDraw::clarity (g, r, snap); break;
                case radar:  DashDraw::radar (g, r, snap, target); break;
                case spec:   spectrum (r); break;
                case sgram:  sgramPanel (r); break;
                case levels: DashDraw::meters (g, r, snap); break;
                case field:  DashDraw::soundField (g, r, snap); break;
                default:
                {
                    // left: Clarity panel + radar  ·  middle: spectrum + spectrogram  ·  right: levels + sound field
                    auto left = r.removeFromLeft (r.getWidth() * 0.32f);
                    auto right = r.removeFromRight (r.getWidth() * 0.30f);
                    left.removeFromRight (6); right.removeFromLeft (6);
                    auto lTop = left.removeFromTop (left.getHeight() * 0.56f); left.removeFromTop (10);
                    DashDraw::clarity (g, lTop, snap);
                    DashDraw::radar (g, left, snap, target);
                    auto rTop = right.removeFromTop (right.getHeight() * 0.52f); right.removeFromTop (10);
                    DashDraw::meters (g, rTop, snap);
                    DashDraw::soundField (g, right, snap);
                    auto mTop = r.removeFromTop (r.getHeight() * 0.62f); r.removeFromTop (10);
                    spectrum (mTop);
                    sgramPanel (r);
                }
            }
        }
        // one new column of the spectrogram per frame (newest on the right)
        void addSpectrogramColumn()
        {
            if (snap.db.size() != (size_t) HQSpectrum::points) return;
            const int w = 800, h = 320;
            if (! spectrogram.isValid()) { spectrogram = Image (Image::RGB, w, h, true); Graphics (spectrogram).fillAll (Colour (0xff121212)); }
            spectrogram.moveImageSection (0, 0, 1, 0, w - 1, h);
            for (int y = 0; y < h; ++y)
            {
                auto i = (int) ((float) (h - 1 - y) / (h - 1) * (HQSpectrum::points - 1));
                auto v = jlimit (0.0f, 1.0f, (snap.db[(size_t) i] + 96.0f) / 90.0f);
                Colour c = v < 0.25f ? Colour (0xff121212).interpolatedWith (Colour (0xff23408e), v / 0.25f)
                         : v < 0.5f ? Colour (0xff23408e).interpolatedWith (Colour (0xff2db7a0), (v - 0.25f) / 0.25f)
                         : v < 0.75f ? Colour (0xff2db7a0).interpolatedWith (Colour (0xffff7a2e), (v - 0.5f) / 0.25f)
                         : Colour (0xffff7a2e).interpolatedWith (Colours::white, (v - 0.75f) / 0.25f);
                spectrogram.setPixelAt (w - 1, y, c);
            }
        }
        void mouseMove (const MouseEvent& e) override { mouseX = specArea.contains (e.position) ? (float) e.x : -1.0f; }
        void mouseDrag (const MouseEvent& e) override { mouseMove (e); }
        void mouseExit (const MouseEvent&) override { mouseX = -1; }
        void mouseDoubleClick (const MouseEvent&) override { toggleFull(); }
        bool keyPressed (const KeyPress& k) override
        {
            if (k.isKeyCode (KeyPress::escapeKey))
            {
                if (auto* w = findParentComponentOfClass<DocumentWindow>()) { if (w->isFullScreen()) w->setFullScreen (false); else w->setVisible (false); }
                return true;
            }
            auto ch = k.getTextCharacter();
            if (ch >= '1' && ch <= '7') { setMode (ch - '1'); return true; }
            if (ch == 'f' || ch == 'F') { toggleFull(); return true; }
            return false;
        }
        MasterDash::Snap snap;
        Image spectrogram;
        Rectangle<float> specArea;
        float mouseX = -1;
        int smoothIdx = 1, mode = 0;
        bool rtaMode = false;
        OwnedArray<UI::FlatButton> viewB;
        UI::FlatButton holdB { "Hold" }, smoothB { "Smooth 1/12" }, freezeB { "Freeze" }, modeB { "FFT curve" };
        UI::FlatButton runB { "Pause" }, resetB { "Reset" }, followB { "Follow play" }, fullB { "Full screen" };
        ComboBox presetBox;
    };
    View* view = nullptr;
    bool watching = false;
    void timerCallback() override
    {
        if (! view->freezeB.getToggleState())
        {
            view->snap = MasterDash::get().snapshot();
            view->addSpectrogramColumn();
        }
        view->runB.setButtonText (view->snap.paused ? "Start" : "Pause");
        view->followB.setToggleState (view->snap.follow, dontSendNotification);
        if (view->presetBox.getSelectedId() != view->snap.preset + 1) view->presetBox.setSelectedId (view->snap.preset + 1, dontSendNotification);
        view->repaint();
    }
};
