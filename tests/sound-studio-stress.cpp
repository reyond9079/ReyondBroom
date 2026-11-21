// SPDX-License-Identifier: GPL-2.0-or-later
#include "../native/soundstudio/presets.h"
#include "../native/soundstudio/storage.h"
#include <chrono>
#include <future>
#include <iostream>
#include <thread>

using namespace ftebroom::soundstudio;
namespace {
using Clock=std::chrono::steady_clock;
std::string scramble(std::string bytes,Pcg32& rng) {
  int edits=1+rng.next()%12;
  for (int e=0;e<edits;++e) {
    const auto offset=rng.next()%(bytes.size()+1);
    const auto ch=char(rng.next()&255);
    switch (rng.next()%4) {
    case 0: if (offset<bytes.size()) bytes[offset]=ch; break;
    case 1: if (offset<bytes.size()) bytes.erase(offset,1); break;
    case 2: bytes.insert(offset,1,ch); break;
    default: bytes.resize(offset); break;
    }
  }
  return bytes;
}
Json fuzz(int seconds) {
  const auto d=instantiate(presets().front());
  const auto encoded=writeDocument(d).dump();
  const auto baked=encodeWave(render(compile(d)),profile("q1.conservative"),d.seed);
  const auto wavManifest=manifest(d,profile("q1.conservative"),baked,"test.wav",true).dump();
  const std::pair<const char*,std::string> fixtures[]={
    {"json",encoded},{"wav",baked.bytes},{"graph",encoded},{"manifest",wavManifest}
  };
  std::vector<std::future<std::pair<std::string,uint64_t>>> jobs;
  for (const auto& [kind,corpus]:fixtures) {
    jobs.push_back(std::async(std::launch::async,[&, kindName=std::string(kind), &seedCorpus=corpus] {
      Pcg32 rng(1,hashId(kindName));
      uint64_t count=0;
      const auto end=Clock::now()+std::chrono::seconds(seconds);
      do {
        auto candidate=scramble(seedCorpus,rng);
        try {
          if (kindName=="wav") inspectWave(candidate);
          else if (kindName=="manifest") verifyWave(baked.bytes,parseJson(candidate));
          else if (kindName=="graph") compile(readDocument(std::string_view(candidate)),{},true);
          else readDocument(std::string_view(candidate));
        } catch (const Error&) {
        }
        ++count;
      } while (Clock::now()<end);
      return std::make_pair(std::move(kindName),count);
    }));
  }
  Json result={{"secondsPerParser",seconds},{"cases",Json::object()}};
  for (auto& job:jobs) {
    auto [type,count]=job.get();
    result["cases"][type]=count;
  }
  return result;
}
Document shortGraph(unsigned i) {
  Pcg32 rng(i,12);
  auto d=instantiate(presets()[i%presets().size()]);
  d.seed=i; d.frames=400+int(rng.next()%3500); d.loop={};
  for (auto& layer:d.layers) { layer.start=0; layer.frames=d.frames; }
  for (auto& macro:d.macros) macro.value=rng.unit();
  return d;
}
Json stress() {
  unsigned runs=0;
  std::vector<std::future<unsigned>> workers;
  for (unsigned worker=0;worker<4;++worker) {
    workers.push_back(std::async(std::launch::async,[worker] {
      unsigned passed=0;
      for (unsigned i=worker;i<10000;i+=4) {
        auto d=shortGraph(i);
        const auto p=compile(d);
        const auto r=render(p);
        require(std::isfinite(r.metrics.rms) && r.metrics.truePeak<=.892 &&
                r.pcm->size()==size_t(d.frames)*2,"Invalid random render for seed "+std::to_string(i));
        if (i%100==0)
          require(*r.pcm==*render(p,nullptr,64).pcm,"Different random graph blocks");
        if (i%10==0) {
          Control c;
          c.cancelled=true;
          bool cancelled=false;
          try { render(p,&c); } catch (const Error& e) { cancelled=e.code==ErrorCode::Cancelled; }
          require(cancelled,"Pre-cancelled render did not terminate");
        }
        ++passed;
      }
      return passed;
    }));
  }
  for (auto& worker:workers) runs+=worker.get();
  auto d=instantiate(presets()[51]);
  d.frames=2*d.rate; d.loop={};
  for (auto& l:d.layers) { l.start=0; l.frames=d.frames; }
  const auto base=d.layers.front();
  for (int i=int(d.layers.size());i<8;++i) {
    auto l=base; l.id="layer-"+std::to_string(i);
    d.layers.push_back(std::move(l));
  }
  const auto p=compile(d);
  std::vector<double> timings;
  for (int i=0;i<110;++i) {
    const auto start=Clock::now();
    render(p);
    const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    if (i>=10) timings.push_back(ms);
  }
  std::sort(timings.begin(),timings.end());
  std::vector<double> cancellation;
  for (int i=0;i<1000;++i) {
    Control c;
    auto renderJob=std::async(std::launch::async,[&] {
      try { render(p,&c); }
      catch (const Error& e) { return e.code==ErrorCode::Cancelled; }
      return false;
    });
    const auto waiting=Clock::now();
    while (c.progress.load()==0 && std::chrono::duration<double>(Clock::now()-waiting).count()<1)
      std::this_thread::yield();
    require(c.progress.load()>0,"No progress from render worker");
    const auto start=Clock::now();
    c.cancelled=true;
    const auto success=renderJob.get();
    const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    require(success,"In-flight cancellation did not stop its render");
    cancellation.push_back(ms);
  }
  std::sort(cancellation.begin(),cancellation.end());
  return {{"randomGraphs",runs},{"cancelledBeforeRender",runs/10},
    {"cancelledWhileRendering",cancellation.size()},{"cancelMsMax",cancellation.back()},
    {"cancelMsP95",cancellation[949]},
    {"warm2s8LayersMs",{{"attempts",timings.size()},{"p95",timings[94]},{"p99",timings[98]},
       {"targetP95",250},{"targetPassed",timings[94]<=250}}}};
}
}
int main(int argc,char** argv) {
  try {
    require(argc>=2,"Usage: sound-studio-stress <new-report> [fuzz-seconds]");
    const auto report=fs::u8path(argv[1]);
    require(!fs::exists(report),"Choose a fresh report path.");
    Json evidence;
    if (argc>2) {
      const int seconds=std::stoi(argv[2]);
      require(seconds>=1 && seconds<=3600,"Choose a duration of 1 to 3600 seconds.");
      evidence=fuzz(seconds);
    } else evidence=stress();
    writeAtomic(report,evidence.dump(2)+"\n");
    std::cout<<evidence.dump(2)<<'\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
  }
}
