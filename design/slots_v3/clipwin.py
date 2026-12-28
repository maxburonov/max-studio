import subprocess
from PIL import Image, ImageDraw, ImageFont
F=lambda s,b=0: ImageFont.truetype('/usr/share/fonts/truetype/liberation/LiberationSans-%s.ttf'%('Bold' if b else 'Regular'),s)
sl=lambda p,v:f'<b class=tr><i style="width:{p}%"></i><q style="left:{p}%"></q></b><em>{v}</em>'
st=lambda v:f'<span class=st><u>−</u>{v}<u>+</u></span>'
dd=lambda v:f'<span class=dd>{v}<svg width=11 height=7 viewBox="0 0 11 7" fill=none stroke="#d0d0d0" stroke-width=2><path d="M1 1l4.5 4.5L10 1"/></svg></span>'
R=lambda n,c:f'<p><s>{n}</s>{c}</p>'
h='''<!doctype html><meta charset=utf-8><style>*{box-sizing:border-box;margin:0}html{overflow:hidden}body{width:430px;height:680px;background:#4a4a4a;border-radius:12px;color:#ececec;font:16px "Liberation Sans"}
.t{height:42px;background:#3a3a3a;text-align:center;line-height:42px;font-weight:bold;position:relative}.t:before{content:"";position:absolute;left:14px;top:14px;width:14px;height:14px;border-radius:7px;background:#ff5f57}
.m{padding:14px}.c{display:flex;gap:8px;margin-bottom:12px}.c div{flex:1;background:#5e5e5e;border-radius:7px;text-align:center;font-weight:bold;font-size:15px;line-height:33px;color:#dcdcdc}
h4{font-size:16px;margin:10px 0 5px}.k{background:#383838;border-radius:10px;padding:5px 12px}p{height:36px;display:flex;align-items:center}s{text-decoration:none;flex:1}em{font-style:normal;color:#cfcfcf;width:82px;text-align:right}
.tr{display:block;position:relative;width:130px;height:6px;border-radius:3px;background:#222}.tr i{position:absolute;height:6px;border-radius:3px;background:#dcdcdc}.tr q{quotes:none;position:absolute;top:-6px;margin-left:-9px;width:18px;height:18px;border-radius:9px;background:#f0f0f0}
.st{display:flex;justify-content:space-between;width:144px;background:#5e5e5e;border-radius:7px;line-height:28px;padding:0 10px}.st u{text-decoration:none;color:#cfcfcf}.dd{display:flex;justify-content:space-between;align-items:center;width:176px;background:#5e5e5e;border-radius:7px;line-height:28px;padding:0 10px}.v{color:#cfcfcf}</style>'''
h+='<div class=t>Clip · Lead Vox 3</div><div class=m><div class=c><div>Mute</div><div>Loop</div><div>Reverse</div></div><h4>Sound</h4><div class=k>'
h+=R('Gain',sl(66,'+3.0 dB'))+R('Transpose',st('+2'))+R('Fine tune',st('0 ct'))+R('Channels',dd('Mono'))
h+='</div><h4>Time</h4><div class=k>'+R('Quantize',dd('Off'))+R('Delay',st('0 ms'))+R('Fade in',st('20 ms'))+R('Fade out',st('60 ms'))
h+='</div><h4>Analysis</h4><div class=k>'+R('Loudness','<span class=v>-23.0 LUFS · peak -20.0</span>')+R('Tempo','<span class=v>92.0 BPM</span>')+R('Key','<span class=v>C minor</span>')
h+='</div><div class=c style="margin:16px 0 0"><div>Auto FX…</div><div>Stem Split…</div><div>Bounce</div></div></div>'
open('cw.html','w').write(h)
subprocess.run(['google-chrome','--headless','--no-sandbox','--disable-gpu','--window-size=430,680','--screenshot=cw.png','file:///tmp/sl/cw.html'],stderr=subprocess.DEVNULL)
W=354; i1=Image.open('i1.png').convert('RGB').crop((0,36,W,1440)); cw=Image.open('cw.png').convert('RGB')
o=Image.new('RGB',(2*W+430+100,1404+100),(24,24,24)); d=ImageDraw.Draw(o)
for x,t,u in ((20,'Trek tanlangan',''),(40+W,'Klip tanlangan','inspector o\'zgarmaydi'),(80+2*W,'Klip sozlamalari','alohida oyna: F1 yoki o\'ng tugma')):
    d.text((x,14),t,font=F(24,1),fill=(255,)*3); d.text((x,46),u,font=F(18),fill=(175,)*3)
o.paste(i1,(20,80)); o.paste(i1,(40+W,80)); o.paste(cw,(80+2*W,80))
o.save('/home/claude/wt/next/design/inspector_v2.png')
