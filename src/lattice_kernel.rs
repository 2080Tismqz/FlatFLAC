// Flat integer-lattice quantization. Input and output are separate interleaved stereo buffers.
// All integers below fit i32 for 16/24 bit PCM. MSE sums fit u64.
#![cfg_attr(not(test),no_std)]
use core::slice;
#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    extern "C" { fn abort() -> !; }
    unsafe { abort() }
}

#[inline(always)]
fn rounded(x: i32, shift: u32) -> i32 {
    // Arithmetic right shift gives floor, including for negative half ties.
    let q = x >> shift;
    (x + ((1 << (shift - 1)) - 1) + (q & 1)) >> shift
}

#[inline]
fn lr(src: &[i32], dst: &mut [i32], s: u32, limit: i32) {
    for (v, z) in src.iter().zip(dst.iter_mut()) {
        *z = (rounded(*v, s) << s).clamp(-limit, limit);
    }
}

#[inline]
fn ms(src: &[i32], dst: &mut [i32], s: u32, scale: i32) -> bool {
    let mut peak = 0;
    for (v,z) in src.chunks_exact(2).zip(dst.chunks_exact_mut(2)) {
        let mid = rounded(v[0]+v[1], s+1) << s;
        let side = rounded(v[0]-v[1], s+1) << s;
        z[0] = mid+side;
        z[1] = mid-side;
        peak = peak.max(z[0].abs()).max(z[1].abs());
    }
    peak < scale
}

// Safety: caller supplies aligned, disjoint buffers of the declared lengths.
#[no_mangle]
pub unsafe extern "C" fn render_rust(
    a:*const i32, caps:*const i32, kinds:*const i32, n:i32, bits:i32,
    y:*mut i32, mse:*mut f64, overflow:*mut i32
) -> i32 {
    if n<=0 || n>524288 || (bits!=16 && bits!=24) || a.is_null() || caps.is_null()
        || kinds.is_null() || y.is_null() || mse.is_null() || overflow.is_null() { return -1; }
    let n=n as usize;
    let x=slice::from_raw_parts(a,n*4096);
    let dst=slice::from_raw_parts_mut(y,n*4096);
    let cap=slice::from_raw_parts(caps,n);
    let k=slice::from_raw_parts(kinds,n);
    let err=slice::from_raw_parts_mut(mse,n*4);
    let scale=1i32 << (bits-1);
    let norm=1.0 / (1024.0 * (scale as f64) * (scale as f64));
    let mut ov=0;
    for (j,(src,out)) in x.chunks_exact(4096).zip(dst.chunks_exact_mut(4096)).enumerate(){
        if cap[j]<0 || cap[j]>bits-6 || k[j]<0 {return -2;}
        let kind=k[j].min(2*cap[j]);
        let s=(kind>>1) as u32;
        if kind==0 {
            out.copy_from_slice(src);
            err[4*j..4*j+4].fill(0.0);
            continue;
        }
        if kind&1==0 || !ms(src,out,s,scale) {
            ov+=kind&1;
            if s==0 {
                for (v,z) in src.iter().zip(out.iter_mut()){*z=(*v).clamp(1-scale,scale-1);}
            } else {
                lr(src,out,s,scale-(1<<s));
            }
        }
        for (i,(u,v)) in src.chunks_exact(1024).zip(out.chunks_exact(1024)).enumerate(){
            let mut sum=0u64;
            for (p,q) in u.iter().zip(v.iter()){
                let e=(*p-*q) as i64;
                sum+=(e*e) as u64;
            }
            err[4*j+i]=(sum as f64)*norm;
        }
    }
    *overflow=ov;
    0
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn signed_ties() {
        for s in 1..=19 {
            for z in -1000..=1000 {
                let x=z*(1<<(s-1));
                assert_eq!(rounded(x,s),((x as f64)/(1u32<<s) as f64).round_ties_even() as i32);
            }
        }
    }
}
