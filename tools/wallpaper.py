"""Aster · 远潮. Procedural desktop artwork, no network input."""
import sys, pathlib, math, random
from PIL import Image,ImageDraw,ImageFilter
import numpy as np
p=pathlib.Path(sys.argv[1])/'media';p.mkdir(exist_ok=True)
r=random.Random(2016);rng=np.random.default_rng(811)
w,h=1280,800;horizon=451
X=np.arange(w);Y=np.arange(h)[:,None]
def gradient(keys,at):
    return np.stack([np.interp(at,[a[0] for a in keys],[(a[1]>>bit)&255 for a in keys]) for bit in [16,8,0]],axis=-1)
def img(ar):return Image.fromarray(np.uint8(ar.clip(0,255)))
def rgb(c):return ((c>>16)&255,(c>>8)&255,c&255)
def mix(a,b,m):return a+(b-a)*m[:,:,None]
base=gradient([(0,0x292d66),(96,0x4e509c),(211,0x9684c1),(305,0xf4a6ab),(398,0xffbd91),(462,0xffddb2)],Y+X*0.)
sx,sy=858,309;R=np.hypot(X-sx,Y-sy)
base=mix(base,np.array([255,178,117]),np.exp(-R**2/109000)*.5)
base=mix(base,np.array([255,225,163]),np.exp(-R**2/16800)*.91)
base=mix(base,np.array([255,249,218]),np.clip((74-R)*1.3,0,1))
def noise2(lx,ly):
    return np.asarray(Image.fromarray(rng.random((ly,lx)).astype('float32')).resize((w,h),Image.Resampling.BICUBIC))
cloud=sum((noise2(6*i,27*i)-.5)/i**.8 for i in [1,2,4,8,16])
base=mix(base,np.array([255,182,169]),np.clip(cloud-.12,0,.8)*np.exp(-((Y-243)/160)**2)*.5)
base=mix(base,np.array([255,218,176]),np.clip(cloud-.39,0,1)*np.exp(-((Y-297)/112)**2)*1.8)
sky=img(base);draw=ImageDraw.Draw(sky,'RGBA');
for _ in range(206):
    x=r.randrange(w);y=r.randrange(17,261);s=r.random()**4*1.4;alpha=int((1-y/300)*r.randint(60,215));draw.ellipse((x-s,y-s,x+s,y+s),(255,249,225,alpha))
    if s>1.17:draw.line((x,y-3,x,y+3),(255,248,232,129));draw.line((x-2,y,x+2,y),(255,248,232,95))
for x,y,l in [(486,122,95),(175,214,62)]:
    for j in range(l):draw.line((x+j,y-j*.43,x+j+2,y-j*.43-.86),(255,239,220,int((1-j/l)**2*160)))
for x,y,sz in [(694,283,8),(733,243,5),(744,236,3),(708,265,5),(693,259,3)]:
    draw.line((x-sz,y-2,x-2,y,x,y+2,x+sz//2,y-2,x+sz,y-3),(76,61,94,173),1)
land=np.array(sky,dtype=np.float32)
def ridge(points,begin,end,jitter,seed):
    prof=np.interp(X,np.linspace(0,w,len(points)),points)
    for i in [12,24,48,96,192,384,768]:prof+=np.interp(X,np.linspace(0,w,i),rng.normal(0,1,i))*jitter*(12/i)**.76
    t=np.clip((Y-prof)/np.maximum(42,horizon-prof),0,1)
    color=gradient([(0,begin),(1,end)],t)
    edge=np.interp(X,np.arange(w),prof)
    facet=np.zeros_like(t)
    for j in range(horizon):
        pos=X+np.maximum(j-prof,0)*.6
        facet[j]=np.interp(pos+9,X,edge)-np.interp(pos,X,edge)
    color+=((np.minimum(13,np.maximum(-9,facet*1.4)))*(1-t)**1.2)[:,:,None]*np.array([1,.6,.66]);
    land[:]=mix(land,color,np.clip(Y-prof+.35,0,1));return prof
ridge([335,348,305,292,331,286,272,318,338,300,326,310,336,367,343,356,373,340,313,336,296,312,300,255,269],0xbf7998,0xffc3a0,13,1)
ridge([298,310,334,318,352,341,331,340,395,379,328,353,379,366,401,388,380,411,393,375,383,360,326,334,328,285,258],0x915e93,0xe69ba3,10,2)
ridge([274,304,333,343,357,373,367,363,371,393,398,409,403,427,445,452,446,418,404,395,387,354,348,310,326],0x64538a,0xbe7e9e,9,3)
ridge([321,356,374,392,392,420,418,433,440,453,454,467,464,456,470,455,453,445,425,429,407,417,391,382,362,320],0x464173,0x99688f,6,4)
# Lake: reflect the actual peaks and the disk with depth-dependent ripple.
refl=land.copy();d=np.maximum(0,Y-horizon)/(h-horizon)
shoal=noise2(21,680)-.5;thin=noise2(67,510)-.5
u=np.clip(X+(shoal+thin)*50*(.11+d),0,w-1).astype(int)
v=np.clip(2*horizon-Y+(thin+shoal)*32*(.2+d),0,horizon-1).astype(int)
water=land[v,u];water=mix(water,gradient([(0,0xffbc9e),(.12,0xeb97a4),(.5,0x7768a7),(1,0x24294e)],d),.39+d*.55)
water+=((thin*.68+shoal)*np.maximum(3,(1-d)*12))[:,:,None]
land[horizon:]=water[horizon:]
im=img(land);draw=ImageDraw.Draw(im,'RGBA')
for i in range(1450):
    t=r.random()**1.5; y=horizon+t*(h-horizon);dx=r.gauss(0,34+85*t);x=sx+dx;sz=(1+r.random()**3*42)*(t+.18);a=round(r.uniform(13,210)*(1-t)*math.exp(-abs(dx)/(65+t*70)))
    draw.line((x-sz,y,x+sz,y),(255,241,189,a),1 if t<.58 else 2)
for i in range(560):
    x=r.randrange(1280);y=r.randrange(horizon,h);sz=r.random()**2*46+2;draw.line((x,y,x+sz,y),((255,199,180,r.randint(5,41)) if i%2 else (54,40,104,r.randint(6,38))))
for x,y,size in [(687,516,17),(632,493,7),(970,468,5)]:
    draw.polygon([(x-size,y),(x+size,y),(x+size*.6,y+.21*size),(x-size*.66,y+.21*size)],fill='#452f58');draw.line((x,y,x,y-size*1.95),fill='#523661');draw.polygon([(x-1,y-size*1.95),(x-size*.95,y-2),(x-1,y-2)],fill='#fff0ca');draw.polygon([(x+2,y-size*1.55),(x+size*.84,y-2),(x+2,y-2)],fill='#d96863')
    for j in range(size):draw.line((x-size*.5+r.uniform(-2,3),y+size*.35+j*2,x+r.uniform(1,size),y+size*.35+j*2),(63,43,95,75-j*3))
def pine(x,y,size,c):
    draw.line((x,y,x,y-size),fill=c,width=max(1,int(size/38)))
    for j in range(int(size*.56)):
        f=r.uniform(.05,1);radius=(.02+f*.2)*size*r.uniform(.6,1);k=y-size*(1-f*.83);draw.polygon([(x,k-size*.17),(x-radius,k+radius*.4),(x,k),(x+radius,k+radius*.4)],fill=c)
def coast(points,color,trees=0):
    profile=np.interp(X,[pt[0] for pt in points],[pt[1] for pt in points]);a,b=points[0][0],points[-1][0];
    for i in [20,39,80,160,400,800]:profile+=np.interp(X,np.linspace(0,w,i),rng.normal(0,1,i))*4*(20/i)**.57
    pts=[(x,profile[x]) for x in range(a,b,2)];base=points[-1][1] if a==0 else points[0][1]
    draw.polygon(pts+[(b,base),(a,base)],fill=color)
    if trees:
        for i in range(int((b-a)*.67)):
            x=r.randrange(a,b);ht=r.uniform(.1,1.0)*trees*max(0,(base-profile[x])/(max(1,max(base-profile[a:b]))))**.88
            if ht>=3:pine(x,profile[x]+1,ht,color)
coast([(0,392),(97,403),(189,430),(298,463),(404,469),(512,482)],'#403660',31)
coast([(921,497),(1018,480),(1120,435),(1247,388),(1280,380)],'#40365f',42)
coast([(0,404),(156,447),(206,498),(334,535),(456,558)],'#282949',69)
coast([(954,574),(1118,527),(1190,498),(1280,473)],'#242749',85)
coast([(0,480),(105,551),(215,600),(397,695),(594,760),(716,812)],'#161b36',139)
coast([(631,814),(842,764),(989,687),(1190,603),(1280,552)],'#111831',95)
for a,b,c in [(0,311,0x10152c),(980,1279,0x0b132a)]:
    for i in range(55):
        x=r.randrange(a,b);s=1-min(x,1280-x)/360;pine(x,821,52+305*s*r.uniform(.46,1.18),rgb(c))
# Mild paper grain. Keep pre-rendered art outside the source tree.
im=img(np.asarray(im,dtype=np.float32)+rng.normal(0,1.42,(h,w,1)))
im.save(p/'Tide.png',compress_level=5)
im.crop((0,82,w,607)).resize((1040,384),Image.Resampling.LANCZOS).save(p/'Ridge.png')
