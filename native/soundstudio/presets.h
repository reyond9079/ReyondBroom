// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "render.h"

namespace ftebroom::soundstudio {
enum class Voice { Shot, Blast, Energy, Relay, Atmosphere, Throat, Step, Impact, Drone, Chime };
struct Recipe {
  Voice voice;
  const char* names;
  double seconds, fundamental, brightness, motion;
  bool loop;
};
inline constexpr const char* families[]={
  "Weapons","Explosions","Sci-Fi","Mechanical","Environment","Creatures",
  "Footsteps","Physics","Horror Ambient","UI Pickups"
};
// Each row defines a related physical or musical mechanism. Four entries per
// row use progressively different spectral, time and excitation settings.
inline const Recipe recipes[]={
  {Voice::Shot,"Pocket nailer|Bolt driver|Pneumatic riveter|Iron spike caster",.32,160,3700,.4,false},
  {Voice::Shot,"Short barrel|Double barrel|Heavy pump|Wide bore",.46,115,3100,.7,false},
  {Voice::Shot,"Cap fire|Spring pistol|Ceramic popgun|Paper cap reel",.24,270,6000,.58,false},
  {Voice::Shot,"Brass latch|Chamber lock|Slide reset|Magazine catch",.31,510,4700,.18,false},
  {Voice::Energy,"Coil shot|Short pulse|Plasma burst|Arc discharge",.43,340,4800,.49,false},
  {Voice::Impact,"Light casing|Steel casing|Loose cartridge|Shell skid",.52,870,6800,.65,false},
  {Voice::Blast,"Fragment charge|Grenade burst|Crate bomb|Wall breach",1.7,75,2800,.54,false},
  {Voice::Blast,"Distant blast|Valley echo|Hillside charge|Far thunderclap",2.5,54,710,.45,false},
  {Voice::Blast,"Buried charge|Tunnel collapse|Subfloor blast|Cavern rupture",2.1,48,440,.7,false},
  {Voice::Blast,"Spark charge|Flash compound|Burner flameout|Steam vessel burst",1.25,113,3700,.72,false},
  {Voice::Energy,"Short teleport|Portal fold|Beacon arrival|Transit burst",1.2,250,3600,.52,false},
  {Voice::Energy,"Shield charge|Shield drop|Field recharge|Field overload",1.5,145,5100,.42,false},
  {Voice::Energy,"Rail coil charge|Capacitor rise|Scanner ping|Arc startup",.94,400,6200,.8,false},
  {Voice::Drone,"Reactor hum|Portal idle|Force field|Fusion circulation",2.3,116,2900,.38,true},
  {Voice::Drone,"Power conduit|Resonant chamber|Magnetic levitation|Vacuum relay",2.1,184,3400,.57,true},
  {Voice::Relay,"Servo sweep|Optics focus|Lens carriage|Stepper engage",.86,335,2250,.8,false},
  {Voice::Relay,"Iron latch|Wood bolt|Cam lock|Ratchet pawl",.41,265,2600,.42,false},
  {Voice::Relay,"Cargo lift|Vault door|Pressure gate|Roller shutter",1.65,117,1450,.66,false},
  {Voice::Relay,"Bearing squeal|Rusty hinge|Worn bushing|Dry roller",1.24,750,5400,.88,false},
  {Voice::Relay,"Belt drive|Small motor|Compressor cycle|Spindle",2.1,143,3800,.63,true},
  {Voice::Relay,"Stirring gears|Conveyor ratchet|Clutch slip|Old dynamo",1.95,91,1500,.6,true},
  {Voice::Impact,"Oil can strike|Wrench on plate|Iron pipe ring|Copper hook",.91,460,6500,.55,false},
  {Voice::Atmosphere,"Cave breeze|Window draught|Ridge wind|Sand gusts",2.8,123,560,.48,true},
  {Voice::Atmosphere,"Roof drizzle|Stone rain|Heavy rain|Rain in gutter",2.4,288,5400,.66,true},
  {Voice::Atmosphere,"Hearth|Small campfire|Hot embers|Rush fire",2.5,159,2900,.82,true},
  {Voice::Atmosphere,"Rock seep|Spring trickle|Shallow creek|Water wheel run",2.6,390,3500,.58,true},
  {Voice::Atmosphere,"Cavern breath|Long tunnel|Snow squall|Vent pressure",3.1,78,930,.42,true},
  {Voice::Blast,"Storm roll|Dry lightning|Basement shake|Ice shelf crack",2.15,60,1700,.46,false},
  {Voice::Throat,"Small growl|Den growl|Low snarl|Ragged roar",1.14,88,1000,.57,false},
  {Voice::Throat,"Thin breath|Worn breath|Labored breath|Close gasp",1.55,132,2600,.38,false},
  {Voice::Throat,"Reed call|Marsh call|Hollow croak|Cave trill",.91,177,1700,.84,false},
  {Voice::Throat,"Metallic chirr|Rising call|Deep warning|Distress howl",1.32,258,3800,.64,false},
  {Voice::Step,"Plate boot|Grate boot|Aluminium tread|Hollow rung",.43,640,5300,.62,false},
  {Voice::Step,"Slate heel|Paving heel|Granite boot|Loose stone step",.36,235,3600,.54,false},
  {Voice::Step,"Dry dust step|Clay step|Dirt boot|Gravel shoe",.35,142,1850,.48,false},
  {Voice::Step,"Oak floor shoe|Wood stair|Loose floorboard|Dock tread",.42,160,1450,.4,false},
  {Voice::Step,"Powder step|Packed snow boot|Icy crust|Snow over ice",.39,307,5600,.79,false},
  {Voice::Step,"Shallow splash|Wet tile|Puddle boot|Flooded step",.47,359,4400,.72,false},
  {Voice::Impact,"Glass chip|Glass break|Thick glass fracture|Window splinter",.78,1200,7800,.77,false},
  {Voice::Impact,"Steel tap|Hammer blow|Cymbal edge|Bar drop",.93,424,6200,.36,false},
  {Voice::Impact,"Wood knock|Pine split|Dry branch|Heavy timber crack",.51,210,2250,.51,false},
  {Voice::Impact,"Pebble fall|Stone knock|Rubble impact|Boulder strike",.65,101,1350,.69,false},
  {Voice::Impact,"Chain hit|Dropped gears|Bent panel|Spring snap",.7,580,5050,.85,false},
  {Voice::Drone,"Room pressure|Cellar hum|Wall vibration|Forest dread",3.7,42,655,.34,true},
  {Voice::Drone,"Bell shadow|Thin ghost|Breathing glass|Harmonic veil",3.25,255,1800,.62,true},
  {Voice::Drone,"Tunnel tension|Wavering pipes|Pressure swell|Wire singing",2.9,78,2820,.75,true},
  {Voice::Throat,"Distant exhale|Dry whisper|Stairwell call|Hollow breath",2.4,109,1900,.44,false},
  {Voice::Chime,"Soft click|Confirm click|Back click|Closed menu",.18,560,4800,.27,false},
  {Voice::Chime,"Minor pickup|Bright pickup|Energy pickup|Bonus pickup",.56,440,5500,.68,false},
  {Voice::Chime,"Short warning|Low battery|Alarm ping|Ready signal",.49,312,4250,.8,false},
};
struct Preset {
  const Recipe* recipe;
  std::string id, name;
  int character;
};
inline const std::vector<Preset>& presets() {
  static const auto catalogue=[] {
    std::vector<Preset> items;
    for (const auto& recipe:recipes) {
      std::string_view names=recipe.names;
      for (int take=0;!names.empty();++take) {
        auto separator=names.find('|');
        std::string name(names.substr(0,separator));
        auto id=name;
        for (auto& c:id) {
          if (c==' ') c='-';
          else if (c>='A' && c<='Z') c=char(c-'A'+'a');
        }
        items.push_back({&recipe,std::move(id),std::move(name),take});
        if (separator==names.npos) break;
        names.remove_prefix(separator+1);
      }
    }
    return items;
  }();
  return catalogue;
}
// Some families deliberately share a mechanism, such as a weapon casing
// exciting a modal resonator. Family metadata comes from the catalogue row.
inline size_t familyIndex(const Preset& p) {
  const size_t row=size_t(p.recipe-recipes);
  constexpr size_t ends[]={6,10,16,22,28,32,38,43,47,50};
  return size_t(std::upper_bound(std::begin(ends),std::end(ends),row)-std::begin(ends));
}
struct PresetBuilder {
  Document d;
  Node& add(const char* id,NodeType type,std::string from={}) {
    if (!from.empty()) d.connections.push_back({std::move(from),id,"audio"});
    Node node;
    node.id=id; node.type=type;
    d.nodes.push_back(std::move(node));
    return d.nodes.back();
  }
  void layer(const char* id,const char* label,const char* output,double gain,double position=0,double fraction=1,double pan=0) {
    auto offset=int(position*d.frames);
    const auto length=std::min(int(fraction*d.frames),d.frames-offset);
    d.layers.push_back({id,label,output,offset,length,gain,pan});
  }
};
inline Document instantiate(const Preset& preset) {
  const auto& r=*preset.recipe;
  const auto k=preset.character;
  const auto f=r.fundamental*std::array<double,4>{1.,.78,1.26,.59}[k];
  const auto high=r.brightness*std::array<double,4>{1.,1.22,.72,1.48}[k];
  const auto seconds=r.seconds*std::array<double,4>{1.,1.17,.82,1.34}[k];
  const auto movement=std::min(.94,r.motion*std::array<double,4>{1.,.7,1.16,.88}[k]);
  PresetBuilder b;
  auto& d=b.d;
  d.id=d.preset=preset.id; d.name=preset.name;
  d.frames=int(seconds*d.rate);
  d.seed=splitMix(hashId(preset.id));
  d.tags={families[familyIndex(preset)],r.loop?"Loop":"One-shot"};
  d.license="CC0-1.0";
  d.provenance="Original ReyondBroom synthesis recipe, no recorded source assets.";
  if (r.loop) d.loop={0,d.frames,d.rate*15/1000};

  auto& tone=b.add("tone",NodeType::Oscillator).p;
  tone.shape=(r.voice==Voice::Relay && k==2)?Shape::Pulse:Shape::Sine;
  tone.duty=.31;
  tone.frequency=f; tone.amplitude=.58;
  tone.index=movement*(r.voice==Voice::Energy||r.voice==Voice::Throat?3.6:1.15);
  tone.ratio=std::array<double,4>{1.5,2.,2.9,1.21}[k];
  if (!r.loop) tone.sweep=r.voice==Voice::Energy?12+movement*17:
    r.voice==Voice::Chime?0:-5-11*movement;
  auto& motion=b.add("motion",NodeType::Lfo).p;
  motion.shape=k==1?Shape::Triangle:k==3?Shape::SampleHold:Shape::Sine;
  motion.rate=.27+4*movement; motion.depth=movement*.26;
  if (r.voice==Voice::Drone || r.voice==Voice::Throat || r.voice==Voice::Energy || r.voice==Voice::Relay)
    d.connections.push_back({"motion","tone","pitch"});
  auto& air=b.add("air",NodeType::Noise).p;
  air.shape=(r.voice==Voice::Blast || r.voice==Voice::Drone)?Shape::Brown:
    k==2?Shape::White:Shape::Pink;
  auto& colour=b.add("colour",NodeType::Filter,"air").p;
  colour.shape=(r.voice==Voice::Throat || r.voice==Voice::Step || r.voice==Voice::Relay)?Shape::Band:Shape::Low;
  colour.cutoff=high; colour.q=colour.shape==Shape::Band?1.1+2*movement:.7;
  if (r.loop || r.voice==Voice::Throat)
    d.connections.push_back({"motion","colour","cutoff"});
  auto& body=b.add("body",NodeType::Envelope,"tone").p;
  body.attack=r.loop?0:(r.voice==Voice::Energy || r.voice==Voice::Throat)?seconds*.13:.004;
  body.decay=r.loop?0:seconds*.18; body.sustain=r.loop?1:.24;
  body.release=r.loop?0:seconds*.48;
  auto& texture=b.add("texture",NodeType::Envelope,"colour").p;
  texture.attack=r.loop?0:r.voice==Voice::Throat?.14:.003;
  texture.decay=r.loop?0:seconds*.23; texture.sustain=r.loop?1:.23;
  texture.release=r.loop?0:seconds*.61;
  const bool hit=r.voice==Voice::Shot || r.voice==Voice::Step || r.voice==Voice::Impact ||
                 r.voice==Voice::Blast || (r.voice==Voice::Relay && !r.loop);
  if (hit) {
    b.add("excitation",NodeType::Impulse);
    auto& metal=b.add("resonator",NodeType::Modal,"excitation").p;
    metal.frequency=(r.voice==Voice::Blast?f*.8:f*(r.voice==Voice::Shot?2:1));
    metal.count=5+2*k; metal.resonance=seconds*(.29+.18*movement);
    metal.spread=movement*.71;
    b.layer("contact","Contact and resonance","resonator",r.voice==Voice::Impact?.64:.36);
    if (r.voice==Voice::Step || r.voice==Voice::Shot || r.voice==Voice::Blast)
      b.layer("falloff","Secondary contact","texture",.35,.16+.19*movement,.43,k%2?.19:-.18);
  }
  if (r.voice==Voice::Step || r.voice==Voice::Relay || r.voice==Voice::Atmosphere) {
    auto& grains=b.add("friction",NodeType::Friction).p;
    grains.cutoff=std::max(170.,high*.51); grains.q=1.15;
    grains.rate=12+140*movement; grains.depth=.19+movement*.51; grains.spread=.5;
    auto& contour=b.add("friction-envelope",NodeType::Envelope,"friction").p;
    contour.attack=r.loop?0:.009; contour.decay=r.loop?0:seconds*.11;
    contour.sustain=r.loop?1:.1; contour.release=r.loop?0:seconds*.62;
    b.layer("surface","Surface texture","friction-envelope",.64,r.loop?0:.075,r.loop?1:.66,.13);
  }
  if (r.voice==Voice::Energy || r.voice==Voice::Chime) {
    auto bodyCopy=d.nodes.front().p;
    b.add("overtone",NodeType::Oscillator).p=bodyCopy;
    auto& overtone=b.d.nodes.back().p;
    overtone.frequency=bodyCopy.frequency*std::array<double,4>{1.5,2.,1.25,2.5}[k];
    auto& fade=b.add("overtone-envelope",NodeType::Envelope,"overtone").p;
    fade.attack=.009; fade.decay=.02; fade.sustain=.3; fade.release=seconds*.4;
    b.layer("signal","Overtone","overtone-envelope",.42,.15+k*.05,.68,-.18);
  }
  double toneGain=(r.voice==Voice::Energy || r.voice==Voice::Chime || r.voice==Voice::Drone)?1.:
    r.voice==Voice::Atmosphere?.07:r.voice==Voice::Throat?.63:.19;
  b.layer("body-layer","Body","body",toneGain);
  b.layer("noise-layer","Air and texture","texture",r.voice==Voice::Chime?.12:r.voice==Voice::Atmosphere?1.:.7,0,1,-.05);
  using Target=MacroTarget;
  const auto macro=[&](const char* id,const char* label,std::initializer_list<Target> targets) {
    d.macros.push_back({id,label,"",.5,.5,.65,targets});
  };
  macro("weight",r.voice==Voice::Chime?"Pitch":"Weight",{{"tone","frequency",std::max(20.,f*.77),f*1.23},
    {"body","amplitude",.85,1.15}});
  macro("colour",r.voice==Voice::Throat?"Formant":"Brightness",{{"colour","cutoff",high*.65,high*1.35},
    {"texture","amplitude",.75,1.25}});
  macro("movement",r.voice==Voice::Chime?"Urgency":"Movement",{{"motion","depth",movement*.14,movement*.38},
    {"tone","index",std::max(.01,movement*.44),movement*(r.voice==Voice::Energy?4.8:2.1)}});
  const double tail=r.loop?0:seconds*.43;
  macro("tail",r.loop?"Air level":"Tail",{{"body","release",tail*.59,tail*1.41},
    {"air","amplitude",.68,1.32}});
  return std::move(d);
}
} // namespace ftebroom::soundstudio
