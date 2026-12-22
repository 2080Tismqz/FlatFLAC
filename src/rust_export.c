#include <stdint.h>
extern int32_t render_rust(const int32_t*,const int32_t*,const int32_t*,int32_t,int32_t,int32_t*,double*,int32_t*);
__declspec(dllexport) int32_t flatflac_rust(const int32_t *a,const int32_t *cap,const int32_t *k,int32_t n,int32_t b,int32_t *y,double *m,int32_t *ov){
    return render_rust(a,cap,k,n,b,y,m,ov);
}
