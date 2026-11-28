// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "storage.h"

namespace ftebroom::soundstudio {
inline bool lockTarget(Document& d,const MacroTarget& target,bool lock) {
  auto node=std::find_if(d.nodes.begin(),d.nodes.end(),[&](const Node& n){return n.id==target.node;});
  if (node==d.nodes.end()) return false;
  const auto key=target.node+"."+target.parameter;
  if (!lock) return d.locks.erase(key)!=0;
  if (d.locks.count(key)) return false;
  auto plan=compile(d,{},true);
  const auto& def=parameter(target.parameter);
  node->p.*def.field=plan.nodes[size_t(node-d.nodes.begin())].node.p.*def.field;
  d.locks.insert(key);
  return true;
}
inline bool mutableMacro(const Document& d,const Macro& macro) {
  if (d.locks.count(macro.id) || macro.weight<=0) return false;
  return std::any_of(macro.targets.begin(),macro.targets.end(),[&](const MacroTarget& t) {
    const bool pitch=(t.parameter=="frequency" || t.parameter=="sweep" || t.parameter=="ratio" ||
                      t.parameter=="index" || t.parameter=="depth" || t.parameter=="rate");
    return t.minimum!=t.maximum && !d.locks.count(t.node+"."+t.parameter) &&
           (!pitch || !d.locks.count("pitch"));
  });
}
inline std::vector<Document> variations(const Document& parent,const Samples& samples,int count,double intensity,
                                         Control* control=nullptr,std::vector<Metrics>* metrics=nullptr) {
  require(count>=1 && count<=64 && inRange(intensity,0,1),"Invalid variation request.");
  if(intensity==0)return {};
  auto immutable=parent;
  if (parent.locks.count("pitch")) {
    for (const auto& macro:parent.macros)
      for (const auto& target:macro.targets)
        if (target.parameter=="frequency" || target.parameter=="sweep" || target.parameter=="ratio" ||
            target.parameter=="index" || target.parameter=="depth" || target.parameter=="rate")
          lockTarget(immutable,target,true);
  }
  const bool reseed=!parent.locks.count("seed") &&
    std::any_of(parent.nodes.begin(),parent.nodes.end(),[](const auto& n) {
      return !n.seedLocked && (n.type==NodeType::Noise || n.type==NodeType::Friction ||
        n.type==NodeType::Granular || n.type==NodeType::Modal ||
        (n.type==NodeType::Lfo && n.p.shape==Shape::SampleHold));
    });
  require(reseed ||
    std::any_of(immutable.macros.begin(),immutable.macros.end(),[&](const Macro& m){return mutableMacro(immutable,m); }),
    "No mutable parameters.");
  auto signature=[](const Plan& plan) {
    Json vector=Json::array();
    for (const auto& n:plan.nodes) vector.push_back(writeParameters(n.node.p));
    return vector.dump();
  };
  auto original=compile(parent,samples);
  std::set<std::string> hashes{signature(original)+std::to_string(parent.seed)};
  std::set<std::string> audioHashes;
  const auto addAudio=[&](const Render& rendered) {
    auto& pcm=*rendered.pcm;
    return audioHashes.insert(sha256({reinterpret_cast<const char*>(pcm.data()),pcm.size()*sizeof(float)})).second;
  };
  addAudio(render(original,control));
  std::vector<Document> accepted;
  for (int i=0;i<count;++i) {
    for (int attempt=0;attempt<32;++attempt) {
      if (control) control->check();
      const auto entropy=splitMix(parent.seed^hashId(generatorVersion)^splitMix(uint64_t(i)*32+attempt));
      auto candidate=immutable;
      if (reseed) candidate.seed=splitMix(entropy);
      for (auto& macro:candidate.macros) if (mutableMacro(candidate,macro)) {
        Pcg32 rng(entropy,hashId(macro.id));
        // Sum of uniforms: bounded, symmetric, repeatable. Reflect the first
        // excursion at either endpoint so the extreme settings stay mutable.
        const auto change=(rng.bipolar()+rng.bipolar()+rng.bipolar())*intensity*macro.weight*.16;
        const auto value=macro.value+change;
        macro.value=value<0?-value:value>1?2-value:value;
      }
      Plan plan;
      try { plan=compile(candidate,samples); }
      catch (const Error& error) {
        if (error.code==ErrorCode::Schema) continue;
        throw;
      }
      if (!hashes.insert(signature(plan)+std::to_string(candidate.seed)).second) continue;
      auto baked=render(plan,control);
      if (baked.metrics.rms<.0001 || baked.metrics.rawPeak>1.4 || !addAudio(baked)) continue;
      candidate.name=parent.name.substr(0,224)+" - Variant "+std::to_string(i+1);
      candidate.id="variant-"+std::to_string(entropy);
      accepted.push_back(std::move(candidate));
      if (metrics) metrics->push_back(baked.metrics);
      break;
    }
  }
  return accepted;
}
} // namespace ftebroom::soundstudio
