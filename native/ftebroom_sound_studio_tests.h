// SPDX-License-Identifier: GPL-2.0-or-later
if (std::string_view(mode).substr(0,4)=="rb22") {
  const auto folder=std::filesystem::u8path(root);
  if (folder.empty() || !std::filesystem::is_directory(folder)) return;
  auto& s=soundStudio;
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
  if (action=="rb22open") {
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
    expect(click("play") && s.playing,"rb22_native_play_control");
  } else if (action=="rb22edit") {
    auto before=s.doc.macros.front().value;
    expect(click("macro/weight") && before!=s.doc.macros.front().value,"rb22_macro_real_input");
    soundStudioCommitEdit();
    expect(s.dirty && !s.undo.empty(),"rb22_history_records_edit");
    expect(click("generate"),"rb22_generate_control");
  } else if (action=="rb22save") {
    soundStudioPoll();
    expect(s.variants.size()==8,"rb22_eight_variations");
    const auto file=folder/"studio-qa.rbsound";
    auto seed=s.doc.seed;
    expect(soundStudioSave(file) && !s.dirty,"rb22_source_saved");
    soundStudioOpen(file);
    expect(s.doc.seed==seed && s.path==file,"rb22_source_reopened");
    expect(click("bake"),"rb22_bake_control");
  } else if (action=="rb22send") {
    auto path=folder/"sound/rb";
    bool baked=false;
    if (std::filesystem::is_directory(path))
      for (const auto& file:std::filesystem::recursive_directory_iterator(path))
        if (file.path().extension()==".wav") baked|=
          rbStudio::inspectWave(rbStudio::readBytes(file.path(),128*1024*1024)).rate==22050;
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
  }
  return;
}
