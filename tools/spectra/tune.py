# Calibrate native family colours so each world's area-mean colour has the chromaticity its
# measured spectrum gives (spec/eye.py), keeping each map's luminance. Bases from the world with
# the default haze (or the family's only world); haze filters from the hazier sibling.
import re, subprocess, numpy as np, sys, os
from PIL import Image
E=os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../..')); S=sys.argv[-1] if len(sys.argv) > 1 and os.path.isdir(sys.argv[-1]) else os.path.join(E, 'build-' + os.environ.get('USER', 'user'), 'tune')
TARGET={'jupiter':[0.511,0.506,0.411],'saturn':[0.542,0.476,0.318],'uranus':[0.361,0.551,0.591],
        'neptune':[0.267,0.471,0.591],'titan':[0.279,0.216,0.118]}
BASE={'ammonia':'jupiter','methane':'neptune','hydrocarbon':'titan'}
HAZE={'ammonia':('saturn',0.45),'methane':('uranus',0.5)}
lin=lambda c:np.where(c<=0.04045,c/12.92,((c+0.055)/1.055)**2.4)
enc=lambda c:np.where(c<=0.0031308,12.92*c,1.055*np.clip(c,0,1)**(1/2.4)-0.055)
Yw=np.array([0.2126,0.7152,0.0722])
def chroma(c): c=np.array(c,float); return c/(c@Yw)
def measure(w):
  subprocess.run([E+'/build-'+os.environ.get('USER','user')+'/ecumene','bake',f'{E}/worlds/giants/{w}.toml','-o',f'{S}/t_{w}','--size','256','--no-exr','--solver-res','128'],check=True,capture_output=True)
  a=lin(np.asarray(Image.open(f'{S}/t_{w}/{w}_albedo_equirect.png').convert('RGB')).astype(float)/255); h=a.shape[0]
  wt=np.cos((0.5-(np.arange(h)+0.5)/h)*np.pi)[:,None,None]
  return (a*wt).sum((0,1))/(wt.sum()*a.shape[1])
src=open(E+'/src/flow/giant.cpp').read()
pat=re.compile(r'\{"(\w+)", "(\w{6})", "(\w{6})", "(\w{6})", "(\w{6})", \{([\d., ]+)\}\}')
def table(s): return {m.group(1):[m.group(2),m.group(3),m.group(4),m.group(5),[float(x) for x in m.group(6).split(',')]] for m in pat.finditer(s)}
def write(t):
  global src
  def rep(m):
    n=m.group(1); z,b,p,st,h=t[n]
    return '{"%s", "%s", "%s", "%s", "%s", {%s}}'%(n,z,b,p,st,', '.join('%.3g'%x for x in h))
  src=pat.sub(rep,src); open(E+'/src/flow/giant.cpp','w').write(src)
  subprocess.run(['cmake','--build',E+'/build-'+os.environ.get('USER','user'),'-j2'],check=True,capture_output=True)
def scale_hex(h,k):
  c=lin(np.array([int(h[i:i+2],16) for i in (0,2,4)])/255)*k
  return ''.join('%02x'%int(round(v)) for v in np.clip(enc(c)*255,0,255))
os.makedirs(S, exist_ok=True)
ZONES='--zones' in sys.argv
for it in range(int(sys.argv[1]) if len(sys.argv)>1 and sys.argv[1].isdigit() else 3):
  t=table(src); report=[]
  for fam,w in BASE.items():
    m=measure(w); k=(chroma(TARGET[w])/chroma(m))**0.6
    if it==0 and ZONES:   # zones and poles take the spectrum's hue at their own lightness
      for j in (0,2):
        c=lin(np.array([int(t[fam][j][i:i+2],16) for i in (0,2,4)])/255)
        tc=chroma(TARGET[w])**(0.0 if j==0 else 1.0)   # zones white: fresh ammonia, methane or haze ice, sunlit
        t[fam][j]=scale_hex(t[fam][j],chroma(tc/(tc@Yw))/chroma(c))
    if it>0 or not ZONES:       # the belts carry what the mean still lacks
      t[fam][:4]=[scale_hex(h,k) for h in t[fam][:4]]   # one factor: the palette's own contrasts kept
    report.append('%s b/r %.2f->%.2f'%(w,m[2]/m[0],TARGET[w][2]/TARGET[w][0]))
  write(t)
  for fam,(w,hz) in HAZE.items():
    m=measure(w); k=(chroma(TARGET[w])/chroma(m))**0.6
    e=(hz-0.2)/0.25; f=np.array(t[fam][4])*(k**(1/2.2))**(1/e); t[fam][4]=list(f/f.max())
    report.append('%s b/r %.2f->%.2f'%(w,m[2]/m[0],TARGET[w][2]/TARGET[w][0]))
  write(t)
  print('iter',it,'; '.join(report)); sys.stdout.flush()
print(table(src))
