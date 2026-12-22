"""Bound rate extrapolation by verifying a third pilot if more than two intervals away."""
import numpy as np
from src.flat_lattice import build_options

def propose(sig,cap,bits,fs,target,measure,mode='adaptive',beta=.8):
    if not np.isfinite(target) or target<=0:raise ValueError('Invalid target')
    base=-np.log2(np.mean((sig.astype('d')+1e-7)**(-beta),axis=1))
    base+= (24 if bits==24 else 12)-np.median(base)
    lower,upper,span=(8,36,5) if bits==24 else (2,20,3)
    calls=[]
    def trial(offset):
        k=np.minimum(np.clip(np.rint(base+offset).astype('i'),lower,upper),2*cap)
        rate=measure(k)
        calls.append((float(offset),float(rate)))
        return rate
    r0=trial(0)
    step=-span if r0<target else span
    r1=trial(step)
    slope=max((r0-r1)/step,fs/4000.)
    raw=(r0-target)/slope
    bias=float(np.clip(raw,-24 if mode=='wide' else -14,24 if mode=='wide' else 14))
    if mode=='adaptive' and abs(raw)>2*span:
        r2=trial(bias)
        local=(r1-r2)/(bias-step)
        if local>0:
            bias+=float(np.clip((r2-target)/local,-span,span))
    return build_options(base+bias,cap,bits),calls,bias
