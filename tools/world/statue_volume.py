# Turns a statue model (.glb, upright, facing +x) into the solid cell volume the generator builds from (assets/world/colossus.vol).
# Needs numpy, scipy and trimesh.
# usage: python3 statue_volume.py in.glb out.vol height_cells
import sys, struct, numpy as np, trimesh
from scipy import ndimage as nd
m = trimesh.load(sys.argv[1], force='mesh'); N = int(sys.argv[3]); S = 2
v = m.vertices.copy(); lo, hi = v.min(0), v.max(0); print('size', hi-lo, len(m.faces))
cell = (hi[1]-lo[1])/(N*S); pad = 4
dims = np.ceil((hi-lo)/cell).astype(int)+2*pad
occ = np.zeros(dims, bool)
tri = (v[m.faces]-lo)/cell+pad
e = np.max([np.linalg.norm(tri[:,1]-tri[:,0],axis=1),np.linalg.norm(tri[:,2]-tri[:,0],axis=1),np.linalg.norm(tri[:,2]-tri[:,1],axis=1)],axis=0)
for k in range(1, int(np.ceil(e.max()*2))+2):
    sel = tri[(np.ceil(e*2).astype(int)+1)==k]
    if not len(sel): continue
    for i in range(k+1):
        for j in range(k+1-i):
            a,b=i/k,j/k; p=sel[:,0]*(1-a-b)+sel[:,1]*a+sel[:,2]*b
            q=np.floor(p).astype(int); occ[q[:,0],q[:,1],q[:,2]]=True
occ = nd.binary_closing(occ, iterations=2)
solid = nd.binary_fill_holes(occ)
for ax in range(3):   # what an open underside left hollow
    f = np.stack([nd.binary_fill_holes(s) for s in np.moveaxis(solid,ax,0)]) ; solid = np.moveaxis(f,0,ax) if ax==1 else solid
solid = nd.binary_erosion(solid)
d = nd.gaussian_filter(solid.astype(np.float32), 0.9)
D = (np.array(d.shape)+S-1)//S*S; d = np.pad(d, [(0,D[i]-d.shape[i]) for i in range(3)])
d = d.reshape(D[0]//S,S,D[1]//S,S,D[2]//S,S).mean((1,3,5))
g = np.clip(np.round(d*15),0,15).astype(np.uint8)          # [x,y,z]
print('grid', g.shape, 'fill', (g>7).mean())
flat = g.transpose(1,2,0).ravel()                            # x fastest, then z, then y
ch = np.flatnonzero(np.diff(flat))+1; st = np.r_[0,ch]; ln = np.diff(np.r_[st,len(flat)]); out = bytearray()
for s,l in zip(st,ln):
    val=int(flat[s])
    while l>0:
        if l<=15: out.append(val|(l<<4)); l=0        # a short run: its length in the high nibble
        else: r=min(l,65535); out += bytes([val]) + struct.pack('<H', r); l-=r
open(sys.argv[2],'wb').write(struct.pack('<4sHHHH', b'VOL1', *g.shape, pad//S)+out); print(len(out))
from PIL import Image
s=g>7; imgs=[]
for ax,fl in ((2,True),(0,False)):
    a = np.moveaxis(s,ax,2); a = a[:,:,::-1] if fl else a
    dep = np.where(a.any(2), a.argmax(2), a.shape[2]); gy,gx=np.gradient(dep.astype(float)); im = np.clip(140-gx*25+gy*25,20,255)*(dep<a.shape[2])
    if ax==0: im=im
    imgs.append(np.flipud((im if ax==2 else im).T if ax==2 else im).astype(np.uint8))
h=max(i.shape[0] for i in imgs); imgs=[np.pad(i,((0,h-i.shape[0]),(0,8))) for i in imgs]
Image.fromarray(np.hstack(imgs)).resize((sum(i.shape[1] for i in imgs)*3,h*3)).save(sys.argv[2]+'.png')
