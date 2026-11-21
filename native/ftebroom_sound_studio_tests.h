// SPDX-License-Identifier: GPL-2.0-or-later
if (std::string_view(mode).substr(0,4)=="rb22") {
  const auto folder=std::filesystem::u8path(root);
  if (folder.empty() || !std::filesystem::is_directory(folder)) return;
  const auto actual=ImGui::GetIO().DisplaySize;
  testW=actual.x; testH=actual.y;
  auto& s=soundStudio;
  static uint64_t savedSeed=0;
  auto click=[&](const char* key) {
    auto item=soundStudioTestItems.find(key);
    if (item==soundStudioTestItems.end()) return false;
    auto p=item->second;
    event(0,0,0,p.x,p.y,testW,testH);
    event(1,mouseKeys[0],0,p.x,p.y,testW,testH);
    event(0,0,0,p.x,p.y,testW,testH);
    event(2,mouseKeys[0],0,p.x,p.y,testW,testH);
    frame(); frame();
    return true;
  };
  const std::string_view action(mode);
  static rbAudio::Id originalSource=0;
  if (action=="rb22layout") {
    char factor[16]{}, theme[16]{};
    commands->Argv(2,factor,sizeof factor); commands->Argv(3,theme,sizeof theme);
    recentWindow=false; setupNeeded=false; firstSetupStep=-1;
    uiScaleChoice=std::clamp(int(std::strtol(factor,nullptr,10)),0,4);
    uiTheme=std::string_view(theme)=="light"?3:0; uiStyle();
    auto display=ImGui::GetIO().DisplaySize;
    testW=display.x; testH=display.y;
    soundStudioTestActive=true;
    soundStudioOpen(); frame(); frame();
    auto* window=ImGui::FindWindowByName("Sound editor");
    expect(window && window->Size.x<=display.x && window->Size.y<=display.y &&
      soundStudioTestItems.count("render") && soundStudioTestItems.count("bolt-driver"),
      "rb22_layout_controls_visible");
  } else if (action=="rb22open") {
    recentWindow=false; setupNeeded=false; firstSetupStep=-1;
    gameProfile=0; std::snprintf(baseq3,sizeof baseq3,"%s",root);
    soundStudioTestActive=true;
    modFilesOpen=false; modFilesVisible=false; modelViewerOpen=false;
    soundEditorOpen=true; soundState.requestFocus=true;
    soundState.project.name="Existing timeline";
    soundState.dirty=true;
    frame(); frame();
    expect(click("studio-tab") && soundStudioMode,"rb22_tab_opens_studio");
    expect(soundState.project.name=="Existing timeline" && soundState.dirty,"rb22_preserves_dirty_timeline");
    expect(click("bolt-driver") && s.doc.preset=="bolt-driver","rb22_factory_selection");
    expect(click("render"),"rb22_render_control");
  } else if (action=="rb22preview") {
    soundStudioPoll();
    expect(s.preview.rendered.pcm && s.preview.rendered.metrics.rms>0 && s.previewRevision==s.revision,
      "rb22_waveform_from_render");
    frame();
    expect(soundStudioTestItems.count("waveform/bolt-driver"),"rb22_factory_card_waveform");
    if (soundStudioTestItems.count("sound-tab")) click("sound-tab");
    expect(click("play") && s.playing,"rb22_native_play_control");
  } else if (action=="rb22edit") {
    auto before=s.doc.macros.front().value;
    expect(click("macro/weight") && before!=s.doc.macros.front().value,"rb22_macro_real_input");
    soundStudioCommitEdit();
    expect(s.dirty && !s.undo.empty(),"rb22_history_records_edit");
    if (soundStudioTestItems.count("export-tab")) click("export-tab");
    expect(click("generate"),"rb22_generate_control");
  } else if (action=="rb22save") {
    soundStudioPoll();
    expect(s.variants.size()==8,"rb22_eight_variations");
      expect(s.variationMetrics.size()==s.variants.size() &&
        std::all_of(s.variationMetrics.begin(),s.variationMetrics.end(),[](const auto& metric) {
          return std::isfinite(metric.rms) && metric.rms>0 && metric.peak>=metric.rms;
        }),"rb22_variations_have_metrics");
    const auto file=folder/"studio-qa.rbsound";
    savedSeed=s.doc.seed;
    expect(soundStudioSave(file),"rb22_source_save_queued");
  } else if (action=="rb22reopen") {
    soundStudioPoll();
    const auto file=folder/"studio-qa.rbsound";
    expect(!s.fileJob.valid() && !s.dirty && std::filesystem::is_regular_file(file),"rb22_source_saved");
    soundStudioOpen(file);
    expect(s.fileJob.valid(),"rb22_source_open_queued");
  } else if (action=="rb22bake") {
    soundStudioPoll();
    expect(!s.fileJob.valid() && s.doc.seed==savedSeed && s.path==folder/"studio-qa.rbsound","rb22_source_reopened");
    if (soundStudioTestItems.count("export-tab")) click("export-tab");
    expect(click("bake"),"rb22_bake_control");
  } else if (action=="rb22send") {
    const auto path=folder/std::filesystem::u8path(s.bakedRelative);
    const bool baked=!s.bakedRelative.empty() && std::filesystem::is_regular_file(path) &&
      rbStudio::inspectWave(rbStudio::readBytes(path,128*1024*1024)).rate==22050;
    expect(baked,"rb22_mod_contains_game_wav");
    soundState.cursor=2400;
    expect(click("timeline-send"),"rb22_send_control");
  } else if (action=="rb22timeline") {
    soundStudioPoll(); soundFinish();
    auto& p=soundState.project;
    expect(!soundStudioMode && p.clips.size()==1 && p.clips.front().at==2400 &&
      p.sources.size()==1 && p.sources.front().pcm,"rb22_timeline_clip_and_source");
    soundHistory(false);
    expect(p.clips.empty() && p.sources.empty(),"rb22_timeline_send_is_one_undo");
    expect(soundStudio.path==folder/"studio-qa.rbsound","rb22_separate_document_state");
  } else if (action=="rb22update") {
    auto& p=soundState.project;
    soundHistory(true);
    if (p.clips.size()!=1) { expect(false,"rb22_update_fixture"); return; }
    auto& clip=p.clips.front();
    clip.db=-3.5f; clip.in=100; clip.out-=100;
    clip.keys={{1200,-7}};
    originalSource=clip.source;
    soundState.selected={clip.id};
    expect(click("studio-tab") && soundStudioMode,"rb22_update_fixture");
    if (soundStudioTestItems.count("export-tab")) click("export-tab");
    ++s.doc.seed;
    soundStudioChanged();
    expect(click("timeline-update"),"rb22_update_control");
  } else if (action=="rb22updated") {
    soundStudioPoll(); soundFinish();
    auto& p=soundState.project;
    expect(p.clips.size()==1 && p.sources.size()==2 && p.clips.front().source!=originalSource &&
      p.clips.front().at==2400 && p.clips.front().db==-3.5f && p.clips.front().in==100 &&
      p.clips.front().keys.size()==1 && p.clips.front().keys[0].db==-7,
      "rb22_update_preserves_timeline_edits");
    soundHistory(false);
    expect(p.clips.size()==1 && p.clips.front().source==originalSource && p.sources.size()==1,
      "rb22_update_undo_restores_immutable_source");
  } else if (action=="rb22cue") {
    char model[240]{};
    cvars->GetString("ftebroom_test_cue_model",model,sizeof model);
    modelViewerLoad(model); modelViewerPlay=false;
    soundEditorOpen=false;
    std::snprintf(modelCues.manifest,sizeof modelCues.manifest,"sound/rb/cue.rbsoundevents.json");
    frame(); frame();
  } else if (action=="rb22cueload") {
    expect(cvars->GetFloat("ftebroom_modelviewer_poses")==2,"rb22_animated_model_loaded");
    expect(click("model-cues") && click("model-cues-load"),"rb22_animation_manifest_control");
  } else if (action=="rb22cueplay") {
    expect(modelCues.enabled && modelCues.loaded.samples.size()==1,"rb22_animation_manifest_loaded");
    const auto duration=cvars->GetFloat("ftebroom_modelviewer_duration");
    modelViewerClock=duration*.499; modelViewerPlay=false;
    frame();
    expect(!modelCues.queued,"rb22_animation_seek_silent");
    modelViewerPlay=true;
    frame();
    expect(modelCues.queued,"rb22_animation_preview_stream_queued");
    modelViewerOpen=false;
    frame();
    expect(!modelCues.queued,"rb22_animation_close_stops_stream");
  } else if (action=="rb22loop") {
    const auto& presets=rbStudio::presets();
    const auto found=std::find_if(presets.begin(),presets.end(),[](const auto& p) {
      return p.id=="ridge-wind";
    });
    if (found==presets.end()) { expect(false,"rb22_loop_fixture"); return; }
    soundStudioOpen();
    soundStudioLoad(rbStudio::instantiate(*found));
    soundStudioStart();
    expect(s.doc.loop.end>0,"rb22_loop_fixture");
  } else if (action=="rb22loopedit") {
    soundStudioPoll(); frame();
    if (soundStudioTestItems.count("sound-tab")) click("sound-tab");
    expect(click("waveform-zoom") && s.waveformZoom>1,"rb22_waveform_zoom");
    s.waveformZoom=1; frame(); frame();
    if (!soundStudioTestItems.count("loop-start")) { expect(false,"rb22_loop_drag"); return; }
    const auto position=soundStudioTestItems.at("loop-start");
    const auto before=s.doc.loop.start;
    event(0,0,0,position.x,position.y,testW,testH);
    event(1,mouseKeys[0],0,position.x,position.y,testW,testH);
    frame();
    event(0,0,0,position.x+60,position.y,testW,testH);
    frame();
    event(2,mouseKeys[0],0,position.x+60,position.y,testW,testH);
    frame(); frame();
    expect(s.doc.loop.start>before && s.undo.size()==1,"rb22_loop_drag");
    soundStudioHistory(false);
    expect(s.doc.loop.start==before && s.undo.empty(),"rb22_loop_drag_undo");
    s.loop=true;
    s.playing=true;
    const auto originalLoop=s.preview.rendered.loop;
    s.preview.rendered.loop.end=s.preview.rendered.loop.start+60;
    const auto beforePrime=soundStudioPlaybackTime();
    s.queueClock=beforePrime-1;
    soundStudioPlayback();
    expect(s.playing && s.queued && s.queueClock>=beforePrime+1.18,
      "rb22_audio_primes_after_late_frame");
    s.preview.rendered.loop=originalLoop;
    s.queueClock=soundStudioPlaybackTime()-1;
    soundStudioPlayback();
    expect(s.playing && s.queued && s.message=="Preview resumed after an audio interruption.",
      "rb22_audio_recovers_after_late_frame");
    soundStudioStop();
  } else if (action=="rb22layers") {
    auto fixture=s.doc;
    fixture.layers.front().start=0;
    fixture.layers.front().frames=fixture.frames/2;
    const auto layer=fixture.layers.front().id;
    const auto length=fixture.layers.front().frames;
    soundStudioLoad(std::move(fixture));
    frame(); frame();
    if (soundStudioTestItems.count("sound-tab")) click("sound-tab");
    const auto key="layer-bar/"+layer;
    if (!click("layer-timeline") || !soundStudioTestItems.count(key)) {
      expect(false,"rb22_layer_drag"); return;
    }
    const auto pos=soundStudioTestItems.at(key);
    event(0,0,0,pos.x,pos.y,testW,testH);
    event(1,mouseKeys[0],0,pos.x,pos.y,testW,testH);
    frame();
    event(0,0,0,pos.x+60,pos.y,testW,testH);
    frame();
    event(2,mouseKeys[0],0,pos.x+60,pos.y,testW,testH);
    frame(); frame();
    expect(s.doc.layers.front().start>0 && s.doc.layers.front().frames==length &&
      s.undo.size()==1,"rb22_layer_drag");
    soundStudioHistory(false);
    expect(s.doc.layers.front().start==0 && s.doc.layers.front().frames==length &&
      s.undo.empty(),"rb22_layer_drag_undo");
    s.playWhenReady=true;
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape,true);
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape,false);
    frame();
    expect(!s.playWhenReady && !s.playing,"rb22_escape_cancels_pending_preview");
  } else if (action=="rb22future") {
    auto fixture=rbStudio::writeDocument(s.doc);
    fixture["schemaVersion"]=2;
    fixture["futureSetting"]="Preserve this field";
    const auto file=folder/"future.rbsound";
    rbStudio::writeAtomic(file,fixture.dump(2)+"\n");
    soundStudioOpen(file);
    frame(); frame();
    expect(s.dirty && click("replace-discard") && (s.fileJob.valid() || s.readOnlySource),
      "rb22_future_source_open_queued");
  } else if (action=="rb22futurecheck") {
    const auto file=folder/"future.rbsound";
    const auto before=rbStudio::readBytes(file,rbStudio::documentLimit);
    const auto document=rbStudio::writeDocument(s.doc);
    const auto activePath=s.path;
    frame(); frame();
    expect(s.readOnlySource && s.readOnlySource->path==file && s.readOnlySource->text==before &&
      soundStudioTestItems.count("future-source"),"rb22_future_source_visible_read_only");
    expect(click("future-close") && !s.readOnlySource && s.dirty && s.path==activePath &&
      activePath!=file && rbStudio::writeDocument(s.doc)==document &&
      rbStudio::readBytes(file,rbStudio::documentLimit)==before,"rb22_future_source_close_preserves_documents");
  }
  return;
}
