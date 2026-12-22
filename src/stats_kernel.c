/* Fused quantizer plus a headroom bound for symmetric end-point clamping. */
#include "lattice_kernel.c"
API void flatflac_cap(const int32_t *a, int32_t n, int bits, int32_t *cap) {
    const int S=1<<(bits-1);
    for(int f=0;f<n;f++){
        const int32_t *p=a+(size_t)f*4096;
        int s=cap[f];
        for(int j=0;j<4;j++,p+=1024){
            for(int c=0;c<2;c++){
                int peak=0;
                for(int i=c;i<1024;i+=2){
                    int v=abs(p[i]); if(v>peak)peak=v;
                }
                if(peak+(1<<s)<=S)continue;
                double e=0;
                for(int i=c;i<1024;i+=2)e+=(double)p[i]*p[i];
                double tol=fmax(bits==24?16:1,0.05*sqrt(e/512));
                while(s>0 && peak-S+(1<<s)>tol)s--;
            }
        }
        cap[f]=s;
    }
}
