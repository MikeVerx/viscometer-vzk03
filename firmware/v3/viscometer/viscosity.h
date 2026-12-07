#pragma once
#include <cmath>
#include <cstdint>
struct Stats {
  uint32_t n=0; double mean=0,m2=0;
  void clear(){n=0;mean=m2=0;}
  void push(double x){++n;double d=x-mean;mean+=d/n;m2+=d*(x-mean);}
  double sd()const{return n>1?std::sqrt(std::fmax(0.0,m2/(n-1))):0;}
};
struct RefPoint {float rpm; double delta, noise; uint32_t n;};
inline bool goodSignal(double d,double noise){return std::isfinite(d)&&std::isfinite(noise)&&noise>=0&&std::fabs(d)>=20&&std::fabs(d)>=5*noise;}
enum class FitIssue { Fit_OK, Fit_INVALID_INPUT, Fit_COUNT, Fit_SIGNAL, Fit_ORDER, Fit_MODEL, Fit_LINEARITY };
inline FitIssue referenceFitIssue(const RefPoint* p,unsigned n,double ref,double& k,double& worst,unsigned& bad){
  k=0;worst=0;bad=0;
  if(n<1||n>16||!std::isfinite(ref)||ref<=0)return FitIssue::Fit_INVALID_INPUT;
  double xx=0,xy=0;
  for(unsigned i=0;i<n;i++){
    bad=i;
    if(!std::isfinite(p[i].rpm)||p[i].rpm<1||p[i].rpm>300)return FitIssue::Fit_INVALID_INPUT;
    if(p[i].n<20)return FitIssue::Fit_COUNT;
    if(!goodSignal(p[i].delta,p[i].noise))return FitIssue::Fit_SIGNAL;
    if(i&&(p[i].rpm<=p[i-1].rpm||p[i].delta*p[i-1].delta<=0||std::fabs(p[i].delta)<=std::fabs(p[i-1].delta)))return FitIssue::Fit_ORDER;
    double x=ref*p[i].rpm;xx+=x*x;xy+=x*p[i].delta;
  }
  k=xy/xx;if(!std::isfinite(k)||k==0)return FitIssue::Fit_MODEL;
  for(unsigned i=0;i<n;i++){double expected=k*ref*p[i].rpm;double e=std::fabs(p[i].delta-expected)/std::fabs(expected);if(e>worst){worst=e;bad=i;}}
  return worst<=0.15?FitIssue::Fit_OK:FitIssue::Fit_LINEARITY;
}
inline bool referenceFit(const RefPoint* p,unsigned n,double ref,double& k,double& worst){unsigned bad;return referenceFitIssue(p,n,ref,k,worst,bad)==FitIssue::Fit_OK;}
inline double estimateViscosity(double delta,double k,float rpm,float lo,float hi,double noise){
  if(!std::isfinite(k)||k==0||!std::isfinite(rpm)||rpm<=0||rpm<lo||rpm>hi||!goodSignal(delta,noise))return NAN;
  double v=delta/(k*rpm);return std::isfinite(v)&&v>0?v:NAN;
}

// Experimental empirical calibration: quality indicators never veto a usable
// same-polarity response. Strict referenceFit remains available for diagnostics.
inline bool empiricalFit(const RefPoint* p,unsigned n,double ref,double& k,double& worst,unsigned& warnings){
  k=0;worst=0;warnings=0;
  if(n<1||n>16||!std::isfinite(ref)||ref<=0)return false;
  double xx=0,xy=0;
  for(unsigned i=0;i<n;++i){
    const auto& a=p[i];
    if(!std::isfinite(a.rpm)||a.rpm<1||a.rpm>300||a.n==0||!std::isfinite(a.delta)||a.delta==0||!std::isfinite(a.noise)||a.noise<0)return false;
    if(i&&(a.rpm<=p[i-1].rpm||((a.delta>0)!=(p[0].delta>0))))return false;
    if(!goodSignal(a.delta,a.noise))warnings|=1;if(a.n<20)warnings|=8;
    if(i&&std::fabs(a.delta)<=std::fabs(p[i-1].delta))warnings|=2;
    double x=ref*a.rpm;xx+=x*x;xy+=x*a.delta;
  }
  k=xy/xx;if(!std::isfinite(k)||k==0)return false;
  for(unsigned i=0;i<n;++i){double e=std::fabs(p[i].delta-k*ref*p[i].rpm)/std::fabs(k*ref*p[i].rpm);if(e>worst)worst=e;}
  if(worst>0.15)warnings|=4;
  return std::isfinite(worst);
}
// Piecewise linear interpolation of measured reference response, not extrapolation.
inline double empiricalSensitivity(const RefPoint* p,unsigned n,double ref,double rpm){
  if(n<1||n>16||!std::isfinite(ref)||ref<=0||!std::isfinite(rpm)||rpm<p[0].rpm||rpm>p[n-1].rpm)return NAN;
  for(unsigned i=0;i<n;++i){
    if(rpm==p[i].rpm)return p[i].delta/(ref*rpm);
    if(i&&rpm<p[i].rpm){double f=(rpm-p[i-1].rpm)/(p[i].rpm-p[i-1].rpm);return (p[i-1].delta+f*(p[i].delta-p[i-1].delta))/(ref*rpm);}
  }
  return NAN;
}
inline double empiricalViscosity(double delta,double k,float rpm){
  if(!std::isfinite(delta)||!std::isfinite(k)||k==0||!std::isfinite(rpm)||rpm<=0)return NAN;
  double v=delta/(k*rpm);return std::isfinite(v)&&v>=0?v:NAN;
}

// Signed estimate from all samples. Sign reversal is reported, not hidden by abs() or discarded.
inline double measurementEstimate(double delta,double k,float rpm){
  if(!std::isfinite(delta)||!std::isfinite(k)||k==0||!std::isfinite(rpm)||rpm<=0)return NAN;
  double v=delta/(k*rpm);return std::isfinite(v)?v:NAN;
}
