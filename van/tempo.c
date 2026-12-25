// Finds how fast a beat is and where its first bar starts. Works on the decoded samples:
// hits show up as sudden growth in three bands, and a steady row of hits gives the tempo.
#include "van.h"
#include <math.h>
#define PER_SECOND 200                 // steps of the hit curve, roughly
#define LONGEST (PER_SECOND*240)       // four minutes are plenty
// How much of the curve lies on a comb of beats. phase and gap are in steps.
static double comb(const float *hit,int n,double phase,double gap){
    double sum=0;int count=0;
    for(double t=phase;t<n-2;t+=gap,count++){
        int i=(int)t;double f=t-i;
        sum+=hit[i]*(1-f)+hit[i+1]*f;
    }
    return count?sum/count:0;
}
static double best_phase(const float *hit,int n,double gap,double *phase){
    double best=-1;
    for(double p=0;p<gap;p+=.5){double s=comb(hit,n,p,gap);if(s>best){best=s;*phase=p;}}
    return best;
}
Tempo find_tempo(const short *pcm,unsigned rate,unsigned channels,size_t frames,volatile LONG *generation,LONG mine){
    Tempo out={0};
    size_t hop=max(1,rate/PER_SECOND);
    double pace=(double)rate/hop;           // steps a second, exactly
    int n=(int)min((size_t)LONGEST,frames/hop);
    if(n<PER_SECOND*4)return out;
    float *hit=calloc((size_t)n*3+n,sizeof(float)),*low=hit+n,*mid=hit+2*n,*high=hit+3*n;
    if(!hit)return out;
    // One-pole filters split the sound at about 160 Hz and 2400 Hz.
    float a=1-expf(-6.2832f*160/rate),b=1-expf(-6.2832f*2400/rate),l1=0,l2=0,m1=0;
    for(int i=0;i<n;i++){
        double el=0,em=0,eh=0;
        const short *p=pcm+(size_t)i*hop*channels;
        for(size_t k=0;k<hop;k++,p+=channels){
            float x=(p[0]+(channels>1?p[1]:p[0]))/65536.f;
            l1+=a*(x-l1);l2+=a*(l1-l2);m1+=b*(x-m1);
            float h=x-m1,m=m1-l2;
            el+=l2*l2;em+=m*m;eh+=h*h;
        }
        low[i]=logf(1+2000*sqrtf((float)(el/hop)));mid[i]=logf(1+1000*sqrtf((float)(em/hop)));high[i]=logf(1+2000*sqrtf((float)(eh/hop)));
        if(!(i&1023)&&*generation!=mine){free(hit);return out;}
    }
    // Growth over 15 ms, minus what is usual around it.
    float *kick=malloc((size_t)n*sizeof(float));if(!kick){free(hit);return out;}
    for(int i=0;i<n;i++){
        int j=max(0,i-3);
        kick[i]=max(0,low[i]-low[j]);
        hit[i]=1.4f*kick[i]+max(0,mid[i]-mid[j])+.4f*max(0,high[i]-high[j]);
    }
    double mean=0,run=0;const int wide=PER_SECOND/2;
    float *flat=malloc((size_t)n*sizeof(float));if(!flat){free(hit);free(kick);return out;}
    for(int i=0;i<min(n,wide);i++)run+=hit[i];
    for(int i=0;i<n;i++){
        int lo=i-wide,hi=i+wide;
        if(hi<n&&i)run+=hit[hi];
        if(lo>0)run-=hit[lo-1];
        double usual=run/(min(n-1,hi)-max(0,lo)+1);
        flat[i]=(float)max(0,hit[i]-usual);mean+=flat[i];
    }
    mean/=n;
    if(mean<=1e-6){free(hit);free(kick);free(flat);return out;}
    // How alike the curve is to itself one beat, two beats and four beats later.
    double best=0,gapBest=0;
    static double like[PER_SECOND*5];
    int most=min((int)(sizeof(like)/sizeof(*like)),n/2);
    for(int lag=0;lag<most;lag++){
        double s=0;
        for(int i=0;i+lag<n;i++)s+=flat[i]*flat[i+lag];
        like[lag]=s/(n-lag);
        if(!(lag&63)&&*generation!=mine){free(hit);free(kick);free(flat);return out;}
    }
#define LIKE(t) ((t)<most-1?like[(int)(t)]*(1-((t)-(int)(t)))+like[(int)(t)+1]*((t)-(int)(t)):0)
    for(double bpm=60;bpm<200;bpm+=.25){
        double gap=60*pace/bpm;
        double s=LIKE(gap)+.7*LIKE(2*gap)+1.3*LIKE(4*gap)+.25*LIKE(gap/2);
        double away=log2(bpm/112);
        s*=exp(-away*away*.9);          // people nod between 70 and 170
        if(s>best){best=s;gapBest=gap;}
    }
    // Follow the whole song to pin the tempo down, then prefer a round number.
    double bpm=60*pace/gapBest,phase=0,top=-1,exact=bpm;
    for(double t=bpm-1.2;t<=bpm+1.2;t+=.05){
        double p,s=best_phase(flat,n,60*pace/t,&p);
        if(s>top){top=s;exact=t;phase=p;}
    }
    double whole=round(exact),p,s=best_phase(flat,n,60*pace/whole,&p);
    if(fabs(whole-exact)<=.3&&s>=top*.95){exact=whole;phase=p;top=s;}
    double gap=60*pace/exact;
    // The first of four beats usually has the deepest drum and starts something new.
    double bar=-1;int first=0;
    for(int k=0;k<4;k++){
        double v=comb(kick,n,phase+k*gap,gap*4)+.35*comb(flat,n,phase+k*gap,gap*4);
        if(v>bar*1.02){bar=v;first=k;}
    }
    out.bpm=(int)lround(exact*10);
    double start=(phase+first*gap)*1000/pace,length=gap*4*1000/pace;
    out.start=(int)lround(fmod(start,length));
    out.sure=(int)max(0,min(100,100*(top/mean-1)/3));
    free(hit);free(kick);free(flat);
    return out;
}
