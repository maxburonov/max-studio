import sys,re
G,OUT=sys.argv[1],sys.argv[2]
h=open(OUT+'/324_chain_rich.html').read()
a=h.index('<div class="detail">'); s=h.index('<script>',a)
data=open(G+'/data.js').read(); mod=open(G+'/mod.js').read(); tune=open(G+'/tune.js').read()
cards=['tune','tone','dyn','color','tame','air','space']
BAR='''<div class="sbar"><span class="sb gear">⚙</span><span class="sb an"><i></i>Analysis</span><span class="sb">Listen again</span><span class="sp"></span><span class="st">Input <b>−3.2 dB</b></span><span class="st">Output <b>0.0 dB</b></span><span class="st">Mix <b>100 %</b></span></div><div class="grain"></div>'''
CSS='''.sbar{position:absolute;left:30px;right:30px;bottom:14px;height:40px;display:flex;align-items:center;gap:10px;font-size:12px;color:#c5cde6}.sb{padding:9px 14px;border-radius:12px;background:#12141b;border:1px solid #1f2230;display:flex;align-items:center;gap:8px}.sb.gear{padding:9px 12px}.sb.an i{width:14px;height:14px;border-radius:50%;background:radial-gradient(circle,#fff 0 1px,transparent 1.5px) 0 0/4px 4px,radial-gradient(circle at 40% 35%,#6f8cff,#1636c9);display:inline-block}.sp{flex:1}.st{color:#7a85a8;padding:0 14px;border-left:1px solid #1f2230}.st b{color:#fff;font-weight:500;margin-left:6px}
.grain{position:absolute;inset:0;pointer-events:none;opacity:.07;mix-blend-mode:overlay;background-image:url("data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' width='160' height='160'><filter id='n'><feTurbulence type='fractalNoise' baseFrequency='.9' numOctaves='2' stitchTiles='stitch'/></filter><rect width='160' height='160' filter='url(%23n)'/></svg>")}'''
def fin(x):
    x=x.replace('height:774px;','height:830px;').replace('top:236px;bottom:30px','top:236px;bottom:70px').replace('</style>',CSS+'</style>',1)
    i=x.index('<div class="detail"');j=x.rindex('</div>',0,x.index('<script>',i))
    return x[:j]+BAR+x[j:]
xt=h[:a]+'<div class="detail" id="det"></div>\n</div>\n'+h[s:]
xt=xt.replace('</body>',f'<script>{data}</script><script>{mod}</script><script>{tune}</script><script>buildTune(document.getElementById("det"))</script></body>')
open(f'{OUT}/324_mod_tune.html','w').write(fin(xt))
for k in cards[1:]:
    x=h[:a]+'<div class="detail" id="det"></div>\n</div>\n'+h[s:]
    x=x.replace('class="c on"','class="c"').replace(f'class="c" data-k="{k}"',f'class="c on" data-k="{k}"').replace(f'class="c off" data-k="{k}"',f'class="c on" data-k="{k}"')
    x=x.replace('</body>',f'<script>{data}</script><script>{mod}</script><script>buildModule("{k}",document.getElementById("det"))</script></body>')
    open(f'{OUT}/324_mod_{k}.html','w').write(fin(x))
print('ok')
