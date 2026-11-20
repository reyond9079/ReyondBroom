// SPDX-License-Identifier: GPL-2.0-or-later
static bool soundStudioParameterSlider(const char* label,double& value,double low,double high) {
  return ImGui::SliderScalar(label,ImGuiDataType_Double,&value,&low,&high,"%.3f");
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
static void soundStudioGraph() {
  auto& d=soundStudio.doc;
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
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
}
