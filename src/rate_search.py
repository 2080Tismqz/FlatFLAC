"""Restore low-shift lattice choices when the candidate proposal window degenerates."""
import numpy as np
from src.native_bridge import rust_render,setup
from src.flat_lattice import choose_lagrangian
from src.flac_pack import packets

def trial(a,cap,key,n,fs,b,h,engine=rust_render):
    k=np.minimum(2*cap,key).astype('i')
    z,e,_=engine(a,cap,k,b)
    header,frames=packets(z.reshape(-1,2)[:n],fs,b,1)
    if len(header)!=h:raise ValueError('header mismatch')
    return k,np.fromiter(map(len,frames),'i8'),e

def solve(k,mask,rates,mse,sig,n,fs,h,size,extras):
    kk=np.vstack([k]+[t[0] for t in extras])
    r=np.vstack([rates]+[t[1] for t in extras])
    e=np.concatenate([mse]+[t[2][None] for t in extras])
    valid=np.vstack([mask]+[~(kk[:i]==kk[i]).any(0) for i in range(len(k),len(kk))])
    c,res=choose_lagrangian(r,e,sig.astype('f').astype('d'),n,fs,h,size*fs/125/n,mask=valid)
    j=np.arange(len(c))
    return kk[c,j],res,e[c,j]
