// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "document.h"
#include <array>
#include <atomic>
#include <memory>
#include <numeric>
#include <queue>

namespace ftebroom::soundstudio {
constexpr double pi = 3.1415926535897932384626433832795;
using Pcm = std::vector<float>;
struct Sample { int rate = authorRate, channels = 2; std::shared_ptr<const Pcm> pcm; };
using Samples = std::map<std::string,Sample>;
struct Control {
  std::atomic<bool> cancelled{false};
  std::atomic<unsigned> progress{0};
  void check() const { require(!cancelled, "Render cancelled.", ErrorCode::Cancelled); }
};
struct Metrics { double peak = 0, rms = 0, dcLeft = 0, dcRight = 0, truePeak = 0, rawPeak = 0; };
struct Render {
  std::shared_ptr<const Pcm> pcm;
  int rate = authorRate;
  Loop loop;
  Metrics metrics;
  std::array<float,512> peaks{};
};
struct CompiledNode {
  Node node;
  std::vector<size_t> audio;
  int pitch = -1, am = -1, cutoff = -1;
  Sample sample;
};
struct CompiledLayer {
  Layer layer;
  size_t output;
  std::vector<size_t> order;
};
struct Plan {
  int rate = 0, frames = 0;
  uint64_t seed = 0;
  double gain = 1;
  Loop loop;
  std::vector<CompiledNode> nodes;
  std::vector<size_t> order;
  std::vector<CompiledLayer> layers;
};
inline bool audioInput(NodeType type) {
  return type == NodeType::Envelope || type == NodeType::Filter || type == NodeType::Gain ||
    type == NodeType::Mix || type == NodeType::Modal || type == NodeType::Saturate ||
    type == NodeType::Bitcrush || type == NodeType::Delay || type == NodeType::Reverb ||
    type == NodeType::Compressor || type == NodeType::Limiter;
}
inline bool sampleInput(NodeType type) { return type == NodeType::Sample || type == NodeType::Granular; }
inline bool restrictedUri(std::string_view text) {
  if (text.empty() || text.size() > 240 || text.front()=='/' || text.find_first_of("\\:\0") != text.npos) return false;
  for (unsigned char c : text) if (c < 32) return false;
  size_t start = 0;
  for (;;) {
    const auto slash = text.find('/',start);
    const auto segment = text.substr(start,slash-start);
    if (segment.empty() || segment=="." || segment=="..") return false;
    if (slash==text.npos) return true;
    start=slash+1;
  }
}
inline void validateParameters(const Node& node) {
  const auto& p=node.p;
  for (const auto& def:parameterDefs)
    require(inRange(p.*def.field,def.low,def.high),node.id + ": " + def.name + " is outside its range.");
  const auto type=node.type;
  require(p.count>=1 && p.count<=64 && p.bits>=4 && p.bits<=16 && p.downsample>=1 && p.downsample<=32 &&
          (p.oversampling==2 || p.oversampling==4),node.id+": invalid discrete parameters.");
  if (type==NodeType::Oscillator)
    require(p.shape<=Shape::Pulse && p.frequency>=20 && p.ratio<=16,node.id+": invalid oscillator controls.");
  if (type==NodeType::Noise)
    require(p.shape>=Shape::White && p.shape<=Shape::Brown,node.id+": choose white, pink or brown noise.");
  if (type==NodeType::Lfo)
    require((p.shape==Shape::Sine || p.shape==Shape::Triangle || p.shape==Shape::SampleHold) && p.rate<=40,
            node.id+": invalid LFO settings.");
  if (type==NodeType::Filter)
    require(p.shape>=Shape::Low && p.shape<=Shape::Peak,node.id+": invalid filter shape.");
  if (type==NodeType::Modal)
    require(p.count>=4 && p.count<=32,node.id+": modal bank requires 4 to 32 resonators.");
  if (type==NodeType::Granular)
    require(p.seconds>=.005 && p.seconds<=.2 && p.rate>=1,node.id+": grains require 5 to 200 ms and at least one per second.");
  if (type==NodeType::Delay) require(p.seconds<=2,node.id+": delay exceeds two seconds.");
  if (sampleInput(type)) require(p.regionStart<p.regionEnd,node.id+": empty sample region.");
  require(node.points.size()<=64,node.id+": too many envelope points.");
  double last=-1;
  for (const auto& point:node.points) {
    require(inRange(point.time,0,120) && inRange(point.value,0,1) && point.time>last,
            node.id+": envelope points must be finite and strictly ordered.");
    last=point.time;
  }
}
inline Plan compile(const Document& d, const Samples& samples = {}, bool allowUnresolved = false) {
  require(identifier(d.id) && !d.name.empty() && d.name.size() <= 256 && d.tags.size()<=32 &&
          d.provenance.size()<=2048 && d.license.size()<=128,"Invalid document metadata.");
  for (const auto& tag:d.tags) require(tag.size()<=64,"Tag is too long.");
  require((d.rate==44100 || d.rate==48000) && d.frames>0 &&
          d.frames<=d.rate*(d.loop.end ? 120 : 30),"Invalid duration or sample rate.");
  require(inRange(d.gain,0,4),"Invalid master gain.");
  require((!d.loop.end && !d.loop.start && !d.loop.crossfade) ||
    (d.loop.start>=0 && d.loop.start<d.loop.end && d.loop.end<=d.frames && d.loop.crossfade>=0 &&
     d.loop.crossfade<=d.rate/20 && 2*d.loop.crossfade<(d.loop.end-d.loop.start)),"Invalid loop bounds.");
  require(!d.nodes.empty() && d.nodes.size()<=256 && !d.layers.empty() && d.layers.size()<=16 &&
          d.connections.size()<=1024 && d.dependencies.size()<=32 && d.macros.size()<=8,
          "Graph is empty or exceeds its resource budget.");
  Plan plan;
  plan.rate=d.rate; plan.frames=d.frames; plan.seed=d.seed; plan.gain=d.gain; plan.loop=d.loop;
  std::map<std::string,size_t> ids;
  for (const auto& node:d.nodes) {
    require(identifier(node.id) && ids.emplace(node.id,plan.nodes.size()).second,"Duplicate or invalid node ID.");
    validateParameters(node);
    plan.nodes.push_back({node,{},-1,-1,-1,{}});
  }
  auto indexOf=[&](const std::string& id) {
    auto found=ids.find(id);
    require(found!=ids.end(),"Missing graph node: "+id);
    return found->second;
  };
  std::set<std::string> macros, targets;
  for (const auto& m:d.macros) {
    require(identifier(m.id) && macros.insert(m.id).second && !m.label.empty() && m.label.size()<=64 &&
            m.unit.size()<=40 && inRange(m.value,0,1) && inRange(m.initial,0,1) &&
            inRange(m.weight,0,1) && !m.targets.empty() && m.targets.size()<=32,"Invalid macro "+m.id);
    for (const auto& target:m.targets) {
      auto& p=plan.nodes[indexOf(target.node)].node.p;
      const auto& def=parameter(target.parameter);
      const auto key=target.node+"."+target.parameter;
      require(targets.insert(key).second && inRange(target.minimum,def.low,def.high) &&
              inRange(target.maximum,def.low,def.high),"Invalid macro target "+key);
      if (!d.locks.count(key)) p.*def.field=target.minimum+(target.maximum-target.minimum)*m.value;
    }
  }
  for (const auto& node:plan.nodes) validateParameters(node.node);
  std::map<std::string,const Dependency*> dependencies;
  std::set<std::string> depPaths;
  uint64_t dependencyBytes=0;
  for (const auto& dep:d.dependencies) {
    auto folded=dep.uri;
    for (auto& c:folded) if (c>='A' && c<='Z') c+=32;
    require(identifier(dep.id) && dependencies.emplace(dep.id,&dep).second && restrictedUri(dep.uri) &&
      depPaths.insert(folded).second && dep.sha256.size()==64 &&
      dep.sha256.find_first_not_of("0123456789abcdef")==std::string::npos &&
      !dep.license.empty() && !dep.provenance.empty() && dep.license.size()<=128 &&
      dep.provenance.size()<=2048 && dep.rate>=8000 && dep.rate<=192000 &&
      dep.channels>=1 && dep.channels<=2 && dep.frames>0,"Invalid dependency "+dep.id);
    const auto bytes=uint64_t(dep.frames)*2*sizeof(float);
    dependencyBytes+=bytes;
    require(bytes<256ull*1024*1024 && dependencyBytes<=512ull*1024*1024,"Decoded sample budget exceeded.");
  }
  for (auto& node:plan.nodes) if (sampleInput(node.node.type)) {
    auto dep=dependencies.find(node.node.dependency);
    require(dep!=dependencies.end(),node.node.id+": sample dependency is missing.",ErrorCode::Dependency);
    auto source=samples.find(dep->first);
    if (source==samples.end() && allowUnresolved) continue;
    require(source!=samples.end() && source->second.pcm && source->second.rate==dep->second->rate &&
      source->second.channels==dep->second->channels && source->second.pcm->size()==size_t(dep->second->frames)*2,
      node.node.id+": dependency is absent or does not match its metadata.",ErrorCode::Dependency);
    node.sample=source->second;
  }
  const size_t count=plan.nodes.size();
  std::vector<unsigned> incoming(count);
  std::vector<std::vector<size_t>> dependenciesOf(count), uses(count);
  std::set<std::array<std::string,3>> seen;
  for (const auto& edge:d.connections) {
    size_t from=indexOf(edge.from), to=indexOf(edge.to);
    require(seen.insert({edge.from,edge.to,edge.port}).second,"Duplicate connection.");
    auto& target=plan.nodes[to];
    bool control=plan.nodes[from].node.type==NodeType::Lfo;
    if (edge.port=="audio") {
      require(!control && audioInput(target.node.type) &&
        (target.audio.empty() || target.node.type==NodeType::Mix),"Incompatible audio port on "+edge.to);
      target.audio.push_back(from);
    } else {
      int* slot=nullptr;
      if (edge.port=="pitch" && (target.node.type==NodeType::Oscillator || sampleInput(target.node.type))) slot=&target.pitch;
      if (edge.port=="am" && target.node.type!=NodeType::Lfo) slot=&target.am;
      if (edge.port=="cutoff" && target.node.type==NodeType::Filter) slot=&target.cutoff;
      require(control && slot && *slot==-1,"Incompatible control port on "+edge.to);
      *slot=int(from);
    }
    uses[from].push_back(to);
    dependenciesOf[to].push_back(from);
    ++incoming[to];
  }
  for (const auto& node:plan.nodes)
    require(!audioInput(node.node.type) || !node.audio.empty(),node.node.id+": missing audio input.");
  std::priority_queue<size_t,std::vector<size_t>,std::greater<size_t>> ready;
  for (size_t i=0;i<count;++i) if (!incoming[i]) ready.push(i);
  while (!ready.empty()) {
    size_t i=ready.top(); ready.pop();
    plan.order.push_back(i);
    for (size_t to:uses[i]) if (!--incoming[to]) ready.push(to);
  }
  require(plan.order.size()==count,"Graph contains a cycle.");
  if (!d.output.empty()) require(plan.nodes[indexOf(d.output)].node.type!=NodeType::Lfo,"Output must be audio.");
  std::set<std::string> layers;
  const bool solo=std::any_of(d.layers.begin(),d.layers.end(),[](const Layer& l){return l.solo && !l.mute;});
  uint64_t steps=0;
  for (const auto& l:d.layers) {
    require(identifier(l.id) && layers.insert(l.id).second && l.name.size()<=128 &&
      l.start>=0 && l.frames>0 && l.start<=d.frames-l.frames && inRange(l.gain,0,4) &&
      inRange(l.pan,-1,1),"Invalid layer "+l.id);
    auto output=indexOf(l.output);
    require(plan.nodes[output].node.type!=NodeType::Lfo,"Layer output is a control signal.");
    if (l.mute || (solo && !l.solo)) continue;
    std::vector<bool> used(count);
    std::vector<size_t> visit{output};
    while (!visit.empty()) {
      auto n=visit.back(); visit.pop_back();
      if (used[n]) continue;
      used[n]=true;
      visit.insert(visit.end(),dependenciesOf[n].begin(),dependenciesOf[n].end());
    }
    CompiledLayer layer{l,output,{}};
    for (auto i:plan.order) if (used[i]) {
      layer.order.push_back(i);
      const auto& n=plan.nodes[i].node;
      steps+=uint64_t(l.frames)*(n.type==NodeType::Modal?n.p.count:
                                n.type==NodeType::Granular?64:
                                n.type==NodeType::Saturate?8*n.p.oversampling:1);
    }
    plan.layers.push_back(std::move(layer));
  }
  require(steps<=450000000,"Graph exceeds the render operation budget.");
  return plan;
}

inline double lerp(double a,double b,double t) { return a+(b-a)*t; }
inline double bounded(double x) { return std::clamp(x,0.,1.); }
inline double polyBlep(double t,double dt) {
  if (t < dt) { t/=dt; return 2*t-t*t-1; }
  if (t > 1-dt) { t=(t-1)/dt; return t*t+2*t+1; }
  return 0;
}
inline double wrap(double phase) { return phase-std::floor(phase); }
inline double pulse(double phase,double dt,double duty) {
  return (phase<duty?1.:-1.)+polyBlep(phase,dt)-polyBlep(wrap(phase+1-duty),dt);
}
inline double bandLimitedSaw(double phase,double dt) {
  constexpr int length=2048, levels=10;
  using Table=std::array<float,length>;
  static const auto tables=[] {
    std::array<Table,levels> result{};
    for (int i=0;i<length;++i) {
      const double angle=2*pi*i/length;
      const double recurrence=2*std::cos(angle);
      double previous=0, current=std::sin(angle), sum=0;
      int table=0;
      for (int harmonic=1;harmonic<=(1<<(levels-1));++harmonic) {
        sum+=current/harmonic;
        if (harmonic==(1<<table)) result[table++][i]=float(-2*sum/pi);
        const double next=recurrence*current-previous;
        previous=current;
        current=next;
      }
    }
    return result;
  }();
  const double limit=.45/dt;
  int exponent=0;
  std::frexp(limit,&exponent);
  const int level=std::clamp(exponent-1,0,levels-1);
  const double position=phase*length;
  const int index=int(position);
  const auto read=[&](int row) {
    return lerp(tables[row][index],tables[row][(index+1)%length],position-index);
  };
  if (!level) return read(0);
  // Blend only tables whose highest harmonic stays inside the passband.
  return lerp(read(level-1),read(level),bounded(limit/(1<<level)-1));
}
struct Biquad {
  double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
  void setup(Shape type,double cutoff,double q,int rate,double db=0) {
    const auto w=2*pi*std::clamp(cutoff,10.,.45*rate)/rate;
    const auto c=std::cos(w), alpha=std::sin(w)/(2*q);
    double a0=1+alpha;
    a1=-2*c; a2=1-alpha;
    switch (type) {
    case Shape::High: b0=b2=(1+c)/2; b1=-(1+c); break;
    case Shape::Band: b0=alpha; b1=0; b2=-alpha; break;
    case Shape::Notch: b0=b2=1; b1=-2*c; break;
    case Shape::Peak: {
      auto a=std::pow(10.,db/40);
      b0=1+alpha*a; b1=-2*c; b2=1-alpha*a;
      a0=1+alpha/a; a2=1-alpha/a;
      break;
    }
    default: b0=b2=(1-c)/2; b1=1-c; break;
    }
    b0/=a0; b1/=a0; b2/=a0; a1/=a0; a2/=a0;
  }
  double apply(double x) {
    const auto y=b0*x+z1;
    z1=b1*x-a1*y+z2; z2=b2*x-a2*y;
    return y;
  }
};
struct Resonator { double c=0,r2=0,feed=0,y1=0,y2=0; };
struct Grain { double position=0,step=0; int age=0,length=0; };
struct NodeState {
  Pcg32 rng;
  double phase=0, fmPhase=0, triangle=0, slow=0, hold=0, pink[7]{},
         brown=0, dc=0, previous=0, detector=0, counter=0, gain=1;
  Biquad filter;
  std::array<Biquad,4> saturationInput{}, saturationOutput{};
  std::array<Resonator,32> modes{};
  std::array<Grain,64> grains{};
  std::vector<float> delay;
  std::array<size_t,4> delayOffset{}, delayLength{}, delayCursor{};
  std::array<double,4> delayFeedback{};
  int segment=0;
};
inline double envelope(const Node& n,NodeState& st,int frame,int length,int rate) {
  const double t=double(frame)/rate;
  if (!n.points.empty()) {
    while (size_t(st.segment+1)<n.points.size() && n.points[st.segment+1].time<=t) ++st.segment;
    const auto& a=n.points[st.segment];
    if (t<a.time || size_t(st.segment+1)>=n.points.size()) return a.value;
    const auto& b=n.points[st.segment+1];
    const auto f=(t-a.time)/(b.time-a.time);
    if (a.interpolation==Interpolation::Step) return a.value;
    if (a.interpolation==Interpolation::Exponential) {
      if (a.value==0 || b.value==0) return lerp(a.value,b.value,f*f);
      return a.value*std::pow(b.value/a.value,f);
    }
    return lerp(a.value,b.value,f);
  }
  const auto& p=n.p;
  const double fromEnd=double(length-1-frame)/rate;
  double value=1;
  if (p.attack>0 && t<p.attack) value=t/p.attack;
  else if (p.decay>0 && t<p.attack+p.decay) value=lerp(1,p.sustain,(t-p.attack)/p.decay);
  else value=p.sustain;
  if (p.release>0 && fromEnd<p.release) value*=fromEnd/p.release;
  return value;
}
inline double noise(Shape shape,NodeState& st) {
  double white=st.rng.bipolar();
  if (shape==Shape::White) return white;
  if (shape==Shape::Brown) {
    st.brown=.994*st.brown+.027*white;
    st.dc=.999*st.dc+.001*st.brown;
    return 3*(st.brown-st.dc);
  }
  auto* b=st.pink;
  b[0]=.99886*b[0]+white*.0555179; b[1]=.99332*b[1]+white*.0750759;
  b[2]=.969*b[2]+white*.153852; b[3]=.8665*b[3]+white*.3104856;
  b[4]=.55*b[4]+white*.5329522; b[5]=-.7616*b[5]-white*.016898;
  double value=(b[0]+b[1]+b[2]+b[3]+b[4]+b[5]+b[6]+white*.5362)*.21;
  b[6]=white*.115926;
  return value;
}
inline NodeState initialState(const CompiledNode& item,uint64_t seed,int rate) {
  const auto& n=item.node;
  const auto& p=n.p;
  NodeState st;
  st.rng=Pcg32(splitMix((n.seedLocked?n.seed:seed)^hashId(n.id)^hashId(generatorVersion)),hashId(n.id));
  st.hold=st.rng.bipolar();
  st.filter.setup(p.shape,p.cutoff,p.q,rate,p.index*2);
  if (n.type==NodeType::Saturate) {
    const auto stages=st.saturationOutput.size();
    for (size_t i=0;i<stages;++i) {
      // Remove interpolation images before shaping and excess harmonics before decimation.
      const auto q=1./(2*std::cos(pi*(2*i+1)/(4*stages)));
      st.saturationOutput[i].setup(Shape::Low,.40*rate,q,rate*p.oversampling);
      if (p.oversampling>1) st.saturationInput[i]=st.saturationOutput[i];
    }
  }
  if (n.type==NodeType::Friction) st.filter.setup(Shape::Band,p.cutoff,p.q,rate);
  if (n.type==NodeType::Delay || n.type==NodeType::Reverb) {
    const int taps=n.type==NodeType::Delay?1:4;
    constexpr double room[]{.0297,.0371,.0411,.0437};
    size_t total=0;
    for (int i=0;i<taps;++i) {
      st.delayOffset[i]=total;
      st.delayLength[i]=size_t(std::max(1L,std::lround(rate*(taps==1?p.seconds:room[i]*(1+.3*p.spread)))));
      st.delayFeedback[i]=taps==1?p.feedback:
        std::pow(.001,double(st.delayLength[i])/(std::max(.1,p.seconds)*rate));
      total+=st.delayLength[i];
    }
    st.delay.assign(total,0);
  }
  if (n.type==NodeType::Modal) for (int i=0;i<p.count;++i) {
    const double f=std::min(.45*rate,p.frequency*(1+i*(1.+.6*p.spread))*(1+.12*p.spread*st.rng.bipolar()));
    const double theta=2*pi*f/rate;
    const double r=std::exp(-std::log(1000.)/(p.resonance/(1+.12*i)*rate));
    st.modes[i]={2*r*std::cos(theta),r*r,std::sin(theta)/(1.+i),0,0};
  }
  return st;
}
inline double sampleAt(const Sample& s,double frame) {
  if (!s.pcm || frame<0 || frame>=s.pcm->size()/2) return 0;
  const auto frames=s.pcm->size()/2;
  auto a=size_t(frame), b=std::min(a+1,frames-1);
  return lerp(.5*((*s.pcm)[2*a]+(*s.pcm)[2*a+1]),.5*((*s.pcm)[2*b]+(*s.pcm)[2*b+1]),frame-a);
}
inline double processNode(const CompiledNode& item,NodeState& st,const std::vector<double>& values,
                          int frame,int length,int rate) {
  const auto& n=item.node;
  const auto& p=n.p;
  double in=0;
  for (auto input:item.audio) in+=values[input];
  if (n.bypass && audioInput(n.type)) return in;
  const auto control=[&](int index){return index<0?0.:values[size_t(index)];};
  const double bend=p.sweep*double(frame)/std::max(1,length-1)+12*control(item.pitch);
  double y=0;
  switch (n.type) {
  case NodeType::Oscillator: {
    double f=std::clamp(bend==0?p.frequency:p.frequency*std::exp2(bend/12),.01,.45*rate);
    double dt=f/rate, phase=st.phase;
    if (p.shape==Shape::Sine) {
      const double fm=std::min(p.index,std::max(0.,(.45*rate/f-1)/p.ratio-1.));
      y=std::sin(2*pi*phase+fm*std::sin(2*pi*st.fmPhase));
      st.fmPhase=wrap(st.fmPhase+std::min(dt*p.ratio,.45));
    } else if (p.shape==Shape::Saw) y=bandLimitedSaw(phase,dt);
    else if (p.shape==Shape::Pulse) y=pulse(phase,dt,p.duty)-(2*p.duty-1);
    else {
      st.triangle=(1-2*dt)*st.triangle+4*dt*pulse(phase,dt,.5);
      st.dc+=.001*(st.triangle-st.dc);
      y=st.triangle-st.dc;
    }
    st.phase=wrap(phase+dt);
    break;
  }
  case NodeType::Noise: y=noise(p.shape,st); break;
  case NodeType::Impulse: y=frame==0?1:0; break;
  case NodeType::Lfo: {
    if (p.shape==Shape::SampleHold) y=st.hold;
    else if (p.shape==Shape::Triangle) y=1-4*std::abs(st.phase-.5);
    else y=std::sin(2*pi*st.phase);
    st.phase+=p.rate/rate;
    if (st.phase>=1) { st.phase-=1; st.hold=st.rng.bipolar(); }
    return y*p.depth;
  }
  case NodeType::Envelope: y=in*envelope(n,st,frame,length,rate); break;
  case NodeType::Filter:
    if (item.cutoff>=0) {
      const auto wanted=std::clamp(p.cutoff*std::exp2(3*control(item.cutoff)),10.,.45*rate);
      if (frame==0) st.slow=wanted;
      st.slow+=(wanted-st.slow)*.002;
      if (!(frame&7)) st.filter.setup(p.shape,st.slow,p.q,rate,p.index*2);
    }
    y=st.filter.apply(in); break;
  case NodeType::Gain: case NodeType::Mix: y=in; break;
  case NodeType::Modal:
    for (int i=0;i<p.count;++i) {
      auto& m=st.modes[i];
      const double out=m.feed*in+m.c*m.y1-m.r2*m.y2;
      m.y2=m.y1; m.y1=out;
      y+=out;
    }
    break;
  case NodeType::Friction: {
    const auto tick=st.rng.unit()<p.rate/rate;
    st.slow=.93*st.slow+(tick?st.rng.bipolar()*p.spread:0);
    y=st.filter.apply(p.depth*st.rng.bipolar()+st.slow);
    break;
  }
  case NodeType::Sample: case NodeType::Granular: {
    const auto& s=item.sample;
    require(bool(s.pcm),"Sample dependency was not resolved.",ErrorCode::Dependency);
    const double start=p.regionStart*(s.pcm->size()/2), end=p.regionEnd*(s.pcm->size()/2);
    const double stride=double(s.rate)/rate*std::exp2(bend/12)*(p.reverse?-1:1);
    if (n.type==NodeType::Sample) {
      if (frame==0) st.counter=p.reverse?end-1:start;
      if (st.counter>=start && st.counter<end) y=sampleAt(s,st.counter);
      st.counter+=stride;
    } else {
      st.counter+=p.rate/rate;
      if (frame==0 || st.counter>=1) {
        if (st.counter>=1) st.counter-=1;
        for (auto& g:st.grains) if (!g.length) {
          const auto base=bounded(.5+(st.rng.unit()-.5)*p.jitter);
          g={start+base*std::max(0.,end-start-1),stride*std::exp2(st.rng.bipolar()*p.spread/6),
             0,std::max(2,int(std::round(p.seconds*rate)))};
          break;
        }
      }
      double weights=0;
      for (auto& g:st.grains) if (g.length) {
        const double window=.5-.5*std::cos(2*pi*g.age/(g.length-1));
        if (g.position>=start && g.position<end) y+=window*sampleAt(s,g.position);
        weights+=window;
        g.position+=g.step;
        if (++g.age==g.length) g.length=0;
      }
      y/=std::max(1.,weights);
    }
    break;
  }
  case NodeType::Saturate: {
    const auto drive=1+9*p.depth;
    for (int i=1;i<=p.oversampling;++i) {
      const double sample=lerp(st.previous,in,double(i)/p.oversampling);
      double shaped=sample;
      for (auto& filter:st.saturationInput) shaped=filter.apply(shaped);
      shaped=std::tanh(shaped*drive)/std::tanh(drive);
      for (auto& filter:st.saturationOutput) shaped=filter.apply(shaped);
      if (i==p.oversampling) y=lerp(sample,shaped,p.mix);
    }
    st.previous=in;
    break;
  }
  case NodeType::Bitcrush: {
    const double quant=double(1u<<(p.bits-1));
    if (frame%p.downsample==0) st.hold=std::round(in*quant)/quant;
    y=lerp(in,st.hold,p.mix);
    break;
  }
  case NodeType::Delay: case NodeType::Reverb: {
    const bool room=n.type==NodeType::Reverb;
    const int taps=room?4:1;
    for (int i=0;i<taps;++i) {
      auto& tap=st.delay[st.delayOffset[i]+st.delayCursor[i]];
      y+=tap/taps;
      const double feedback=st.delayFeedback[i];
      tap=float(in+tap*feedback);
      if (++st.delayCursor[i]>=st.delayLength[i]) st.delayCursor[i]=0;
    }
    y=n.type==NodeType::Delay?(1-p.mix)*in+p.mix*y:lerp(in,y,p.mix);
    break;
  }
  case NodeType::Compressor: case NodeType::Limiter: {
    const auto peak=std::abs(in);
    const auto speed=std::max(1./rate,peak>st.detector?p.attack:p.release);
    st.detector+=(peak-st.detector)*(1-std::exp(-1/(speed*rate)));
    const double level=20*std::log10(std::max(1.e-8,st.detector));
    const double over=level-p.threshold;
    const double knee=p.knee;
    const double soft=knee>0 && over>-knee/2 && over<knee/2 ? (over+knee/2)*(over+knee/2)/(2*knee) : std::max(0.,over);
    const double desired=std::pow(10.,-soft*(1-1/std::max(1.,p.ratio))/20.);
    st.gain+=(desired-st.gain)*.08;
    y=in*st.gain;
    if (n.type==NodeType::Limiter) {
      const double ceiling=std::pow(10.,p.threshold/20.);
      y=std::clamp(y,-ceiling,ceiling);
    }
    break;
  }
  }
  return y*p.amplitude*(1+control(item.am));
}
inline Metrics analyse(const Pcm& pcm,double rawPeak=0,Control* control=nullptr) {
  Metrics m;
  m.rawPeak=rawPeak;
  if (pcm.empty()) return m;
  double squares=0;
  for (size_t i=0;i<pcm.size();++i) {
    if (control && !(i&2047)) control->check();
    const double x=pcm[i];
    m.peak=std::max(m.peak,std::abs(x));
    squares+=x*x;
    (i&1?m.dcRight:m.dcLeft)+=x;
  }
  const auto frames=pcm.size()/2;
  m.dcLeft/=frames; m.dcRight/=frames;
  m.rms=std::sqrt(squares/pcm.size());
  m.truePeak=m.peak;
  if (m.peak==0) return m;
  // Four-phase, 16-tap windowed-sinc intersample measurement.
  static const auto phases=[] {
    std::array<std::array<double,16>,3> out{};
    for (size_t p=0;p<3;++p) {
      double sum=0;
      for (int k=0;k<16;++k) {
        const double x=k-7.-(p+1)*.25;
        const double w=.5+.5*std::cos(pi*x/8);
        out[p][k]=std::sin(pi*x)/(pi*x)*w;
        sum+=out[p][k];
      }
      for (auto& k:out[p]) k/=sum;
    }
    return out;
  }();
  for (size_t frame=0;frame+1<frames;++frame) for (int c=0;c<2;++c) {
    if (control && c==0 && !(frame&1023)) control->check();
    for (const auto& phase:phases) {
      double value=0;
      for (int k=0;k<16;++k) {
        auto j=std::clamp<int64_t>(int64_t(frame)+k-7,0,int64_t(frames)-1);
        value+=pcm[2*size_t(j)+c]*phase[k];
      }
      m.truePeak=std::max(m.truePeak,std::abs(value));
    }
  }
  return m;
}
inline void smoothLoopSeam(Pcm& pcm,const Loop& loop,int rate) {
  const int fade=std::min(rate/1000,(loop.end-loop.start)/4);
  if (fade<3) return;
  for (int c=0;c<2;++c) {
    const auto head=size_t(loop.start)*2+c, tail=size_t(loop.end-1)*2+c;
    const float seam=(pcm[head]+pcm[tail])*.5f;
    for (int i=0;i<fade;++i) {
      const auto t=bounded(double(i-1)/(fade-2));
      const auto mix=t*t*(3-2*t);
      pcm[head+2*i]=float(lerp(seam,pcm[head+2*i],mix));
      pcm[tail-2*i]=float(lerp(seam,pcm[tail-2*i],mix));
    }
  }
}
inline void removeDc(Pcm& pcm,int fade,Control* control=nullptr) {
  const int frames=int(pcm.size()/2);
  const auto weight=[&](int f) {
    return fade?bounded(double(std::min(f,frames-1-f))/fade):1.;
  };
  double mean[2]{}, weights=0;
  for (int f=0;f<frames;++f) {
    if (control && !(f&1023)) control->check();
    const auto w=weight(f);
    mean[0]+=pcm[2*f]*w; mean[1]+=pcm[2*f+1]*w;
    weights+=w;
  }
  if (weights) { mean[0]/=weights; mean[1]/=weights; }
  for (int f=0;f<frames;++f) {
    if (control && !(f&1023)) control->check();
    const auto w=weight(f);
    pcm[2*f]=float((pcm[2*f]-mean[0])*w);
    pcm[2*f+1]=float((pcm[2*f+1]-mean[1])*w);
  }
}
inline void peakGuard(Pcm& pcm,Metrics& metrics,double ceiling,Control* control=nullptr) {
  if (metrics.truePeak<=ceiling) return;
  const auto gain=ceiling/metrics.truePeak;
  for (size_t i=0;i<pcm.size();++i) {
    if (control && !(i&2047)) control->check();
    pcm[i]=float(pcm[i]*gain);
  }
  metrics.peak*=gain; metrics.truePeak*=gain; metrics.rms*=gain;
  metrics.dcLeft*=gain; metrics.dcRight*=gain;
}
inline Render render(const Plan& plan,Control* control=nullptr,unsigned block=256) {
  require(block>=1 && block<=1024,"Invalid block length.");
  if (control) control->check();
  auto pcm=std::make_shared<Pcm>(size_t(plan.frames)*2);
  uint64_t total=0, done=0;
  for (const auto& layer:plan.layers) total+=layer.layer.frames;
  for (const auto& layer:plan.layers) {
    std::vector<NodeState> states(plan.nodes.size());
    for (auto i:layer.order) states[i]=initialState(plan.nodes[i],plan.seed,plan.rate);
    std::vector<double> values(plan.nodes.size());
    const auto& l=layer.layer;
    const double left=std::cos(pi*(l.pan+1)/4)*l.gain;
    const double right=std::sin(pi*(l.pan+1)/4)*l.gain;
    for (int first=0;first<l.frames;first+=int(block)) {
      if (control) { control->check(); control->progress=unsigned(done*85/std::max(uint64_t(1),total)); }
      int end=std::min(l.frames,first+int(block));
      for (int i=first;i<end;++i) {
        for (auto j:layer.order) {
          values[j]=processNode(plan.nodes[j],states[j],values,i,l.frames,plan.rate);
          if (!std::isfinite(values[j]) || std::abs(values[j])>1000000)
            throw Error(ErrorCode::Dsp,plan.nodes[j].node.id+": unstable signal at frame "+std::to_string(i));
        }
        const auto sample=values[layer.output]*plan.gain;
        (*pcm)[size_t(l.start+i)*2]+=float(sample*left);
        (*pcm)[size_t(l.start+i)*2+1]+=float(sample*right);
      }
      done+=end-first;
    }
  }
  double rawPeak=0;
  for (size_t i=0;i<pcm->size();++i) {
    if (control && !(i&2047)) control->check();
    rawPeak=std::max(rawPeak,std::abs(double((*pcm)[i])));
  }
  auto loop=plan.loop;
  if (loop.end && loop.crossfade>0) {
    const int start=loop.start, end=loop.end, n=loop.crossfade;
    for (int i=0;i<n;++i) {
      const double phase=n==1?pi/2:double(i)/(n-1)*pi/2;
      for (int c=0;c<2;++c) {
        auto& tail=(*pcm)[size_t(end-n+i)*2+c];
        tail=float(tail*std::cos(phase)+(*pcm)[size_t(start+i)*2+c]*std::sin(phase));
      }
    }
    loop.start+=n;
  }
  if (loop.end) smoothLoopSeam(*pcm,loop,plan.rate);
  removeDc(*pcm,loop.end?0:std::max(1,plan.rate*2/1000),control);
  if (control) { control->check(); control->progress=92; }
  Render result;
  result.pcm=pcm; result.rate=plan.rate; result.loop=loop;
  result.metrics=analyse(*pcm,rawPeak,control);
  peakGuard(*pcm,result.metrics,.891250938,control);
  for (int i=0;i<plan.frames;++i) {
    if (control && !(i&1023)) control->check();
    const auto peak=std::max(std::abs((*pcm)[size_t(i)*2]),std::abs((*pcm)[size_t(i)*2+1]));
    auto& slot=result.peaks[size_t(i)*result.peaks.size()/size_t(plan.frames)];
    slot=std::max(slot,peak);
  }
  if (control) { control->check(); control->progress=100; }
  return result;
}
} // namespace ftebroom::soundstudio
