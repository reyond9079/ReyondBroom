// SPDX-License-Identifier: GPL-2.0-or-later
#include "../native/soundstudio/presets.h"
#include "../native/soundstudio/variations.h"
#include "../native/soundstudio/binding.h"
#include "../native/soundstudio/events.h"
#include <iostream>

using namespace ftebroom::soundstudio;

namespace {
void check(bool value,const char* label) {
  if (!value) throw std::runtime_error(label);
}
template<class Fn>
void rejects(ErrorCode category,Fn action) {
  try {
    action();
  } catch (const Error& e) {
    check(e.code==category,"Wrong error code");
    return;
  }
  throw std::runtime_error("Invalid input was accepted");
}
Document tone(double frequency=440) {
  Document d;
  d.id="sine"; d.name="Sine"; d.gain=.5;
  Node gen; gen.id="sine"; gen.p.frequency=frequency;
  d.nodes={gen};
  d.layers={{"body","Body","sine",0,d.frames}};
  return d;
}
double spectralPower(const Pcm& pcm,int rate,double frequency) {
  double real=0, imaginary=0;
  const auto frames=pcm.size()/2;
  for (size_t i=0;i<frames;++i) {
    double t=2*pi*frequency*i/rate;
    real+=pcm[i*2]*std::cos(t);
    imaginary+=pcm[i*2]*std::sin(t);
  }
  return 4*(real*real+imaginary*imaginary)/(frames*frames);
}
void testDocument() {
  Pcg32 rng(42,54);
  for (uint32_t expected:{0xa15c02b7u,0x7b47f409u,0xba1d3330u,0x83d2f293u,0xbfa4784bu,0xcbed606eu})
    check(rng.next()==expected,"Published PCG32 vector");
  auto d=tone();
  d.seed=UINT64_MAX;
  auto bytes=writeDocument(d).dump();
  check(writeDocument(readDocument(std::string_view(bytes))).dump()==bytes,"Exact document and uint64 seed round trip");
  rejects(ErrorCode::Schema,[]{ parseJson("{\"id\":1,\"id\":2}"); });
  rejects(ErrorCode::Schema,[]{ parseJson("{\"a\":[[[[}"); });
  rejects(ErrorCode::Schema,[]{ parseJson(std::string(250,'[')); });
  rejects(ErrorCode::Schema,[]{ seedNumber("18446744073709551616"); });
  auto j=writeDocument(d);
  j["schemaVersion"]=2;
  rejects(ErrorCode::Schema,[&]{ readDocument(j); });
  rejects(ErrorCode::Schema,[&]{ auto invalid=d; invalid.layers[0].start=-1; compile(invalid); });
}
void testGraph() {
  auto d=tone();
  Node a; a.id="a"; a.type=NodeType::Gain;
  Node b=a; b.id="b";
  d.nodes.push_back(a); d.nodes.push_back(b);
  d.connections={{"a","b","audio"},{"b","a","audio"}};
  rejects(ErrorCode::Schema,[&]{ compile(d); });
  d.connections={{"sine","b","cutoff"},{"b","a","audio"}};
  rejects(ErrorCode::Schema,[&]{ compile(d); });
  d.connections={{"sine","b","audio"},{"b","a","audio"}};
  d.layers[0].output="a";
  auto one=render(compile(d),nullptr,1);
  auto full=render(compile(d),nullptr,512);
  check(*one.pcm==*full.pcm,"Block size changed the render");
  check(std::abs(one.metrics.rms-.25)<.002,"Sine RMS");
  check(spectralPower(*one.pcm,one.rate,440)>10000*spectralPower(*one.pcm,one.rate,480),"Sine frequency");
  check(std::abs(one.metrics.dcLeft)<.0001 && one.pcm->front()==0 && one.pcm->back()==0,"DC and one-shot fade");
  auto invalid=d;
  invalid.nodes[0].p.frequency=std::numeric_limits<double>::quiet_NaN();
  rejects(ErrorCode::Schema,[&]{ compile(invalid); });
  Control cancel; cancel.cancelled=true;
  rejects(ErrorCode::Cancelled,[&]{ render(compile(d),&cancel); });
}
void testSignalFixtures() {
  const auto d=tone(1000);
  const auto signal=render(compile(d));
  const double amplitude=d.gain/std::sqrt(2.);
  double worst=0;
  for (int i=128;i<d.frames-128;++i) {
    const auto expected=amplitude*std::sin(2*pi*i/48.);
    worst=std::max(worst,std::abs((*signal.pcm)[size_t(i)*2]-expected));
  }
  check(signal.pcm->size()==96000 && worst/amplitude<.0001 &&
        std::abs(signal.metrics.dcLeft)<1e-5,"1 kHz oscillator reference fixture");
  Biquad low;
  low.setup(Shape::Low,1000,.70710678,48000);
  double actual=0;
  for (int i=0;i<48000;++i) {
    const auto x=low.apply(std::sin(2*pi*i/48));
    if (i>=4800) actual+=x*x;
  }
  const double gainDb=10*std::log10(actual/43200*2);
  check(std::abs(gainDb+3.0103)<.05,"Biquad -3 dB frequency");
  auto delayed=tone();
  delayed.nodes[0].type=NodeType::Impulse;
  Node delay; delay.id="delay"; delay.type=NodeType::Delay;
  delay.p.seconds=.10; delay.p.feedback=.5; delay.p.mix=1;
  delayed.nodes.push_back(delay);
  delayed.connections={{"sine","delay","audio"}};
  delayed.layers[0].output="delay";
  const auto echo=render(compile(delayed));
  auto value=[&](size_t frame){ return (*echo.pcm)[frame*2]; };
  check(value(4800)-value(4799)>.34 && std::abs((value(9600)-value(9599))/(value(4800)-value(4799))-.5)<1e-5,
        "Delay length and feedback");

  constexpr double maxAliasPower=1.e-5; // -50 dB relative to the fundamental
  auto saw=tone(1750);
  saw.nodes[0].p.shape=Shape::Saw;
  const auto sawSignal=render(compile(saw));
  double sawAliasPower=0;
  for (int harmonic=14;harmonic<40;++harmonic) {
    const auto folded=std::abs(std::remainder(harmonic*1750.,48000.));
    if (std::remainder(folded,1750.))
      sawAliasPower+=spectralPower(*sawSignal.pcm,48000,folded);
  }
  check(sawAliasPower < maxAliasPower*spectralPower(*sawSignal.pcm,48000,1750),
        "Unwanted folded harmonics in saw-tooth fixture");

  auto shaped=tone(7000);
  Node saturation; saturation.id="saturation"; saturation.type=NodeType::Saturate;
  saturation.p.depth=.65; saturation.p.oversampling=4; saturation.p.mix=1;
  shaped.nodes.push_back(saturation);
  shaped.connections={{"sine","saturation","audio"}};
  shaped.layers[0].output="saturation";
  const auto saturated=render(compile(shaped));
  const double saturatedAlias=spectralPower(*saturated.pcm,48000,1000)+
                              spectralPower(*saturated.pcm,48000,13000);
  check(saturatedAlias<maxAliasPower*spectralPower(*saturated.pcm,48000,7000),
        "Unwanted folded harmonics after saturation");
}
void testWave(const fs::path& root) {
  auto d=tone();
  d.loop={1200,45000,720};
  auto r=render(compile(d));
  check(r.loop.start==1920,"Crossfade loop start");
  check(std::abs((*r.pcm)[2*r.loop.start]-(*r.pcm)[2*(r.loop.end-1)])<1e-7,
        "Crossfade did not align the loop seam");
  for (const auto& p:profiles) {
    auto baked=encodeWave(r,p,d.seed);
    auto repeated=encodeWave(r,p,d.seed);
    check(baked.bytes==repeated.bytes,"Dither changed same-seed WAV");
    const auto path=root/(std::string(p.id)+".wav");
    const auto m=manifest(d,p,baked,path,true);
    check(verifyWave(baked.bytes,m).at("valid")==true,"Export verification");
    auto wrong=m; wrong["sha256"]=std::string(64,'0');
    rejects(ErrorCode::Gate,[&]{verifyWave(baked.bytes,wrong);});
    const auto w=inspectWave(baked.bytes);
    check(w.rate==p.rate && w.channels==p.channels && w.bits==p.bits,"Unexpected WAV profile");
    check((w.loop.end!=0)==(p.loop==LoopMode::Cue||p.loop==LoopMode::Authoring),"Unexpected embedded loop");
    writeAtomic(path,baked.bytes);
    rejects(ErrorCode::Dependency,[&]{ inspectWave(std::string_view(baked.bytes).substr(0,baked.bytes.size()-1)); });
  }
  auto silent=render(compile(tone()));
  auto zero=std::make_shared<Pcm>(50);
  silent.pcm=zero;
  // Keep the byte owner alive while checking odd-size 8-bit data below.
  auto silence=encodeWave(silent,profile("q1.retro"),1);
  auto w=inspectWave(silence.bytes);
  check(std::all_of(w.data.begin(),w.data.end(),[](unsigned char x){return x==128;}),"8-bit silence must be unsigned 128");
  auto high=render(compile(tone(5700)));
  const auto lowpass=resample(*high.pcm,48000,11025);
  const Pcm interior(lowpass.begin()+512,lowpass.end()-512);
  check(analyse(interior).rms<high.metrics.rms*.001,"Retro downsample failed 60 dB stopband rejection");
  const auto pass=render(compile(tone(4410)));
  const auto converted=resample(*pass.pcm,48000,11025);
  check(std::abs(20*std::log10(analyse(converted).rms/pass.metrics.rms))<.2,"Retro passband exceeded 0.2 dB ripple");
  const std::string path="sound/rb/dark-blast/take.wav";
  check(bindingPath(gameBinding("q3.classic"),path)==path,"Quake III sound key includes sound dir");
  check(bindingPath(gameBinding("q2.classic"),path)=="rb/dark-blast/take.wav","Quake II sound key is relative");
  check(gameBinding("hl.goldsrc").key=="message" && gameBinding("q1.conservative").entity.empty(),
    "Incorrect target binding capability");
  rejects(ErrorCode::Schema,[]{bindingPath(gameBinding("q3.classic"),"sound/rb/../take.wav");});
}
void testStorage(const fs::path& root) {
  auto d=tone();
  auto path=root/"check.rbsound";
  const auto previous=saveDocument(path,d);
  d.seed=100;
  saveDocument(path,d);
  check(openDocument(path).seed==100 && openDocument(root/"check.rbsound.bak").seed==1,"Backup and atomic save");
  rejects(ErrorCode::Io,[&]{saveDocument(path,d,previous);});
  rejects(ErrorCode::Io,[&]{saveDocument(path,d,{},true);});
  bool blocked=false;
  try { writeAtomic(path,"wrong",false); } catch (const std::exception&) { blocked=true; }
  check(blocked,"Exclusive atomic write replaced an existing destination");
  check(openDocument(path).seed==100,"External change guard altered the source");
  check(!restrictedUri("../a.wav") && !restrictedUri("C:/a.wav") && !restrictedUri("a.wav:s"),"Traversal path validation");
  const auto samples=render(compile(tone()));
  auto baked=encodeWave(samples,profile("q1.conservative"),1);
  writeAtomic(root/"dep.wav",baked.bytes);
  d.dependencies={{"dep","dep.wav",ftebroom::sha256(baked.bytes),"CC0-1.0","Synthetic test fixture","audio/wav",22050,1,baked.frames}};
  d.nodes[0].type=NodeType::Sample;
  d.nodes[0].dependency="dep";
  auto loaded=resolveSamples(d,root);
  check(render(compile(d,loaded)).metrics.rms>.01,"Decoded mono dependency");
  const auto copy=portableCopy(d,root,root/"portable");
  const auto packaged=openDocument(copy);
  const auto bundled=resolveSamples(packaged,copy.parent_path());
  check(*render(compile(d,loaded)).pcm==*render(compile(packaged,bundled)).pcm,
    "Portable sample package changed the sound");
  const auto hybrid=importSample(tone(),root,root/"dep.wav","CC0-1.0","Synthetic test fixture");
  check(hybrid.layers.size()==2 && hybrid.dependencies.size()==1 && !resolveSamples(hybrid,root).empty(),
    "Imported sample was not attached to a separate layer");
  auto bytes=baked.bytes;
  bytes.back()^=1;
  writeAtomic(root/"dep.wav",bytes);
  rejects(ErrorCode::Dependency,[&]{resolveSamples(d,root);});
  const auto& originalSample=hybrid.dependencies.front();
  const auto replacement=encodeWave(render(compile(tone(650))),profile("q1.conservative"),1);
  writeAtomic(root/"replacement.wav",replacement.bytes);
  Control cancelled; cancelled.cancelled=true;
  rejects(ErrorCode::Cancelled,[&]{
    relinkSample(hybrid,root,originalSample.id,root/"replacement.wav","CC0-1.0","Synthetic test fixture",&cancelled);
  });
  const auto replacementHash=ftebroom::sha256(replacement.bytes);
  check(!fs::exists(root/"assets"/("wav-"+replacementHash.substr(0,20)+".wav")),"Cancelled relink left a new asset");
  const auto linked=relinkSample(hybrid,root,originalSample.id,root/"replacement.wav","CC0-1.0","Synthetic test fixture");
  const auto& linkedSample=linked.dependencies.front();
  check(linkedSample.id==originalSample.id && linkedSample.sha256==replacementHash && linkedSample.uri!=originalSample.uri,
    "Relink did not preserve the reference or choose a new content path");
  const auto originalGraph=writeDocument(hybrid), linkedGraph=writeDocument(linked);
  check(originalGraph["layers"]==linkedGraph["layers"] && originalGraph["nodes"]==linkedGraph["nodes"],
    "Relink changed the sample layer or graph");
  saveDocument(root/"relinked.rbsound",linked);
  check(resolveSamples(openDocument(root/"relinked.rbsound"),root).size()==1 && resolveSamples(hybrid,root).size()==1,
    "Relink did not survive a round trip or keep the old sample available");
}
void testVariations() {
  auto d=instantiate(presets().front());
  const auto unchanged=writeDocument(d);
  std::vector<Metrics> zeroIntensityMetrics;
  check(variations(d,{},8,0,nullptr,&zeroIntensityMetrics).empty() &&
        zeroIntensityMetrics.empty() && writeDocument(d)==unchanged,
        "Zero intensity must leave the original sound unchanged");
  d.locks={"seed","pitch","duration"};
  auto target=d.macros[1].targets[0];
  lockTarget(d,target,true);
  auto original=compile(d);
  auto a=variations(d,{},4,.7), b=variations(d,{},4,.7);
  check(a.size()==4 && b.size()==4,"Missing variation candidates");
  for (size_t i=0;i<a.size();++i) {
    check(writeDocument(a[i])==writeDocument(b[i]),"Variation derivation changed");
    const auto p=compile(a[i]);
    check(p.frames==d.frames && p.seed==d.seed && p.nodes[0].node.p.frequency==original.nodes[0].node.p.frequency,
          "Duration, seed or pitch lock changed");
    check(p.nodes[3].node.p.cutoff==original.nodes[3].node.p.cutoff,"Effective target lock changed");
  }
  for (const auto& macro:d.macros) d.locks.insert(macro.id);
  rejects(ErrorCode::Schema,[&]{variations(d,{},1,.8);});
}
void testEvents() {
  const std::string wav="sound/rb/object/chime.wav";
  const EventTrack track{"models/fixture.mdl","walk",24,24,{{"left",wav,4},{"right",wav,16}}};
  const auto restored=readEvents(writeEvents(track));
  check(eventsCrossed(restored,3,4,true,false).size()==1,"Animation event did not fire when crossed");
  check(eventsCrossed(restored,4,4,true,false).empty(),"Animation event fired twice");
  check(eventsCrossed(restored,0,17,false,false).empty(),"Scrubbing fired an animation event");
  const auto loop=eventsCrossed(restored,14,6,true,true);
  check(loop.size()==2 && loop[0].id=="right" && loop[1].id=="left","Animation loop order");
  const EventTrack quake{"progs/fixture.mdl","frames",24,24,{{"start",wav,0},{"mid",wav,12}}};
  const auto preview=readEvents(writeEvents(quake));
  check(eventsDuringPlayback(preview,.49,.51,1).size()==1,"Playback missed the next cue");
  check(eventsDuringPlayback(preview,.51,.49,1).empty(),"A seek emitted a cue");
  const auto wrap=eventsDuringPlayback(preview,.99,1.01,1);
  check(wrap.size()==1 && wrap[0].id=="start","Playback missed the frame-zero cue at wrap");
  check(eventsDuringPlayback(preview,.1,3.5,1).size()==2,"A stalled frame repeated its cues");
}
void testProfile(const Document& d,const Render& render,const Profile& p) {
  const auto wav=encodeWave(render,p,d.seed);
  const auto decoded=readWave(wav.bytes);
  const auto metrics=analyse(*decoded.pcm);
  if (metrics.truePeak>.903 || std::abs(metrics.dcLeft)>.001 || std::abs(metrics.dcRight)>.001 ||
      metrics.rms<=.001)
    throw std::runtime_error(d.id+" / "+std::string(p.id)+" failed decoded audio bounds for seed "+
        std::to_string(d.seed)+": peak "+std::to_string(metrics.truePeak)+
        ", DC "+std::to_string(metrics.dcLeft)+", RMS "+std::to_string(metrics.rms));
  if (wav.loop.end) {
    const auto& samples=*decoded.pcm;
    const auto begin=size_t(wav.loop.start)*2, end=size_t(wav.loop.end-1)*2;
    for (int c=0;c<p.channels;++c) {
      const auto cross=samples[begin+c]-samples[end+c];
      const auto first=samples[begin+c+2]-samples[begin+c];
      const auto last=samples[end+c]-samples[end+c-2];
      check(std::abs(cross)<=.005 && std::abs(first-last)<=.01,"Exported loop discontinuity");
    }
  }
}
void setRate(Document& d,int rate) {
  const auto previous=d.rate;
  const auto atRate=[&](int frame){return int(std::lround(double(frame)*rate/previous));};
  d.rate=rate; d.frames=atRate(d.frames);
  for (auto& l:d.layers) {
    l.start=atRate(l.start);
    l.frames=std::min(d.frames-l.start,atRate(l.frames));
  }
  d.loop={atRate(d.loop.start),atRate(d.loop.end),atRate(d.loop.crossfade)};
}
Json catalogue(unsigned seeds,bool fullAcoustics) {
  std::set<std::string> ids, fingerprints, output;
  std::array<size_t,10> familyCounts{};
  size_t loops=0, complex=0;
  Json metrics=Json::array();
  for (const auto& preset:presets()) {
    auto d=instantiate(preset);
    ++familyCounts[familyIndex(preset)];
    check(ids.insert(d.id).second,"Duplicate factory ID");
    auto j=writeDocument(d);
    check(fingerprints.insert(j["nodes"].dump()+j["layers"].dump()).second,"Structurally identical factory recipe");
    loops+=d.loop.end!=0;
    complex+=std::any_of(d.nodes.begin(),d.nodes.end(),[](const Node& n) {
      return n.type==NodeType::Modal || n.type==NodeType::Friction;
    });
    double minRms=1,maxPeak=0,maxDc=0;
    for (unsigned i=0;i<seeds;++i) {
      if (i) d.seed=splitMix(d.seed+i);
      auto r=render(compile(d));
      if (i==0) {
        const auto bytes=std::string_view(reinterpret_cast<const char*>(r.pcm->data()),r.pcm->size()*sizeof(float));
        check(output.insert(ftebroom::sha256(bytes)).second,"Identical factory audio");
      }
      minRms=std::min(minRms,r.metrics.rms);
      maxPeak=std::max(maxPeak,r.metrics.rawPeak);
      maxDc=std::max({maxDc,std::abs(r.metrics.dcLeft),std::abs(r.metrics.dcRight)});
      if (fullAcoustics) {
        auto alt=d; setRate(alt,44100);
        const auto other=render(compile(alt));
        for (const auto& p:profiles) {
          testProfile(d,r,p);
          testProfile(alt,other,p);
        }
      }
    }
    if (minRms<=.001 || maxPeak>1.4 || maxDc>.001)
      throw std::runtime_error(d.id+" failed the basic acoustic bounds, RMS "+std::to_string(minRms)+
        ", peak "+std::to_string(maxPeak)+", DC "+std::to_string(maxDc));
    metrics.push_back({{"id",d.id},{"rmsMin",minRms},{"rawPeakMax",maxPeak},{"dcMax",maxDc},{"loop",d.loop.end!=0}});
  }
  check(familyCounts==std::array<size_t,10>{24,16,24,24,24,16,24,20,16,12},"Incorrect factory family counts");
  check(loops>=30 && complex>=20,"Too few loop or modal/friction factory recipes");
  return {{"presets",metrics},{"seeds",seeds},{"loopCount",loops},{"complexCount",complex},
    {"caseCount",ids.size()*seeds},{"decodedExports",fullAcoustics?ids.size()*seeds*std::size(profiles)*2:0}};
}
}
int main(int argc,char** argv) {
  try {
    check(argc>=2,"Provide a dedicated test output directory");
    const auto root=fs::u8path(argv[1]);
    fs::create_directories(root);
    const unsigned seeds=argc>2?std::stoul(argv[2]):1;
    check(seeds>=1 && seeds<=32,"Seed count is outside the test range");
    testDocument();
    testGraph();
    testSignalFixtures();
    testWave(root);
    testStorage(root);
    testVariations();
    testEvents();
    const bool full=argc>3 && std::string_view(argv[3])=="--full-acoustics";
    auto evidence=catalogue(seeds,full);
    evidence["status"]="PASS";
    writeAtomic(root/"core.json",evidence.dump(2)+"\n");
    std::cout<<"PASS document, graph, DSP, WAV, storage, variation locks and "
             <<evidence["caseCount"]<<" factory renders\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr<<"FAIL "<<e.what()<<'\n';
    return 1;
  }
}
