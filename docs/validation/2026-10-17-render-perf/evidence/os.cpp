
#include "Dsp/Oversampling.h"
#include <cstdio>
#include <cmath>
#include <vector>
int main(int, char** argv){
  FILE* f=fopen(argv[1],"wb"); unsigned s=12345;
  for(int stages=1;stages<=3;++stages) for(int eco=0;eco<2;++eco){
    eon::Oversampler o; o.setStages(stages); o.ecoStage0=eco; o.prepare(512);
    std::vector<float> in(512), up(512*8), out(512);
    for(int b=0;b<300;++b){ int n=1+(b*97)%512;
      for(int i=0;i<n;++i){ s=s*1664525u+1013904223u; in[i]=(float)((s>>8)/16777216.0*2-1); }
      o.up(in.data(),n,up.data()); for(int i=0;i<(n<<stages);++i) up[i]=std::tanh(2*up[i]);
      o.down(up.data(),out.data(),n); fwrite(up.data(),4,n<<stages,f); fwrite(out.data(),4,n,f);
      if(b==150) o.reset(); }
  }
  fclose(f);
}
