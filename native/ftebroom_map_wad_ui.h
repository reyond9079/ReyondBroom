// SPDX-License-Identifier: GPL-2.0-or-later
static void mapWadEditor(const std::string& key,const std::string& value)
{
  namespace fs=std::filesystem;
  using namespace ftebroom::quake1;
  auto entries=wadReferences(value);
  static uint64_t generation=0;
  static int selected=-1;
  static fs::path folder,listedFolder;
  static std::vector<std::pair<bool,fs::path>> filesInFolder;
  static BrowserNavigationState navigation;
  static std::string error;
  if(generation!=documentGeneration) {
    generation=documentGeneration;
    selected=-1;
    folder.clear();
    listedFolder.clear();
    error.clear();
  }
  if(selected>=int(entries.size()))selected=int(entries.size())-1;
  const auto apply=[&] {
    entityProperty("set",key,wadReferenceList(entries));
    error.clear();
  };
  if(entries.empty())ImGui::TextDisabled("No WADs attached to this map.");
  else if(ImGui::BeginChild("Attached WADs",{0,ImGui::GetTextLineHeightWithSpacing()*std::min(5,int(entries.size()))+8},ImGuiChildFlags_Borders)) {
    for(int i=0;i<int(entries.size());++i) {
      ImGui::PushID(i);
      if(ImGui::Selectable(entries[i].c_str(),selected==i))selected=i;
      if(browserQaEnabled)browserQaItem("wad/entry/"+std::to_string(i));
      if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",entries[i].c_str());
      ImGui::PopID();
    }
  }
  if(!entries.empty())ImGui::EndChild();
  if(ImGui::Button("Add WAD...")) {
    std::error_code ec;
    if(!fs::is_directory(folder,ec))folder=documentDefaultFolder();
    if(!fs::is_directory(folder,ec))folder=fs::u8path(q1Authoring());
    listedFolder.clear();
    navigation={};
    error.clear();
    ImGui::OpenPopup("Add WAD to map");
  }
  browserQaItem("wad/add");
  ImGui::SameLine();
  ImGui::BeginDisabled(selected<0);
  if(ImGui::Button("Remove WAD")) {
    entries.erase(entries.begin()+selected);
    selected=std::min(selected,int(entries.size())-1);
    apply();
  }
  ImGui::EndDisabled();
  browserQaItem("wad/remove");
  ImGui::BeginDisabled(selected<=0);
  if(ImGui::Button("Move up")) {
    std::swap(entries[selected],entries[selected-1]);
    --selected;
    apply();
  }
  ImGui::EndDisabled();
  browserQaItem("wad/up");
  ImGui::SameLine();
  ImGui::BeginDisabled(selected<0||selected+1>=int(entries.size()));
  if(ImGui::Button("Move down")) {
    std::swap(entries[selected],entries[selected+1]);
    ++selected;
    apply();
  }
  ImGui::EndDisabled();
  browserQaItem("wad/down");
  if(ImGui::Button("Reload WADs"))documentWadsReloadRequested=true;
  browserQaItem("wad/reload");
  if(!error.empty())ImGui::TextWrapped("%s",error.c_str());

  ImGui::SetNextWindowSize({580*uiScale(),360*uiScale()},ImGuiCond_Appearing);
  if(ImGui::BeginPopupModal("Add WAD to map",nullptr,ImGuiWindowFlags_NoSavedSettings)) {
    if(browserNavigationButton(true)&&folder.has_parent_path())folder=folder.parent_path();
    ImGui::SameLine();
    if(auto path=browserNavigation("wad-folder",navigation,folder,true)) {
      std::error_code ec;
      if(fs::is_directory(*path,ec))folder=*path;
      else error="Choose an existing directory.";
    }
    if(folder!=listedFolder) {
      listedFolder=folder;
      filesInFolder.clear();
      std::error_code ec;
      for(fs::directory_iterator it(folder,ec),end;!ec&&it!=end;it.increment(ec)) {
        std::error_code status;
        const bool directory=it->is_directory(status);
        if(directory||(!status&&it->is_regular_file(status)&&entityLower(it->path().extension().u8string())==".wad"))
          filesInFolder.emplace_back(directory,it->path());
      }
      if(ec)error=ec.message();
      std::sort(filesInFolder.begin(),filesInFolder.end(),[](const auto& a,const auto& b){
        return a.first!=b.first?a.first>b.first:a.second.filename()<b.second.filename();
      });
    }
    if(ImGui::BeginChild("WAD files",{0,-ImGui::GetFrameHeightWithSpacing()*2},ImGuiChildFlags_Borders)) {
      for(const auto& [directory,path]:filesInFolder) {
        const auto name=path.filename().u8string();
        if(!ImGui::Selectable((directory?name+"/":name).c_str())) {
          if(browserQaEnabled)browserQaItem("wad/pick/"+name);
          continue;
        }
        if(directory)folder=path;
        else try {
          auto absolute=fs::absolute(path).lexically_normal();
          auto bytes=q1Read(absolute);
          if(bytes.compare(0,4,gameProfile==4?"WAD3":"WAD2"))throw std::runtime_error("WAD type does not match the active game profile.");
          wad(bytes);
          auto relative=documentFile.empty()?fs::path{}:absolute.lexically_relative(documentFile.parent_path());
          auto reference=(relative.empty()?absolute:relative).generic_u8string();
          if(reference.find_first_of(";\r\n\"")!=reference.npos)throw std::runtime_error("The WAD path contains a separator or quote.");
          const auto existing=std::find_if(entries.begin(),entries.end(),[&](auto entry){
            std::replace(entry.begin(),entry.end(),'\\','/');
            auto check=fs::u8path(entry);
            if(check.is_relative())check=(documentFile.empty()?documentDefaultFolder():documentFile.parent_path())/check;
            return check.lexically_normal()==absolute;
          });
          if(existing==entries.end()) {
            entries.push_back(reference);
            selected=int(entries.size())-1;
            apply();
          }else selected=int(existing-entries.begin());
          ImGui::CloseCurrentPopup();
        }catch(const std::exception& e){error=e.what();}
        break;
      }
    }
    ImGui::EndChild();
    if(!error.empty())ImGui::TextWrapped("%s",error.c_str());
    if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}
