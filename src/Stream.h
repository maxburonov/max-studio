#pragma once
// included from Main.cpp

//==============================================================================
// Master → phones / tablets on the same Wi-Fi.
//  * Listen   : the master mix plays on the device (WebSocket + Web Audio, no app to install)
//  * Analyzer : the detailed master spectrum on the device (every frequency, exact Hz / note / dB on touch)
// A small web server inside Max Studio serves one page; the QR codes open it. Nothing leaves the network.

#include <csignal>
#include "qr/qrcodegen.hpp"
#include "qr/qrcodegen.cpp"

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
:root{--bg:#121316;--card:#1b1d22;--line:#2a2d35;--text:#eceef3;--dim:#8d91a0;--accent:#6fa8ff;--hold:#f4e6c1}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;height:100%;background:var(--bg);color:var(--text);font:15px -apple-system,BlinkMacSystemFont,"SF Pro Text","Helvetica Neue",sans-serif;overflow:hidden}
header{display:flex;align-items:center;gap:10px;padding:12px 14px 8px}
header b{font-size:15px;letter-spacing:.4px}
.tabs{margin-left:auto;display:flex;background:var(--card);border:1px solid var(--line);border-radius:10px;padding:3px}
.tabs button{background:none;border:0;color:var(--dim);font:inherit;font-size:13px;padding:6px 12px;border-radius:7px}
.tabs button.on{background:#2b2f39;color:var(--text)}
#listen,#spec{position:absolute;left:0;right:0;top:54px;bottom:0}
#listen{display:flex;flex-direction:column;align-items:center;justify-content:center;gap:18px;padding:20px;text-align:center}
#play{width:150px;height:150px;border-radius:50%;border:1px solid var(--line);background:radial-gradient(circle at 50% 35%,#2b2f39,#1b1d22);color:var(--text);font:600 17px inherit}
#play.on{box-shadow:0 0 0 6px rgba(111,168,255,.12),0 0 40px rgba(111,168,255,.25)}
.meter{width:240px;height:8px;border-radius:4px;background:var(--card);overflow:hidden;border:1px solid var(--line)}
.meter i{display:block;height:100%;width:0;background:linear-gradient(90deg,#4cd964,#ffd166 75%,#ff5a5f)}
.small{color:var(--dim);font-size:13px}
input[type=range]{width:240px}
#spec canvas{width:100%;height:calc(100% - 44px);display:block;touch-action:none}
.bar{display:flex;gap:8px;padding:6px 12px;height:44px;align-items:center}
.bar button{background:var(--card);border:1px solid var(--line);color:var(--dim);font:inherit;font-size:12px;padding:6px 10px;border-radius:8px}
.bar button.on{color:var(--text);border-color:#4b5262}
#read{margin-left:auto;font-variant-numeric:tabular-nums;font-size:13px;color:var(--text)}
#state{font-size:12px;color:var(--dim)}
</style></head><body>
<header><b>MAX STUDIO</b><span id="state">connecting…</span>
<div class="tabs"><button id="tL">Listen</button><button id="tS">Analyzer</button></div></header>
<div id="listen">
 <button id="play">Tap to listen</button>
 <div class="meter"><i id="lv"></i></div>
 <div class="small" id="lat">The master of Max Studio plays here.</div>
 <input id="vol" type="range" min="0" max="1" step="0.01" value="1">
 <div class="small">Volume on this device</div>
</div>
<div id="spec">
 <canvas id="cv"></canvas>
 <div class="bar"><button id="bHold" class="on">Hold</button><button id="bSm">Smooth 1/12</button><button id="bFr">Freeze</button><span id="read">touch the curve</span></div>
</div>
<script>
const q=new URLSearchParams(location.search);let mode=q.get('m')==='listen'?'listen':'spec';
const $=id=>document.getElementById(id);
let info={rate:48000,points:1024,fmin:20,fmax:20000},db=null,hold=null,peaks=[],frozen=false,showHold=true,smoothIdx=1;
const smooths=[0,1/12,1/6,1/3],smoothNames=['Smooth off','Smooth 1/12','Smooth 1/6','Smooth 1/3'];
let ws,ctx,node,ring,rW=0,rR=0,playing=false,gain,levelPeak=0;
function setMode(m){mode=m;$('listen').style.display=m==='listen'?'flex':'none';$('spec').style.display=m==='spec'?'block':'none';
 $('tL').className=m==='listen'?'on':'';$('tS').className=m==='spec'?'on':'';history.replaceState(null,'','?m='+m);connect();resize();}
$('tL').onclick=()=>setMode('listen');$('tS').onclick=()=>setMode('spec');
function connect(){ if(ws){ws.onclose=null;ws.close();}
 ws=new WebSocket('ws://'+location.host+'/ws?'+(mode==='listen'?'audio=1&spec=0':'audio=0&spec=1'));ws.binaryType='arraybuffer';
 ws.onopen=()=>$('state').textContent='connected';
 ws.onclose=()=>{$('state').textContent='reconnecting…';setTimeout(connect,1500);};
 ws.onmessage=e=>{ if(typeof e.data==='string'){info=JSON.parse(e.data);return;}
  const t=new Uint16Array(e.data,0,1)[0];
  if(t===2&&!frozen){const n=info.points,a=new Int16Array(e.data,2,n*2);db=new Float32Array(n);hold=new Float32Array(n);
   for(let i=0;i<n;i++){db[i]=a[i]/100;hold[i]=a[n+i]/100;}
   const dv=new DataView(e.data,2+n*4);peaks=[];for(let k=0;k<3;k++){const hz=dv.getFloat32(k*8,true),d=dv.getFloat32(k*8+4,true);if(hz>0)peaks.push([hz,d]);}}
  if(t===1&&playing){const a=new Int16Array(e.data,2);for(let i=0;i<a.length;i+=2){ring[0][rW]=a[i]/32768;ring[1][rW]=a[i+1]/32768;rW=(rW+1)%ring[0].length;}}
 };}
// ---- listen
$('play').onclick=()=>{ if(playing){playing=false;ctx&&ctx.suspend();$('play').textContent='Tap to listen';$('play').className='';return;}
 if(!ctx){ctx=new (window.AudioContext||window.webkitAudioContext)();gain=ctx.createGain();gain.connect(ctx.destination);
  node=ctx.createScriptProcessor(2048,0,2);node.connect(gain);
  const N=info.rate*4;ring=[new Float32Array(N),new Float32Array(N)];
  let pos=0;node.onaudioprocess=ev=>{const L=ev.outputBuffer.getChannelData(0),R=ev.outputBuffer.getChannelData(1),N=ring[0].length;
   const step=info.rate/ctx.sampleRate;let avail=(rW-Math.floor(pos)+N)%N;const target=info.rate*0.25;
   if(avail>info.rate*1.0){pos=(rW-target+N)%N;avail=target;}            // too far behind: catch up
   let pk=0;for(let i=0;i<L.length;i++){ if(avail<4){L[i]=R[i]=0;continue;}
    const i0=Math.floor(pos),f=pos-i0,i1=(i0+1)%N;L[i]=ring[0][i0]*(1-f)+ring[0][i1]*f;R[i]=ring[1][i0]*(1-f)+ring[1][i1]*f;
    pk=Math.max(pk,Math.abs(L[i]),Math.abs(R[i]));pos=(pos+step)%N;avail-=step;}
   levelPeak=Math.max(pk,levelPeak*0.9);$('lat').textContent='Delay about '+Math.round(avail/info.rate*1000+ctx.baseLatency*1000||0)+' ms';};}
 ctx.resume();playing=true;rW=0;$('play').textContent='Listening';$('play').className='on';};
$('vol').oninput=e=>{if(gain)gain.gain.value=e.target.value;};
setInterval(()=>{$('lv').style.width=Math.min(100,levelPeak*100)+'%';},50);
// ---- analyzer
const cv=$('cv'),g=cv.getContext('2d');let touchX=null;
function resize(){const r=cv.getBoundingClientRect(),d=window.devicePixelRatio||1;cv.width=r.width*d;cv.height=r.height*d;g.setTransform(d,0,0,d,0,0);}
window.onresize=resize;
$('bHold').onclick=e=>{showHold=!showHold;e.target.className=showHold?'on':'';};
$('bSm').onclick=e=>{smoothIdx=(smoothIdx+1)%4;e.target.textContent=smoothNames[smoothIdx];};
$('bFr').onclick=e=>{frozen=!frozen;e.target.className=frozen?'on':'';};
const pos=e=>{const r=cv.getBoundingClientRect();return (e.touches?e.touches[0].clientX:e.clientX)-r.left;};
cv.addEventListener('pointerdown',e=>{touchX=pos(e);});cv.addEventListener('pointermove',e=>{if(e.pointerType==='mouse'||e.buttons)touchX=pos(e);});
cv.addEventListener('pointerleave',()=>{touchX=null;});
const names=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
function note(f){const m=69+12*Math.log2(f/440),n=Math.round(m),c=Math.round((m-n)*100);return names[(n%12+12)%12]+(Math.floor(n/12)-1)+(c?(c>0?' +':' ')+c+'c':'');}
function fmtHz(f){return f>=1000?(f/1000).toFixed(f>=10000?2:3)+' kHz':f.toFixed(1)+' Hz';}
function smooth(a){const o=smooths[smoothIdx];if(!o||!a)return a;const n=a.length,w=Math.max(1,Math.round(o*(n-1)/Math.log2(info.fmax/info.fmin)/2));
 const out=new Float32Array(n);for(let i=0;i<n;i++){let s=0,c=0;for(let k=i-w;k<=i+w;k++){if(k<0||k>=n)continue;s+=Math.pow(10,a[k]/10);c++;}out[i]=10*Math.log10(s/c);}return out;}
function draw(){const W=cv.clientWidth,H=cv.clientHeight,top=-6,bot=-96,padL=34,padB=20;g.clearRect(0,0,W,H);
 const X=f=>padL+(W-padL-6)*Math.log(f/info.fmin)/Math.log(info.fmax/info.fmin),Y=d=>6+(H-padB-6)*(top-d)/(top-bot);
 g.font='10px -apple-system,Helvetica';g.textBaseline='middle';
 for(let d=-6;d>=bot;d-=6){g.fillStyle=d%12===0?'rgba(255,255,255,.08)':'rgba(255,255,255,.04)';g.fillRect(padL,Y(d),W-padL,1);
  if(d%12===0){g.fillStyle='#6b7080';g.textAlign='right';g.fillText(d,padL-6,Y(d));}}
 const majors=[20,50,100,200,500,1000,2000,5000,10000,20000];g.textAlign='center';
 for(let dec=10;dec<=10000;dec*=10)for(let k=1;k<10;k++){const f=dec*k;if(f<info.fmin||f>info.fmax)continue;const x=X(f),maj=majors.includes(f);
  g.fillStyle=maj?'rgba(255,255,255,.10)':'rgba(255,255,255,.035)';g.fillRect(x,6,1,H-padB-6);
  if(maj){g.fillStyle='#8d91a0';g.fillText(f>=1000?(f/1000)+'k':f,x,H-padB/2);}}
 const n=info.points,fAt=i=>info.fmin*Math.pow(info.fmax/info.fmin,i/(n-1));
 const s=smooth(db),h=smooth(hold);
 if(s){const gr=g.createLinearGradient(0,Y(top),0,Y(bot));gr.addColorStop(0,'rgba(238,163,196,.55)');gr.addColorStop(.45,'rgba(134,180,242,.40)');gr.addColorStop(1,'rgba(134,220,198,.08)');
  g.beginPath();g.moveTo(X(fAt(0)),Y(bot));for(let i=0;i<n;i++)g.lineTo(X(fAt(i)),Y(Math.max(bot,s[i])));g.lineTo(X(fAt(n-1)),Y(bot));g.closePath();g.fillStyle=gr;g.fill();
  g.beginPath();for(let i=0;i<n;i++){const x=X(fAt(i)),y=Y(Math.max(bot,s[i]));i?g.lineTo(x,y):g.moveTo(x,y);}g.strokeStyle='#cfe0ff';g.lineWidth=1.4;g.stroke();
  if(showHold&&h){g.beginPath();for(let i=0;i<n;i++){const x=X(fAt(i)),y=Y(Math.max(bot,h[i]));i?g.lineTo(x,y):g.moveTo(x,y);}g.strokeStyle='rgba(244,230,193,.55)';g.lineWidth=1;g.stroke();}
  // the three strongest peaks (exact frequency measured in the app)
  g.textAlign='center';for(const [hz,d] of peaks){if(d<bot+20)continue;const i=Math.round((n-1)*Math.log(hz/info.fmin)/Math.log(info.fmax/info.fmin));if(i<0||i>=n)continue;
   const x=X(hz),y=Y(Math.max(bot,s[i]));g.fillStyle='#fff';g.beginPath();g.arc(x,y,2.5,0,7);g.fill();
   g.fillStyle='rgba(18,19,22,.85)';const t=fmtHz(hz)+' · '+note(hz)+' · '+d.toFixed(1)+' dB';const tw=g.measureText(t).width+10;g.fillRect(x-tw/2,y-22,tw,15);g.fillStyle='#eceef3';g.fillText(t,x,y-14.5);}
  if(touchX!==null){const f=info.fmin*Math.pow(info.fmax/info.fmin,(touchX-padL)/(W-padL-6));if(f>=info.fmin&&f<=info.fmax){
   const i=Math.round((n-1)*Math.log(f/info.fmin)/Math.log(info.fmax/info.fmin));g.fillStyle='rgba(255,255,255,.5)';g.fillRect(touchX,6,1,H-padB-6);
   g.fillStyle='#fff';g.beginPath();g.arc(touchX,Y(Math.max(bot,s[i])),3,0,7);g.fill();
   $('read').textContent=fmtHz(f)+'   '+note(f)+'   '+s[i].toFixed(1)+' dB';}}}
 requestAnimationFrame(draw);}
setMode(mode);requestAnimationFrame(draw);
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
            pump.stopThread (2000);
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

        struct Client { std::unique_ptr<StreamingSocket> s; bool audio = false, spec = false, dead = false; };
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
            HQSpectrum::get().users = sp + (int) appWatchers.load();
            nAudio = a; nSpec = sp;
        }

    public:
        std::atomic<int> appWatchers { 0 };   // the big analyzer window inside the app
        void setAppWatching (bool on) { appWatchers += on ? 1 : -1; HQSpectrum::get().users = nSpec.load() + appWatchers.load(); }

    private:
        static bool sendAll (StreamingSocket& s, const void* d, int n)
        {
            auto* p = static_cast<const char*> (d);
            while (n > 0)
            {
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

        // accepts connections; plain HTTP gets the page, /ws becomes a stream client
        void run() override
        {
            while (! threadShouldExit())
            {
                if (listener->waitUntilReady (true, 200) <= 0) continue;
                std::unique_ptr<StreamingSocket> s (listener->waitForNextConnection());
                if (s == nullptr) { if (threadShouldExit()) break; continue; }
                String req;
                char buf[2048];
                auto t0 = Time::getMillisecondCounter();
                while (! req.contains ("\r\n\r\n") && req.length() < 16000 && Time::getMillisecondCounter() - t0 < 3000)
                {
                    if (s->waitUntilReady (true, 500) <= 0) continue;
                    auto n = s->read (buf, sizeof (buf), false);
                    if (n <= 0) break;
                    req += String::fromUTF8 (buf, n);
                }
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
                    auto json = "{\"rate\":" + String ((int) AudioTap::get().sampleRate.load()) + ",\"points\":" + String (HQSpectrum::points)
                              + ",\"fmin\":" + String (HQSpectrum::fMin) + ",\"fmax\":" + String (HQSpectrum::fMax) + "}";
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
                int lastFrame = -1;
                while (! threadShouldExit())
                {
                    wait (10);
                    bool anyAudio = owner.nAudio.load() > 0, anySpec = owner.nSpec.load() > 0;
                    int frames = anyAudio ? AudioTap::get().read (pcm, 4096) : 0;
                    bool sendSpec = false;
                    auto now = Time::getMillisecondCounterHiRes();
                    if (anySpec && now - lastSpec > 33.0)
                    {
                        lastSpec = now;
                        lastFrame = HQSpectrum::get().update (db, hold);
                        specMsg.assign ((size_t) HQSpectrum::points * 2 + 1 + 12, 0);      // + 3 peaks x (Hz, dB) as float32
                        specMsg[0] = 2;
                        for (int i = 0; i < HQSpectrum::points; ++i)
                        {
                            specMsg[(size_t) i + 1] = (int16) jlimit (-32000, 32000, (int) std::lround (db[(size_t) i] * 100.0f));
                            specMsg[(size_t) (i + HQSpectrum::points) + 1] = (int16) jlimit (-32000, 32000, (int) std::lround (hold[(size_t) i] * 100.0f));
                        }
                        auto pk = HQSpectrum::get().getPeaks();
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
                            // anything from the device (a close, a ping): read it; nothing = still there
                            if (c->s->waitUntilReady (true, 0) > 0)
                            {
                                char tmp[512];
                                auto n = c->s->read (tmp, sizeof (tmp), false);
                                if (n <= 0 || ((uint8) tmp[0] & 0x0f) == 0x8) { c->dead = true; changed = true; continue; }
                            }
                            bool ok = true;
                            if (c->audio && frames > 0) ok = sendFrame (*c->s, audioMsg.data(), audioMsg.size(), true);
                            if (ok && c->spec && sendSpec) ok = sendFrame (*c->s, specMsg.data(), specMsg.size() * 2, true);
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
        g.setColour (Colour (0xff111216));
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
                            float mouseX, int smoothSteps, bool showHold)
{
    auto& c = P();
    const float top = -6.0f, bot = -96.0f;
    auto plot = r.withTrimmedLeft (40.0f).withTrimmedBottom (22.0f).withTrimmedRight (8.0f);
    auto X = [&] (float hz) { return plot.getX() + plot.getWidth() * std::log (hz / HQSpectrum::fMin) / std::log (HQSpectrum::fMax / HQSpectrum::fMin); };
    auto Y = [&] (float d) { return plot.getY() + plot.getHeight() * (top - jlimit (bot, top, d)) / (top - bot); };
    g.setFont (FontOptions (11.0f));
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
    g.setFont (FontOptions (11.0f, Font::bold));
    for (auto& pk : HQSpectrum::get().getPeaks())
    {
        if (pk.hz <= 0 || pk.db < bot + 20.0f) continue;
        auto f = pk.hz;
        auto i = jlimit (0, n - 1, (int) std::lround (HQSpectrum::indexOf (f)));
        auto pt = Point<float> (X (f), Y (s[(size_t) i]));
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (5.0f, 5.0f).withCentre (pt));
        auto t = fmt (f) + "  " + HQSpectrum::noteName (f) + "  " + String (pk.db, 1) + " dB";
        auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (11.0f, Font::bold), t) + 12.0f;
        auto box = Rectangle<float> (pt.x - w / 2, pt.y - 24.0f, w, 16.0f);
        g.setColour (Colour (0xff121316).withAlpha (0.85f)); g.fillRoundedRectangle (box, 4.0f);
        g.setColour (Colours::white); g.drawText (t, box, Justification::centred);
    }
    if (mouseX >= plot.getX() && mouseX <= plot.getRight())
    {
        auto f = HQSpectrum::fMin * std::pow (HQSpectrum::fMax / HQSpectrum::fMin, (mouseX - plot.getX()) / plot.getWidth());
        auto i = jlimit (0, n - 1, (int) std::lround (HQSpectrum::indexOf (f)));
        g.setColour (Colours::white.withAlpha (0.5f)); g.fillRect (mouseX, plot.getY(), 1.0f, plot.getHeight());
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre ({ mouseX, Y (s[(size_t) i]) }));
        auto t = fmt (f) + "    " + HQSpectrum::noteName (f) + "    " + String (s[(size_t) i], 1) + " dB";
        auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (13.0f, Font::bold), t) + 16.0f;
        auto box = Rectangle<float> (jlimit (plot.getX(), plot.getRight() - w, mouseX + 10.0f), plot.getY() + 6.0f, w, 22.0f);
        g.setColour (Colour (0xff121316).withAlpha (0.9f)); g.fillRoundedRectangle (box, 5.0f);
        g.setColour (Colours::white); g.setFont (FontOptions (13.0f, Font::bold)); g.drawText (t, box, Justification::centred);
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
            g.setColour (c.text); g.setFont (FontOptions (16.0f, Font::bold));
            g.drawText ("Scan with the phone's camera", head.removeFromTop (22), Justification::centredLeft);
            g.setColour (c.text3); g.setFont (FontOptions (12.0f));
            g.drawText ("The phone must be on the same Wi-Fi as this Mac. Nothing leaves your network.", head, Justification::centredLeft);
            r.removeFromBottom (44);
            auto left = r.removeFromLeft (r.getWidth() / 2).reduced (8, 0), right = r.reduced (8, 0);
            auto card = [&] (Rectangle<int> a, const Image& img, const String& title, const String& sub, const String& url)
            {
                g.setColour (c.bg2); g.fillRoundedRectangle (a.toFloat(), 10.0f);
                auto in = a.reduced (14);
                g.setColour (c.text); g.setFont (FontOptions (14.0f, Font::bold));
                g.drawText (title, in.removeFromTop (20), Justification::centred);
                g.setColour (c.text3); g.setFont (FontOptions (11.5f));
                g.drawText (sub, in.removeFromTop (16), Justification::centred);
                auto urlArea = in.removeFromBottom (36);
                if (img.isValid() && s.isRunning())
                {
                    auto q = in.reduced (4).withSizeKeepingCentre (jmin (in.getWidth(), in.getHeight()) - 8, jmin (in.getWidth(), in.getHeight()) - 8);
                    g.drawImage (img, q.toFloat(), RectanglePlacement::centred);
                }
                g.setColour (c.text2); g.setFont (FontOptions (11.0f));
                g.drawText (s.isRunning() ? url : String ("sharing is off"), urlArea.removeFromTop (16), Justification::centred, true);
            };
            card (left, qrL, "Listen", "the master mix plays on the device", s.url (true));
            card (right, qrS, "Analyzer", "every frequency, touch for Hz / note / dB", s.url (false));
            g.setColour (c.text2); g.setFont (FontOptions (12.0f));
            g.drawText (s.isRunning() ? String (s.numListening()) + " listening   " + String (s.numWatching()) + " watching the analyzer"
                                      : String ("Not sharing"), getLocalBounds().reduced (20).removeFromBottom (32), Justification::centredLeft);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (20);
            auto bottom = r.removeFromBottom (32);
            stopB.setBounds (bottom.removeFromRight (130));
            bottom.removeFromRight (8);
            copyS.setBounds (bottom.removeFromRight (120));
            bottom.removeFromRight (8);
            copyL.setBounds (bottom.removeFromRight (110));
        }
        Image qrL, qrS;
        UI::FlatButton stopB { "Stop sharing" }, copyL { "Copy Listen link" }, copyS { "Copy Analyzer link" };
    };
    Content* content = nullptr;
    void timerCallback() override { if (isVisible()) content->repaint(); }
};

//==============================================================================
// The big analyzer (double-click the master's small one): the detailed curve + LUFS, Esc / double-click closes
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
    HQSpectrumWindow() : DocumentWindow ("Master spectrum", P().bg0, DocumentWindow::closeButton | DocumentWindow::maximiseButton, true)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (view = new View(), false);
        setResizable (true, true);
        auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay();
        setBounds ((d != nullptr ? d->userArea : Rectangle<int> (0, 0, 1400, 900)).reduced (40));
    }
    void visibilityChanged() override
    {
        if (isVisible() == watching) return;
        watching = isVisible();
        StreamNet::Server::get().setAppWatching (watching);
        if (watching) startTimerHz (30); else stopTimer();
    }
    void closeButtonPressed() override { setVisible (false); }

private:
    struct View : public Component
    {
        View()
        {
            setWantsKeyboardFocus (true);
            for (auto* b : { &holdB, &smoothB, &freezeB }) { addAndMakeVisible (b); b->setClickingTogglesState (b != &smoothB); }
            holdB.setToggleState (true, dontSendNotification);
            smoothB.onClick = [this] { smoothIdx = (smoothIdx + 1) % 4; const char* t[] = { "Smooth off", "Smooth 1/12", "Smooth 1/6", "Smooth 1/3" }; smoothB.setButtonText (t[smoothIdx]); };
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (24).removeFromTop (30);
            freezeB.setBounds (r.removeFromRight (80)); r.removeFromRight (6);
            smoothB.setBounds (r.removeFromRight (110)); r.removeFromRight (6);
            holdB.setBounds (r.removeFromRight (70));
        }
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff121316));
            auto r = getLocalBounds().reduced (24);
            auto head = r.removeFromTop (30);
            g.setColour (P().text); g.setFont (FontOptions (18.0f, Font::bold));
            g.drawText ("Master spectrum", head, Justification::centredLeft);
            auto& lm = LoudnessMeter::get();
            g.setColour (P().text2); g.setFont (FontOptions (13.0f));
            g.drawText ("Short-term " + (lm.shortTerm > -70 ? String (lm.shortTerm, 1) : String ("-inf")) + " LUFS    Integrated "
                        + (lm.integrated > -70 ? String (lm.integrated, 1) : String ("-inf")) + " LUFS    True peak "
                        + (lm.truePeakDb > -70 ? String (lm.truePeakDb, 1) : String ("-inf")) + " dBTP",
                        head.withTrimmedLeft (200).withTrimmedRight (290), Justification::centredLeft);
            r.removeFromTop (12);
            const int steps[] = { 0, 4, 9, 17 };      // ~1/12, 1/6, 1/3 octave on the 1024-point scale
            drawHQSpectrum (g, r.toFloat(), db, hold, mouseX, steps[smoothIdx], holdB.getToggleState());
        }
        void mouseMove (const MouseEvent& e) override { mouseX = (float) e.x; }
        void mouseDrag (const MouseEvent& e) override { mouseX = (float) e.x; }
        void mouseExit (const MouseEvent&) override { mouseX = -1; }
        void mouseDoubleClick (const MouseEvent&) override { if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->setVisible (false); }
        bool keyPressed (const KeyPress& k) override
        {
            if (k.isKeyCode (KeyPress::escapeKey)) { if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->setVisible (false); return true; }
            return false;
        }
        std::vector<float> db, hold;
        float mouseX = -1;
        int smoothIdx = 1;
        UI::FlatButton holdB { "Hold" }, smoothB { "Smooth 1/12" }, freezeB { "Freeze" };
    };
    View* view = nullptr;
    bool watching = false;
    void timerCallback() override
    {
        LoudnessMeter::get().update();
        std::vector<float> d, h;
        HQSpectrum::get().update (d, h);
        if (! view->freezeB.getToggleState()) { view->db = std::move (d); view->hold = std::move (h); }
        view->repaint();
    }
};
