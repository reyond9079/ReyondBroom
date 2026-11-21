// SPDX-License-Identifier: GPL-2.0-or-later
struct ModelCueAssets {
  rbStudio::EventTrack track;
  rbStudio::Samples samples;
};
struct ModelCueVoice {
  rbStudio::Sample sample;
  double position=0, step=1, gain=1;
};
static struct {
  std::future<ModelCueAssets> loading;
  ModelCueAssets loaded;
  std::vector<ModelCueVoice> voices;
  std::filesystem::path root;
  std::string model, message;
  char manifest[256]{};
  double horizon=0;
  bool queued=false,enabled=false,advancing=false;
} modelCues;
static constexpr int modelCueRate=48000,modelCueChannel=1837;

static void modelCueStop() {
  if (soundAPI && modelCues.queued)
    soundAPI->RawAudio(modelCueChannel,nullptr,modelCueRate,0,2,2,1);
  modelCues.queued=false;
  modelCues.advancing=false;
  modelCues.voices.clear();
}
static ModelCueAssets modelCueLoad(const std::filesystem::path& root,const std::string& relative) {
  using namespace rbStudio;
  require(relative.rfind("sound/rb/",0)==0 && fs::u8path(relative).extension()==".json",
    "Enter the path of an exported cue manifest relative to this mod.",ErrorCode::Dependency);
  ModelCueAssets loaded;
  const auto path=dependencyPath(root,relative);
  loaded.track=readEvents(Json::parse(readBytes(path,documentLimit)));
  size_t decoded=0;
  for (const auto& cue:loaded.track.cues) {
    if (loaded.samples.count(cue.sound)) continue;
    const auto wav=readBytes(dependencyPath(root,cue.sound),8*1024*1024);
    const auto info=inspectWave(wav);
    decoded+=size_t(info.frames)*2*sizeof(float);
    require(info.frames>0 && decoded<=32*1024*1024,
      "The cue samples exceed the preview budget or contain empty audio.",ErrorCode::Dependency);
    loaded.samples.emplace(cue.sound,readWave(wav));
  }
  return loaded;
}
static void modelCueAudio() {
  auto& state=modelCues;
  if (!soundAPI || !state.queued) return;
  const auto now=ImGui::GetTime();
  if (state.horizon<now-.1) {
    if (state.voices.empty()) { modelCueStop(); return; }
    state.horizon=now;
  }
  while (!state.voices.empty() && state.horizon<now+.04) {
    std::array<int16_t,1024> block{};
    for (size_t i=0;i<block.size()/2;++i) {
      std::array<double,2> mix{};
      for (auto& voice:state.voices) {
        const auto& pcm=*voice.sample.pcm;
        const auto base=size_t(voice.position);
        if (base>=pcm.size()/2) continue;
        const size_t next=std::min(base+1,pcm.size()/2-1);
        const double fraction=voice.position-base;
        for (size_t ch=0;ch<2;++ch)
          mix[ch]+=voice.gain*(pcm[base*2+ch]*(1-fraction)+pcm[next*2+ch]*fraction);
        voice.position+=voice.step;
      }
      for (size_t ch=0;ch<2;++ch)
        block[i*2+ch]=int16_t(std::clamp(mix[ch],-1.,1.)*32767);
    }
    state.voices.erase(std::remove_if(state.voices.begin(),state.voices.end(),[](const auto& voice) {
      return voice.position>=voice.sample.pcm->size()/2;
    }),state.voices.end());
    soundAPI->RawAudio(modelCueChannel,block.data(),modelCueRate,int(block.size()/2),2,2,1);
    state.horizon+=double(block.size()/2)/modelCueRate;
  }
}
static void modelCuePanel(const char* clip,int sequence,int frames,double before,double advanced,double period) {
  auto& state=modelCues;
  if (!soundAPI) soundAPI=(plugaudiofuncs_t*)core->GetEngineInterface(plugaudiofuncs_name,sizeof(plugaudiofuncs_t));
  if (!state.model.empty() && state.model!=modelViewerPath) {
    modelCueStop(); state.enabled=false; state.loaded={};
  }
  if (state.loading.valid() && state.loading.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
    try {
      auto loaded=state.loading.get();
      if (loaded.track.model!=modelViewerPath || modFileRoot()!=state.root)
        throw std::runtime_error("This cue does not belong to the current model and mod.");
      state.loaded=std::move(loaded); state.enabled=true; state.message.clear();
    } catch (const std::exception& e) { state.message=e.what(); }
  }
  if (!state.loaded.track.model.empty() && state.root!=modFileRoot()) {
    modelCueStop(); state.enabled=false; state.loaded={};
  }
  const bool expanded=ImGui::TreeNode("Animation audio cues");
  soundStudioTestItem("model-cues");
  if (expanded) {
    ImGui::SetNextItemWidth(std::max(100.f,ImGui::GetContentRegionAvail().x-96.f*uiScale()));
    ImGui::InputTextWithHint("##cue-manifest","sound/rb/cue-….rbsoundevents.json",
      state.manifest,sizeof state.manifest);
    ImGui::SameLine();
    ImGui::BeginDisabled(state.loading.valid() || !*state.manifest || !soundAPI);
    if (ImGui::Button("Load cues")) {
      modelCueStop(); state.enabled=false; state.loaded={};
      state.model=modelViewerPath; state.root=modFileRoot(); state.message.clear();
      try {
        if (state.root.empty()) throw std::runtime_error("Select this model's mod first.");
        state.loading=std::async(std::launch::async,modelCueLoad,state.root,std::string(state.manifest));
      } catch (const std::exception& e) { state.message=e.what(); }
    }
    soundStudioTestItem("model-cues-load");
    ImGui::EndDisabled();
    if (state.loading.valid()) ImGui::TextUnformatted("Loading cue sounds…");
    if (!state.message.empty()) ImGui::TextWrapped("%s",state.message.c_str());
    if (!state.loaded.track.model.empty()) {
      ImGui::Checkbox("Play animation audio", &state.enabled);
      if (state.loaded.track.frames!=frames ||
          (state.loaded.track.clip!=clip && state.loaded.track.clip!=std::to_string(sequence)))
        ImGui::TextWrapped("The cue expects clip %s with %d frames.",
          state.loaded.track.clip.c_str(),state.loaded.track.frames);
    }
    ImGui::TreePop();
  }
  const auto& track=state.loaded.track;
  if (!state.enabled || !soundAPI || !modelViewerPlay || track.frames!=frames ||
      (track.clip!=clip && track.clip!=std::to_string(sequence))) { modelCueStop(); return; }
  auto cues=rbStudio::eventsDuringPlayback(track,before,advanced,period);
  if (!state.advancing && before==0 && advanced>0 && advanced<period) {
    auto first=rbStudio::eventsCrossed(track,-1,0,true,false);
    cues.insert(cues.begin(),first.begin(),first.end());
  }
  state.advancing=true;
  for (const auto& cue:cues) {
    const auto& sample=state.loaded.samples.at(cue.sound);
    if (!state.queued) { state.queued=true; state.horizon=ImGui::GetTime(); }
    if (state.voices.size()==16) state.voices.erase(state.voices.begin());
    state.voices.push_back({sample,0.,double(sample.rate)/modelCueRate*std::exp2(cue.pitchSemitones/12),
                            std::pow(10.,cue.gainDb/20)*.25118864});
  }
  modelCueAudio();
}
