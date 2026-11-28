// SPDX-License-Identifier: GPL-2.0-or-later
// File operations stay inside configured roots; archive writes retain backups.
#ifdef _WIN32
#include <shellapi.h>
#endif
#include "ftebroom_wad_browser.h"
#include "ftebroom_browser_navigation.h"
static bool modFilesOpen=false,modFilesVisible=false;
static bool modFilesRequestFocus=false;
static std::map<std::string,ImVec2> modFilesTestItems;
static ImVec2 modFilesMin,modFilesMax;
static std::filesystem::path modFilesFolder,modFilesRoot;
static bool modFilesSources=false;
static bool modFilesShowHidden=false;
using ModFileEntry=std::pair<bool,std::filesystem::path>;
static std::vector<ModFileEntry> modFilesEntries;
static std::map<std::filesystem::path,std::vector<ModFileEntry>> modFilesTreeCache;
static bool modFilePacked(const std::filesystem::path& path){std::filesystem::path archive;std::string member;return ftebroom::pak::split(path,archive,member);}
static bool modFileMember(const std::filesystem::path& path){std::filesystem::path archive;std::string member;return ftebroom::pak::split(path,archive,member)&&!member.empty();}
static std::vector<ModFileEntry> modFileList(const std::filesystem::path& path){auto entries=wadBrowseFolder(path)?wadBrowseList(path):ftebroom::pak::list(path);for(auto& e:entries)if(wadBrowseFolder(e.second))e.first=true;std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.first!=b.first?a.first>b.first:a.second.filename()<b.second.filename();});return entries;}
static std::vector<ModFileEntry> modFileVisibleList(const std::filesystem::path& folder) {
  auto entries=modFileList(folder);
  if(!modFilesShowHidden)entries.erase(std::remove_if(entries.begin(),entries.end(),[](const auto& entry){
    const auto name=entry.second.filename().u8string();
    return !name.empty()&&name.front()=='.';
  }),entries.end());
  return entries;
}
static std::string modFileModelPath(const std::filesystem::path& path);
static void modFileOpenMap(const std::filesystem::path& path) {
  if(entityLower(path.extension().u8string())!=".map")return;
  command("ftebroom_generator cancel\n");
  documentRequest("@"+path.u8string());
}

static bool modFilesRefresh=true,modFilesImageRefresh=false;
static bool modFilesReplacePacked=false;
static std::string modFilesError;
static std::filesystem::path modFileRoot(){return std::filesystem::u8path(gameProfile==0?std::string(baseq3):gameRuntime());}
static std::vector<std::filesystem::path> modFileRoots(){
  std::vector<std::filesystem::path> roots;auto mod=modFileRoot();if(!mod.empty())roots.push_back(mod);
  if(gameProfile==1 && *baseq3){auto authoring=std::filesystem::u8path(baseq3);if(authoring!=mod)roots.push_back(authoring);}
  return roots;
}
static std::string modFileModelPath(const std::filesystem::path& path){
  std::filesystem::path archive;std::string member;if(ftebroom::pak::split(path,archive,member))return member;
  for(const auto& root:modFileRoots()){auto relative=path.lexically_relative(root);if(!relative.empty()&&!relative.is_absolute()&&*relative.begin()!="..")return relative.generic_u8string();}
  return {};
}
static bool modFileInside(const std::filesystem::path& path) {
  std::filesystem::path wad;std::string member;if(wadBrowseSplit(path,wad,member)&&!member.empty())return modFileInside(wad);
  for(const auto& candidate:modFileRoots()) {
    if(!std::filesystem::is_directory(candidate))continue;
    auto root=std::filesystem::weakly_canonical(candidate);
    auto relative=std::filesystem::weakly_canonical(path).lexically_relative(root);
    if(!relative.empty()&&!relative.is_absolute()&&*relative.begin()!="..")return true;
  }return false;
}
static void modFileValidate(const std::filesystem::path& path) {
  if(!modFileInside(path))throw std::runtime_error("Choose a path inside a configured mod or authoring directory.");
}
static std::string modFileBytes(const std::filesystem::path& path){
  if(wadBrowseMember(path))return wadBrowseRead(path);
  if(modFileMember(path))return ftebroom::pak::read(path);
  if(!std::filesystem::is_regular_file(ftebroom::filesystemAccessPath(path)))
    throw std::runtime_error("Choose a regular file up to 512 MiB.");
  return ftebroom::pak::readFile(path);
}
static void modFileImportMap(const std::filesystem::path& path,float x,float y) {
  modFileValidate(path);auto bytes=modFileBytes(path);
  if(bytes.empty()||bytes.size()>16*1024*1024)throw std::runtime_error("Import requires a MAP file up to 16 MiB.");
  auto profile=ftebroom::mapProfile(bytes);
  if(profile.terrain)throw std::runtime_error("Terrain maps cannot be imported as brush geometry.");
  if(profile.profile>=0 && (profile.profile>=2?profile.profile:0)!=(gameProfile>=2?gameProfile:0))throw std::runtime_error("Import a map from the same game family; Quake 1 and Quake 3 materials are not interchangeable.");
  qhandle_t handle;
  if(files->Open("data/import-in.map",&handle,2)<0)throw std::runtime_error("Cannot stage the imported map.");
  files->Write(handle,bytes.data(),static_cast<int>(bytes.size()));files->Close(handle);
  command(("ftebroom_import_file 0 "+std::to_string(x)+" "+std::to_string(y)+"\n").c_str());
}
static void lmpShow(const std::filesystem::path& path);
namespace { static void characterOpenFile(const std::filesystem::path& path); }
#include "ftebroom_asset_tools.h"
#include "ftebroom_sound_editor.h"
#include "ftebroom_image_viewer.h"
#include "ftebroom_model_converter.h"
#include "ftebroom_bsp_uv_panel.h"
#include "ftebroom_model_editor.h"
#include "ftebroom_bb_ui.h"
static std::filesystem::path modFileCopy(const std::filesystem::path& source,const std::filesystem::path& folder) {
  modFileValidate(folder);
  if(wadBrowseFolder(folder))throw std::runtime_error("Use the texture importer to add images to a WAD.");
  if(modFilePacked(folder)){
    auto target=folder/source.filename();if(target==source)return target;
    if(!modFilesReplacePacked)for(int i=1;ftebroom::pak::exists(target);i++)target=folder/(source.stem().u8string()+"-"+std::to_string(i)+source.extension().u8string());
    ftebroom::pak::replace(target,modFileBytes(source));modFilesRefresh=true;return target;
  }
  if(modFileMember(source)||wadBrowseMember(source)){auto bytes=modFileBytes(source);auto target=folder/source.filename();for(int i=1;std::filesystem::exists(target);i++)target=folder/(source.stem().u8string()+"-"+std::to_string(i)+source.extension().u8string());std::ofstream out(target,std::ios::binary);out.write(bytes.data(),bytes.size());if(!out)throw std::runtime_error("Cannot extract PAK member.");modFilesRefresh=true;return target;}
  if(!std::filesystem::is_regular_file(source)||std::filesystem::is_symlink(source))throw std::runtime_error("Drop regular files; symbolic links and directories are not imported.");
  auto target=folder/source.filename();
  if(std::filesystem::exists(target)&&std::filesystem::equivalent(source,target))return target;
  for(int i=1;std::filesystem::exists(target);i++)target=folder/(source.stem().u8string()+"-"+std::to_string(i)+source.extension().u8string());
  std::filesystem::copy_file(source,target);modFilesRefresh=true;return target;
}
static void modFileMove(const std::filesystem::path& source,const std::filesystem::path& folder) {
  modFileValidate(source);modFileValidate(folder);
  if(wadBrowseMember(source)||wadBrowseFolder(folder))throw std::runtime_error("WAD textures can be viewed or copied; use the texture importer to modify a WAD.");
  if(modFileMember(source)){ftebroom::pak::rename(source,folder/source.filename());modFilesRefresh=true;return;}
  if(modFilePacked(folder)){modFileCopy(source,folder);return;}
  auto target=folder/source.filename();
  if(source==target)return;
  for(const auto& root:modFileRoots())if(std::filesystem::is_directory(root)&&std::filesystem::equivalent(source,root))throw std::runtime_error("Cannot move a configured root directory.");
  if(std::filesystem::exists(target))throw std::runtime_error("Destination already exists.");
  if(std::filesystem::is_symlink(source))throw std::runtime_error("Moving symbolic links is not supported.");
  if(std::filesystem::is_directory(source)) {
    auto relative=std::filesystem::weakly_canonical(folder).lexically_relative(std::filesystem::weakly_canonical(source));
    if(!relative.empty()&&*relative.begin()!="..")throw std::runtime_error("Cannot move a folder into itself.");
  }
  std::filesystem::rename(source,target);modFilesRefresh=true;
}
static void modFilesTarget(const std::filesystem::path& folder) {
  if(wadBrowseFolder(folder))return;
  if(ImGui::BeginDragDropTarget()) {
    if(auto payload=ImGui::AcceptDragDropPayload("FTEBROOM_MOD_FILE")) {
      try {modFileMove(std::filesystem::u8path((const char*)payload->Data),folder);}catch(const std::exception& e){modFilesError=e.what();}
    }
    ImGui::EndDragDropTarget();
  }
}
static void modFilesExplorer() {
#ifdef _WIN32
  auto folder=ftebroom::pak::diskFolder(wadBrowseFolder(modFilesFolder)?modFilesFolder.parent_path():modFilesFolder);
  ShellExecuteW(nullptr,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
#else
  const char* tool=
#ifdef __APPLE__
    "open";
#else
    "xdg-open";
#endif
  std::string folder=ftebroom::pak::diskFolder(wadBrowseFolder(modFilesFolder)?modFilesFolder.parent_path():modFilesFolder).string();char* args[]={const_cast<char*>(tool),folder.data(),nullptr};pid_t pid;
  if(!posix_spawnp(&pid,tool,nullptr,nullptr,args,environ))std::thread([pid](){while(waitpid(pid,nullptr,0)<0&&errno==EINTR){}}).detach();
#endif
}
static std::filesystem::path modFilesClipboard,modFilesRename;
static bool modFilesCut=false,modFilesGrid=true,modFilesCreateRequest=false;
static int modFilesThumbnailSize=72;
static BrowserNavigationState modFilesNavigation;
static char modFilesRenameName[256]={};
static void modFilesPaste() {
  modFileValidate(modFilesClipboard);modFileValidate(modFilesFolder);
  if(modFilesCut){if(!modFileMember(modFilesClipboard)&&modFilePacked(modFilesFolder))throw std::runtime_error("Use Copy to import into a PAK; cross-boundary Cut is not supported.");modFileMove(modFilesClipboard,modFilesFolder);modFilesClipboard.clear();return;}
  if(std::filesystem::is_symlink(modFilesClipboard))throw std::runtime_error("Symbolic links are not copied.");
  if(!std::filesystem::is_directory(modFilesClipboard)){modFileCopy(modFilesClipboard,modFilesFolder);return;}
  auto relative=std::filesystem::weakly_canonical(modFilesFolder).lexically_relative(std::filesystem::weakly_canonical(modFilesClipboard));
  if(!relative.empty()&&*relative.begin()!="..")throw std::runtime_error("Cannot copy a folder into itself.");
  for(auto& item:std::filesystem::recursive_directory_iterator(modFilesClipboard))if(item.is_symlink())throw std::runtime_error("Folder contains symbolic links.");
  auto target=modFilesFolder/modFilesClipboard.filename();
  for(int n=1;std::filesystem::exists(target);n++)target=modFilesFolder/(modFilesClipboard.filename().u8string()+"-"+std::to_string(n));
  std::filesystem::copy(modFilesClipboard,target,std::filesystem::copy_options::recursive);modFilesRefresh=true;
}
static void modFileIcon(ImVec2 p,float size,bool folder) {
  auto d=ImGui::GetWindowDrawList();
  if(uiModern()) {
    auto c=ImGui::GetColorU32(uiModernPalette().secondary);float line=1.5f*uiScale();
    if(folder){
      d->PathLineTo({p.x+size*.08f,p.y+size*.25f});d->PathLineTo({p.x+size*.38f,p.y+size*.25f});
      d->PathLineTo({p.x+size*.48f,p.y+size*.36f});d->PathLineTo({p.x+size*.9f,p.y+size*.36f});
      d->PathLineTo({p.x+size*.9f,p.y+size*.8f});d->PathLineTo({p.x+size*.08f,p.y+size*.8f});
      d->PathStroke(c,ImDrawFlags_Closed,line);
      d->AddLine({p.x+size*.08f,p.y+size*.4f},{p.x+size*.9f,p.y+size*.4f},c,line);
    }else{
      d->AddRect({p.x+size*.24f,p.y+size*.1f},{p.x+size*.76f,p.y+size*.9f},c,3*uiScale(),0,line);
      for(int i=0;i<3;i++)d->AddLine({p.x+size*.35f,p.y+size*(.4f+i*.14f)},
        {p.x+size*.65f,p.y+size*(.4f+i*.14f)},c,line);
    }
    return;
  }
  auto color=folder?IM_COL32(221,178,74,255):IM_COL32(177,190,209,255);
  if(folder){d->AddRectFilled({p.x+size*.1f,p.y+size*.15f},{p.x+size*.5f,p.y+size*.38f},color,2);d->AddRectFilled({p.x+size*.1f,p.y+size*.3f},{p.x+size*.9f,p.y+size*.8f},color,2);}
  else {d->AddRectFilled({p.x+size*.25f,p.y+size*.1f},{p.x+size*.75f,p.y+size*.9f},color,2);for(int i=0;i<3;i++)d->AddLine({p.x+size*.35f,p.y+size*(.4f+i*.14f)},{p.x+size*.65f,p.y+size*(.4f+i*.14f)},IM_COL32(70,80,95,255),1);}
}
static std::filesystem::path modFilesEditPath;
static std::string modFilesEditOriginal,modFilesEditError;
static std::vector<char> modFilesEditBuffer(1024*1024+1);
static bool modFilesEditOpen=false;
static bool modFileText(const std::filesystem::path& path){auto ext=entityLower(path.extension().u8string());return std::string("|.txt|.cfg|.shader|.ent|.def|.fgd|.qc|.map|.mtr|.md|.json|.glsl|.h|.c|.inc|.lst|.rc|").find("|"+ext+"|")!=std::string::npos;}
static bool modFilesEditConfirm=false;
static std::filesystem::path modFilesEditPending;
static bool modFilesTextDirty(){return modFilesEditOpen&&modFilesEditOriginal!=modFilesEditBuffer.data();}
static void modFilesDelete(const std::filesystem::path& path){
  modFileValidate(path);
  for(const auto& root:modFileRoots())if(std::filesystem::weakly_canonical(path)==std::filesystem::weakly_canonical(root))throw std::runtime_error("Cannot delete a configured root.");
  if(modFileMember(path)){ftebroom::pak::erase(path);modFilesError="Deleted archive member.";}
  else {
    if(std::filesystem::is_symlink(path))throw std::runtime_error("Symbolic links are not deleted.");
    std::filesystem::remove_all(path);modFilesError="Deleted.";
  }
  modFilesRefresh=true;
}
static void modFilesEdit(const std::filesystem::path& path){
  if(modFilesTextDirty()){if(path!=modFilesEditPath){modFilesEditPending=path;modFilesEditConfirm=true;}return;}
  modFileValidate(path);auto bytes=modFileBytes(path);if(bytes.size()>=modFilesEditBuffer.size()||bytes.find('\0')!=bytes.npos)throw std::runtime_error("Text editor supports text files up to 1 MiB. Replace binary files by importing them.");
  modFilesEditPath=path;modFilesEditOriginal=bytes;std::fill(modFilesEditBuffer.begin(),modFilesEditBuffer.end(),0);std::copy(bytes.begin(),bytes.end(),modFilesEditBuffer.begin());modFilesEditError.clear();modFilesEditOpen=true;
}
static void modFilesSaveText(){
  modFileValidate(modFilesEditPath);if(modFileBytes(modFilesEditPath)!=modFilesEditOriginal)throw std::runtime_error("File changed since opening. Close and reopen it before saving.");
  std::string bytes(modFilesEditBuffer.data());
  if(modFileMember(modFilesEditPath))ftebroom::pak::replace(modFilesEditPath,bytes);
  else {auto backup=modFilesEditPath;backup+=".ftebroom-"+std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count())+".bak";std::filesystem::copy_file(modFilesEditPath,backup);std::ofstream out(modFilesEditPath,std::ios::binary);out.write(bytes.data(),bytes.size());if(!out)throw std::runtime_error("Cannot save file; original is in the backup.");}
  modFilesEditOriginal=bytes;modFilesRefresh=true;
}
static void modFilesTextPanel(){
  if(modFilesEditConfirm)ImGui::OpenPopup("Unsaved text changes");
  if(ImGui::BeginPopupModal("Unsaved text changes",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
    ImGui::TextUnformatted("Save the current text file before closing or opening another file?");
    bool finish=false;
    if(ImGui::Button("Save"))try{modFilesSaveText();finish=true;}catch(const std::exception& e){modFilesEditError=e.what();}
    ImGui::SameLine();if(ImGui::Button("Discard"))finish=true;
    ImGui::SameLine();if(ImGui::Button("Cancel")){modFilesEditPending.clear();modFilesEditConfirm=false;ImGui::CloseCurrentPopup();}
    if(finish){auto next=modFilesEditPending;modFilesEditPending.clear();modFilesEditOpen=false;modFilesEditConfirm=false;ImGui::CloseCurrentPopup();if(!next.empty())try{modFilesEdit(next);}catch(const std::exception& e){modFilesError=e.what();}}
    if(!modFilesEditError.empty())ImGui::TextWrapped("%s",modFilesEditError.c_str());ImGui::EndPopup();
  }
  if(!modFilesEditOpen)return;bool open=true;ImGui::SetNextWindowSize({760,520},ImGuiCond_FirstUseEver);
  if(ImGui::Begin("Mod text editor",&open)){
    ImGui::TextWrapped("%s",modFilesEditPath.u8string().c_str());
    ImGui::InputTextMultiline("##contents",modFilesEditBuffer.data(),modFilesEditBuffer.size(),{-1,-ImGui::GetFrameHeightWithSpacing()*3},ImGuiInputTextFlags_AllowTabInput);
    if(ImGui::Button("Save with backup"))try{modFilesSaveText();modFilesEditError="Saved. Reload mod resources to see asset changes.";}catch(const std::exception& e){modFilesEditError=e.what();}
    ImGui::SameLine();if(ImGui::Button("Close"))open=false;
    if(!modFilesEditError.empty())ImGui::TextWrapped("%s",modFilesEditError.c_str());
  }ImGui::End();if(!open){if(modFilesTextDirty())modFilesEditConfirm=true;else modFilesEditOpen=false;}
}
// Expand only visible/open branches; do not traverse symbolic links or archive payloads.
static void modFilesTree(const std::filesystem::path& folder,std::filesystem::path& navigate,int depth,int& budget) {
  if(depth>48||budget<=0)return;
  try {
    auto found=modFilesTreeCache.find(folder);if(found==modFilesTreeCache.end()) {
      modFileValidate(folder);
      if(!modFilePacked(folder)&&std::filesystem::is_symlink(folder))return;
      auto entries=modFileVisibleList(folder);
      // Rendering uses the directory snapshot. File operations still validate
      // live paths before accessing or modifying their destinations.
      entries.erase(std::remove_if(entries.begin(),entries.end(),[](const auto& entry){
        return !modFileInside(entry.second)||(!modFilePacked(entry.second)&&std::filesystem::is_symlink(entry.second));
      }),entries.end());
      found=modFilesTreeCache.emplace(folder,std::move(entries)).first;
    }
    for(const auto& entry:found->second){if(--budget<0)break;auto path=entry.second;
      auto id=path.generic_u8string();ImGui::PushID(id.c_str());
      bool expandedStored=entry.first&&ImGui::GetStateStorage()->GetBool(ImGui::GetID("node"),false);
      if(!expandedStored&&!ImGui::IsRectVisible({ImGui::GetContentRegionAvail().x,ImGui::GetTextLineHeight()})){ImGui::Dummy({0,ImGui::GetTextLineHeight()});ImGui::PopID();continue;}
      bool archive=entityLower(path.extension().u8string())==".pak"||entityLower(path.extension().u8string())==".pk3";
      auto flags=ImGuiTreeNodeFlags_OpenOnArrow|ImGuiTreeNodeFlags_SpanAvailWidth;
      if(!entry.first)flags|=ImGuiTreeNodeFlags_Leaf|ImGuiTreeNodeFlags_NoTreePushOnOpen;
      if(path==modFilesFolder)flags|=ImGuiTreeNodeFlags_Selected;
      const bool soft=uiModern();
      const auto start=ImGui::GetCursorScreenPos();
      const float labelOffset=ImGui::GetTreeNodeToLabelSpacing();
      bool expanded=ImGui::TreeNodeEx("node",flags,"%s%s%s",soft?"     ":"",
        archive?(ftebroom::pak::zipFile(path)?"[PK3] ":"[PAK] "):"",path.filename().u8string().c_str());
      if(browserQaEnabled)browserQaItem("files/tree/"+id);
      if(soft&&ImGui::IsItemVisible())modFileIcon({start.x+labelOffset,start.y+2*uiScale()},13*uiScale(),entry.first);
      if(ImGui::IsItemClicked()&&!ImGui::IsItemToggledOpen()&&entry.first)navigate=path;
      if(ImGui::IsItemHovered()&&ImGui::IsMouseDoubleClicked(0)&&!entry.first) {
        if(soundStudioFile(path))soundStudioOpen(path);else if(entityLower(path.extension().u8string())==".rbchar"&&!modFileMember(path))characterOpenFile(path);else if(entityLower(path.extension().u8string())==".lmp")lmpShow(path);else if(modelViewableFile(path))modelEditorShow(modFileModelPath(path));else if(soundFile(path))soundOpen(path);else if(imageFile(path))imageViewerShow(path);else if(entityLower(path.extension().u8string())==".map")modFileOpenMap(path);else if(modFileText(path))modFilesEdit(path);
      }
      if(entry.first&&expanded){modFilesTree(path,navigate,depth+1,budget);ImGui::TreePop();}ImGui::PopID();
    }
  }catch(const std::exception& e){ImGui::TextDisabled("%s",e.what());}
}
static void modFilesViewButton(bool tiles)
{
  const bool selected=modFilesGrid==tiles;
  if(selected){
    ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_Header));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImGui::GetStyleColorVec4(ImGuiCol_HeaderHovered));
  }
  const float height=ImGui::GetFrameHeight();
  if(ImGui::Button(tiles?"##tiles":"##list",{height,height}))modFilesGrid=tiles;
  if(selected)ImGui::PopStyleColor(2);
  browserQaItem(tiles?"files/view-tiles":"files/view-list");
  if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",uiTr(tiles?"Tile view":"List view"));
  const auto origin=ImGui::GetItemRectMin();
  const auto point=[&](float x,float y){return ImVec2{origin.x+x*height,origin.y+y*height};};
  auto* draw=ImGui::GetWindowDrawList();
  const auto color=ImGui::GetColorU32(ImGuiCol_Text);
  const float line=std::max(1.f,height*.055f);
  if(tiles){
    for(float y:{.24f,.54f})
      for(float x:{.24f,.54f})
        draw->AddRect(point(x,y),point(x+.22f,y+.22f),color,1,0,line);
  }else{
    for(float y:{.29f,.5f,.71f}){
      draw->AddCircleFilled(point(.25f,y),line*.65f,color,8);
      draw->AddLine(point(.39f,y),point(.77f,y),color,line);
    }
  }
}

static void editorStatusLine(const char* status,bool warning,bool reserveZoom=false)
{
  const bool filesOpen=modFilesOpen;
  if (!jamEditing()) {
    if(ImGui::SmallButton(filesOpen?"Hide files":"Show files")){
      modFilesOpen=!filesOpen;
      modFilesRequestFocus=modFilesOpen;
    }
    browserQaItem(filesOpen?"files/hide":"files/show");
    ImGui::SameLine();
  }
  const auto& style=ImGui::GetStyle();
  const float available=ImGui::GetContentRegionAvail().x;
  const float zoomWidth=reserveZoom?std::min(90.f,available*.28f)+ImGui::GetFrameHeight()+2*style.ItemSpacing.x:0;
  const float textSpace=std::max(0.f,available-zoomWidth);
  const std::string filename=documentName+".map"+(cvars->GetFloat("ftebroom_dirty")?" *":"");
  const float filenameWidth=std::min(ImGui::CalcTextSize(filename.c_str()).x,textSpace*.34f);
  auto drawText=[&](const char* text,float width){
    const char* end=nullptr;
    ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(),width,0,text,nullptr,&end);
    ImGui::TextUnformatted(text,end);
  };
  if(textSpace>filenameWidth+style.ItemSpacing.x){
    if(warning)ImGui::PushStyleColor(ImGuiCol_Text,uiModern()?uiModernPalette().warning:ImVec4{1,.65f,.15f,1});
    drawText(status,textSpace-filenameWidth-style.ItemSpacing.x);
    if(warning)ImGui::PopStyleColor();
    ImGui::SameLine();
  }
  ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  drawText(filename.c_str(),filenameWidth+1);
  ImGui::PopStyleColor();
  browserQaItem("files/status-document");
  if(ImGui::IsItemHovered()){
    ImGui::BeginTooltip();
    if(!documentFile.empty())ImGui::TextUnformatted(documentFile.u8string().c_str());
    char group[256]{},entity[160]{};
    cvars->GetString("ftebroom_open_group",group,sizeof group);
    cvars->GetString("ftebroom_selected_entity",entity,sizeof entity);
    if(*group)ImGui::Text("Open group: %s",group);
    if(*entity)ImGui::Text("Entity: %s",entity);
    ImGui::Text("Selection: %d brushes, %d entities, %d faces",
      int(cvars->GetFloat("ftebroom_selection_count")),int(cvars->GetFloat("ftebroom_entity_selection_count")),
      int(cvars->GetFloat("ftebroom_face_count")));
    ImGui::EndTooltip();
  }
}

static void modFilesPanel(const char* status,bool warning) {
  if(modFilesImageRefresh){clearFileImages();modFilesImageRefresh=false;}
  fileImagePump();
  assetToolsPanel();
  soundPanel();
  imageViewerPanel();
  modelConverterPanel();
  modFilesTextPanel();
  modFilesVisible=false;if(cvars->GetFloat("ftebroom_skip_setup"))modFilesTestItems.clear();if(!modFilesOpen||jamEditing())return;
  ImGui::SetNextWindowSize({650*uiScale(),450*uiScale()},ImGuiCond_FirstUseEver);
  if(modFilesRequestFocus){ImGui::SetNextWindowFocus();modFilesRequestFocus=false;}
  if(uiSoftPanelBegin(uiModFilesName,&modFilesOpen)) {
    modFilesVisible=true;modFilesMin=ImGui::GetWindowPos();auto sz=ImGui::GetWindowSize();modFilesMax={modFilesMin.x+sz.x,modFilesMin.y+sz.y};
    browserQaWindow("files/panel");
    if(!altHeld&&!ImGui::IsAnyItemActive()&&ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_H)) {
      modFilesShowHidden=!modFilesShowHidden;
      modFilesRefresh=true;
    }
    ImGui::BeginChild("Mod file browser",{0,-ImGui::GetFrameHeightWithSpacing()},
      ImGuiChildFlags_None,ImGuiWindowFlags_HorizontalScrollbar);
    try {
      if(gameProfile!=1)modFilesSources=false;
      auto root=gameProfile==1 && (modFilesSources||modFileRoot().empty()||!std::filesystem::is_directory(modFileRoot()))?std::filesystem::u8path(baseq3):modFileRoot();modFileValidate(root);
      if(root!=modFilesRoot){modFilesRoot=root;modFilesFolder=root;modFilesRefresh=true;modFilesError.clear();}
      if(browserNavigationButton(true)&&modFilesFolder!=root){modFilesFolder=modFilesFolder.parent_path();modFilesRefresh=true;}
      browserQaItem("files/up");modFilesTarget(modFilesFolder.parent_path());
      ImGui::SameLine();
      if(browserNavigationButton(false)){modFilesRefresh=true;clearEntityPreviews();}
      browserQaItem("files/refresh");
      ImGui::SameLine();
      const auto& style=ImGui::GetStyle();
      const float height=ImGui::GetFrameHeight();
      const float explorerWidth=ImGui::CalcTextSize(uiTr("Open in file manager")).x+2*style.FramePadding.x;
      if(ImGui::GetContentRegionAvail().x<explorerWidth+5*height+3*style.ItemSpacing.x){
        if(ImGui::Button("##open-in-file-manager",{height,height}))modFilesExplorer();
        const auto pos=ImGui::GetItemRectMin();
        modFileIcon({pos.x+height*.16f,pos.y+height*.14f},height*.68f,true);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",uiTr("Open in file manager"));
      }else if(ImGui::Button("Open in file manager"))modFilesExplorer();
      browserQaItem("files/open-in-manager");
      ImGui::SameLine();modFilesViewButton(false);
      ImGui::SameLine();modFilesViewButton(true);
      ImGui::SameLine();
      if(auto chosen=browserNavigation("mod-folder",modFilesNavigation,modFilesFolder,true)){
        modFileValidate(*chosen);
        if(!wadBrowseFolder(*chosen)&&!modFilePacked(*chosen)&&!std::filesystem::is_directory(*chosen))throw std::runtime_error("Choose an existing folder or archive.");
        modFilesFolder=*chosen;modFilesRefresh=true;
      }
      if(modFilesRefresh){modFilesImageRefresh=true;modFilesEntries=modFileVisibleList(modFilesFolder);modFilesTreeCache.clear();modFilesRefresh=false;}
      if(modFilePacked(modFilesFolder))ImGui::Checkbox("Replace matching files on import (backup)",&modFilesReplacePacked);
      if(!modFilesError.empty())ImGui::TextWrapped("%s",modFilesError.c_str());
      ImGui::Separator();std::filesystem::path navigate;
      const float renameHeight=modFilesRename.empty()?0:ImGui::GetTextLineHeightWithSpacing()+2*ImGui::GetFrameHeightWithSpacing();
      const float contentsHeight=std::max(1.f,ImGui::GetContentRegionAvail().y-renameHeight);
      ImGui::BeginChild("Folder hierarchy",{std::min(230.f,ImGui::GetContentRegionAvail().x*.35f),contentsHeight},ImGuiChildFlags_Borders|ImGuiChildFlags_ResizeX);
      int treeBudget=4000;
      if(gameProfile==1) {
        for(int source=0;source<2;source++) {
          auto treeRoot=source?std::filesystem::u8path(baseq3):modFileRoot();
          ImGui::PushID(source);bool available=!treeRoot.empty()&&std::filesystem::is_directory(treeRoot);
          ImGui::BeginDisabled(!available);
          bool expanded=ImGui::TreeNodeEx(source?"Map sources / authoring assets":"Mod files",ImGuiTreeNodeFlags_DefaultOpen|ImGuiTreeNodeFlags_OpenOnArrow);
          if(available&&ImGui::IsItemClicked()&&!ImGui::IsItemToggledOpen())navigate=treeRoot;
          if(expanded){if(available)modFilesTree(treeRoot,navigate,0,treeBudget);ImGui::TreePop();}
          ImGui::EndDisabled();ImGui::PopID();
        }
      } else {if(ImGui::Selectable("Mod root",modFilesFolder==root))navigate=root;modFilesTree(root,navigate,0,treeBudget);}
      if(treeBudget<=0)ImGui::TextDisabled("Collapse branches to display more entries.");
      ImGui::EndChild();ImGui::SameLine();ImGui::BeginChild("Folder contents",{0,contentsHeight},ImGuiChildFlags_None,ImGuiWindowFlags_AlwaysVerticalScrollbar|ImGuiWindowFlags_None);
      browserQaWindow("files/grid");
      if(modFilesGrid)browserHoverZoom(modFilesThumbnailSize,48,180);
      const float tileSize=float(modFilesThumbnailSize);
      int columns=modFilesGrid?std::max(1,int(ImGui::GetContentRegionAvail().x/(tileSize+12))):1;
      float rowHeight=modFilesGrid?tileSize+38:ImGui::GetTextLineHeightWithSpacing()+5;
      ImGuiListClipper clipper;clipper.Begin(((int)modFilesEntries.size()+columns-1)/columns,rowHeight);
      while(clipper.Step())for(int row=clipper.DisplayStart;row<clipper.DisplayEnd;row++)for(int col=0;col<columns;col++) {
        int i=row*columns+col;if(i>=(int)modFilesEntries.size())break;
        auto& entry=modFilesEntries[i];auto path=entry.second;bool directory=entry.first;auto label=path.filename().u8string();
        if(col)ImGui::SameLine();ImGui::PushID(i);auto p=ImGui::GetCursorScreenPos();
        if(ImGui::Selectable("##file",false,ImGuiSelectableFlags_AllowDoubleClick,{modFilesGrid?tileSize+8:ImGui::GetContentRegionAvail().x,rowHeight-ImGui::GetStyle().ItemSpacing.y})&&directory)navigate=path;
        browserQaItem("files/item/"+label);
        if(cvars->GetFloat("ftebroom_skip_setup")&&soundFile(path)) {
          ImRect visible(ImGui::GetItemRectMin(),ImGui::GetItemRectMax());visible.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
          if(visible.GetWidth()>0&&visible.GetHeight()>0)modFilesTestItems[path.generic_u8string()]=visible.GetCenter();
        }
        if(ImGui::IsItemHovered()&&ImGui::IsMouseDoubleClicked(0)&&!directory) {
          if(soundStudioFile(path))soundStudioOpen(path);else if(entityLower(path.extension().u8string())==".rbchar"&&!modFileMember(path))characterOpenFile(path);else if(entityLower(path.extension().u8string())==".lmp")lmpShow(path);else if(modelViewableFile(path))modelEditorShow(modFileModelPath(path));else if(soundFile(path))soundOpen(path);else if(imageFile(path))imageViewerShow(path);else if(entityLower(path.extension().u8string())==".map")modFileOpenMap(path);else if(modFileText(path))modFilesEdit(path);
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",label.c_str());
        if(ImGui::BeginDragDropSource()){auto value=path.u8string();ImGui::SetDragDropPayload("FTEBROOM_MOD_FILE",value.c_str(),value.size()+1);ImGui::TextUnformatted(label.c_str());ImGui::EndDragDropSource();}
        if(directory)modFilesTarget(path);
        if(ImGui::BeginPopupContextItem("file_actions")) {
          if(ImGui::MenuItem("Create file...",nullptr,false,!wadBrowseFolder(modFilesFolder)))modFilesCreateRequest=true;browserQaItem("files/context-create");
          ImGui::Separator();
          if(!directory&&entityLower(path.extension().u8string())==".lmp"&&ImGui::MenuItem("Open LMP viewer"))lmpShow(path);
          if (!directory && imageFile(path)) {
            if (ImGui::MenuItem("Edit image...")) imageViewerShow(path, true);
            browserQaItem("files/edit-image");
          }
          if(directory&&!wadBrowseFolder(path)&&ImGui::MenuItem("New WAD..."))newWadShow(path);
          if(!directory&&modelViewableFile(path)&&ImGui::MenuItem("Open in model editor"))modelEditorShow(modFileModelPath(path));
          if(!directory&&soundStudioFile(path)&&ImGui::MenuItem("Open in Procedural Sound Studio"))soundStudioOpen(path);
          if(!directory&&modelFile(path)&&ImGui::MenuItem("Open native model inspector"))modelNativeInspectorShow(modFileModelPath(path));
          if(directory&&ImGui::MenuItem("New model here"))bbNew(path);
          if(!directory&&modelFile(path)&&ImGui::MenuItem("Convert..."))modelConverterShow(modFileModelPath(path));
          if(ImGui::MenuItem("Copy")){modFilesClipboard=path;modFilesCut=false;}
          ImGui::BeginDisabled(wadBrowseMember(path));
          if(ImGui::MenuItem("Cut")){modFilesClipboard=path;modFilesCut=true;}
          if(ImGui::MenuItem("Paste",nullptr,false,!modFilesClipboard.empty())){try{modFilesPaste();}catch(const std::exception& e){modFilesError=e.what();}}
          if(ImGui::MenuItem("Delete")){try{modFilesDelete(path);}catch(const std::exception& e){modFilesError=e.what();}}
          if(ImGui::MenuItem("Rename...")){modFilesRename=path;std::snprintf(modFilesRenameName,sizeof modFilesRenameName,"%s",label.c_str());}
          ImGui::EndDisabled();
          if(!directory&&modFileText(path)&&ImGui::MenuItem("Edit text...")){try{modFilesEdit(path);}catch(const std::exception& e){modFilesError=e.what();}}
          if(ImGui::MenuItem("Open containing directory"))modFilesExplorer();ImGui::EndPopup();
        }
        float icon=modFilesGrid?tileSize:rowHeight-5;
        bool preview=false;if(ImGui::IsRectVisible(p,{p.x+icon,p.y+icon})&&modFilesGrid&&!directory&&modelFile(path)){ftebroom::EntityDefinition def;def.model=modFileModelPath(path);def.brush=false;preview=entityModelTile(def,p,icon);}
        if(ImGui::IsRectVisible(p,{p.x+icon,p.y+icon})&&modFilesGrid&&!directory&&imageFile(path))preview=fileImageTile(path,p,icon);
        if(!preview)modFileIcon(p,icon,directory);
        if(directory&&(entityLower(path.extension().u8string())==".pak"||entityLower(path.extension().u8string())==".pk3")){auto d=ImGui::GetWindowDrawList();d->AddRectFilled({p.x+icon*.43f,p.y+icon*.3f},{p.x+icon*.58f,p.y+icon*.8f},uiChrome(IM_COL32(85,110,155,255),UiTone::Muted));}
        auto ext=entityLower(path.extension().u8string());
        if(!directory && !preview){auto list=ImGui::GetWindowDrawList();auto color=uiChrome(IM_COL32(45,75,110,255),UiTone::Selection);
          if(ext==".wav"||ext==".ogg"||ext==".mp3"||ext==".flac"){list->AddCircleFilled({p.x+icon*.38f,p.y+icon*.66f},icon*.1f,color);list->AddLine({p.x+icon*.47f,p.y+icon*.66f},{p.x+icon*.47f,p.y+icon*.25f},color,2);list->AddLine({p.x+icon*.47f,p.y+icon*.25f},{p.x+icon*.68f,p.y+icon*.3f},color,3);}
          else if(ext==".png"||ext==".jpg"||ext==".jpeg"||ext==".tga"||ext==".bmp"){list->AddTriangleFilled({p.x+icon*.3f,p.y+icon*.7f},{p.x+icon*.5f,p.y+icon*.4f},{p.x+icon*.7f,p.y+icon*.7f},color);list->AddCircleFilled({p.x+icon*.65f,p.y+icon*.3f},icon*.06f,color);}
        }
        auto d=ImGui::GetWindowDrawList();ImVec2 text=modFilesGrid?ImVec2(p.x+3,p.y+tileSize):ImVec2(p.x+icon+7,p.y+2);
        d->PushClipRect(p,{p.x+(modFilesGrid?tileSize+8:ImGui::GetContentRegionAvail().x),p.y+rowHeight-4},true);d->AddText(text,ImGui::GetColorU32(ImGuiCol_Text),label.c_str());d->PopClipRect();
        ImGui::PopID();
      }
      if(ImGui::BeginPopupContextWindow("mod_files_context",ImGuiPopupFlags_MouseButtonRight|ImGuiPopupFlags_NoOpenOverItems)){
        if(ImGui::MenuItem("Create file...",nullptr,false,!wadBrowseFolder(modFilesFolder)))modFilesCreateRequest=true;browserQaItem("files/context-create");
        if(ImGui::MenuItem("New model here"))bbNew(modFilesFolder);
        if(ImGui::MenuItem("Open Procedural Sound Studio"))soundStudioOpen();
        if(!wadBrowseFolder(modFilesFolder)&&ImGui::MenuItem("New WAD..."))newWadShow(modFilesFolder);
        if(ImGui::MenuItem("Paste",nullptr,false,!modFilesClipboard.empty()))try{modFilesPaste();}catch(const std::exception& e){modFilesError=e.what();}
        if(ImGui::MenuItem("Reload engine resources"))command("fs_restart fresh\nftebroom_assets_ready\n");
        if(ImGui::MenuItem("Open this directory in OS file manager"))modFilesExplorer();ImGui::EndPopup();
      }
      ImGui::EndChild();
      if(!navigate.empty()){
        modFileValidate(navigate);
        if(gameProfile==1){auto sourceRoot=std::filesystem::u8path(baseq3);auto relative=navigate.lexically_relative(sourceRoot);modFilesSources=!relative.empty()&&!relative.is_absolute()&&*relative.begin()!="..";modFilesRoot=modFilesSources?sourceRoot:modFileRoot();}
        modFilesFolder=navigate;modFilesRefresh=true;
      }
    }catch(const std::exception& e){modFilesError=e.what();ImGui::TextWrapped("%s",modFilesError.c_str());}
    if(modFilesCreateRequest){ImGui::OpenPopup("Create mod file");modFilesCreateRequest=false;}
    if(ImGui::BeginPopupModal("Create mod file",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
      static char name[256]={},contents[8192]={};
      ImGui::TextDisabled("%s",modFilesFolder.u8string().c_str());
      ImGui::InputText("Name",name,sizeof name);browserQaItem("files/create-name");ImGui::InputTextMultiline("Initial file contents",contents,sizeof contents,{420*uiScale(),100*uiScale()});
      bool packed=modFilePacked(modFilesFolder);ImGui::BeginDisabled(packed);bool folder=ImGui::Button("Create folder");ImGui::EndDisabled();ImGui::SameLine();bool file=ImGui::Button("Create file");browserQaItem("files/create-confirm");
      if(packed)ImGui::TextDisabled("PAK folders are implicit: use subfolder/file.cfg as the name.");
      if(folder||file)try{
        auto leaf=std::filesystem::u8path(name);if(leaf.empty()||(!packed&&leaf.has_parent_path())||leaf.is_absolute()||leaf=="."||leaf=="..")throw std::runtime_error("Enter a valid relative file or folder name.");
        auto target=modFilesFolder/leaf;modFileValidate(target);if(ftebroom::pak::exists(target)||std::filesystem::exists(target))throw std::runtime_error("Name already exists.");
        if(packed)ftebroom::pak::replace(target,contents);else if(folder)std::filesystem::create_directory(target);else{std::ofstream out(target,std::ios::binary);out<<contents;if(!out)throw std::runtime_error("Cannot create file.");}
        modFilesRefresh=true;*name=*contents=0;modFilesError.clear();ImGui::CloseCurrentPopup();
      }catch(const std::exception& e){modFilesError=e.what();}
      ImGui::SameLine();if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
      if(!modFilesError.empty())ImGui::TextWrapped("%s",modFilesError.c_str());ImGui::EndPopup();
    }
    if(!modFilesRename.empty()) {
      uiSectionHeading("Rename file / folder");ImGui::InputText("New name",modFilesRenameName,sizeof modFilesRenameName);
      if(ImGui::Button("Rename"))try {
        auto leaf=std::filesystem::u8path(modFilesRenameName);if(leaf.empty()||leaf.has_parent_path()||leaf=="."||leaf=="..")throw std::runtime_error("Enter a single filename.");
        auto target=modFilesRename.parent_path()/leaf;modFileValidate(modFilesRename);modFileValidate(target);
        if(std::filesystem::exists(target)||ftebroom::pak::exists(target))throw std::runtime_error("Name already exists.");
        if(modFileMember(modFilesRename))ftebroom::pak::rename(modFilesRename,target);else std::filesystem::rename(modFilesRename,target);modFilesRename.clear();modFilesRefresh=true;
      }catch(const std::exception& e){modFilesError=e.what();}
      ImGui::SameLine();if(ImGui::Button("Cancel rename"))modFilesRename.clear();
    }
    ImGui::EndChild();
    if(uiStatusInFiles)editorStatusLine(status,warning,modFilesGrid);
    if(modFilesGrid){
      if(uiStatusInFiles)ImGui::SameLine();
      browserThumbnailFooter("mod-thumbnail",modFilesThumbnailSize,48,180);
    }
  }ImGui::End();
}
