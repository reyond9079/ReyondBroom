// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "render.h"
#include <cstring>
#include <mutex>

namespace ftebroom::soundstudio {
enum class LoopMode { None, Cue, WholeFile, Authoring };
struct Profile {
  std::string_view id, label;
  int rate, channels, bits;
  LoopMode loop;
};
inline constexpr Profile profiles[] = {
  {"q1.conservative","Quake",22050,1,16,LoopMode::Cue},
  {"q1.retro","Quake (8-bit)",11025,1,8,LoopMode::Cue},
  {"q2.classic","Quake II",22050,1,16,LoopMode::Cue},
  {"q3.classic","Quake III Arena",22050,1,16,LoopMode::WholeFile},
  {"hl.goldsrc","Half-Life",22050,1,16,LoopMode::None},
  {"fte.baked","FTE",44100,1,16,LoopMode::None},
  {"author.wav","Authoring WAV",48000,2,24,LoopMode::Authoring}
};
inline const Profile& profile(std::string_view id) {
  for (const auto& p:profiles) if (p.id==id) return p;
  throw Error(ErrorCode::Schema,"Unknown WAV profile: "+std::string(id));
}
inline void put(std::string& dst,uint32_t value,int bytes=4) {
  for (int i=0;i<bytes;++i) dst+=static_cast<char>((value>>(8*i))&255);
}
inline void chunk(std::string& out,std::string_view id,std::string_view bytes) {
  out+=id; put(out,uint32_t(bytes.size())); out+=bytes;
  if (bytes.size()%2) out+='\0';
}
inline uint32_t get(std::string_view input,size_t pos,int bytes=4) {
  require(pos<=input.size() && size_t(bytes)<=input.size()-pos,"Truncated WAV.",ErrorCode::Dependency);
  uint32_t value=0;
  for (int i=0;i<bytes;++i) value|=uint32_t(uint8_t(input[pos+i]))<<(i*8);
  return value;
}
struct WaveView {
  int rate=0, channels=0, bits=0, frames=0;
  std::string_view data;
  Loop loop;
};
inline WaveView inspectWave(std::string_view input) {
  const auto valid=[](bool ok,const char* msg){ require(ok,msg,ErrorCode::Dependency); };
  valid(input.size()>=12 && input.substr(0,4)=="RIFF" && input.substr(8,4)=="WAVE" &&
        get(input,4)==input.size()-8,"Invalid RIFF/WAVE header or size.");
  WaveView w;
  bool data=false, format=false, cue=false;
  int loopLength=0;
  for (size_t pos=12;pos<input.size();) {
    valid(input.size()-pos>=8,"Truncated WAV chunk header.");
    auto id=input.substr(pos,4);
    size_t size=get(input,pos+4), padding=size&1;
    pos+=8;
    valid(size<=input.size()-pos && padding<=input.size()-pos-size,"Truncated WAV chunk.");
    auto bytes=input.substr(pos,size);
    if (id=="fmt ") {
      valid(!format && size>=16 && get(bytes,0,2)==1,"Expected one integer PCM format chunk.");
      auto channels=get(bytes,2,2), rate=get(bytes,4), bits=get(bytes,14,2);
      valid((channels==1 || channels==2) && rate>=8000 && rate<=96000 &&
            (bits==8 || bits==16 || bits==24),"Unsupported WAV format.");
      auto frameBytes=channels*(bits/8);
      valid(frameBytes==get(bytes,12,2) && frameBytes*rate==get(bytes,8),"Invalid WAV alignment.");
      w.channels=int(channels); w.rate=int(rate); w.bits=int(bits);
      format=true;
    } else if (id=="data") {
      valid(!data && size>0,"Expected one nonempty WAV data chunk.");
      w.data=bytes; data=true;
    } else if (id=="cue ") {
      valid(!cue && size>=28 && get(bytes,0)>0 && get(bytes,24)<=INT32_MAX,"Invalid WAV cue.");
      w.loop.start=int(get(bytes,24)); cue=true;
    } else if (id=="LIST" && size>=24 && bytes.substr(0,4)=="adtl" &&
               bytes.substr(4,4)=="ltxt" && bytes.substr(20,4)=="mark") {
      auto length=get(bytes,16);
      valid(cue && length>0 && length<=INT32_MAX,"Invalid WAV loop length.");
      loopLength=int(length);
    }
    pos+=size+padding;
  }
  valid(data && format,"Missing WAV format or data.");
  const size_t stride=w.channels*(w.bits/8);
  valid(w.data.size()%stride==0 && w.data.size()/stride<=INT32_MAX,"Invalid WAV data length.");
  w.frames=int(w.data.size()/stride);
  if (cue) {
    valid(w.loop.start<w.frames && loopLength<=w.frames-w.loop.start,"WAV loop exceeds PCM.");
    w.loop.end=loopLength?w.loop.start+loopLength:w.frames;
  }
  return w;
}
inline Sample readWave(std::string_view input) {
  const auto w=inspectWave(input);
  require(w.frames<=w.rate*30,"A dependency exceeds the 30 second budget.",ErrorCode::Dependency);
  auto pcm=std::make_shared<Pcm>(size_t(w.frames)*2);
  const int width=w.bits/8, scale=1<<(w.bits-1);
  for (size_t i=0;i<pcm->size();++i) {
    size_t index=w.channels==1?i/2:i;
    int value=int(get(w.data,index*width,width));
    if (w.bits==8) value-=scale;
    else if (value>=scale) value-=scale*2;
    (*pcm)[i]=float(double(value)/scale);
  }
  return {w.rate,w.channels,pcm};
}
struct ResampleFilter {
  static constexpr int phases=256;
  int radius;
  std::vector<double> table;
  const double* phase(int index) const { return table.data()+size_t(index)*radius*2; }
};
inline std::shared_ptr<const ResampleFilter> resampleFilter(int inRate,int outRate,Control* control) {
  static std::mutex mutex;
  static std::map<std::pair<int,int>,std::shared_ptr<const ResampleFilter>> filters;
  const auto ratioKey=std::make_pair(inRate,outRate);
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto found=filters.find(ratioKey);
    if (found!=filters.end()) return found->second;
  }
  const double ratio=std::min(1.,double(outRate)/inRate);
  const double cutoff=.9*ratio;
  const int radius=std::clamp(int(std::ceil(29.5/ratio)),30,256);
  auto filter=std::make_shared<ResampleFilter>();
  filter->radius=radius;
  filter->table.resize(size_t(radius)*2*ResampleFilter::phases);
  for (int phase=0;phase<ResampleFilter::phases;++phase) {
    if (control && !(phase&7)) control->check();
    auto* coefficients=filter->table.data()+size_t(phase)*radius*2;
    double total=0;
    for (int k=0;k<radius*2;++k) {
      const double x=k-radius+1-double(phase)/ResampleFilter::phases;
      const double t=pi*x*cutoff;
      const double window=.42+.5*std::cos(pi*x/radius)+.08*std::cos(2*pi*x/radius);
      const double weight=cutoff*window*(t==0?1.:std::sin(t)/t);
      coefficients[k]=weight; total+=weight;
    }
    for (int k=0;k<radius*2;++k) coefficients[k]/=total;
  }
  std::lock_guard<std::mutex> lock(mutex);
  if (filters.size()>=16) filters.erase(filters.begin());
  return filters.emplace(ratioKey,filter).first->second;
}
inline Pcm resample(const Pcm& input,int inRate,int outRate,Control* control=nullptr) {
  if (inRate==outRate) return input;
  const size_t inFrames=input.size()/2;
  const auto frames=std::max<int64_t>(1,(int64_t(inFrames)*outRate+inRate/2)/inRate);
  Pcm out(size_t(frames)*2);
  const auto kernel=resampleFilter(inRate,outRate,control);
  const int radius=kernel->radius;
  for (int64_t f=0;f<frames;++f) {
    if (control && !(f&1023)) control->check();
    const auto t=f*inRate;
    const auto* filter=kernel->phase((t%outRate)*ResampleFilter::phases/outRate);
    double left=0,right=0;
    const int64_t offset=t/outRate-radius+1;
    for (int k=0;k<radius*2;++k) {
      const int64_t i=offset+k;
      if (i<0 || i>=int64_t(inFrames)) continue;
      left+=input[2*size_t(i)]*filter[k]; right+=input[2*size_t(i)+1]*filter[k];
    }
    out[2*size_t(f)]=float(left); out[2*size_t(f)+1]=float(right);
  }
  return out;
}
struct Wave {
  std::string bytes;
  int frames;
  Loop loop;
  Metrics metrics;
  std::vector<std::string> warnings;
};
inline Wave encodeWave(const Render& source,const Profile& p,uint64_t seed,bool dither=true,Control* control=nullptr) {
  require(source.pcm && !source.pcm->empty() && !(source.pcm->size()&1) && source.rate>=8000 &&
          source.rate<=96000,"No valid render to export.",ErrorCode::Dsp);
  auto pcm=resample(*source.pcm,source.rate,p.rate,control);
  int frames=int(pcm.size()/2);
  Wave w{{},frames,{}, {}, {}};
  if (source.loop.end) {
    const auto convert=[&](int frame) { return int(std::llround(double(frame)*p.rate/source.rate)); };
    int start=convert(source.loop.start), end=std::min(frames,convert(source.loop.end));
    require(start>=0 && end-start>=2,"The loop is too short for this export rate.",ErrorCode::Dsp);
    if (p.loop==LoopMode::Cue || p.loop==LoopMode::Authoring) w.loop={start,end,0};
    else if (p.loop==LoopMode::WholeFile) {
      pcm=Pcm(pcm.begin()+2*start,pcm.begin()+2*end);
      frames=end-start; w.frames=frames; w.loop={0,frames,0};
    } else w.warnings.emplace_back("This profile exports the sound without embedded loop metadata.");
  }
  if (p.channels==1) {
    for (int f=0;f<frames;++f) pcm[2*f]=pcm[2*f+1]=(pcm[2*f]+pcm[2*f+1])*.5f;
  }
  if (w.loop.end) smoothLoopSeam(pcm,w.loop,p.rate);
  removeDc(pcm,w.loop.end?0:std::max(1,p.rate/2000),control);
  w.metrics=analyse(pcm,source.metrics.rawPeak,control);
  if (p.channels==1 && source.metrics.rms>0 && w.metrics.rms<source.metrics.rms*.5012)
    w.warnings.emplace_back("Mono export lost more than 6 dB. Check stereo phase.");
  const int scale=1<<(p.bits-1), width=p.bits/8;
  const double ceiling=.891250938-2./scale;
  peakGuard(pcm,w.metrics,ceiling,control);
  std::string data;
  data.reserve(size_t(frames)*width*p.channels);
  Pcg32 rng(splitMix(seed^hashId(p.id)),31337);
  for (int f=0;f<frames;++f) {
    if (control && !(f&1023)) control->check();
    for (int c=0;c<p.channels;++c) {
      auto value=pcm[2*f+c];
      require(std::isfinite(value),"Non-finite PCM sample.",ErrorCode::Dsp);
      const bool seam=w.loop.end && ((f>=w.loop.start && f<w.loop.start+2) ||
                                     (f>=w.loop.end-2 && f<w.loop.end));
      double noise=dither?(rng.bipolar()-rng.bipolar())*.5:0;
      if (seam) noise=0;
      int q=value==0?0:std::clamp(int(std::lround(value*scale+noise)),-scale,scale-1);
      put(data,uint32_t(p.bits==8?q+128:q),width);
    }
  }
  std::string contents="WAVE", fmt;
  put(fmt,1,2); put(fmt,p.channels,2); put(fmt,p.rate);
  put(fmt,p.rate*p.channels*width); put(fmt,p.channels*width,2); put(fmt,p.bits,2);
  chunk(contents,"fmt ",fmt);
  if (w.loop.end && p.loop!=LoopMode::WholeFile) {
    std::string cue, text;
    put(cue,1); put(cue,1); put(cue,w.loop.start); cue+="data";
    put(cue,0); put(cue,0); put(cue,w.loop.start);
    chunk(contents,"cue ",cue);
    put(text,1); put(text,w.loop.end-w.loop.start); text+="mark";
    for (int i=0;i<4;++i) put(text,0,2);
    std::string list="adtl"; chunk(list,"ltxt",text); chunk(contents,"LIST",list);
  }
  chunk(contents,"data",data);
  w.bytes="RIFF"; put(w.bytes,uint32_t(contents.size())); w.bytes+=contents;
  return w;
}
} // namespace ftebroom::soundstudio
