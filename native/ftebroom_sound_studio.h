// SPDX-License-Identifier: GPL-2.0-or-later
#include "soundstudio/presets.h"
#include "soundstudio/variations.h"
#include "soundstudio/binding.h"
#include "soundstudio/events.h"
#include <complex>
#include <optional>

namespace rbStudio = ftebroom::soundstudio;
struct StudioWork {
  rbStudio::Render rendered;
  std::array<float,64*48> spectrum{};
  std::vector<rbStudio::Document> variants;
  std::vector<rbStudio::Metrics> variationMetrics;
  std::optional<rbStudio::Document> edited;
  std::optional<std::vector<std::filesystem::path>> userFiles;
  std::filesystem::path path;
  std::string message, bakedRelative, sampleRelinkNotice;
  float auditionGain=.25118864f;
  bool timeline=false, audition=false;
};
struct StudioPin { rbStudio::Document doc; std::filesystem::path path; float gain=.25118864f; };
using StudioWaveform=std::array<float,32>;
struct StudioTransition {
  rbStudio::Render outgoing;
  size_t from=0, elapsed=0;
  float gain=0;
  bool loop=false;
};
struct StudioReadOnlySource {
  std::filesystem::path path;
  std::string text;
  bool truncated=false;
};
struct StudioFileWork {
  std::optional<rbStudio::Document> source;
  std::optional<StudioReadOnlySource> readOnlySource;
  std::filesystem::path path;
  std::string hash;
  bool recovered=false,autosaved=false;
};
struct SoundStudioState {
  rbStudio::Document doc;
  std::array<StudioPin,2> pins;
  rbStudio::Document committed;
  std::deque<rbStudio::Document> undo, redo;
  std::filesystem::path path, pendingPath, jobMod, bakedMod;
  std::shared_ptr<rbStudio::Control> control;
  std::future<StudioWork> job;
  std::future<StudioFileWork> fileJob;
  std::optional<StudioReadOnlySource> readOnlySource;
  std::future<std::vector<std::pair<size_t,StudioWaveform>>> waveformJob;
  std::shared_ptr<rbStudio::Control> waveformControl;
  std::map<size_t,StudioWaveform> waveforms;
  StudioWork preview;
  StudioTransition transition;
  SoundImportRequest timelineRequest;
  std::vector<rbStudio::Document> variants;
  std::vector<rbStudio::Metrics> variationMetrics;
  std::vector<std::string> favourites, recentPresets;
  std::vector<std::filesystem::path> userFiles;
  std::string message, bakedRelative, savedHash, layerDrag, relinkSampleId, sampleRelinkNotice;
  bool dirty=false, focused=false, queued=false, playing=false, loop=false, playWhenReady=false;
  bool promptReplace=false, promptClose=false, promptPath=false, savePath=false;
  bool promptReadOnly=false, promptRelinkNotice=false;
  bool editPending=false, autoPreview=false, promptSample=false, pendingRecovery=false, promptEvent=false;
  bool libraryLoaded=false, scanLibrary=false;
  enum class AfterSave { None, Replace, Close } afterSave=AfterSave::None;
  int pendingPreset=-1, category=-1, variationCount=8, variant=-1, jobProfile=-1, jobMap=-1, bakedMap=-1;
  int loopHandle=0, waveformZoom=1;
  int dragStartFrame=0;
  float dragStartX=0;
  bool dragWasDirty=false;
  unsigned revision=0, renderRevision=0, previewRevision=0, requestedPreviewRevision=0;
  float intensity=.45f, previewGain=.25118864f;
  bool matchAuditionLevel=false;
  bool spatialPreview=false, followEmitter=false;
  int emitterId=-1, emitterMap=-1;
  float monitorAzimuth=0, monitorDistance=64;
  size_t cursor=0;
  double queueClock=0, playbackFrame=0, playbackGap=0, lastEdit=0, lastRecovery=0;
  char search[128]{}, filename[4096]{};
  char samplePath[4096]{}, sampleLicense[129]{}, sampleOrigin[2049]{};
  char eventModel[241]{}, eventClip[97]{}, eventId[97]="sound-cue";
  int eventFrame=0, eventFrames=30, eventRate=30;
  float eventGain=0,eventPitch=0;
  int libraryMode=0;
  ~SoundStudioState() {
    if (control) control->cancelled=true;
    if (waveformControl) waveformControl->cancelled=true;
  }
};
static SoundStudioState soundStudio;
static void soundStudioFinishSave();
static void soundStudioFinishReplace();
static bool soundStudioTestActive=false;
static std::map<std::string,ImVec2> soundStudioTestItems;
static void soundStudioTestItem(const char* id) {
  if (!soundStudioTestActive || !ImGui::IsItemVisible()) return;
  auto a=ImGui::GetItemRectMin(), b=ImGui::GetItemRectMax();
  soundStudioTestItems[id]={(a.x+b.x)/2,(a.y+b.y)/2};
}
static bool soundStudioFile(const std::filesystem::path& path) {
  return !modFileMember(path) && entityLower(path.extension().u8string())==".rbsound";
}
#include "ftebroom_model_audio_cues.h"
static std::vector<std::string> soundStudioLibraryPreference(const char* key,size_t maximum) {
  char value[4096]{};
  cvars->GetString(key,value,sizeof value);
  std::istringstream input(value);
  std::vector<std::string> ids;
  for (std::string id;input>>id && ids.size()<maximum;)
    if (rbStudio::identifier(id) && std::find(ids.begin(),ids.end(),id)==ids.end()) ids.push_back(id);
  return ids;
}
static void soundStudioLibraryPreference(const char* key,const std::vector<std::string>& ids) {
  std::string text;
  for (const auto& id:ids) {
    if (!text.empty()) text+=' ';
    text+=id;
  }
  command(("seta "+std::string(key)+" "+organizationQuote(text)+"\n").c_str());
}
static void soundStudioRememberPreset(const std::string& id) {
  if (!rbStudio::identifier(id)) return;
  auto& list=soundStudio.recentPresets;
  list.erase(std::remove(list.begin(),list.end(),id),list.end());
  list.insert(list.begin(),id);
  if (list.size()>16) list.resize(16);
  soundStudioLibraryPreference("ftebroom_sound_studio_recent",list);
}
static double soundStudioPlaybackTime() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static void soundStudioStop() {
  auto& s=soundStudio;
  if (s.queued && soundAPI && s.preview.rendered.rate)
    soundAPI->RawAudio(1836,nullptr,s.preview.rendered.rate,0,2,2,1);
  s.queued=s.playing=false;
  s.transition={};
  s.playbackFrame=s.playbackGap=0;
}
static void soundStudioChanged() {
  auto& s=soundStudio;
  soundStudioStop();
  s.playWhenReady=false;
  s.bakedRelative.clear();
  if (s.control) s.control->cancelled=true;
  ++s.revision;
  s.dirty=true; s.editPending=true; s.lastEdit=ImGui::GetTime();
}
static void soundStudioCommitEdit() {
  auto& s=soundStudio;
  if (!s.editPending) return;
  s.editPending=false;
  if (s.committed.id.empty()) return;
  s.redo.clear();
  s.undo.push_back(std::move(s.committed));
  // Hold only a small number of bounded source documents, excluding PCM.
  if (s.undo.size()>8) s.undo.pop_front();
  s.committed=s.doc;
}
static void soundStudioHistory(bool redo) {
  auto& s=soundStudio;
  soundStudioCommitEdit();
  auto& from=redo?s.redo:s.undo;
  auto& to=redo?s.undo:s.redo;
  if (from.empty()) return;
  to.push_back(std::move(s.doc));
  s.doc=std::move(from.back()); from.pop_back();
  s.committed=s.doc;
  soundStudioChanged(); s.editPending=false;
}
static void soundStudioLoad(rbStudio::Document d,std::filesystem::path p={},bool dirty=false,std::string hash={}) {
  auto& s=soundStudio;
  soundStudioChanged();
  s.preview={}; s.variants.clear(); s.variationMetrics.clear(); s.variant=-1;
  s.doc=std::move(d); s.path=std::move(p);
  s.layerDrag.clear();
  s.loopHandle=0; s.waveformZoom=1;
  s.savedHash=std::move(hash);
  s.undo.clear(); s.redo.clear(); s.committed=s.doc;
  s.dirty=dirty; s.editPending=false; s.message.clear();
}
static const char* soundStudioProfile() {
  constexpr const char* ids[]={"q3.classic","fte.baked","q1.conservative","q2.classic","hl.goldsrc"};
  return gameProfile>=0 && gameProfile<5?ids[gameProfile]:ids[2];
}
static rbStudio::Document soundStudioNewDocument() {
  rbStudio::Document doc;
  doc.id="new-sound";
  doc.name="New sound";
  doc.profile=soundStudioProfile();
  rbStudio::Node oscillator;
  oscillator.id="tone";
  doc.nodes.push_back(std::move(oscillator));
  doc.layers.push_back({"tone-layer","Tone","tone",0,doc.frames});
  return doc;
}
static void soundStudioReadSource(const std::filesystem::path& path,bool recovery=false) {
  auto& s=soundStudio;
  if (s.fileJob.valid()) { s.message="Wait for the current file operation."; return; }
  try {
    if (!recovery && !soundStudioFile(path)) throw std::runtime_error("Choose an unpacked .rbsound document.");
    s.message=recovery?"Reading autosave…":"Opening procedural sound…";
    s.fileJob=std::async(std::launch::async,[path,recovery] {
      StudioFileWork work;
      if (recovery) {
        auto j=rbStudio::parseJson(rbStudio::readBytes(path,rbStudio::documentLimit));
        if (j.at("kind")!="reyondbroom-sound-recovery" || j.at("version")!=1)
          throw std::runtime_error("Unsupported procedural recovery format.");
        work.source=rbStudio::readDocument(j.at("document"));
        rbStudio::compile(*work.source,{},true);
        work.path=std::filesystem::u8path(j.at("file").get<std::string>());
        work.hash=j.at("fileSha256").get<std::string>();
        work.recovered=true;
      } else {
        auto bytes=rbStudio::readBytes(path,rbStudio::documentLimit);
        const auto json=rbStudio::parseJson(bytes);
        const auto schema=json.find("schemaVersion");
        const auto generator=json.find("generatorVersion");
        if (json.is_object() && json.contains("kind") && json.at("kind")==rbStudio::kind &&
            schema!=json.end() && schema->is_number_integer() && *schema>=1 &&
            generator!=json.end() && generator->is_string() &&
            (*schema>1 || *generator!=rbStudio::generatorVersion)) {
          constexpr size_t limit=64*1024;
          const bool truncated=bytes.size()>limit;
          if (truncated) {
            size_t end=limit;
            while ((static_cast<unsigned char>(bytes[end])&0xc0)==0x80) --end;
            bytes.resize(end);
          }
          work.readOnlySource=StudioReadOnlySource{path,std::move(bytes),truncated};
          return work;
        }
        work.source=rbStudio::readDocument(json);
        rbStudio::compile(*work.source,{},true);
        work.hash=ftebroom::sha256(bytes);
        work.path=path;
      }
      return work;
    });
  } catch (const std::exception& e) { s.message=e.what(); }
}
static void soundStudioOpen(std::filesystem::path path={}) {
  soundStudioMode=true;
  soundEditorOpen=true; soundState.requestFocus=true;
  soundStop();
  auto& s=soundStudio;
  if (!s.libraryLoaded) {
    s.libraryLoaded=true;
    s.favourites=soundStudioLibraryPreference("ftebroom_sound_studio_favourites",64);
    s.recentPresets=soundStudioLibraryPreference("ftebroom_sound_studio_recent",16);
  }
  if (path.empty()) {
    if (s.doc.id.empty()) {
      auto d=rbStudio::instantiate(rbStudio::presets().front()); d.profile=soundStudioProfile();
      soundStudioLoad(std::move(d));
    }
    return;
  }
  if (s.fileJob.valid()) { s.message="Wait for the current file operation."; return; }
  if (s.dirty) {
    s.pendingRecovery=false;
    s.pendingPath=std::move(path); s.pendingPreset=-1; s.promptReplace=true;
    return;
  }
  soundStudioReadSource(path);
}
static void soundStudioScanLibrary() {
  auto& s=soundStudio;
  const auto root=modFileRoot();
  if (s.job.valid() || root.empty()) return;
  s.scanLibrary=false;
  s.renderRevision=s.revision;
  s.jobMod=root; s.jobProfile=gameProfile; s.jobMap=organizationMapEpoch;
  s.control=std::make_shared<rbStudio::Control>();
  const auto control=s.control;
  s.job=std::async(std::launch::async,[root,control] {
    StudioWork result;
    try {
      std::vector<std::filesystem::path> files;
      for (const auto& item:std::filesystem::directory_iterator(ftebroom::filesystemAccessPath(root))) {
        control->check();
        if (item.is_regular_file() && !item.is_symlink() && item.path().extension()==".rbsound")
          files.push_back(item.path());
        if (files.size()==256) break;
      }
      std::sort(files.begin(),files.end());
      result.message=std::to_string(files.size())+" saved sounds in this mod.";
      result.userFiles=std::move(files);
    } catch (const std::exception& e) { result.message=e.what(); }
    control->progress=100;
    return result;
  });
}
static void soundStudioSpectrum(StudioWork& work,rbStudio::Control& control) {
  constexpr size_t bins=512;
  auto& pcm=*work.rendered.pcm;
  for (size_t x=0;x<64;++x) {
    control.check();
    std::array<std::complex<double>,bins> fft{};
    auto start=int64_t((pcm.size()/2)*x/63)-int64_t(bins/2);
    for (size_t i=0,rev=0;i<bins;++i) {
      auto at=start+int64_t(i);
      if (at>=0 && at<int64_t(pcm.size()/2))
        fft[rev]=.25*(1-std::cos(2*rbStudio::pi*i/(bins-1)))*(pcm[2*at]+pcm[2*at+1]);
      for (size_t bit=bins/2;bit && !((rev^=bit)&bit);bit/=2) {}
    }
    for (size_t n=2;n<=bins;n*=2) {
      const auto delta=std::polar(1.,-2*rbStudio::pi/n);
      for (size_t k=0;k<bins;k+=n) {
        std::complex<double> phase(1);
        for (size_t i=0;i<n/2;++i) {
          const auto a=fft[k+i], b=phase*fft[k+i+n/2];
          fft[k+i]=a+b; fft[k+i+n/2]=a-b; phase*=delta;
        }
      }
    }
    for (size_t y=0;y<48;++y) {
      const size_t bin=size_t(std::pow(255.,double(y)/47.));
      const double db=20*std::log10(std::max(1e-6,std::abs(fft[bin])/(bins/4)));
      work.spectrum[x*48+y]=float(std::clamp((db+75)/75,0.,1.));
    }
  }
}
static void soundStudioStart(bool generate=false,bool exportFile=false,bool toTimeline=false,
                             const StudioPin* audition=nullptr,rbAudio::Id replaceClip=0) {
  auto& s=soundStudio;
  if (s.job.valid() || s.doc.id.empty()) return;
  if (s.waveformControl) s.waveformControl->cancelled=true;
  try {
    const auto document=audition?audition->doc:s.doc;
    const auto sourcePath=audition?audition->path:s.path;
    const auto count=s.variationCount;
    const auto intensity=s.intensity;
    const auto mod=modFileRoot();
    if (exportFile || toTimeline) {
      if (mod.empty() || !std::filesystem::is_directory(mod))
        throw std::runtime_error("Configure a writable mod directory to bake assets.");
      modFileValidate(mod);
    }
    if (toTimeline && (soundBusy() || soundState.capture.active() || soundState.recordAt>=0))
      throw std::runtime_error("Finish the current Timeline operation first.");
    if (toTimeline)
      s.timelineRequest={{},soundState.track,soundState.cursor,false,replaceClip,soundState.revision};
    s.renderRevision=s.revision;
    s.jobMod=mod; s.jobProfile=gameProfile; s.jobMap=organizationMapEpoch;
    s.control=std::make_shared<rbStudio::Control>();
    const auto control=s.control;
    const bool compare=audition!=nullptr;
    const auto auditionGain=compare?audition->gain:0.f;
    if (compare) s.playWhenReady=true;
    s.message=generate?"Generating variations…":exportFile||toTimeline?"Baking WAV…":"Rendering preview…";
    s.job=std::async(std::launch::async,[=] {
      StudioWork work;
      try {
        const auto samples=rbStudio::resolveSamples(document,sourcePath.parent_path(),control.get());
        if (generate) {
          work.variants=rbStudio::variations(document,samples,count,intensity,control.get(),&work.variationMetrics);
          work.message=std::to_string(work.variants.size())+" of "+std::to_string(count)+" distinct variations.";
        } else {
          work.rendered=rbStudio::render(rbStudio::compile(document,samples),control.get());
          if (exportFile || toTimeline) {
            const auto& profile=rbStudio::profile(toTimeline?"author.wav":document.profile);
            const auto wave=rbStudio::encodeWave(work.rendered,profile,document.seed,true,control.get());
            const auto digest=ftebroom::sha256(wave.bytes);
            const auto id=ftebroom::sha256(document.id).substr(0,8);
            const auto root=rbStudio::childDirectory(mod,std::filesystem::path("sound")/"rb"/id);
            const auto relative="sound/rb/"+id+"/"+digest.substr(0,28)+".wav";
            work.path=root/(digest.substr(0,28)+".wav");
            auto m=rbStudio::manifest(document,profile,wave,work.path,true);
            if (!sourcePath.empty()) m["sourceFile"]=sourcePath.filename().u8string();
            auto manifest=work.path;
            manifest.replace_extension(".manifest.json");
            if (std::filesystem::exists(manifest)) {
              const auto suffix=m.at("sourceSha256").get<std::string>().substr(0,16);
              manifest=work.path; manifest.replace_extension("."+suffix+".manifest.json");
            }
            rbStudio::verifyWave(wave.bytes,m);
            control->check();
            if (std::filesystem::exists(work.path)) {
              if (rbStudio::readBytes(work.path,128*1024*1024)!=wave.bytes)
                throw std::runtime_error("A different file already exists at the generated path.");
            } else rbStudio::writeAtomic(work.path,wave.bytes);
            rbStudio::writeAtomic(manifest,m.dump(2)+"\n");
            work.timeline=toTimeline;
            if (!toTimeline) work.bakedRelative=relative;
            work.message="Baked "+relative;
            for (const auto& warning:wave.warnings) work.message+="\n"+warning;
          } else {
            soundStudioSpectrum(work,*control);
            work.audition=compare;
            work.auditionGain=auditionGain;
            work.message=compare?"Audition: "+document.name:"Preview ready.";
          }
        }
      } catch (const std::exception& e) {
        work={}; work.message=e.what();
      }
      return work;
    });
  } catch (const std::exception& e) { s.playWhenReady=false; s.message=e.what(); }
}
static void soundStudioImportSample() {
  auto& s=soundStudio;
  try {
    if (s.job.valid() || s.path.empty()) throw std::runtime_error("Save the sound and wait for the current operation.");
    auto source=std::filesystem::u8path(s.samplePath);
    soundValidate(source,soundRoots());
    const auto root=s.path.parent_path();
    const auto document=s.doc;
    const std::string license=s.sampleLicense, provenance=s.sampleOrigin;
    const auto relinkId=s.relinkSampleId;
    s.control=std::make_shared<rbStudio::Control>();
    const auto control=s.control;
    s.renderRevision=s.revision;
    s.jobMod=modFileRoot(); s.jobProfile=gameProfile; s.jobMap=organizationMapEpoch;
    s.message=relinkId.empty()?"Importing sample…":"Relinking sample…";
    s.job=std::async(std::launch::async,[=] {
      StudioWork work;
      try {
        if (relinkId.empty()) {
          work.edited=rbStudio::importSample(document,root,source,license,provenance,control.get());
          work.message="Added an imported sample layer.";
        } else {
          work.edited=rbStudio::relinkSample(document,root,relinkId,source,license,provenance,control.get());
          const auto old=std::find_if(document.dependencies.begin(),document.dependencies.end(),
                                     [&](const auto& dep) { return dep.id==relinkId; });
          const auto& updated=work.edited->dependencies[size_t(old-document.dependencies.begin())];
          work.message="Sample relinked. Render the sound again.";
          work.sampleRelinkNotice="Previous SHA-256\n"+old->sha256+"\nCurrent SHA-256\n"+updated.sha256;
        }
      } catch (const std::exception& e) { work.message=e.what(); }
      return work;
    });
  } catch (const std::exception& e) { s.message=e.what(); }
}
static float soundStudioMonitorGain() {
  const auto& s=soundStudio;
  const auto& preview=s.preview;
  const auto monitor=preview.audition?preview.auditionGain:s.previewGain;
  if (!std::isfinite(monitor)) return 0;
  const auto rms=preview.rendered.metrics.rms;
  const auto matching=preview.audition && s.matchAuditionLevel && rms>0
    ? std::clamp(.125/rms,.25,4.) : 1.;
  return float(std::clamp(monitor*matching,0.,1.));
}
static void soundStudioPoll() {
  auto& s=soundStudio;
  if (s.fileJob.valid() && s.fileJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
    try {
      auto file=s.fileJob.get();
      if (file.source) {
        soundStudioLoad(std::move(*file.source),std::move(file.path),file.recovered,std::move(file.hash));
        s.message=file.recovered?"Recovered unsaved procedural edits.":"Procedural sound opened.";
      } else if (file.readOnlySource) {
        soundStudioStop();
        if (s.control) s.control->cancelled=true;
        s.playWhenReady=false;
        s.readOnlySource=std::move(file.readOnlySource);
        s.promptReadOnly=true;
        s.message.clear();
      } else if (!file.autosaved) {
        s.savedHash=std::move(file.hash); s.path=std::move(file.path); s.dirty=false;
        s.message="Procedural sound saved.";
        soundStudioFinishSave();
      }
    } catch (const std::exception& e) {
      s.afterSave=SoundStudioState::AfterSave::None; s.message=e.what();
    }
  }
  if (s.fileJob.valid()) return;
  if (s.job.valid() && (s.jobProfile!=gameProfile || s.jobMap!=organizationMapEpoch || s.jobMod!=modFileRoot()) && s.control) {
    s.control->cancelled=true;
    s.playWhenReady=false;
    s.renderRevision=0;
  }
  if (!s.job.valid() || s.job.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
  auto result=s.job.get();
  s.control.reset();
  if (s.renderRevision!=s.revision) return;
  s.message=result.message;
  if (!result.bakedRelative.empty()) {
    s.bakedRelative=std::move(result.bakedRelative);
    s.bakedMod=s.jobMod; s.bakedMap=s.jobMap;
  }
  if (result.userFiles) s.userFiles=std::move(*result.userFiles);
  else if (result.edited) {
    soundStudioCommitEdit();
    s.doc=std::move(*result.edited);
    soundStudioChanged();
    soundStudioCommitEdit();
    if (!result.sampleRelinkNotice.empty()) {
      s.sampleRelinkNotice=std::move(result.sampleRelinkNotice);
      s.promptRelinkNotice=true;
    }
  } else if (result.timeline && !result.path.empty()) {
    soundStudioStop();
    if (s.timelineRequest.revision!=soundState.revision)
      s.message="The Timeline changed during the bake. Send the sound again to use its current state.";
    else soundOpen(result.path,&s.timelineRequest);
  } else if (result.path.empty() && result.rendered.pcm) {
    StudioTransition transition;
    if (result.audition && s.playWhenReady && s.playing && s.queued && s.preview.rendered.pcm) {
      transition.outgoing=s.preview.rendered;
      transition.loop=s.loop && transition.outgoing.loop.end;
      const auto remaining=size_t(std::max(0.,s.queueClock-soundStudioPlaybackTime())*transition.outgoing.rate);
      if (s.cursor>=remaining) transition.from=s.cursor-remaining;
      else if (transition.loop) {
        const auto loop=transition.outgoing.loop;
        const auto span=size_t(loop.end-loop.start);
        const auto rewind=(remaining+size_t(loop.start)-s.cursor)%span;
        transition.from=size_t(loop.start)+(span-rewind)%span;
      }
      transition.gain=soundStudioMonitorGain();
    }
    soundStudioStop(); s.preview=std::move(result); s.cursor=0; s.previewRevision=s.revision;
    s.transition=std::move(transition);
    if (s.playWhenReady && soundStudioMode && soundAPI) { s.queueClock=soundStudioPlaybackTime(); s.playing=true; }
    s.playWhenReady=false;
  } else if (!result.variants.empty()) {
    s.variants=std::move(result.variants);
    s.variationMetrics=std::move(result.variationMetrics); s.variant=-1;
  } else s.playWhenReady=false;
}
static bool soundStudioSelectedEmitter(int& id,float (&position)[3]) {
  const auto& s=soundStudio;
  if (s.doc.id.empty() || s.doc.profile!=soundStudioProfile() || entityProperties.size()!=1 ||
      entityProperties.begin()->first<=0) return false;
  const auto& binding=rbStudio::gameBinding(s.doc.profile);
  const auto& fields=entityProperties.begin()->second;
  const auto type=fields.find("classname"), origin=fields.find("origin");
  if (binding.entity.empty() || type==fields.end() || type->second!=binding.entity ||
      origin==fields.end()) return false;
  const auto& text=origin->second;
  const char* value=text.c_str()+(!text.empty() && text.front()=='\'');
  if (std::sscanf(value,"%f %f %f",position,position+1,position+2)!=3) return false;
  for (auto value:position) if (!std::isfinite(value)) return false;
  id=entityProperties.begin()->first;
  return true;
}
static bool soundStudioEmitterPosition() {
  auto& s=soundStudio;
  int id=-1;
  float position[3], camera[7];
  char state[512]{};
  cvars->GetString("ftebroom_camera_state",state,sizeof state);
  if (s.emitterMap!=organizationMapEpoch || !soundStudioSelectedEmitter(id,position) ||
      id!=s.emitterId || !cameraParse(state,camera)) {
    s.followEmitter=false;
    return false;
  }
  const double x=position[0]-camera[0],y=position[1]-camera[1],z=position[2]-camera[2];
  s.monitorDistance=float(std::sqrt(x*x+y*y+z*z));
  s.monitorAzimuth=float(camera[4]-std::atan2(y,x)*180/rbStudio::pi);
  return true;
}
static void soundStudioPlayback() {
  auto& s=soundStudio;
  if (!s.playing || !soundAPI || !s.preview.rendered.pcm) return;
  if (s.followEmitter && !soundStudioEmitterPosition()) {
    soundStudioStop();
    return;
  }
  auto& r=s.preview.rendered;
  auto frames=r.pcm->size()/2;
  const bool looping=s.loop && r.loop.end;
  auto end=looping?size_t(r.loop.end):frames;
  const double now=soundStudioPlaybackTime();
  if (s.playbackFrame)
    s.playbackGap=std::max(s.playbackGap*.94,std::min(1.,now-s.playbackFrame));
  s.playbackFrame=now;
  // The mixer can keep playing a stationary loop while the viewport stalls.
  // Keep spatial and A/B previews short so live updates stay responsive.
  const bool stationaryLoop=looping && !s.spatialPreview && !s.followEmitter && !s.preview.audition;
  const double ahead=std::clamp(.12+3*s.playbackGap,stationaryLoop?1.2:.20,1.4);
  if (s.queued && !looping && s.cursor>=end) {
    if (now>=s.queueClock+.08) soundStudioStop();
    return;
  }
  if (!s.queued) s.queueClock=now;
  else if (s.queueClock+.06<now) {
    s.queueClock=now;
    s.message="Preview resumed after an audio interruption.";
  }
  std::array<int16_t,16384> block{};
  const auto gain=soundStudioMonitorGain();
  const auto azimuth=std::isfinite(s.monitorAzimuth)?s.monitorAzimuth:0.f;
  const auto distance=std::isfinite(s.monitorDistance)?std::max(s.monitorDistance,0.f):0.f;
  const auto direction=std::sin(azimuth*rbStudio::pi/180);
  const auto attenuation=1./(1.+distance/256.);
  const double left=std::sqrt((1-direction)*.5)*attenuation;
  const double right=std::sqrt((1+direction)*.5)*attenuation;
  for (int queued=0;queued<10 && s.queueClock<now+ahead;++queued) {
    if (s.cursor>=end) {
      if (looping) s.cursor=size_t(r.loop.start);
      else {
        if (s.queueClock<=now) soundStudioStop();
        return;
      }
    }
    const auto available=looping?block.size()/2:std::min(block.size()/2,end-s.cursor);
    const auto count=std::min(available,size_t(std::ceil((now+ahead-s.queueClock)*r.rate)));
    for (size_t i=0;i<count;++i) {
      // Fill whole blocks even when one loop is shorter than a block.
      if (s.cursor==end) s.cursor=size_t(r.loop.start);
      const auto in=s.cursor++*2;
      double l=(*r.pcm)[in]*gain, rSample=(*r.pcm)[in+1]*gain;
      auto& transition=s.transition;
      const auto fadeFrames=size_t(r.rate/100);
      if (s.preview.audition && transition.elapsed<fadeFrames) {
        const auto fade=double(transition.elapsed)/fadeFrames;
        l*=fade; rSample*=fade;
        if (transition.outgoing.pcm) {
          const auto& old=transition.outgoing;
          auto frame=transition.from+transition.elapsed*old.rate/r.rate;
          if (transition.loop && frame>=size_t(old.loop.end))
            frame=size_t(old.loop.start)+(frame-size_t(old.loop.end))%size_t(old.loop.end-old.loop.start);
          if (frame<old.pcm->size()/2) {
            l+=(*old.pcm)[frame*2]*transition.gain*(1-fade);
            rSample+=(*old.pcm)[frame*2+1]*transition.gain*(1-fade);
          }
        }
        ++transition.elapsed;
      } else if (transition.outgoing.pcm) transition.outgoing={};
      if (s.spatialPreview || s.followEmitter) {
        const auto mono=(l+rSample)*.5;
        l=mono*left; rSample=mono*right;
      }
      block[2*i]=int16_t(std::clamp(l,-1.,1.)*32767);
      block[2*i+1]=int16_t(std::clamp(rSample,-1.,1.)*32767);
    }
    soundAPI->RawAudio(1836,block.data(),r.rate,int(count),2,2,1);
    s.queued=true; s.queueClock+=double(count)/r.rate;
  }
}
static void soundStudioTogglePlayback() {
  auto& s=soundStudio;
  if (s.playing || s.playWhenReady) { soundStudioStop(); s.playWhenReady=false; return; }
  if (!soundAPI) return;
  if (!s.preview.rendered.pcm || s.previewRevision!=s.revision || s.preview.audition) {
    if (!s.job.valid()) {
      s.playWhenReady=true;
      soundStudioStart();
    }
    return;
  }
  soundStop();
  const auto& r=s.preview.rendered;
  const auto end=s.loop && r.loop.end?size_t(r.loop.end):r.pcm->size()/2;
  if (s.cursor>=end) s.cursor=0;
  s.queueClock=soundStudioPlaybackTime(); s.playing=true;
}
static void soundStudioPathDialog(bool save) {
  auto& s=soundStudio;
  auto root=modFileRoot();
  if (root.empty()) root=settingsPath().parent_path();
  auto path=s.path.empty()?root/(s.doc.id+".rbsound"):s.path;
  std::snprintf(s.filename,sizeof(s.filename),"%s",path.u8string().c_str());
  s.savePath=save; s.promptPath=true;
}
static bool soundStudioSave(const std::filesystem::path& path) {
  auto& s=soundStudio;
  try {
    if (s.fileJob.valid()) throw std::runtime_error("Wait for the current file operation.");
    if (!soundStudioFile(path)) throw std::runtime_error("Use a filename ending in .rbsound.");
    const auto roots=soundRoots();
    const auto document=s.doc;
    const auto source=s.path;
    const auto hash=s.savedHash;
    s.fileJob=std::async(std::launch::async,[path,roots,document,source,hash] {
      soundValidate(path,roots);
      if (path!=source && std::filesystem::exists(ftebroom::filesystemAccessPath(path)))
        throw std::runtime_error("A document already exists there. Use a new filename.");
      if (!document.dependencies.empty() && (source.empty() ||
          std::filesystem::weakly_canonical(source.parent_path())!=std::filesystem::weakly_canonical(path.parent_path())))
        throw std::runtime_error("Save beside the original document to keep its relative samples available.");
      StudioFileWork work;
      work.path=path;
      work.hash=rbStudio::saveDocument(path,document,path==source?std::string_view(hash):std::string_view{},
                                      path!=source);
      return work;
    });
    s.message="Saving procedural sound…";
    return true;
  } catch (const std::exception& e) { s.message=e.what(); return false; }
}
static bool soundStudioGuardClose() {
  auto& s=soundStudio;
  soundStudioStop();
  if (s.fileJob.valid()) { s.message="Wait for the current file operation."; return true; }
  if (s.control) s.control->cancelled=true;
  if (s.dirty) {
    soundStudioMode=true;
    s.promptClose=true;
    return true;
  }
  soundStudioMode=false;
  return false;
}
static void soundStudioFinishReplace() {
  auto& s=soundStudio;
  const auto index=s.pendingPreset;
  const auto path=s.pendingPath;
  const bool recovery=s.pendingRecovery;
  s.pendingRecovery=false;
  s.pendingPreset=-1; s.pendingPath.clear();
  try {
    if (recovery) {
      soundStudioReadSource(documentPath("data/procedural-sound-recovery.json"),true);
    } else if (index==-2) {
      soundStudioLoad(soundStudioNewDocument());
    } else if (index>=0) {
      auto doc=rbStudio::instantiate(rbStudio::presets()[size_t(index)]);
      doc.profile=soundStudioProfile();
      soundStudioLoad(std::move(doc));
      soundStudioRememberPreset(s.doc.preset);
      if (s.autoPreview) soundStudioStart();
    } else {
      soundStudioReadSource(path);
    }
  } catch (const std::exception& e) { s.message=e.what(); }
}
static void soundStudioFinishSave() {
  auto& s=soundStudio;
  const auto next=s.afterSave;
  s.afterSave=SoundStudioState::AfterSave::None;
  if (next==SoundStudioState::AfterSave::Replace) soundStudioFinishReplace();
  if (next==SoundStudioState::AfterSave::Close) soundRequest("close");
}
static void soundStudioSelectPreset(int i) {
  auto& s=soundStudio;
  if (s.dirty) { s.pendingPreset=i; s.pendingPath.clear(); s.pendingRecovery=false; s.promptReplace=true; return; }
  auto doc=rbStudio::instantiate(rbStudio::presets()[size_t(i)]);
  doc.profile=soundStudioProfile();
  soundStudioLoad(std::move(doc));
  soundStudioRememberPreset(s.doc.preset);
  if (s.autoPreview) soundStudioStart();
}
static void soundStudioDialogs() {
  auto& s=soundStudio;
  if (s.promptReadOnly) { ImGui::OpenPopup("Read-only procedural source"); s.promptReadOnly=false; }
  if (s.readOnlySource && ImGui::BeginPopupModal("Read-only procedural source",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    auto& file=*s.readOnlySource;
    const auto display=ImGui::GetIO().DisplaySize;
    const float width=std::min(620*uiScale(),display.x*.8f);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+width);
    ImGui::TextUnformatted(file.path.filename().u8string().c_str());
    ImGui::TextUnformatted("This file uses a different sound format version. Open it with a compatible ReyondBroom version to edit or render it.");
    if (file.truncated) ImGui::TextUnformatted("Showing the first 64 KiB of the source file.");
    ImGui::PopTextWrapPos();
    ImGui::InputTextMultiline("##read-only-source",file.text.data(),file.text.size()+1,
                             {width,std::min(270*uiScale(),display.y*.45f)},ImGuiInputTextFlags_ReadOnly);
    soundStudioTestItem("future-source");
    const bool close=ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape,false);
    soundStudioTestItem("future-close");
    if (close) {
      ImGui::CloseCurrentPopup();
      s.readOnlySource.reset();
    }
    ImGui::EndPopup();
  }
  if (s.promptPath) { ImGui::OpenPopup("Procedural sound file"); s.promptPath=false; }
  if (s.promptReplace) { ImGui::OpenPopup("Replace procedural sound"); s.promptReplace=false; }
  if (s.promptClose) { ImGui::OpenPopup("Close procedural sound"); s.promptClose=false; }
  if (s.promptSample) { ImGui::OpenPopup("Import sample"); s.promptSample=false; }
  if (s.promptEvent) { ImGui::OpenPopup("Export animation cue"); s.promptEvent=false; }
  if (s.promptRelinkNotice) { ImGui::OpenPopup("Sample relinked"); s.promptRelinkNotice=false; }
  if (ImGui::BeginPopupModal("Sample relinked",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("Render the sound again after replacing the sample.");
    ImGui::TextUnformatted(s.sampleRelinkNotice.c_str());
    if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {
      ImGui::CloseCurrentPopup();
      s.sampleRelinkNotice.clear();
    }
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopupModal("Export animation cue",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextWrapped("Preview cues in the model editor. In game they require an animation handler.");
    ImGui::InputTextWithHint("Model","progs/character.mdl",s.eventModel,sizeof s.eventModel);
    ImGui::InputText("Animation clip",s.eventClip,sizeof s.eventClip);
    ImGui::InputText("Event ID",s.eventId,sizeof s.eventId);
    ImGui::InputInt("Frame",&s.eventFrame);
    ImGui::InputInt("Clip frames",&s.eventFrames);
    ImGui::InputInt("Frames per second",&s.eventRate);
    ImGui::SliderFloat("Gain (dB)",&s.eventGain,-60,6);
    ImGui::SliderFloat("Pitch (semitones)",&s.eventPitch,-24,24);
    if (ImGui::Button("Export cue")) {
      try {
        const auto root=modFileRoot();
        if (s.bakedRelative.empty() || s.bakedMap!=organizationMapEpoch || s.bakedMod!=root)
          throw std::runtime_error("Bake an up-to-date sound in this mod first.");
        rbStudio::EventTrack track{s.eventModel,s.eventClip,s.eventFrames,s.eventRate,
          {{s.eventId,s.bakedRelative,s.eventFrame,s.eventGain,s.eventPitch}}};
        auto json=rbStudio::writeEvents(track).dump(2)+"\n";
        auto directory=rbStudio::childDirectory(root,std::filesystem::path("sound")/"rb");
        const auto basename="cue-"+ftebroom::sha256(json).substr(0,24)+".rbsoundevents.json";
        rbStudio::writeAtomic(directory/basename,json);
        s.message="Exported sound/rb/"+basename;
        ImGui::CloseCurrentPopup();
      } catch (const std::exception& e) { s.message=e.what(); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    if (!s.message.empty()) ImGui::TextWrapped("%s",s.message.c_str());
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopupModal("Import sample",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    const bool relinking=!s.relinkSampleId.empty();
    ImGui::TextUnformatted(relinking?"Choose a licensed PCM WAV to replace the linked sample."
                                    :"Choose a licensed mono or stereo PCM WAV from this mod.");
    ImGui::InputText("WAV file",s.samplePath,sizeof s.samplePath);
    ImGui::InputText("License",s.sampleLicense,sizeof s.sampleLicense);
    ImGui::InputText("Origin",s.sampleOrigin,sizeof s.sampleOrigin);
    if (ImGui::Button(relinking?"Relink":"Import")) { soundStudioImportSample(); ImGui::CloseCurrentPopup(); }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopupModal("Procedural sound file",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted(s.savePath?"Save an editable .rbsound document":"Open an editable .rbsound document");
    ImGui::SetNextItemWidth(520*uiScale());
    ImGui::InputText("File",s.filename,sizeof s.filename);
    if (ImGui::Button(s.savePath?"Save":"Open")) {
      auto path=std::filesystem::u8path(s.filename);
      if (s.savePath) {
        if (soundStudioSave(path)) ImGui::CloseCurrentPopup();
      } else {
        soundStudioOpen(path);
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
      s.afterSave=SoundStudioState::AfterSave::None;
      ImGui::CloseCurrentPopup();
    }
    if (!s.message.empty()) ImGui::TextWrapped("%s",s.message.c_str());
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopupModal("Replace procedural sound",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("The current sound has unsaved changes.");
    if (ImGui::Button("Save and open")) {
      s.afterSave=SoundStudioState::AfterSave::Replace;
      if (s.path.empty()) { soundStudioPathDialog(true); ImGui::CloseCurrentPopup(); }
      else if (soundStudioSave(s.path)) ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard and open")) {
      s.afterSave=SoundStudioState::AfterSave::None;
      ImGui::CloseCurrentPopup();
      soundStudioFinishReplace();
    }
    soundStudioTestItem("replace-discard");
    ImGui::SameLine();
    if (ImGui::Button("Keep editing")) {
      s.afterSave=SoundStudioState::AfterSave::None;
      ImGui::CloseCurrentPopup();
    }
    if (!s.message.empty()) ImGui::TextWrapped("%s",s.message.c_str());
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopupModal("Close procedural sound",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted("Save the sound before closing or discard its changes.");
    if (ImGui::Button("Save and close")) {
      s.afterSave=SoundStudioState::AfterSave::Close;
      if (s.path.empty()) { soundStudioPathDialog(true); ImGui::CloseCurrentPopup(); }
      else if (soundStudioSave(s.path)) ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard")) {
      s.afterSave=SoundStudioState::AfterSave::None;
      soundStudioLoad({});
      ImGui::CloseCurrentPopup();
      soundStudioMode=false;
      soundRequest("close");
    }
    ImGui::SameLine();
    if (ImGui::Button("Keep editing")) {
      s.afterSave=SoundStudioState::AfterSave::None;
      ImGui::CloseCurrentPopup();
    }
    if (!s.message.empty()) ImGui::TextWrapped("%s",s.message.c_str());
    ImGui::EndPopup();
  }
}
static void soundStudioDrawPreview() {
  auto& s=soundStudio;
  auto& preview=s.preview;
  if (preview.rendered.pcm) {
    const auto frames=preview.rendered.pcm->size()/2;
    const auto& peaks=preview.rendered.peaks;
    const size_t columns=peaks.size(), visible=std::max(size_t(1),columns/size_t(s.waveformZoom));
    if (!s.playing && !s.loopHandle && !s.fileJob.valid()) {
      ImGui::SetNextItemWidth(-1);
      ImGui::SliderInt("##Waveform zoom",&s.waveformZoom,1,8,"Waveform zoom: %dx");
      soundStudioTestItem("waveform-zoom");
    }
    const auto cursorBin=std::min(columns-1,s.cursor*columns/frames);
    const auto first=std::min(columns-visible,cursorBin-std::min(cursorBin,visible/2));
    const auto start=double(first)*frames/columns;
    const auto viewFrames=double(visible)*frames/columns;
    ImGui::PlotHistogram("##Waveform",peaks.data()+first,int(visible),0,
                         "Waveform",0.f,1.f,{-1,88*uiScale()});
    const bool clicked=ImGui::IsItemClicked();
    const auto chartMin=ImGui::GetItemRectMin(), chartMax=ImGui::GetItemRectMax();
    const auto xAt=[&](size_t frame) {return chartMin.x+(chartMax.x-chartMin.x)*float((frame-start)/viewFrames);};
    auto* chart=ImGui::GetWindowDrawList();
    const bool current=s.previewRevision==s.revision;
    const auto loop=current || s.loopHandle?s.doc.loop:preview.rendered.loop;
    const auto mouse=ImGui::GetIO().MousePos;
    const auto seek=std::min(frames-1,size_t(start+viewFrames*
      rbStudio::bounded((mouse.x-chartMin.x)/std::max(1.f,chartMax.x-chartMin.x))));
    if (loop.end) {
      const auto color=ImGui::GetColorU32(ImGuiCol_PlotLinesHovered);
      for (auto edge:{loop.start,loop.end}) {
        const auto x=xAt(size_t(edge)), grip=6*uiScale();
        if (x<chartMin.x-.5f || x>chartMax.x+.5f) continue;
        chart->AddLine({x,chartMin.y},{x,chartMax.y},color);
        chart->AddTriangleFilled({x-grip,chartMin.y},{x+grip,chartMin.y},{x,chartMin.y+grip*1.4f},color);
        if (soundStudioTestActive && current && ImGui::IsItemVisible())
          soundStudioTestItems[edge==loop.start?"loop-start":"loop-end"]={
            std::clamp(x,chartMin.x+2,chartMax.x-2),(chartMin.y+chartMax.y)/2};
        if (current && std::abs(mouse.x-x)<=grip && ImGui::IsItemHovered())
          ImGui::SetTooltip(edge==loop.start?"Drag loop start":"Drag loop end");
      }
      if (clicked && current && !s.fileJob.valid() && !preview.audition) {
        const auto a=std::abs(mouse.x-xAt(size_t(loop.start))), b=std::abs(mouse.x-xAt(size_t(loop.end)));
        if (std::min(a,b)<=6*uiScale()) { soundStudioStop(); s.loopHandle=a<=b?1:2; }
      }
    }
    if (s.loopHandle && ImGui::IsMouseDown(0) && !s.fileJob.valid()) {
      auto& points=s.doc.loop;
      const int frame=int(seek)+(s.loopHandle==2 && mouse.x>=chartMax.x?1:0);
      auto& boundary=s.loopHandle==1?points.start:points.end;
      const int value=s.loopHandle==1?std::clamp(frame,0,points.end-2):
                                     std::clamp(frame,points.start+2,s.doc.frames);
      if (value!=boundary) {
        boundary=value;
        points.crossfade=std::min(points.crossfade,(points.end-points.start-1)/2);
        soundStudioChanged();
      }
    }
    if (clicked && current && !s.loopHandle) {
      const bool resume=s.playing;
      soundStudioStop();
      s.cursor=seek;
      if (resume) { s.playing=true; s.queueClock=soundStudioPlaybackTime(); }
    }
    const auto position=xAt(std::min(s.cursor,frames));
    if (position>=chartMin.x && position<=chartMax.x)
      chart->AddLine({position,chartMin.y},{position,chartMax.y},ImGui::GetColorU32(ImGuiCol_Text),1);
    ImGui::TextDisabled("%.2f s / %.2f s",double(s.cursor)/preview.rendered.rate,
      double(frames)/preview.rendered.rate);
    auto from=ImGui::GetCursorScreenPos();
    auto width=ImGui::GetContentRegionAvail().x;
    float height=76*uiScale();
    auto* draw=ImGui::GetWindowDrawList();
    for (int x=0;x<64;++x) for (int y=0;y<48;++y) {
      float value=preview.spectrum[x*48+y];
      auto colour=ImGui::ColorConvertFloat4ToU32({.045f+.91f*value,.075f+.61f*value,.14f+.28f*value,1});
      draw->AddRectFilled({from.x+width*x/64,from.y+height*(47-y)/48},
                          {from.x+width*(x+1)/64,from.y+height*(48-y)/48},colour);
    }
    ImGui::Dummy({width,height});
    auto& m=preview.rendered.metrics;
    ImGui::TextDisabled("Peak %.1f dBFS  RMS %.1f dBFS",20*std::log10(std::max(1e-6,m.peak)),
      20*std::log10(std::max(1e-6,m.rms)));
  } else ImGui::TextDisabled("Render a preview to see the waveform and spectrum.");
  ImGui::BeginDisabled(!soundAPI);
  if (ImGui::Button(s.playing || s.playWhenReady?"Stop":"Play")) soundStudioTogglePlayback();
  soundStudioTestItem("play");
  ImGui::SameLine(); ImGui::Checkbox("Loop",&s.loop);
  ImGui::SetNextItemWidth(-1);
  ImGui::SliderFloat("##preview-volume",&s.previewGain,0,1,"Preview volume %.2f");
  ImGui::EndDisabled();
  if (s.focused && !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
      !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel) &&
      ImGui::IsKeyPressed(ImGuiKey_Space,false))
    soundStudioTogglePlayback();
}
#include "ftebroom_sound_studio_graph_ui.h"
static void soundStudioSetDuration(rbStudio::Document& d,int frames) {
  frames=std::clamp(frames,d.loop.end?2:1,d.rate*(d.loop.end?120:30));
  const auto scale=[&](int n){ return int(std::llround(double(n)*frames/d.frames)); };
  for (auto& layer:d.layers) {
    layer.start=std::min(frames-1,scale(layer.start));
    layer.frames=std::clamp(scale(layer.frames),1,frames-layer.start);
  }
  if (d.loop.end) {
    d.loop.end=std::clamp(scale(d.loop.end),2,frames);
    d.loop.start=std::min(d.loop.end-2,scale(d.loop.start));
    d.loop.crossfade=std::min({scale(d.loop.crossfade),d.rate/20,(d.loop.end-d.loop.start-1)/2});
  }
  d.frames=frames;
  soundStudioChanged();
}
static void soundStudioLayerTimeline() {
  auto& s=soundStudio;
  auto& d=s.doc;
  const bool open=ImGui::TreeNode("Layer timeline");
  soundStudioTestItem("layer-timeline");
  if (!open) return;
  ImGui::TextDisabled("Drag a layer to move it in time.");
  for (auto& layer:d.layers) {
    ImGui::PushID(layer.id.c_str());
    const float width=std::max(1.f,ImGui::GetContentRegionAvail().x);
    const float height=ImGui::GetFrameHeight();
    ImGui::InvisibleButton("Layer position",{width,height});
    const auto origin=ImGui::GetItemRectMin(), end=ImGui::GetItemRectMax();
    const auto xAt=[&](int frame){ return origin.x+width*float(frame)/d.frames; };
    float first=xAt(layer.start), last=std::min(end.x,std::max(first+2,xAt(layer.start+layer.frames)));
    const float mouse=ImGui::GetIO().MousePos.x;
    if (ImGui::IsItemActivated() && mouse>=first && mouse<=last && layer.frames<d.frames) {
      soundStudioCommitEdit();
      s.layerDrag=layer.id; s.dragStartFrame=layer.start; s.dragStartX=mouse; s.dragWasDirty=s.dirty;
    }
    if (s.layerDrag==layer.id && ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) {
      const double delta=std::clamp(double(mouse-s.dragStartX)/width,-1.,1.)*d.frames;
      const int start=std::clamp(s.dragStartFrame+int(std::llround(delta)),0,d.frames-layer.frames);
      if (start!=layer.start) {
        layer.start=start;
        soundStudioChanged();
        first=xAt(start); last=std::min(end.x,std::max(first+2,xAt(start+layer.frames)));
      }
    }
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s, %.3f–%.3f s",layer.name.c_str(),double(layer.start)/d.rate,
        double(layer.start+layer.frames)/d.rate);
    if (soundStudioTestActive && ImGui::IsItemVisible())
      soundStudioTestItems["layer-bar/"+layer.id]={(first+last)*.5f,(origin.y+end.y)*.5f};
    auto* draw=ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin,end,ImGui::GetColorU32(ImGuiCol_FrameBg),3);
    draw->AddRectFilled({first,origin.y},{last,end.y},ImGui::GetColorU32(
      s.layerDrag==layer.id?ImGuiCol_HeaderActive:ImGuiCol_Header),3);
    draw->PushClipRect(origin,end,true);
    draw->AddText({origin.x+ImGui::GetStyle().FramePadding.x,origin.y+ImGui::GetStyle().FramePadding.y},
      ImGui::GetColorU32(ImGuiCol_Text),layer.name.c_str());
    draw->PopClipRect();
    ImGui::PopID();
  }
  ImGui::TreePop();
}
static void soundStudioDrawParameters() {
  auto& s=soundStudio;
  auto& d=s.doc;
  ImGui::TextUnformatted(d.name.c_str());
  ImGui::TextDisabled("%.3f seconds  /  %d Hz",double(d.frames)/d.rate,d.rate);
  char seed[24]{};
  std::snprintf(seed,sizeof seed,"%llu",static_cast<unsigned long long>(d.seed));
  ImGui::SetNextItemWidth(-1);
  if (ImGui::InputTextWithHint("##Seed","Seed",seed,sizeof seed,
        ImGuiInputTextFlags_CharsDecimal|ImGuiInputTextFlags_EnterReturnsTrue)) {
    try { d.seed=rbStudio::seedNumber(seed); soundStudioChanged(); }
    catch (const std::exception& e) { s.message=e.what(); }
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Deterministic seed. Press Enter to apply.");
  if (ImGui::TreeNode("Time and variation locks")) {
    int frames=d.frames;
    if (ImGui::SliderInt("Duration",&frames,d.loop.end?2:1,d.rate*(d.loop.end?120:30),
                         "%d frames",ImGuiSliderFlags_AlwaysClamp))
      soundStudioSetDuration(d,frames);
    bool looping=d.loop.end!=0;
    ImGui::BeginDisabled(d.frames<2 || d.frames>d.rate*30);
    if (ImGui::Checkbox("Author loop",&looping)) {
      d.loop=looping?rbStudio::Loop{0,d.frames,std::min(d.rate*15/1000,(d.frames-1)/2)}:rbStudio::Loop{};
      soundStudioChanged();
    }
    ImGui::EndDisabled();
    if (d.loop.end) {
      bool edited=ImGui::SliderInt("Loop start",&d.loop.start,0,d.loop.end-2,"%d",ImGuiSliderFlags_AlwaysClamp);
      edited|=ImGui::SliderInt("Loop end",&d.loop.end,d.loop.start+2,d.frames,"%d",ImGuiSliderFlags_AlwaysClamp);
      edited|=ImGui::SliderInt("Crossfade",&d.loop.crossfade,0,
        std::min(d.rate/20,(d.loop.end-d.loop.start-1)/2),"%d frames",ImGuiSliderFlags_AlwaysClamp);
      if (edited) {
        d.loop.crossfade=std::min(d.loop.crossfade,(d.loop.end-d.loop.start-1)/2);
        soundStudioChanged();
      }
    }
    for (const auto& binding:{std::pair{"seed","Lock seed"},std::pair{"pitch","Lock pitch"},std::pair{"duration","Lock duration"}}) {
      bool locked=d.locks.count(binding.first)!=0;
      if (ImGui::Checkbox(binding.second,&locked)) {
        if (locked) d.locks.insert(binding.first);
        else d.locks.erase(binding.first);
        soundStudioChanged();
      }
    }
    ImGui::TreePop();
  }
  soundStudioLayerTimeline();
  for (auto& macro:d.macros) {
    ImGui::PushID(macro.id.c_str());
    float value=float(macro.value);
    bool locked=d.locks.count(macro.id)!=0;
    ImGui::SetNextItemWidth(std::max(70.f,ImGui::GetContentRegionAvail().x-105*uiScale()));
    if (ImGui::SliderFloat(macro.label.c_str(),&value,0,1)) { macro.value=value; soundStudioChanged(); }
    if (soundStudioTestActive) soundStudioTestItem(("macro/"+macro.id).c_str());
    if (ImGui::Checkbox("Lock in variations",&locked)) {
      if (locked) d.locks.insert(macro.id); else d.locks.erase(macro.id);
      soundStudioChanged();
    }
    ImGui::PopID();
  }
  std::string removeLayer;
  if (ImGui::CollapsingHeader("Layers")) for (auto& layer:d.layers) {
    ImGui::PushID(layer.id.c_str());
    if (ImGui::TreeNode(layer.name.c_str())) {
      bool changed=ImGui::Checkbox("Mute",&layer.mute);
      ImGui::SameLine(); changed|=ImGui::Checkbox("Solo",&layer.solo);
      float gain=float(layer.gain), pan=float(layer.pan);
      if (ImGui::SliderFloat("Gain",&gain,0,2)) { layer.gain=gain; changed=true; }
      if (ImGui::SliderFloat("Pan",&pan,-1,1)) { layer.pan=pan; changed=true; }
      const double rate=d.rate;
      double start=layer.start/rate, length=layer.frames/rate;
      if (soundStudioParameterSlider("Start (s)",start,0,(d.frames-layer.frames)/rate)) {
        layer.start=int(std::llround(start*rate)); changed=true;
      }
      if (soundStudioParameterSlider("Length (s)",length,1/rate,(d.frames-layer.start)/rate)) {
        layer.frames=int(std::llround(length*rate)); changed=true;
      }
      if (ImGui::BeginCombo("Layer output",layer.output.c_str())) {
        for (const auto& node:d.nodes)
          if (node.type!=rbStudio::NodeType::Lfo && ImGui::Selectable(node.id.c_str(),node.id==layer.output)) {
            layer.output=node.id; changed=true;
          }
        ImGui::EndCombo();
      }
      if (changed) soundStudioChanged();
      if (d.layers.size()>1 && ImGui::SmallButton("Remove layer")) removeLayer=layer.id;
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  if (!removeLayer.empty()) {
    d.layers.erase(std::remove_if(d.layers.begin(),d.layers.end(),[&](const auto& layer) {
      return layer.id==removeLayer;
    }),d.layers.end());
    soundStudioChanged();
  }
  if (ImGui::CollapsingHeader("Graph")) soundStudioGraph();
  if (ImGui::CollapsingHeader("Spatial audition")) {
    int id=-1;
    float position[3];
    const bool emitter=soundStudioSelectedEmitter(id,position);
    ImGui::BeginDisabled(!emitter && !s.followEmitter);
    if (ImGui::Checkbox("Follow selected emitter in the viewport",&s.followEmitter) && s.followEmitter) {
      s.emitterId=id;
      s.emitterMap=organizationMapEpoch;
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(s.followEmitter);
    ImGui::Checkbox("Set preview position manually",&s.spatialPreview);
    ImGui::BeginDisabled(!s.spatialPreview);
    ImGui::SliderFloat("Azimuth",&s.monitorAzimuth,-180,180,"%.0f deg");
    ImGui::SliderFloat("Distance",&s.monitorDistance,0,2048,"%.0f units");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
  }
  ImGui::BeginDisabled(s.path.empty() || s.job.valid());
  if (ImGui::Button("Import sample…")) { s.relinkSampleId.clear(); s.promptSample=true; }
  if (!s.doc.dependencies.empty()) {
    ImGui::SameLine();
    if (ImGui::Button("Relink sample…")) ImGui::OpenPopup("Choose a linked sample");
    if (ImGui::BeginPopup("Choose a linked sample")) {
      for (const auto& dep:s.doc.dependencies) {
        ImGui::PushID(dep.id.c_str());
        if (ImGui::Selectable(dep.uri.c_str())) {
          s.relinkSampleId=dep.id;
          s.samplePath[0]=s.sampleLicense[0]=s.sampleOrigin[0]='\0';
          s.promptSample=true;
        }
        ImGui::PopID();
      }
      ImGui::EndPopup();
    }
  }
  ImGui::EndDisabled();
  if (s.path.empty()) ImGui::TextDisabled("Save the sound to add local WAV samples.");
}
static void soundStudioDrawVariants() {
  auto& s=soundStudio;
  ImGui::SetNextItemWidth(-1);
  ImGui::SliderInt("##count",&s.variationCount,1,64,"%d candidates");
  ImGui::SetNextItemWidth(-1);
  ImGui::SliderFloat("##intensity",&s.intensity,0.f,1.f,"Intensity %.2f");
  ImGui::BeginDisabled(s.job.valid()||s.intensity==0.f);
  if (ImGui::Button("Generate variations")) soundStudioStart(true);
  soundStudioTestItem("generate");
  ImGui::SameLine();
  if (ImGui::Button("Mutate")) {
    const auto count=s.variationCount;
    s.variationCount=1;
    soundStudioStart(true);
    s.variationCount=count;
  }
  ImGui::EndDisabled();
  ImGui::BeginDisabled(s.job.valid());
  for (size_t i=0;i<s.pins.size();++i) {
    auto& pin=s.pins[i];
    ImGui::PushID(int(i));
    if (ImGui::Button(i?"Pin B":"Pin A")) {
      const auto& selected=s.variant>=0?s.variants[size_t(s.variant)]:s.doc;
      pin={selected,s.path,s.previewGain};
    }
    soundStudioTestItem(i?"pin-b":"pin-a");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Keep the selected variation or current sound for comparison.");
    ImGui::SameLine();
    ImGui::BeginDisabled(pin.doc.id.empty());
    if (ImGui::Button(i?"Play B":"Play A")) soundStudioStart(false,false,false,&pin);
    ImGui::EndDisabled();
    ImGui::PopID();
  }
  ImGui::Checkbox("Match audition levels",&s.matchAuditionLevel);
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Adjust monitor levels for A/B comparison. Export levels stay as saved.");
  for (int i=0;i<int(s.variants.size());++i) {
    ImGui::PushID(i);
    if (ImGui::Selectable(s.variants[size_t(i)].name.c_str(),s.variant==i))
      s.variant=i;
    if (ImGui::IsItemHovered() && size_t(i)<s.variationMetrics.size()) {
      const auto& m=s.variationMetrics[size_t(i)];
      ImGui::SetTooltip("Seed %llu\nRMS %.1f dBFS  Peak %.1f dBFS",
        static_cast<unsigned long long>(s.variants[size_t(i)].seed),
        20*std::log10(std::max(1e-6,m.rms)),20*std::log10(std::max(1e-6,m.peak)));
    }
    ImGui::PopID();
  }
  if (s.variant>=0 && ImGui::Button("Audition selected")) {
    const StudioPin candidate{s.variants[size_t(s.variant)],s.path,s.previewGain};
    soundStudioStart(false,false,false,&candidate);
  }
  if (s.variant>=0 && ImGui::Button("Apply selected variation")) {
    auto selected=s.variants[size_t(s.variant)];
    soundStudioCommitEdit();
    soundStudioChanged(); s.doc=std::move(selected);
    soundStudioCommitEdit();
    if (s.autoPreview) soundStudioStart();
  }
  ImGui::EndDisabled();
}
static void soundStudioContextEmitter() {
  const auto& s=soundStudio;
  if (!contextPlacement.active || contextPlacement.epoch!=organizationMapEpoch ||
      contextPlacement.profile!=gameProfile || s.bakedRelative.empty() ||
      s.bakedMap!=organizationMapEpoch || s.bakedMod!=modFileRoot() ||
      s.doc.profile!=soundStudioProfile()) return;
  const auto& binding=rbStudio::gameBinding(s.doc.profile);
  if (binding.entity.empty() || !ImGui::MenuItem("Sound emitter here")) return;
  const auto value=rbStudio::bindingPath(binding,s.bakedRelative);
  std::ostringstream point;
  for (size_t axis=0;axis<3;++axis) {
    if (axis) point << ' ';
    point << contextPlacement.point[axis]+contextPlacement.normal[axis]*12;
  }
  command(("ftebroom_sound_emitter "+std::to_string(contextPlacement.epoch)+" "+
           std::to_string(contextPlacement.profile)+" "+organizationQuote(point.str())+" "+
           organizationQuote(value)+(s.doc.loop.end?" 1\n":" 0\n")).c_str());
}
static void soundStudioDrawBinding() {
  auto& s=soundStudio;
  if (s.bakedRelative.empty() || s.bakedMap!=organizationMapEpoch || s.bakedMod!=modFileRoot()) return;
  try {
    const auto& binding=rbStudio::gameBinding(s.doc.profile);
    const auto value=rbStudio::bindingPath(binding,s.bakedRelative);
    if (ImGui::Button("Copy sound path")) ImGui::SetClipboardText(value.c_str());
    if (ImGui::Button("Export animation cue…")) s.promptEvent=true;
    if (binding.entity.empty()) {
      ImGui::TextWrapped("%s",binding.explanation.data());
      return;
    }
    const bool profileMatches=s.doc.profile==soundStudioProfile();
    const bool hasSelection=entityProperties.size()==1 && entityProperties.begin()->first>0;
    bool correctClass=false;
    if (hasSelection) {
      const auto& fields=entityProperties.begin()->second;
      const auto it=fields.find("classname");
      correctClass=it!=fields.end() && it->second==binding.entity;
    }
    ImGui::BeginDisabled(!profileMatches || !correctClass);
    if (ImGui::Button("Assign to selected emitter")) {
      entityProperty("set",std::string(binding.key),value);
      s.message="Assigned "+value+". Test playback in the game.";
    }
    ImGui::EndDisabled();
    if (!profileMatches) ImGui::TextWrapped("Select the export profile for the current game.");
    else {
      if (!correctClass) ImGui::TextWrapped("%s",binding.explanation.data());
      ImGui::TextWrapped("To place a new emitter, right-click in the viewport and choose Create > Sound emitter here.");
    }
  } catch (const std::exception& e) {
    ImGui::TextWrapped("%s",e.what());
  }
}
static void soundStudioWaveforms(const std::vector<size_t>& visible) {
  auto& s=soundStudio;
  if (s.waveformJob.valid() || visible.empty() || s.job.valid() || s.fileJob.valid() || s.playing) return;
  const auto control=s.waveformControl=std::make_shared<rbStudio::Control>();
  s.waveformJob=std::async(std::launch::async,[visible,control] {
    std::vector<std::pair<size_t,StudioWaveform>> ready;
    for (const auto index:visible) {
      if (control->cancelled) break;
      StudioWaveform waveform{};
      try {
        const auto peaks=rbStudio::render(rbStudio::compile(
          rbStudio::instantiate(rbStudio::presets()[index])),control.get()).peaks;
        const auto peak=*std::max_element(peaks.begin(),peaks.end());
        if (peak>0) for (size_t i=0;i<peaks.size();++i) {
          auto& bucket=waveform[i*waveform.size()/peaks.size()];
          bucket=std::max(bucket,peaks[i]/peak);
        }
      } catch (const std::exception&) {
        if (control->cancelled) break;
      }
      ready.emplace_back(index,waveform);
    }
    return ready;
  });
}
static void soundStudioLibrary() {
  auto& s=soundStudio;
  ImGui::SetNextItemWidth(-1);
  ImGui::InputTextWithHint("##Search sounds","Search factory presets",s.search,sizeof s.search);
  const char* views[]={"Factory","Favourites","Recent","User"};
  const float width=ImGui::GetContentRegionAvail().x;
  const bool horizontal=width>=290*uiScale();
  ImGui::SetNextItemWidth(horizontal?width*.44f:-1);
  if (ImGui::Combo("##Library view",&s.libraryMode,views,4) && s.libraryMode==3)
    s.scanLibrary=true;
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Library view");
  if (horizontal) ImGui::SameLine();
  ImGui::SetNextItemWidth(-1);
  if (ImGui::BeginCombo("##Families",s.category<0?"All families":rbStudio::families[s.category])) {
    if (ImGui::Selectable("All families",s.category<0)) s.category=-1;
    for (int i=0;i<10;++i)
      if (ImGui::Selectable(rbStudio::families[i],s.category==i)) s.category=i;
    ImGui::EndCombo();
  }
  const auto query=entityLower(s.search);
  ImGui::BeginChild("Factory library");
  if (s.libraryMode==3) {
    if (ImGui::Button("Refresh saved sounds")) s.scanLibrary=true;
    for (const auto& path:s.userFiles) {
      const auto name=path.filename().u8string();
      if ((query.empty() || entityLower(name).find(query)!=std::string::npos) &&
          ImGui::Selectable(name.c_str(),path==s.path))
        soundStudioOpen(path);
    }
    ImGui::EndChild();
    return;
  }
  int i=0;
  std::vector<size_t> thumbnails;
  for (const auto& preset:rbStudio::presets()) {
    const auto fav=std::find(s.favourites.begin(),s.favourites.end(),preset.id);
    const bool match=(s.libraryMode!=1 || fav!=s.favourites.end()) &&
      (s.libraryMode!=2 || std::find(s.recentPresets.begin(),s.recentPresets.end(),preset.id)!=s.recentPresets.end()) &&
      (s.category<0 || size_t(s.category)==rbStudio::familyIndex(preset)) &&
      (query.empty() || entityLower(preset.name).find(query)!=std::string::npos ||
       entityLower(rbStudio::families[rbStudio::familyIndex(preset)]).find(query)!=std::string::npos);
    if (match) {
      ImGui::PushID(i);
      const float rowWidth=ImGui::GetContentRegionAvail().x;
      const auto label=ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##preset",preset.id==s.doc.preset,0,{0,ImGui::GetTextLineHeight()}))
        soundStudioSelectPreset(i);
      soundStudioTestItem(preset.id.c_str());
      if (ImGui::IsItemVisible()) {
        const auto from=ImGui::GetItemRectMin(), to=ImGui::GetItemRectMax();
        const float chartWidth=std::clamp(rowWidth*.27f,22*uiScale(),74*uiScale());
        const float textEnd=std::max(label.x,to.x-chartWidth-8*uiScale());
        auto* draw=ImGui::GetWindowDrawList();
        draw->PushClipRect(label,{textEnd,to.y},true);
        draw->AddText(label,ImGui::GetColorU32(ImGuiCol_Text),
          preset.name.data(),preset.name.data()+preset.name.size());
        draw->PopClipRect();
        const auto found=s.waveforms.find(size_t(i));
        if (found==s.waveforms.end()) {
          if (thumbnails.size()<8) thumbnails.push_back(size_t(i));
        } else {
          if (soundStudioTestActive) soundStudioTestItem(("waveform/"+std::string(preset.id)).c_str());
          const float mid=(from.y+to.y)*.5f, step=chartWidth/found->second.size();
          for (size_t bin=0;bin<found->second.size();++bin) {
            const float x=textEnd+3*uiScale()+float(bin)*step;
            const float h=found->second[bin]*(to.y-from.y)*.42f;
            if (h>.25f) draw->AddLine({x,mid-h},{x,mid+h},ImGui::GetColorU32(ImGuiCol_PlotLines));
          }
        }
      }
    }
    if (match && ImGui::IsItemHovered())
      ImGui::SetTooltip("%s\n%s / %s",preset.name.c_str(),
        rbStudio::families[rbStudio::familyIndex(preset)],preset.recipe->loop?"Loop":"One-shot");
    if (match && ImGui::BeginPopupContextItem()) {
      if (fav!=s.favourites.end() && ImGui::MenuItem("Remove favourite")) {
        s.favourites.erase(fav);
        soundStudioLibraryPreference("ftebroom_sound_studio_favourites",s.favourites);
      } else if (fav==s.favourites.end() && s.favourites.size()<64 && ImGui::MenuItem("Add favourite")) {
        s.favourites.push_back(preset.id);
        soundStudioLibraryPreference("ftebroom_sound_studio_favourites",s.favourites);
      }
      ImGui::EndPopup();
    }
    if (match) ImGui::PopID();
    ++i;
  }
  ImGui::EndChild();
  soundStudioWaveforms(thumbnails);
}
static void soundStudioControls() {
  auto& s=soundStudio;
  ImGui::BeginChild("Sound controls");
  soundStudioDrawPreview();
  ImGui::Checkbox("Auto-render preview",&s.autoPreview);
  if (s.preview.rendered.pcm && s.previewRevision!=s.revision)
    ImGui::TextDisabled("Preview predates the current edits.");
  ImGui::Separator();
  soundStudioDrawParameters();
  ImGui::EndChild();
}
static void soundStudioExport() {
  auto& s=soundStudio;
  ImGui::BeginChild("Bake and compare");
  ImGui::TextUnformatted("Export profile");
  ImGui::SetNextItemWidth(-1);
  if (ImGui::BeginCombo("##Profile",s.doc.profile.c_str())) {
    for (auto& profile:rbStudio::profiles) if (ImGui::Selectable(profile.label.data(),s.doc.profile==profile.id)) {
      s.doc.profile=profile.id; soundStudioChanged();
    }
    ImGui::EndCombo();
  }
  try {
    const auto& profile=rbStudio::profile(s.doc.profile);
    ImGui::TextDisabled("%d Hz / %s / %d-bit PCM",profile.rate,profile.channels==1?"mono":"stereo",profile.bits);
    if (s.doc.loop.end && profile.loop==rbStudio::LoopMode::None)
      ImGui::TextWrapped("This profile bakes a one-shot WAV.");
    if (s.doc.loop.end && profile.loop==rbStudio::LoopMode::WholeFile)
      ImGui::TextWrapped("This profile bakes the loop region as the whole WAV.");
  } catch (const rbStudio::Error& e) { ImGui::TextWrapped("%s",e.what()); }
  ImGui::BeginDisabled(s.job.valid());
  if (ImGui::Button("Bake WAV into mod")) soundStudioStart(false,true);
  soundStudioTestItem("bake");
  if (ImGui::Button("Send to Timeline")) soundStudioStart(false,false,true);
  soundStudioTestItem("timeline-send");
  auto* selected=soundSelected();
  auto* previous=selected?soundState.project.source(selected->source):nullptr;
  const bool generated=previous && soundState.selected.size()==1 &&
    std::filesystem::u8path(previous->uri).generic_u8string().find("/sound/rb/")!=std::string::npos;
  if (generated) {
    if (ImGui::Button("Update selected Timeline clip"))
      soundStudioStart(false,false,true,nullptr,selected->id);
    soundStudioTestItem("timeline-update");
  }
  ImGui::EndDisabled();
  soundStudioDrawBinding();
  ImGui::Separator();
  soundStudioDrawVariants();
  ImGui::EndChild();
}
static void soundStudioPanel() {
  auto& s=soundStudio;
  s.focused=soundState.focused;
  if (s.doc.id.empty()) soundStudioOpen();
  const bool fileBusy=s.fileJob.valid();
  ImGui::BeginDisabled(fileBusy);
  if (ImGui::Button("Open sound…")) ImGui::OpenPopup("Open procedural source");
  if (ImGui::BeginPopup("Open procedural source")) {
    if (ImGui::MenuItem("New sound")) {
      s.pendingPreset=-2; s.pendingPath.clear(); s.pendingRecovery=false;
      if (s.dirty) s.promptReplace=true;
      else soundStudioFinishReplace();
    }
    if (ImGui::MenuItem("Open .rbsound…")) soundStudioPathDialog(false);
    if (ImGui::MenuItem("Recover autosave…")) {
      s.pendingRecovery=true;
      if (s.dirty) s.promptReplace=true;
      else soundStudioFinishReplace();
    }
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button("Save sound")) {
    if (s.path.empty()) soundStudioPathDialog(true); else soundStudioSave(s.path);
  }
  ImGui::SameLine();
  if (ImGui::Button("Save as…")) soundStudioPathDialog(true);
  ImGui::SameLine();
  if (ImGui::Button("Render preview")) soundStudioStart();
  soundStudioTestItem("render");
  ImGui::SameLine();
  ImGui::BeginDisabled(s.undo.empty());
  if (ImGui::Button("Undo")) soundStudioHistory(false);
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(s.redo.empty());
  if (ImGui::Button("Redo")) soundStudioHistory(true);
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::TextDisabled("%s%s",s.doc.name.c_str(),s.dirty?" *":"");
  if (s.job.valid()) {
    ImGui::ProgressBar(s.control?s.control->progress.load()*.01f:0.f,
      {ImGui::GetContentRegionAvail().x-92*uiScale(),0});
    ImGui::SameLine();
    if (ImGui::Button("Cancel job") && s.control) {
      s.control->cancelled=true;
      s.playWhenReady=false;
    }
  }
  const float statusHeight=s.message.empty()?0:
    std::min(2*ImGui::GetTextLineHeightWithSpacing(),ImGui::GetContentRegionAvail().y*.22f);
  if (ImGui::GetContentRegionAvail().x<790*uiScale()) {
    ImGui::BeginChild("Compact Studio",{0,-statusHeight});
    if (ImGui::BeginTabBar("Studio panels")) {
      const bool library=ImGui::BeginTabItem("Library");
      soundStudioTestItem("library-tab");
      if (library) { soundStudioLibrary(); ImGui::EndTabItem(); }
      const bool sound=ImGui::BeginTabItem("Sound");
      soundStudioTestItem("sound-tab");
      if (sound) { soundStudioControls(); ImGui::EndTabItem(); }
      const bool output=ImGui::BeginTabItem("Export and variations");
      soundStudioTestItem("export-tab");
      if (output) { soundStudioExport(); ImGui::EndTabItem(); }
      ImGui::EndTabBar();
    }
    ImGui::EndChild();
  } else if (ImGui::BeginTable("Procedural Sound Studio",3,
         ImGuiTableFlags_Resizable|ImGuiTableFlags_BordersInnerV|ImGuiTableFlags_SizingStretchProp|
         ImGuiTableFlags_ScrollY,{0,-statusHeight})) {
    ImGui::TableSetupColumn("Factory presets",ImGuiTableColumnFlags_WidthStretch,25);
    ImGui::TableSetupColumn("Preview and sound",ImGuiTableColumnFlags_WidthStretch,45);
    ImGui::TableSetupColumn("Variations and export",ImGuiTableColumnFlags_WidthStretch,30);
    ImGui::TableHeadersRow();
    ImGui::TableNextColumn();
    soundStudioLibrary();
    ImGui::TableNextColumn();
    soundStudioControls();
    ImGui::TableNextColumn();
    soundStudioExport();
    ImGui::EndTable();
  }
  if (!s.message.empty()) {
    ImGui::BeginChild("Studio status",{0,0});
    ImGui::TextWrapped("%s",s.message.c_str());
    ImGui::EndChild();
  }
  soundStudioDialogs();
  ImGui::EndDisabled();
  const bool shortcuts=!fileBusy && s.focused && !ImGui::GetIO().WantTextInput &&
    !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
  if (shortcuts && ctrlHeld && ImGui::IsKeyPressed(ImGuiKey_S,false)) {
    if (s.path.empty()) soundStudioPathDialog(true); else soundStudioSave(s.path);
  }
  if (shortcuts && ctrlHeld && ImGui::IsKeyPressed(ImGuiKey_Z,false))
    soundStudioHistory(shiftHeld);
  if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {
    if (s.editPending || s.loopHandle || !s.layerDrag.empty()) {
      const bool dirty=!s.layerDrag.empty()?s.dragWasDirty:s.dirty;
      s.doc=s.committed; soundStudioChanged(); s.editPending=false; s.loopHandle=0; s.layerDrag.clear();
      s.dirty=dirty;
    }
    else {
      soundStudioStop();
      s.playWhenReady=false;
    }
  }
  if (!s.loopHandle && s.layerDrag.empty() && !ImGui::IsAnyItemActive()) soundStudioCommitEdit();
}
static void soundStudioTick() {
  auto& s=soundStudio;
  soundStudioPoll();
  if (s.waveformJob.valid() && s.waveformJob.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
    for (auto& [index,waveform]:s.waveformJob.get()) s.waveforms.emplace(index,waveform);
    s.waveformControl.reset();
  }
  if ((s.loopHandle || !s.layerDrag.empty()) && !ImGui::IsMouseDown(0)) {
    s.loopHandle=0; s.layerDrag.clear(); soundStudioCommitEdit();
  }
  if (!soundStudioMode) {
    if (s.waveformControl) s.waveformControl->cancelled=true;
    soundStudioStop(); s.focused=false; s.playWhenReady=false; s.followEmitter=false; return;
  }
  if (s.readOnlySource) return;
  soundStudioPlayback();
  if (s.scanLibrary && !s.job.valid()) soundStudioScanLibrary();
  auto now=ImGui::GetTime();
  if (s.autoPreview && !s.job.valid() && s.previewRevision!=s.revision && now>=s.lastEdit+.125 &&
      !s.doc.id.empty() && s.requestedPreviewRevision!=s.revision) {
    s.requestedPreviewRevision=s.revision;
    soundStudioStart();
  }
  if (!s.dirty || s.job.valid() || s.fileJob.valid() || ImGui::IsAnyItemActive() ||
      now<s.lastEdit+30 || now<s.lastRecovery+30) return;
  s.lastRecovery=now;
  try {
    const auto path=documentPath("data/procedural-sound-recovery.json");
    const auto document=s.doc;
    const auto source=s.path.u8string();
    const auto hash=s.savedHash;
    s.fileJob=std::async(std::launch::async,[path,document,source,hash] {
      rbStudio::compile(document,{},true);
      const rbStudio::Json recovery={{"kind","reyondbroom-sound-recovery"},{"version",1},
        {"file",source},{"fileSha256",hash},{"document",rbStudio::writeDocument(document)}};
      rbStudio::writeAtomic(path,recovery.dump(2)+"\n");
      StudioFileWork work; work.autosaved=true; return work;
    });
  } catch (const std::exception& e) { s.message=std::string("Recovery save failed: ")+e.what(); }
}
