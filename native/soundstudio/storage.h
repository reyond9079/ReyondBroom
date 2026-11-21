// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "wave.h"
#include "../ftebroom_filesystem_path.h"
#include "../ftebroom_sha256.h"
#include <fstream>
#include <random>

namespace ftebroom::soundstudio {
namespace fs=std::filesystem;
inline std::string readBytes(const fs::path& path,size_t limit,ErrorCode code=ErrorCode::Io) {
  auto physical=filesystemAccessPath(path);
  std::error_code ec;
  require(fs::is_regular_file(physical,ec) && !ec,"Missing regular file: "+path.u8string(),code);
  auto size=fs::file_size(physical,ec);
  require(!ec && size<=limit,"Cannot read file or file exceeds its budget: "+path.u8string(),code);
  std::ifstream in(physical,std::ios::binary);
  std::string bytes(size_t(size),'\0');
  require(bool(in) && bool(in.read(bytes.data(),std::streamsize(bytes.size()))) &&
          in.peek()==std::char_traits<char>::eof(),"Cannot read complete file: "+path.u8string(),code);
  return bytes;
}
inline void writeAtomic(const fs::path& path,std::string_view bytes,bool replace=true) {
  const auto target=filesystemAccessPath(path);
  fs::path staging;
  std::random_device entropy;
  for (int attempt=0;attempt<12;++attempt) {
    auto candidate=target.parent_path()/(".rb-wave-"+std::to_string(entropy())+"-"+std::to_string(entropy()));
    std::error_code ec;
    if (fs::create_directory(candidate,ec)) { staging=candidate; break; }
    if (ec && ec!=std::errc::file_exists)
      throw Error(ErrorCode::Io,"Cannot create a staging folder: "+ec.message());
  }
  require(!staging.empty(),"Cannot reserve a staging folder.",ErrorCode::Io);
  const auto tmp=staging/"content";
  try {
    std::ofstream out(tmp,std::ios::binary);
    out.write(bytes.data(),std::streamsize(bytes.size()));
    out.close();
    require(bool(out),"Cannot write temporary file for "+path.u8string(),ErrorCode::Io);
#ifdef _WIN32
    const auto flags=MOVEFILE_WRITE_THROUGH | (replace?MOVEFILE_REPLACE_EXISTING:0);
    if (!MoveFileExW(tmp.c_str(),target.c_str(),flags))
      throw Error(ErrorCode::Io,"Cannot replace "+path.u8string()+" (Windows error "+
        std::to_string(GetLastError())+").");
#else
    if (replace) fs::rename(tmp,target);
    else fs::create_hard_link(tmp,target);
#endif
  } catch (...) {
    std::error_code ignored;
    fs::remove(tmp,ignored);
    fs::remove(staging,ignored);
    throw;
  }
  std::error_code ignored;
  fs::remove(tmp,ignored);
  fs::remove(staging,ignored);
}
inline std::string saveDocument(const fs::path& path,const Document& d,std::string_view expectedHash={},
                                bool createOnly=false) {
  compile(d,{},true);
  auto saved=writeDocument(d).dump(2)+"\n";
  if (fs::exists(filesystemAccessPath(path))) {
    require(!createOnly,"A procedural sound already exists at the destination.",ErrorCode::Io);
    auto previous=readBytes(path,documentLimit);
    require(expectedHash.empty() || sha256(previous)==expectedHash,
      "This sound source changed on disk. Reopen it or save a copy.",ErrorCode::Io);
    compile(readDocument(std::string_view(previous)),{},true);
    auto backup=path; backup+=".bak";
    writeAtomic(backup,previous);
    require(readBytes(path,documentLimit)==previous,"The source changed while saving.",ErrorCode::Io);
  } else {
    require(expectedHash.empty(),"The sound source was removed. Save a new copy.",ErrorCode::Io);
  }
  writeAtomic(path,saved,!createOnly);
  return sha256(saved);
}
inline Document openDocument(const fs::path& path,std::string* hash=nullptr) {
  const auto bytes=readBytes(path,documentLimit);
  auto d=readDocument(std::string_view(bytes));
  compile(d,{},true);
  if (hash) *hash=sha256(bytes);
  return d;
}
inline fs::path dependencyPath(const fs::path& root,const std::string& uri) {
  require(restrictedUri(uri),"Invalid relative dependency URI.",ErrorCode::Dependency);
  std::error_code ec;
  const auto base=fs::canonical(filesystemAccessPath(root.empty()?fs::current_path():root),ec);
  require(!ec,"Cannot open the dependency root.",ErrorCode::Dependency);
  auto path=base;
  for (const auto& part:fs::u8path(uri)) {
    path/=part;
    const auto status=fs::symlink_status(path,ec);
    require(!ec && !fs::is_symlink(status),"Dependency is missing or is a symbolic link: "+uri,ErrorCode::Dependency);
#ifdef _WIN32
    auto attributes=GetFileAttributesW(path.c_str());
    require(attributes!=INVALID_FILE_ATTRIBUTES && !(attributes&FILE_ATTRIBUTE_REPARSE_POINT),
      "Dependency path contains a Windows reparse point: "+uri,ErrorCode::Dependency);
#endif
  }
  return path;
}
inline Samples resolveSamples(const Document& d,const fs::path& root,Control* control=nullptr) {
  compile(d,{},true);
  Samples result;
  for (const auto& dep:d.dependencies) {
    if (control) control->check();
    require(dep.mediaType=="audio/wav","Sample dependencies require integer PCM WAV.",ErrorCode::Dependency);
    auto bytes=readBytes(dependencyPath(root,dep.uri),32*1024*1024,ErrorCode::Dependency);
    require(sha256(bytes)==dep.sha256,"Sample content changed. Relink to continue: "+dep.uri,ErrorCode::Dependency);
    auto sample=readWave(bytes);
    require(sample.rate==dep.rate && sample.channels==dep.channels && sample.pcm->size()==size_t(dep.frames)*2,
      "Dependency metadata changed: "+dep.uri,ErrorCode::Dependency);
    result.emplace(dep.id,std::move(sample));
  }
  return result;
}
inline fs::path childDirectory(const fs::path& root,const fs::path& relative) {
  require(!relative.empty() && !relative.has_root_path(),"Expected a relative child directory.",ErrorCode::Io);
  auto directory=fs::canonical(filesystemAccessPath(root));
  for (const auto& segment:relative) {
    require(segment!="." && segment!=".." && !segment.empty(),"Invalid staging directory.",ErrorCode::Io);
    directory/=segment;
    const auto candidate=filesystemAccessPath(directory);
    if (!fs::exists(candidate)) fs::create_directory(candidate);
    const auto status=fs::symlink_status(candidate);
    require(fs::is_directory(status) && !fs::is_symlink(status),"Directory is missing or redirected.",ErrorCode::Io);
#ifdef _WIN32
    const auto attributes=GetFileAttributesW(candidate.c_str());
    require(attributes!=INVALID_FILE_ATTRIBUTES && !(attributes&FILE_ATTRIBUTE_REPARSE_POINT),
      "Directory has a Windows reparse point.",ErrorCode::Io);
#endif
  }
  return directory;
}
inline Dependency sampleDependency(std::string_view bytes,std::string license,std::string provenance) {
  require(!license.empty() && license.size()<=128 && !provenance.empty() && provenance.size()<=2048,
          "Enter the sample license and origin.",ErrorCode::Dependency);
  const auto w=inspectWave(bytes);
  require(w.frames<=w.rate*30,"Import a WAV no longer than 30 seconds.",ErrorCode::Dependency);
  Dependency dep;
  dep.sha256=sha256(bytes);
  dep.id="wav-"+dep.sha256.substr(0,20);
  dep.uri="assets/"+dep.id+".wav";
  dep.license=std::move(license); dep.provenance=std::move(provenance);
  dep.frames=w.frames; dep.rate=w.rate; dep.channels=w.channels;
  return dep;
}
inline void storeSampleAsset(const fs::path& root,const Dependency& dep,std::string_view bytes,Control* control) {
  if (control) control->check();
  const auto asset=childDirectory(root,"assets")/fs::u8path(dep.uri).filename();
  if (fs::exists(filesystemAccessPath(asset))) {
    require(readBytes(dependencyPath(root,dep.uri),32*1024*1024)==bytes,
      "An unrelated asset already uses the sample destination.",ErrorCode::Io);
  } else writeAtomic(asset,bytes);
}
inline Document importSample(Document d,const fs::path& root,const fs::path& source,
                             std::string license,std::string provenance,Control* control=nullptr) {
  require(d.nodes.size()<256 && d.layers.size()<16 && d.dependencies.size()<32,
          "This sound already uses the maximum layers, nodes or dependencies.");
  const auto bytes=readBytes(source,32*1024*1024,ErrorCode::Dependency);
  const auto dep=sampleDependency(bytes,std::move(license),std::move(provenance));
  require(std::none_of(d.dependencies.begin(),d.dependencies.end(),[&](const Dependency& existing) {
    return existing.id==dep.id;
  }),"This sample is already in the sound.");
  d.dependencies.push_back(dep);
  Node node;
  node.id=dep.id; node.type=NodeType::Sample; node.dependency=dep.id;
  d.nodes.push_back(node);
  const int duration=std::clamp(int(std::lround(double(dep.frames)*d.rate/dep.rate)),1,d.frames);
  d.layers.push_back({node.id,"Imported WAV",node.id,0,duration,.65,0});
  compile(d,{},true);
  storeSampleAsset(root,dep,bytes,control);
  return d;
}
inline Document relinkSample(Document d,const fs::path& root,std::string_view id,const fs::path& source,
                             std::string license,std::string provenance,Control* control=nullptr) {
  auto dep=std::find_if(d.dependencies.begin(),d.dependencies.end(),[&](const Dependency& item) { return item.id==id; });
  require(dep!=d.dependencies.end(),"The sample is missing from this document.",ErrorCode::Dependency);
  const auto bytes=readBytes(source,32*1024*1024,ErrorCode::Dependency);
  auto replacement=sampleDependency(bytes,std::move(license),std::move(provenance));
  replacement.id=dep->id;
  *dep=std::move(replacement);
  compile(d,{},true);
  storeSampleAsset(root,*dep,bytes,control);
  return d;
}
inline fs::path portableCopy(const Document& document,const fs::path& sourceRoot,const fs::path& destination,
                             Control* control=nullptr) {
  compile(document,{},true);
  const auto path=filesystemAccessPath(destination);
  require(!fs::exists(path),"Choose a new directory for the portable sound.",ErrorCode::Io);
  std::random_device random;
  auto staging=destination;
  staging+=".incoming-"+std::to_string(random())+"-"+std::to_string(random());
  staging=filesystemAccessPath(staging);
  require(fs::create_directory(staging),"Cannot reserve the portable sound directory.",ErrorCode::Io);
  std::vector<fs::path> files;
  try {
    auto d=document;
    if (!d.dependencies.empty()) fs::create_directory(staging/"assets");
    for (auto& dep:d.dependencies) {
      if (control) control->check();
      auto bytes=readBytes(dependencyPath(sourceRoot,dep.uri),32*1024*1024,ErrorCode::Dependency);
      require(sha256(bytes)==dep.sha256,"Dependency content changed: "+dep.uri,ErrorCode::Dependency);
      const auto wave=inspectWave(bytes);
      require(dep.mediaType=="audio/wav" && dep.rate==wave.rate && dep.channels==wave.channels &&
        dep.frames==wave.frames,"Dependency metadata changed: "+dep.uri,ErrorCode::Dependency);
      dep.uri="assets/"+dep.id+"-"+dep.sha256.substr(0,16)+".wav";
      auto asset=staging/fs::u8path(dep.uri);
      files.push_back(asset);
      writeAtomic(asset,bytes);
    }
    files.push_back(staging/"sound.rbsound");
    saveDocument(files.back(),d);
    if (control) control->check();
    fs::rename(staging,path);
  } catch (...) {
    std::error_code ignored;
    for (const auto& file:files) fs::remove(file,ignored);
    fs::remove(staging/"assets",ignored);
    fs::remove(staging,ignored);
    throw;
  }
  return destination/"sound.rbsound";
}
inline Json waveMetrics(const Metrics& m) {
  return {{"samplePeak",m.peak},{"truePeak",m.truePeak},{"rms",m.rms},
          {"dcLeft",m.dcLeft},{"dcRight",m.dcRight},{"rawPeak",m.rawPeak}};
}
inline Json manifest(const Document& d,const Profile& p,const Wave& wave,const fs::path& path,bool dither) {
  Json deps=Json::array();
  for (const auto& dep:d.dependencies) deps.push_back({{"id",dep.id},{"sha256",dep.sha256}});
  return {{"kind","reyondbroom-sound-export"},{"schemaVersion",1},{"generatorVersion",generatorVersion},
    {"documentVersion",1},{"presetId",d.preset},{"presetVersion",d.presetVersion},{"seed",std::to_string(d.seed)},
    {"render",{{"rate",d.rate},{"frames",d.frames},{"gain",d.gain}}},{"toolchain",__VERSION__},
    {"sourceSha256",sha256(writeDocument(d).dump())},{"dependencies",deps},{"profile",p.id},
    {"profileVersion",1},{"filename",path.filename().u8string()},{"sha256",sha256(wave.bytes)},
    {"rate",p.rate},{"channels",p.channels},{"bits",p.bits},{"frames",wave.frames},{"dither",dither},
    {"loop",{{"startFrame",wave.loop.start},{"endFrame",wave.loop.end},
      {"embedded",wave.loop.end!=0 && p.loop!=LoopMode::WholeFile}}},
    {"metrics",waveMetrics(wave.metrics)},{"warnings",wave.warnings}};
}
inline Json verifyWave(std::string_view bytes,const Json& m) {
  try {
    auto w=inspectWave(bytes);
    const auto& p=profile(m.at("profile").get<std::string>());
    const auto& loop=m.at("loop");
    const bool embedded=loop.at("embedded").get<bool>();
    require(m.at("kind")=="reyondbroom-sound-export" && m.at("schemaVersion")==1 &&
            m.at("profileVersion")==1 && m.at("sha256")==sha256(bytes) &&
            w.rate==p.rate && w.channels==p.channels && w.bits==p.bits && m.at("frames")==w.frames &&
            m.at("rate")==w.rate && m.at("channels")==w.channels && m.at("bits")==w.bits &&
            ((!embedded && !w.loop.end) || (embedded && w.loop.end>0 &&
              loop.at("startFrame")==w.loop.start && loop.at("endFrame")==w.loop.end)),
            "WAV or manifest does not match the selected profile.",ErrorCode::Gate);
    return {{"valid",true},{"rate",w.rate},{"channels",w.channels},{"bits",w.bits},{"frames",w.frames}};
  } catch (const Json::exception& e) { throw Error(ErrorCode::Gate,e.what()); }
}
} // namespace ftebroom::soundstudio
