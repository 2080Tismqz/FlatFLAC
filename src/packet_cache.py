"""Reuse exactly metered packets for the same frame positions."""
from io import BytesIO
import numpy as np
import soundfile as sf
from src.flac_pack import assemble,stream

def finish(x,y,fs,b,h,cache,selected,res,extra):
    raw=[cache[j,0] for j in range(len(selected))]
    original=len(h)+sum(map(len,raw))
    fb=extra.get('base_bytes',res['total_bytes'])>=original
    if fb:
        buf=assemble(x,b,h,raw)
    elif extra:
        # The optional post-pass changed PCM, so only the lossless reference is reusable.
        buf=stream(y,fs,b,'L8')
    else:
        frames=[cache[j,int(key)] for j,key in enumerate(selected)]
        buf=assemble(y,b,h,frames)
    decoded,sr=sf.read(BytesIO(buf),dtype='int32',always_2d=True)
    if sr!=fs or not np.array_equal(decoded>>(32-b),x if fb else y):
        raise RuntimeError('Assembled stream does not match selected PCM')
    return buf,fb,original
