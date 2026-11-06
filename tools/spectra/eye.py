# Karkoschka 1994 full-disc albedo -> the colour an eye adapted to sunlight sees.
# CIE 1931 2-deg CMFs: Wyman, Sloan & Shirley 2013 multi-lobe fit. Sun: 5778 K blackbody.
import numpy as np, sys, os
def g(x,m,s1,s2): return np.exp(-0.5*((x-m)/np.where(x<m,s1,s2))**2)
def cmf(l):
  x=1.056*g(l,599.8,37.9,31.0)+0.362*g(l,442.0,16.0,26.7)-0.065*g(l,501.1,20.4,26.2)
  y=0.821*g(l,568.8,46.9,40.5)+0.286*g(l,530.9,16.3,31.1)
  z=1.217*g(l,437.0,11.8,36.0)+0.681*g(l,459.0,26.0,13.8)
  return np.stack([x,y,z],1)
def sun(l):
  l=l*1e-9; return 1/(l**5*(np.exp(6.62607e-34*2.998e8/(l*1.381e-23*5778))-1))
M=np.array([[3.2406,-1.5372,-0.4986],[-0.9689,1.8758,0.0415],[0.0557,-0.2040,1.0570]])
def enc(c): c=np.clip(c,0,1); return np.where(c<=0.0031308,12.92*c,1.055*c**(1/2.4)-0.055)
def load(f):
  rows=[]
  for line in open(f):
    p=line.split()
    try: rows.append((float(p[0]),float(p[3])))
    except: pass
  return np.array(rows)
for n in sys.argv[1:]:
  d=load(os.path.join(os.path.dirname(os.path.abspath(__file__)), f'karkoschka1994_{n}.txt')); l=d[:,0]; a=d[:,1]
  m=(l>=380)&(l<=780); l,a=l[m],a[m]; w=cmf(l)*sun(l)[:,None]
  white=M@w.sum(0); rgb=(M@(w*a[:,None]).sum(0))/white   # von Kries to the sun's white, linear
  Y=(w[:,1]*a).sum()/w[:,1].sum()
  lam=rgb*1.5   # a Lambert sphere's geometric albedo is 2/3 its albedo
  print('%-8s p_V(Y) %.3f  linear rgb %s  b/r %.2f  sRGB(p) %s  sRGB(Lambert) %s'%(n,Y,np.round(rgb,3),rgb[2]/rgb[0],
        (enc(rgb)*255).round().astype(int),(enc(lam)*255).round().astype(int)))
