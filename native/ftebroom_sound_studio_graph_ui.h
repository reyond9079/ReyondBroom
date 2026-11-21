// SPDX-License-Identifier: GPL-2.0-or-later
static bool soundStudioParameterSlider(const char* label,double& value,double low,double high) {
  return ImGui::SliderScalar(label,ImGuiDataType_Double,&value,&low,&high,"%.3f",ImGuiSliderFlags_AlwaysClamp);
}
static void soundStudioPorts(const rbStudio::Node& node,const char* port,bool required) {
  auto& s=soundStudio;
  auto& d=s.doc;
  auto from=std::find_if(d.connections.begin(),d.connections.end(),[&](const auto& edge) {
    return edge.to==node.id && edge.port==port;
  });
  if (!ImGui::BeginCombo(port,from==d.connections.end()?"Unconnected":from->from.c_str())) return;
  std::string replacement;
  bool edited=!required && ImGui::Selectable("Unconnected",from==d.connections.end());
  const bool control=std::string_view(port)!="audio";
  for (const auto& source:d.nodes)
    if (source.id!=node.id && (source.type==rbStudio::NodeType::Lfo)==control &&
        ImGui::Selectable(source.id.c_str(),from!=d.connections.end() && source.id==from->from)) {
      replacement=source.id; edited=true;
    }
  ImGui::EndCombo();
  if (!edited) return;
  auto editedDoc=d;
  if (from!=d.connections.end()) editedDoc.connections.erase(editedDoc.connections.begin()+(from-d.connections.begin()));
  if (!replacement.empty()) editedDoc.connections.push_back({replacement,node.id,port});
  try {
    rbStudio::compile(editedDoc,{},true);
    d.connections=std::move(editedDoc.connections);
    soundStudioChanged();
  } catch (const std::exception& e) { s.message=e.what(); }
}
static void soundStudioEnvelopePoints(rbStudio::Node& node) {
  if (!ImGui::TreeNode("Envelope points")) return;
  auto& points=node.points;
  const char* interpolation[]={"Linear","Exponential","Step"};
  for (size_t i=0;i<points.size();++i) {
    ImGui::PushID(int(i));
    auto& p=points[i];
    double first=i?points[i-1].time+.0001:0.;
    double last=i+1==points.size()?120.:points[i+1].time-.0001;
    if (first<=last && soundStudioParameterSlider("Time (s)",p.time,first,last))
      soundStudioChanged();
    if (soundStudioParameterSlider("Value",p.value,0,1)) soundStudioChanged();
    int curve=int(p.interpolation);
    if (ImGui::Combo("Curve",&curve,interpolation,3)) {
      p.interpolation=rbStudio::Interpolation(curve); soundStudioChanged();
    }
    const bool erase=ImGui::SmallButton("Remove point");
    ImGui::PopID();
    if (erase) { points.erase(points.begin()+i); soundStudioChanged(); break; }
    ImGui::Separator();
  }
  if (points.size()<64 && (points.empty() || points.back().time<119.999) && ImGui::Button("Add point")) {
    points.push_back({points.empty()?0.:std::min(120.,points.back().time+.04),points.empty()?0.:1.});
    soundStudioChanged();
  }
  ImGui::TreePop();
}
static void soundStudioNodeParameters(rbStudio::Node& node) {
  static const std::map<rbStudio::NodeType,std::vector<const char*>> fields={
    {rbStudio::NodeType::Oscillator,{"frequency","sweep","duty","amplitude","ratio","index"}},
    {rbStudio::NodeType::Lfo,{"rate","depth"}},
    {rbStudio::NodeType::Envelope,{"attack","decay","sustain","release","amplitude"}},
    {rbStudio::NodeType::Filter,{"cutoff","q","index"}},
    {rbStudio::NodeType::Modal,{"frequency","resonance","spread","amplitude"}},
    {rbStudio::NodeType::Friction,{"cutoff","q","rate","depth","spread","amplitude"}},
    {rbStudio::NodeType::Sample,{"sweep","regionStart","regionEnd","amplitude"}},
    {rbStudio::NodeType::Granular,{"sweep","regionStart","regionEnd","rate","seconds","spread","jitter","amplitude"}},
    {rbStudio::NodeType::Saturate,{"index","mix"}},
    {rbStudio::NodeType::Bitcrush,{"mix"}},
    {rbStudio::NodeType::Delay,{"seconds","feedback","mix"}},
    {rbStudio::NodeType::Reverb,{"seconds","spread","mix"}},
    {rbStudio::NodeType::Compressor,{"threshold","release","attack","ratio","knee"}},
    {rbStudio::NodeType::Limiter,{"threshold","release","attack"}},
  };
  static const std::vector<const char*> amplitude={"amplitude"};
  auto& s=soundStudio;
  auto shapePicker=[&](std::initializer_list<rbStudio::Shape> choices) {
    if (!ImGui::BeginCombo("Shape",rbStudio::shapeNames[size_t(node.p.shape)].data())) return;
    for (const auto shape:choices)
      if (ImGui::Selectable(rbStudio::shapeNames[size_t(shape)].data(),node.p.shape==shape)) {
        node.p.shape=shape;
        soundStudioChanged();
      }
    ImGui::EndCombo();
  };
  using rbStudio::NodeType;
  using rbStudio::Shape;
  if (node.type==NodeType::Oscillator)
    shapePicker({Shape::Sine,Shape::Triangle,Shape::Saw,Shape::Pulse});
  else if (node.type==NodeType::Noise)
    shapePicker({Shape::White,Shape::Pink,Shape::Brown});
  else if (node.type==NodeType::Lfo)
    shapePicker({Shape::Sine,Shape::Triangle,Shape::SampleHold});
  else if (node.type==NodeType::Filter)
    shapePicker({Shape::Low,Shape::High,Shape::Band,Shape::Notch,Shape::Peak});
  if (node.type==NodeType::Modal && ImGui::SliderInt("Resonators",&node.p.count,4,32))
    soundStudioChanged();
  if (node.type==NodeType::Bitcrush) {
    if (ImGui::SliderInt("Bits",&node.p.bits,4,16)) soundStudioChanged();
    if (ImGui::SliderInt("Decimation",&node.p.downsample,1,32)) soundStudioChanged();
  }
  if (rbStudio::sampleInput(node.type)) {
    bool granular=node.type==NodeType::Granular;
    if (ImGui::Checkbox("Granular",&granular)) {
      node.type=granular?NodeType::Granular:NodeType::Sample;
      if (granular) { node.p.seconds=.04; node.p.rate=24.; }
      soundStudioChanged();
    }
    if (ImGui::Checkbox("Reverse sample",&node.p.reverse)) soundStudioChanged();
  }
  auto category=fields.find(node.type);
  for (auto name:category==fields.end()?amplitude:category->second) {
    const auto& p=rbStudio::parameter(name);
    const auto key=node.id+"."+name;
    const rbStudio::MacroTarget* target=nullptr;
    const rbStudio::Macro* mapping=nullptr;
    for (const auto& macro:s.doc.macros)
      for (const auto& candidate:macro.targets)
        if (candidate.node==node.id && candidate.parameter==name) { target=&candidate; mapping=&macro; }
    const auto locked=s.doc.locks.count(key)!=0;
    const auto low=std::string_view(name)=="frequency" && node.type==rbStudio::NodeType::Oscillator?20.:
      std::string_view(name)=="seconds" && node.type==rbStudio::NodeType::Granular?.005:p.low;
    auto value=target && !locked?
      rbStudio::lerp(target->minimum,target->maximum,mapping->value):node.p.*p.field;
    ImGui::PushID(name);
    ImGui::BeginDisabled(target && !locked);
    const double high=std::string_view(name)=="rate" && node.type==rbStudio::NodeType::Lfo?40:
      std::string_view(name)=="seconds" && node.type==rbStudio::NodeType::Granular?.2:
      std::string_view(name)=="seconds" && node.type==rbStudio::NodeType::Delay?2:
      std::string_view(name)=="ratio" && node.type==rbStudio::NodeType::Oscillator?16:p.high;
    if (soundStudioParameterSlider(name,value,low,high)) {
      node.p.*p.field=value;
      soundStudioChanged();
    }
    ImGui::EndDisabled();
    if (target) {
      bool checked=locked;
      if (ImGui::Checkbox("Lock macro target",&checked)) {
        try {
          rbStudio::lockTarget(s.doc,*target,checked);
          soundStudioChanged();
        } catch (const std::exception& e) { s.message=e.what(); }
      }
    }
    ImGui::PopID();
  }
}
static void soundStudioAddNode(rbStudio::NodeType type,size_t layer) {
  auto& s=soundStudio;
  auto candidate=s.doc;
  if (candidate.nodes.size()>=256) { s.message="The graph already has 256 nodes."; return; }
  using rbStudio::NodeType;
  using rbStudio::Shape;
  rbStudio::Node node;
  for (size_t suffix=candidate.nodes.size()+1;;++suffix) {
    node.id="node-"+std::to_string(suffix);
    if (std::none_of(candidate.nodes.begin(),candidate.nodes.end(),[&](const auto& n){return n.id==node.id;})) break;
  }
  node.type=type;
  if (type==NodeType::Filter) node.p.shape=Shape::Low;
  if (type==NodeType::Noise) node.p.shape=Shape::Pink;
  if (type==NodeType::Friction) { node.p.rate=50; node.p.depth=.5; node.p.spread=.35; }
  if (type==NodeType::Saturate) node.p.index=1;
  if (type==NodeType::Compressor) node.p.ratio=4;
  if (type==NodeType::Lfo) { node.p.depth=.4; node.p.rate=2.; }
  if (rbStudio::audioInput(type)) {
    auto& use=candidate.layers.at(layer);
    candidate.connections.push_back({use.output,node.id,"audio"});
    use.output=node.id;
  } else if (type!=NodeType::Lfo) {
    candidate.layers.push_back({node.id,std::string(rbStudio::typeNames[size_t(type)]),node.id,0,
      candidate.frames,.55,0});
  }
  candidate.nodes.push_back(std::move(node));
  try {
    rbStudio::compile(candidate,{},true);
    s.doc=std::move(candidate);
    soundStudioChanged();
  } catch (const std::exception& e) { s.message=e.what(); }
}
static void soundStudioGraph() {
  static size_t layer=0;
  auto& d=soundStudio.doc;
  if (d.layers.empty()) return;
  layer=std::min(layer,d.layers.size()-1);
  if (ImGui::BeginCombo("New effect target",d.layers[layer].name.c_str())) {
    for (size_t i=0;i<d.layers.size();++i) {
      ImGui::PushID(int(i));
      if (ImGui::Selectable(d.layers[i].name.c_str(),layer==i)) layer=i;
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  if (ImGui::Button("Add node…")) ImGui::OpenPopup("Node types");
  if (ImGui::BeginPopup("Node types")) {
    for (size_t i=0;i<std::size(rbStudio::typeNames);++i) {
      const auto type=rbStudio::NodeType(i);
      if (!rbStudio::sampleInput(type) && ImGui::MenuItem(rbStudio::typeNames[i].data()))
        soundStudioAddNode(type,layer);
    }
    ImGui::EndPopup();
  }
  std::string remove;
  for (auto& node:d.nodes) {
    ImGui::PushID(node.id.c_str());
    auto title=node.id+" / "+std::string(rbStudio::typeNames[size_t(node.type)]);
    if (ImGui::TreeNode(title.c_str())) {
      if (node.type==rbStudio::NodeType::Mix) {
        for (const auto& edge:d.connections)
          if (edge.to==node.id && edge.port=="audio") ImGui::TextDisabled("Input: %s",edge.from.c_str());
      } else if (rbStudio::audioInput(node.type)) soundStudioPorts(node,"audio",true);
      if (node.type==rbStudio::NodeType::Oscillator || rbStudio::sampleInput(node.type))
        soundStudioPorts(node,"pitch",false);
      if (node.type==rbStudio::NodeType::Filter) soundStudioPorts(node,"cutoff",false);
      if (node.type!=rbStudio::NodeType::Lfo) soundStudioPorts(node,"am",false);
      if (rbStudio::audioInput(node.type) && ImGui::Checkbox("Bypass",&node.bypass)) soundStudioChanged();
      if (ImGui::Checkbox("Lock node seed",&node.seedLocked)) {
        if (node.seedLocked) node.seed=d.seed;
        soundStudioChanged();
      }
      soundStudioNodeParameters(node);
      if (node.type==rbStudio::NodeType::Envelope) soundStudioEnvelopePoints(node);
      const bool used=std::any_of(d.layers.begin(),d.layers.end(),[&](const auto& l){return l.output==node.id;}) ||
        std::any_of(d.connections.begin(),d.connections.end(),[&](const auto& e){return e.from==node.id||e.to==node.id;}) ||
        std::any_of(d.macros.begin(),d.macros.end(),[&](const auto& m){
          return std::any_of(m.targets.begin(),m.targets.end(),[&](const auto& t){return t.node==node.id;});
        });
      ImGui::BeginDisabled(used);
      if (ImGui::SmallButton("Remove unused node")) remove=node.id;
      ImGui::EndDisabled();
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  if (!remove.empty()) {
    d.nodes.erase(std::remove_if(d.nodes.begin(),d.nodes.end(),[&](const auto& node){return node.id==remove;}),d.nodes.end());
    soundStudioChanged();
  }
}
