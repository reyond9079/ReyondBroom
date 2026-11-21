// SPDX-License-Identifier: GPL-2.0-or-later
#include "../native/soundstudio/presets.h"
#include "../native/soundstudio/storage.h"
#include "../native/soundstudio/events.h"
#include <iostream>
#ifdef _WIN32
#include <shellapi.h>
#endif

using namespace ftebroom::soundstudio;

namespace {
constexpr std::string_view usage=R"(rb-sound validate <file> --report <json>
rb-sound render <file> --profile <profile> --output <wav> --report <json>
rb-sound batch <directory> --seeds <json-array> --profiles all --output <new-directory> --report <json>
rb-sound verify <wav> --manifest <manifest> --report <json>
rb-sound portable <file> --output <new-directory> --report <json>
rb-sound events <manifest> --report <json>
rb-sound presets [--output <directory>]
)";
struct Options {
  std::string command;
  fs::path input;
  std::map<std::string,std::string> values;
  fs::path path(const char* name) const { return fs::u8path(value(name)); }
  std::string value(const char* name) const {
    auto it=values.find(name);
    require(it!=values.end(),std::string("Missing ")+name);
    return it->second;
  }
};
Options parse(int argc,char** argv) {
  Options o;
  o.command=argv[1];
  static const std::map<std::string,std::set<std::string>> commands{
    {"validate",{"--report"}},{"render",{"--profile","--output","--report"}},
    {"batch",{"--profiles","--seeds","--output","--report"}},{"verify",{"--manifest","--report"}},
    {"portable",{"--output","--report"}},
    {"events",{"--report"}},
    {"presets",{"--output"}}
  };
  auto command=commands.find(o.command);
  require(command!=commands.end(),"Unknown command: "+o.command);
  int i=2;
  if (o.command!="presets") {
    require(i<argc && std::string_view(argv[i]).substr(0,2)!="--","Expected input path.");
    o.input=fs::u8path(argv[i++]);
  }
  for (;i<argc;i+=2)
    require(i+1<argc && command->second.count(argv[i]) && o.values.emplace(argv[i],argv[i+1]).second,
            "Unknown, duplicate or incomplete option.");
  if (o.command!="presets") for (const auto& option:command->second) o.value(option.c_str());
  return o;
}
std::pair<Render,Document> readRender(const fs::path& path) {
  auto d=openDocument(path);
  auto samples=resolveSamples(d,path.parent_path());
  auto rendered=render(compile(d,samples));
  return {std::move(rendered),std::move(d)};
}
bool samePath(const fs::path& a,const fs::path& b) {
  std::error_code ec;
  if (fs::equivalent(ftebroom::filesystemAccessPath(a),ftebroom::filesystemAccessPath(b),ec) && !ec) return true;
  return fs::weakly_canonical(a)==fs::weakly_canonical(b);
}
void protectInput(const fs::path& input,const fs::path& output) {
  require(!samePath(input,output),"Output would overwrite an input.",ErrorCode::Io);
}
void protectOutputTree(const fs::path& directory,const fs::path& report) {
  const auto relative=fs::weakly_canonical(report).lexically_relative(fs::weakly_canonical(directory));
  require(relative.empty() || relative.is_absolute() || *relative.begin()=="..",
          "Keep the report outside the generated directory.",ErrorCode::Io);
}
Json writeWave(const Document& d,const Render& r,const Profile& p,const fs::path& output) {
  auto wave=encodeWave(r,p,d.seed);
  auto m=manifest(d,p,wave,output,true);
  auto sidecar=output;
  sidecar.replace_extension(".manifest.json");
  verifyWave(wave.bytes,m);
  writeAtomic(output,wave.bytes);
  writeAtomic(sidecar,m.dump(2)+"\n");
  return m;
}
Json batch(const Options& o) {
  require(o.value("--profiles")=="all","Batch supports --profiles all.");
  const auto output=o.path("--output");
  require(!fs::exists(ftebroom::filesystemAccessPath(output)),"Batch output must be a new directory.",ErrorCode::Io);
  auto seeds=parseJson(readBytes(o.path("--seeds"),16384));
  require(seeds.is_array() && !seeds.empty() && seeds.size()<=64,"Provide an array of 1–64 seed strings.");
  std::set<uint64_t> unique;
  for (const auto& x:seeds)
    require(x.is_string() && unique.insert(seedNumber(x.get<std::string>())).second,"Invalid or duplicate seed.");
  std::vector<fs::path> sources;
  for (const auto& entry:fs::directory_iterator(o.input)) if (entry.is_regular_file() && entry.path().extension()==".rbsound") {
    require(sources.size()<256,"Batch accepts at most 256 documents.");
    sources.push_back(entry.path());
  }
  require(!sources.empty(),"No .rbsound documents in the batch.");
  std::sort(sources.begin(),sources.end());
  auto staged=output;
  std::random_device entropy;
  staged+=".incoming-"+std::to_string(entropy())+"-"+std::to_string(entropy());
  require(fs::create_directory(ftebroom::filesystemAccessPath(staged)),"Cannot create batch staging folder.",ErrorCode::Io);
  std::vector<fs::path> created;
  Json cases=Json::array();
  try {
    std::set<std::string> ids;
    for (const auto& source:sources) {
      auto d=openDocument(source);
      require(ids.insert(d.id).second,"Duplicate document ID in batch.");
      const auto samples=resolveSamples(d,source.parent_path());
      for (const auto seed:unique) {
        d.seed=seed;
        auto rendered=render(compile(d,samples));
        for (const auto& p:profiles) {
          auto path=staged/(d.id+"-"+std::to_string(seed)+"-"+std::string(p.id)+".wav");
          auto sidecar=path; sidecar.replace_extension(".manifest.json");
          created.push_back(path);
          created.push_back(sidecar);
          cases.push_back(writeWave(d,rendered,p,path));
        }
      }
    }
    fs::rename(ftebroom::filesystemAccessPath(staged),ftebroom::filesystemAccessPath(output));
  } catch (...) {
    std::error_code ignored;
    for (const auto& path:created) fs::remove(ftebroom::filesystemAccessPath(path),ignored);
    fs::remove(ftebroom::filesystemAccessPath(staged),ignored);
    throw;
  }
  return {{"cases",std::move(cases)},{"caseCount",created.size()/2}};
}
Json execute(const Options& o) {
  if (o.command=="presets") {
    const bool exportSources=o.values.count("--output")!=0;
    fs::path directory;
    if (exportSources) directory=o.path("--output");
    Json presetsFound=Json::array();
    for (const auto& preset:presets()) {
      presetsFound.push_back({{"id",preset.id},{"name",preset.name},{"family",families[familyIndex(preset)]}});
      if (exportSources) {
        auto d=instantiate(preset);
        auto path=directory/(d.id+".rbsound");
        require(!fs::exists(ftebroom::filesystemAccessPath(path)),"Preset destination already exists.",ErrorCode::Io);
        saveDocument(path,d);
      }
    }
    return {{"presets",std::move(presetsFound)},{"caseCount",presets().size()}};
  }
  auto report=o.path("--report");
  protectInput(o.input,report);
  if (o.command=="events") {
    const auto track=readEvents(parseJson(readBytes(o.input,256*1024)));
    return {{"caseCount",track.cues.size()},{"manifest",writeEvents(track)}};
  }
  if (o.command=="validate") {
    auto d=openDocument(o.input);
    const auto plan=compile(d,resolveSamples(d,o.input.parent_path()));
    return {{"caseCount",1},{"valid",true},{"nodes",plan.nodes.size()},{"frames",plan.frames}};
  }
  if (o.command=="batch") {
    protectInput(o.path("--seeds"),report);
    protectOutputTree(o.path("--output"),report);
    return batch(o);
  }
  if (o.command=="verify") {
    protectInput(o.path("--manifest"),report);
    auto result=verifyWave(readBytes(o.input,128*1024*1024),parseJson(readBytes(o.path("--manifest"),documentLimit)));
    result["caseCount"]=1;
    return result;
  }
  if (o.command=="portable") {
    auto output=o.path("--output");
    protectOutputTree(output,report);
    const auto file=portableCopy(openDocument(o.input),o.input.parent_path(),output);
    return {{"caseCount",1},{"file",file.u8string()}};
  }
  const auto output=o.path("--output");
  require(output.extension()==".wav","WAV output needs the .wav extension.");
  auto sidecar=output;
  sidecar.replace_extension(".manifest.json");
  protectInput(o.input,output); protectInput(o.input,sidecar);
  protectInput(output,report); protectInput(sidecar,report);
  auto [rendered,document]=readRender(o.input);
  for (const auto& dep:document.dependencies) {
    auto file=dependencyPath(o.input.parent_path(),dep.uri);
    protectInput(file,output); protectInput(file,sidecar); protectInput(file,report);
  }
  return {{"caseCount",1},{"export",writeWave(document,rendered,profile(o.value("--profile")),output)}};
}
}
int main(int argc,char** argv) {
#ifdef _WIN32
  // The MSVCRT narrow argv can replace characters outside the console code page.
  int wideCount=0;
  auto wide=CommandLineToArgvW(GetCommandLineW(),&wideCount);
  if (!wide) return int(ErrorCode::Io);
  std::vector<std::string> utf8;
  std::vector<char*> pointers;
  try {
    for (int i=0;i<wideCount;++i) utf8.push_back(fs::path(wide[i]).u8string());
    for (auto& argument:utf8) pointers.push_back(argument.data());
  } catch (...) {
    LocalFree(wide);
    return int(ErrorCode::Io);
  }
  LocalFree(wide);
  argc=wideCount; argv=pointers.data();
#endif
  if (argc<2 || std::string_view(argv[1])=="--help") {
    std::cout<<usage;
    return argc<2?2:0;
  }
  try {
    const auto options=parse(argc,argv);
    auto result=execute(options);
    result["kind"]="reyondbroom-sound-report";
    result["schemaVersion"]=1;
    result["status"]="PASS";
    auto bytes=result.dump(2)+"\n";
    if (options.command=="presets") std::cout<<bytes;
    else writeAtomic(options.path("--report"),bytes);
    return 0;
  } catch (const Error& e) {
    std::cerr<<e.what()<<'\n';
    return int(e.code);
  } catch (const Json::exception& e) {
    std::cerr<<e.what()<<'\n';
    return int(ErrorCode::Schema);
  } catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return int(ErrorCode::Io);
  }
}
