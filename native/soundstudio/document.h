// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../third_party/json.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ftebroom::soundstudio {
using Json = nlohmann::json;
constexpr int authorRate = 48000;
constexpr size_t documentLimit = 8 * 1024 * 1024;
inline constexpr std::string_view kind = "reyondbroom-procedural-sound";
inline constexpr std::string_view generatorVersion = "1.0.0";
enum class ErrorCode { Schema = 2, Dependency, Dsp, Io, Cancelled, Gate };
struct Error : std::runtime_error {
  ErrorCode code;
  Error(ErrorCode category, const std::string& message) : std::runtime_error(message), code(category) {}
};
inline void require(bool valid, std::string_view message, ErrorCode category = ErrorCode::Schema) {
  if (!valid) throw Error(category, std::string(message));
}
inline bool inRange(double v, double low, double high) {
  return std::isfinite(v) && v >= low && v <= high;
}
inline bool identifier(std::string_view name) {
  return !name.empty() && name.size() <= 96 && std::all_of(name.begin(), name.end(), [](char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
  });
}
inline uint64_t seedNumber(std::string_view value) {
  uint64_t result = 0;
  require(!value.empty() && value.size() <= 20, "Seed must be a uint64 decimal string.");
  auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
  require(parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size(), "Invalid decimal seed.");
  return result;
}
inline uint64_t hashId(std::string_view value) {
  uint64_t hash = 14695981039346656037ull;
  for (unsigned char c : value) { hash ^= c; hash *= 1099511628211ull; }
  return hash;
}
inline uint64_t splitMix(uint64_t value) {
  value += 0x9e3779b97f4a7c15ull;
  value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
  value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
  return value ^ (value >> 31);
}
class Pcg32 {
  uint64_t state = 0, step;
public:
  Pcg32(uint64_t seed = 0, uint64_t stream = 1) : step((stream << 1) | 1) {
    next();
    state += seed;
    next();
  }
  uint32_t next() {
    uint64_t previous = state;
    state = previous * 6364136223846793005ull + step;
    uint32_t x = uint32_t(((previous >> 18) ^ previous) >> 27);
    uint32_t rotation = uint32_t(previous >> 59);
    return (x >> rotation) | (x << ((0u - rotation) & 31u));
  }
  double unit() { return double(next()) * (1.0 / 4294967296.0); }
  double bipolar() { return 2 * unit() - 1; }
};

enum class NodeType { Oscillator, Noise, Impulse, Lfo, Envelope, Filter, Gain, Mix, Modal, Friction,
                      Sample, Granular, Saturate, Bitcrush, Delay, Reverb, Compressor, Limiter };
enum class Shape { Sine, Triangle, Saw, Pulse, White, Pink, Brown, SampleHold, Low, High, Band, Notch, Peak };
enum class Interpolation { Linear, Exponential, Step };
struct Point { double time = 0, value = 0; Interpolation interpolation = Interpolation::Linear; };
struct Parameters {
  double frequency = 440, sweep = 0, duty = .5, amplitude = 1, cutoff = 2000, q = .70710678,
         attack = 0, decay = 0, sustain = 1, release = 0, rate = 1, depth = 0, ratio = 1,
         index = 0, resonance = .3, spread = 0, feedback = 0, seconds = .15, mix = .25,
         threshold = -12, knee = 3, jitter = 0, regionStart = 0, regionEnd = 1;
  int count = 8, bits = 12, downsample = 1, oversampling = 2;
  bool reverse = false;
  Shape shape = Shape::Sine;
};
struct Node {
  std::string id;
  NodeType type = NodeType::Oscillator;
  Parameters p;
  std::vector<Point> points;
  std::string dependency;
  bool bypass = false, seedLocked = false;
  uint64_t seed = 0;
};
struct Connection { std::string from, to, port = "audio"; };
struct Layer {
  std::string id, name, output;
  int start = 0, frames = 0;
  double gain = 1, pan = 0;
  bool mute = false, solo = false;
};
struct Dependency {
  std::string id, uri, sha256, license, provenance;
  std::string mediaType = "audio/wav";
  int rate = authorRate, channels = 2, frames = 0;
};
struct Loop { int start = 0, end = 0, crossfade = 0; };
struct MacroTarget { std::string node, parameter; double minimum = 0, maximum = 1; };
struct Macro {
  std::string id, label, unit;
  double value = .5, initial = .5, weight = 1;
  std::vector<MacroTarget> targets;
};
struct Document {
  std::string id, name, preset, profile = "q1.conservative";
  uint64_t seed = 1;
  int rate = authorRate, frames = authorRate, presetVersion = 1;
  double gain = .65;
  std::string output;
  std::vector<std::string> tags;
  std::string license, provenance;
  std::vector<Node> nodes;
  std::vector<Connection> connections;
  std::vector<Layer> layers;
  std::vector<Dependency> dependencies;
  std::vector<Macro> macros;
  std::set<std::string> locks;
  Loop loop;
};

inline constexpr std::string_view typeNames[] = {
  "oscillator","noise","impulse","lfo","envelope","filter","gain","mix","modal","friction",
  "sample","granular","saturate","bitcrush","delay","reverb","compressor","limiter"
};
inline constexpr std::string_view shapeNames[] = {
  "sine","triangle","saw","pulse","white","pink","brown","sample-hold","low","high","band","notch","peak"
};
inline constexpr std::string_view interpolationNames[] = {"linear","exponential","step"};
template<class Enum, size_t N>
inline Enum enumName(std::string_view text, const std::string_view (&values)[N]) {
  auto found = std::find(std::begin(values), std::end(values), text);
  require(found != std::end(values), "Unsupported type or shape: " + std::string(text));
  return static_cast<Enum>(found - std::begin(values));
}
struct ParameterDef { const char* name; double Parameters::*field, low, high; };
inline const ParameterDef parameterDefs[] = {
  {"frequency",&Parameters::frequency,0.01,20000}, {"sweep",&Parameters::sweep,-96,96},
  {"duty",&Parameters::duty,.05,.95}, {"amplitude",&Parameters::amplitude,0,4},
  {"cutoff",&Parameters::cutoff,10,20000}, {"q",&Parameters::q,.1,20},
  {"attack",&Parameters::attack,0,10}, {"decay",&Parameters::decay,0,10},
  {"sustain",&Parameters::sustain,0,1}, {"release",&Parameters::release,0,10},
  {"rate",&Parameters::rate,.01,200}, {"depth",&Parameters::depth,0,1},
  {"ratio",&Parameters::ratio,.1,20}, {"index",&Parameters::index,0,10},
  {"resonance",&Parameters::resonance,.001,10}, {"spread",&Parameters::spread,0,1},
  {"feedback",&Parameters::feedback,0,.95}, {"seconds",&Parameters::seconds,.001,10},
  {"mix",&Parameters::mix,0,1}, {"threshold",&Parameters::threshold,-60,0},
  {"knee",&Parameters::knee,0,24}, {"jitter",&Parameters::jitter,0,1},
  {"regionStart",&Parameters::regionStart,0,1}, {"regionEnd",&Parameters::regionEnd,0,1}
};
inline const ParameterDef& parameter(std::string_view name) {
  for (const auto& def : parameterDefs) if (name == def.name) return def;
  throw Error(ErrorCode::Schema, "Unknown parameter: " + std::string(name));
}
inline int integer(const Json& object, const char* key, int initial, int low, int high) {
  auto value = object.find(key);
  if (value == object.end()) return initial;
  require(value->is_number_integer(), std::string(key) + " must be an integer.");
  if (value->is_number_unsigned()) {
    const auto number = value->get<uint64_t>();
    require(high >= 0 && number <= uint64_t(high) && (low < 0 || number >= uint64_t(low)),
            std::string(key) + " is outside its range.");
    return int(number);
  }
  const auto number = value->get<int64_t>();
  require(number >= low && number <= high, std::string(key) + " is outside its range.");
  return int(number);
}
inline Json parseJson(std::string_view bytes) {
  require(!bytes.empty() && bytes.size() <= documentLimit, "Source must be between 1 byte and 8 MiB.");
  std::map<int, std::set<std::string>> keys;
  try {
    auto callback = [&](int depth, Json::parse_event_t event, Json& parsed) {
      require(depth <= 32, "JSON nesting exceeds 32 levels.");
      if (event == Json::parse_event_t::object_start) keys[depth + 1].clear();
      if (event == Json::parse_event_t::key)
        require(keys[depth].insert(parsed.get<std::string>()).second, "Duplicate JSON member.");
      return true;
    };
    return Json::parse(bytes.begin(), bytes.end(), callback);
  } catch (const Json::exception& e) { throw Error(ErrorCode::Schema, e.what()); }
}
inline const Json& list(const Json& j, const char* name, size_t limit) {
  const auto& v = j.at(name);
  require(v.is_array() && v.size() <= limit, std::string(name) + " exceeds its item budget.");
  return v;
}
inline Parameters readParameters(const Json& j) {
  require(j.is_object() && j.size() <= 32, "Invalid parameter object.");
  Parameters p;
  for (const auto& entry : j.items()) {
    const auto& key = entry.key();
    if (key == "shape") p.shape = enumName<Shape>(entry.value().get<std::string>(), shapeNames);
    else if (key == "count") p.count = integer(j,"count",8,1,64);
    else if (key == "bits") p.bits = integer(j,"bits",12,4,16);
    else if (key == "downsample") p.downsample = integer(j,"downsample",1,1,32);
    else if (key == "oversampling") p.oversampling = integer(j,"oversampling",2,2,4);
    else if (key == "reverse") p.reverse = entry.value().get<bool>();
    else { const auto& def = parameter(key); p.*def.field = entry.value().get<double>(); }
  }
  return p;
}
inline Json writeParameters(const Parameters& p) {
  Json j{{"shape",shapeNames[size_t(p.shape)]},{"count",p.count},{"bits",p.bits},
         {"downsample",p.downsample},{"oversampling",p.oversampling},{"reverse",p.reverse}};
  for (const auto& def : parameterDefs) j[def.name] = p.*def.field;
  return j;
}
inline Document readDocument(const Json& j) {
  try {
    require(j.at("kind") == kind, "This file is not a procedural sound.");
    const auto version = integer(j,"schemaVersion",0,1,2147483647);
    require(version == 1 && j.at("generatorVersion") == generatorVersion,
            "This procedural source uses a different version and is read-only.");
    Document d;
    d.id = j.at("documentId").get<std::string>();
    d.name = j.at("name").get<std::string>();
    d.seed = seedNumber(j.at("seed").get<std::string>());
    if (j.contains("preset")) {
      d.preset = j.at("preset").value("id","");
      d.presetVersion = integer(j.at("preset"),"version",1,1,65535);
    }
    const auto& r = j.at("render");
    d.rate = integer(r,"rate",authorRate,44100,48000);
    d.frames = integer(r,"durationFrames",0,1,120*48000);
    require(integer(r,"channels",2,2,2) == 2, "Authoring uses stereo PCM.");
    d.gain = r.value("gain", .65);
    d.output = j.value("outputNode","");
    d.profile = j.value("exportProfile","q1.conservative");
    if (auto m = j.find("metadata"); m != j.end()) {
      if (m->contains("tags")) d.tags = list(*m,"tags",32).get<std::vector<std::string>>();
      d.license = m->value("license","");
      d.provenance = m->value("provenance","");
    }
    for (const auto& n : list(j,"nodes",256)) {
      Node node;
      node.id = n.at("id").get<std::string>();
      node.type = enumName<NodeType>(n.at("type").get<std::string>(),typeNames);
      require(integer(n,"version",1,1,1)==1,"Unsupported node version.");
      if (n.contains("parameters")) node.p = readParameters(n.at("parameters"));
      if (n.contains("points")) for (const auto& p : list(n,"points",64))
        node.points.push_back({p.at("time").get<double>(),p.at("value").get<double>(),
          enumName<Interpolation>(p.value("interpolation","linear"),interpolationNames)});
      node.dependency = n.value("dependency","");
      node.bypass = n.value("bypass",false);
      node.seedLocked = n.value("seedLocked",false);
      node.seed = seedNumber(n.value("seed","0"));
      d.nodes.push_back(std::move(node));
    }
    for (const auto& e : list(j,"connections",1024))
      d.connections.push_back({e.at("from").get<std::string>(),e.at("to").get<std::string>(),e.value("port","audio")});
    for (const auto& l : list(j,"layers",16))
      d.layers.push_back({l.at("id").get<std::string>(),l.value("name","Layer"),l.at("outputNode").get<std::string>(),
        integer(l,"startFrame",0,0,d.frames),integer(l,"durationFrames",0,0,d.frames),l.value("gain",1.),
        l.value("pan",0.),l.value("mute",false),l.value("solo",false)});
    if (j.contains("dependencies")) for (const auto& dep : list(j,"dependencies",32))
      d.dependencies.push_back({dep.at("id").get<std::string>(),dep.at("uri").get<std::string>(),
        dep.at("sha256").get<std::string>(),dep.at("license").get<std::string>(),dep.at("provenance").get<std::string>(),
        dep.value("mediaType","audio/wav"),integer(dep,"rate",authorRate,8000,192000),
        integer(dep,"channels",2,1,2),integer(dep,"frames",0,1,64000000)});
    if (j.contains("macros")) for (const auto& m : list(j,"macros",8)) {
      Macro macro{m.at("id").get<std::string>(),m.at("label").get<std::string>(),m.value("unit",""),
        m.value("value",.5),m.value("initial",.5),m.value("weight",1.),{}};
      for (const auto& t : list(m,"targets",32))
        macro.targets.push_back({t.at("node").get<std::string>(),t.at("parameter").get<std::string>(),
          t.at("min").get<double>(),t.at("max").get<double>()});
      d.macros.push_back(std::move(macro));
    }
    if (j.contains("locks")) for (const auto& l : list(j,"locks",512))
      require(d.locks.insert(l.get<std::string>()).second, "Duplicate lock.");
    if (j.contains("loop") && !j.at("loop").is_null()) {
      const auto& loop = j.at("loop");
      d.loop = {integer(loop,"startFrame",0,0,d.frames),integer(loop,"endFrame",0,1,d.frames),
                integer(loop,"crossfadeFrames",0,0,2400)};
    }
    return d;
  } catch (const Json::exception& e) { throw Error(ErrorCode::Schema,e.what()); }
}
inline Document readDocument(std::string_view bytes) { return readDocument(parseJson(bytes)); }
inline Json writeDocument(const Document& d) {
  Json nodes=Json::array(), edges=Json::array(), layers=Json::array(), dependencies=Json::array(), macros=Json::array();
  for (const auto& node : d.nodes) {
    Json points=Json::array();
    for (const auto& p : node.points) points.push_back({{"time",p.time},{"value",p.value},{"interpolation",interpolationNames[size_t(p.interpolation)]}});
    nodes.push_back({{"id",node.id},{"type",typeNames[size_t(node.type)]},{"version",1},
      {"parameters",writeParameters(node.p)},{"points",points},{"dependency",node.dependency},
      {"bypass",node.bypass},{"seedLocked",node.seedLocked},{"seed",std::to_string(node.seed)}});
  }
  for (const auto& e : d.connections) edges.push_back({{"from",e.from},{"to",e.to},{"port",e.port}});
  for (const auto& l : d.layers) layers.push_back({{"id",l.id},{"name",l.name},{"outputNode",l.output},
    {"startFrame",l.start},{"durationFrames",l.frames},{"gain",l.gain},{"pan",l.pan},{"mute",l.mute},{"solo",l.solo}});
  for (const auto& dep : d.dependencies) dependencies.push_back({{"id",dep.id},{"uri",dep.uri},
    {"sha256",dep.sha256},{"license",dep.license},{"provenance",dep.provenance},{"mediaType",dep.mediaType},
    {"rate",dep.rate},{"channels",dep.channels},{"frames",dep.frames}});
  for (const auto& m : d.macros) {
    Json targets=Json::array();
    for (const auto& t : m.targets) targets.push_back({{"node",t.node},{"parameter",t.parameter},{"min",t.minimum},{"max",t.maximum}});
    macros.push_back({{"id",m.id},{"label",m.label},{"unit",m.unit},{"initial",m.initial},
                     {"value",m.value},{"weight",m.weight},{"targets",targets}});
  }
  Json loop=nullptr;
  if (d.loop.end) loop={{"startFrame",d.loop.start},{"endFrame",d.loop.end},{"crossfadeFrames",d.loop.crossfade}};
  return {{"kind",kind},{"schemaVersion",1},{"generatorVersion",generatorVersion},{"documentId",d.id},
    {"name",d.name},{"seed",std::to_string(d.seed)},{"preset",{{"id",d.preset},{"version",d.presetVersion}}},
    {"render",{{"rate",d.rate},{"channels",2},{"durationFrames",d.frames},{"gain",d.gain}}},
    {"nodes",nodes},{"connections",edges},{"layers",layers},{"outputNode",d.output},{"dependencies",dependencies},
    {"macros",macros},{"locks",d.locks},{"loop",loop},{"exportProfile",d.profile},
    {"metadata",{{"tags",d.tags},{"license",d.license},{"provenance",d.provenance}}}};
}
} // namespace ftebroom::soundstudio
