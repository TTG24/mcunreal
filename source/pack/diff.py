# diff.py A B: compares the pictures k_A_* and k_B_* of test u3
import os, sys; from PIL import Image, ImageChops, ImageStat
L='G:/minecraftunreal/dev/wip/ultragame/look/'; A,B=sys.argv[1:3]
for s in 'fa fb fc fd ua ub uc ud'.split():
    p,q=L+f'k_{A}_{s}.png',L+f'k_{B}_{s}.png'
    if not (os.path.exists(p) and os.path.exists(q)): print(s,'none'); continue
    d=ImageChops.difference(Image.open(p).convert('RGB'),Image.open(q).convert('RGB')).convert('L'); h=d.histogram(); n=sum(h); print(s,'mean %.3f'%ImageStat.Stat(d).mean[0],'over 16: %.3f %%'%(100*sum(h[17:])/n))
