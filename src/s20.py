import numpy as np

def extra(o,m,k,cap,mono=False):
    # k=2*cap is present even if the proposal window ends many steps earlier.
    # A high hit rate at this gap signals that the target window was too fine.
    step=2 if mono else 1
    last=np.max(np.where(m & (o<2*cap),o,0),axis=0)
    gap=2*cap-last
    edge=(k>=last)&(k>0)&(gap>step)
    if edge.mean()<.08:return None
    offsets=[step,2*step]
    if np.mean((k==2*cap)&(gap>3*step))>.15:offsets += [3*step,4*step]
    return np.stack([np.where(edge,np.minimum(last+d,2*cap),k) for d in offsets])

def improve(o,m,r,e,sig,total,header,goal,old,mono=False,ablation=False):
    j=np.arange(len(old));a=sig>1e-6
    if not a.any():return
    c0=np.argmax((o==old)&m,axis=0)
    assert np.all(m[c0,j] & (o[c0,j]==old))
    E=e.sum(2);W=(e*(sig+1e-7)**(-.8)).sum(2)
    budget=r[c0,j].sum()
    before=E[c0,j].sum();ref=W[c0,j].sum()
    if before<=0 or ref<=0:return
    goal_e=total*10**(-(goal+.0001)/10)
    loc=10*np.log10((sig+1e-21)/(e+1e-21))
    def quality(c):
        l=loc[c,j][a]
        return np.r_[np.percentile(l,[1,10]),np.minimum(l,140).mean()]
    q=quality(c0)
    # Convert power errors into distortion units relative to the old allocation.
    A=E/before;D=W/ref
    pen=((2*np.maximum(q[0]+1-loc,0)+np.maximum(q[1]+1-loc,0)+.025*np.maximum(140-loc,0))*a).sum(2)/a.sum()
    trial=None;best=before
    def solve(cost):
        cost=np.where(m,cost,np.inf)
        low=0.;high=1./(len(old)*128)
        for it in range(32):
            c=np.argmin(cost+high*r,axis=0)
            if r[c,j].sum()<=budget:break
            low=high;high*=2
        else:return None
        good=c
        for it in range(23):
            t=(low+high)/2
            c=np.argmin(cost+t*r,axis=0)
            if r[c,j].sum()<=budget:high=t;good=c
            else:low=t
        return good
    for mu in ([0.] if ablation else [0.,.12,.35,1.,3.,9.]):
        c=solve(D+mu*A+min(mu,.5)*pen)
        if c is None:continue
        value=E[c,j].sum()
        if value>best or value>before*.995:continue
        hit=value<=goal_e
        if W[c,j].sum()>ref*(1.10 if hit else 1.03):continue
        if np.any(quality(c)<q-(1.0 if hit else .25)):continue
        trial=c;best=value
        if hit:break
    if trial is None:return
    return o[trial,j],dict(choice=trial,hit_goal=bool(best<=goal_e),capped=bool(best>goal_e),exact=bool(best==0),snr_db=float(10*np.log10(total/best)) if best else None,total_bytes=int(r[trial,j].sum()+header))
