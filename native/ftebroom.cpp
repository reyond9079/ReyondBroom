// SPDX-License-Identifier: GPL-2.0-or-later
// ReyondBroom: Dear ImGui frontend for FTE's native csaddon brush editor.
#include <cstdint>
#include <chrono>
#ifdef _WIN32
#include <process.h>
#define VARGS __cdecl
#else
#include <unistd.h>
#define VARGS
#endif
typedef int uploadfmt_t;
typedef int clipboardtype_t;
typedef struct qdownload_s qdownload_t;
typedef struct downloadlist_s downloadlist_t;
enum dlfailreason_e : int;
enum com_tokentype_e : int;
enum fs_relative : int;
#include "imgui.h"
#include "imgui_internal.h"
#include "plugin.h"
#undef LIKEPRINTF
#include "../engine/qclib/progslib.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>
#include "ftebroom_tool_icons.h"
#include "ftebroom_brush_icons.h"

static plugcorefuncs_t* core;
static plugcmdfuncs_t* commands;
static plugcvarfuncs_t* cvars;
static plug2dfuncs_t* draw;
static pluginputfuncs_t* input;
static void profileLoad(const char* stage,std::chrono::steady_clock::time_point start)
{
  if(!cvars->GetFloat("ftebroom_profile_commit"))return;
  const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  core->Print((std::string("RB_LOAD89 ")+stage+" ms="+std::to_string(ms)+"\n").c_str());
}
static qhandle_t atlas;
static quintptr_t lastTime;
static int mouseKeys[5], wheelUp, wheelDown;
static bool ready;
static bool modEmbedded;
#include "ftebroom_qc_bridge.h"
#include "ftebroom_cursor.h"
#include "ftebroom_linux_platform.h"
static std::string crashCommands;
static void command(const char* text)
{
  if(modEmbedded && std::strncmp(text,"ftebroom_camera_",16)!=0 && std::strncmp(text,"quit",4)!=0)return;
  if(cvars && cvars->GetFloat("ftebroom_bsp_preview") &&
    (!std::strncmp(text,"mod_terrain_save",16)||!std::strncmp(text,"mapedit ",8)))
    commands->AddText("ftebroom_bsp edit\n",qfalse);
  crashCommands+=text;if(crashCommands.size()>32768)crashCommands.erase(0,crashCommands.size()-32768);
  commands->AddText(text, qfalse);
}

#include "ftebroom_imgui_draw.h"
#include "ftebroom_localization.h"
#include "ftebroom_appearance.h"
static void uploadFontAtlas()
{
  auto& io=ImGui::GetIO();
  unsigned char* pixels;
  int w, h;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
  std::vector<unsigned char> tga(18 + w * h * 4, 0);
  tga[2] = 2;
  tga[12] = w & 255;
  tga[13] = w >> 8;
  tga[14] = h & 255;
  tga[15] = h >> 8;
  tga[16] = 32;
  tga[17] = 0x28;
  for (int i = 0; i < w * h; ++i)
  {
    tga[18 + i * 4] = pixels[i * 4 + 2];
    tga[19 + i * 4] = pixels[i * 4 + 1];
    tga[20 + i * 4] = pixels[i * 4];
    tga[21 + i * 4] = pixels[i * 4 + 3];
  }
  atlas = draw->LoadImageData("ftebroom/font.tga", "image/tga", tga.data(), tga.size());
  atlas = draw->LoadImage("ftebroom/font.tga");
  io.Fonts->SetTexID((ImTextureID)atlas);
}
static void initialize()
{
  if (ready)
    return;
  IMGUI_CHECKVERSION();
  cvars->SetFloat("ftebroom_mod_preview",0);
  cvars->GetNVFDG("ftebroom_text_input","0",0,"Native GUI UTF-8 composition request","ReyondBroom");
  cvars->GetNVFDG("ftebroom_world_bound","65536",0,"Coordinate limit for editor geometry","ReyondBroom");
  ImGui::CreateContext();
  auto& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  // render() applies ImDrawCmd::VtxOffset, allowing 16-bit index batches beyond 64K vertices.
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.ConfigWindowsMoveFromTitleBarOnly = true;
  io.IniSavingRate = .5f;
  io.BackendRendererName = "FTE native 2D";
  io.BackendPlatformName = "FTE MenuEvent";
#ifdef _WIN32
  const char* windows = std::getenv("WINDIR");
  std::string font = std::string(windows ? windows : "C:/Windows") + "/Fonts/segoeui.ttf";
#endif
  uiBuildGlyphRanges();
  char cjkPath[4096]={};
  auto fontFiles=(plugfsfuncs_t*)core->GetEngineInterface(plugfsfuncs_name,sizeof(plugfsfuncs_t));
  fontFiles->NativePath("fonts/FTEBroom-CJK.otf",(fs_relative)5,cjkPath,sizeof cjkPath);
  // Rasterize each supported scale, instead of magnifying a small bitmap font.
  for (int i = 0; i < 5; ++i)
  {
    ImFontConfig config;
    config.SizePixels = 17 * (1.f + .25f * i);
#ifdef _WIN32
    if (std::ifstream(font).good())
      uiFonts[i] = io.Fonts->AddFontFromFileTTF(
        font.c_str(), config.SizePixels, &config, io.Fonts->GetGlyphRangesCyrillic());
#endif
    if (!uiFonts[i] && std::ifstream(cjkPath).good())
      uiFonts[i] = io.Fonts->AddFontFromFileTTF(cjkPath, config.SizePixels, &config, uiCJKRanges.Data);
    if (!uiFonts[i])
      uiFonts[i] = io.Fonts->AddFontDefault(&config);
    if(std::ifstream(cjkPath).good()) {
      ImFontConfig merged;merged.MergeMode=true;merged.DstFont=uiFonts[i];
      io.Fonts->AddFontFromFileTTF(cjkPath,config.SizePixels,&merged,uiCJKRanges.Data);
    }
#ifdef _WIN32
    std::string italic =
      std::string(windows ? windows : "C:/Windows") + "/Fonts/segoeuii.ttf";
    if (std::ifstream(italic).good())
      uiItalicFonts[i] = io.Fonts->AddFontFromFileTTF(
        italic.c_str(), config.SizePixels, &config, io.Fonts->GetGlyphRangesCyrillic());
    std::string bold =
      std::string(windows ? windows : "C:/Windows") + "/Fonts/segoeuib.ttf";
    if (std::ifstream(bold).good())
      uiBoldFonts[i] = io.Fonts->AddFontFromFileTTF(
        bold.c_str(), config.SizePixels, &config, io.Fonts->GetGlyphRangesCyrillic());
#endif
    for(auto extra : {uiItalicFonts[i],uiBoldFonts[i]})if(extra&&std::ifstream(cjkPath).good()){ImFontConfig merged;merged.MergeMode=true;merged.DstFont=extra;io.Fonts->AddFontFromFileTTF(cjkPath,config.SizePixels,&merged,uiCJKRanges.Data);}
  }
  uiStyle();
  uploadFontAtlas();
  unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
  uiCursorInitialize(fontFiles,io.Fonts,pixels,w,h);
#ifndef _WIN32
  linuxPlatformInitialize(fontFiles,io.Fonts,pixels,w,h);
#endif
  ready = true;
  char status[96];
  std::snprintf(
    status,
    sizeof status,
    "ReyondBroom: Dear ImGui renderer initialized (atlas %i).\n",
    (int)atlas);
  core->Print(status);
}
static bool safeName(const char* name)
{
  if (!*name)
    return false;
  for (auto p = name; *p; ++p)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9')
          || *p == '_' || *p == '-'))
      return false;
  return true;
}

static bool tourActive=false,tourOfferPending=false;
static void tourBegin();
static bool inspector = true, sceneDrag = false, sceneLook = false, altHeld = false;
static bool selectMapTab = false, selectMaterialTab = false;
static bool ctrlHeld = false, shiftHeld = false;
static bool popupOpen = false, saveRequest = false, openRequest = false;
static float lastX = 0, lastY = 0;
static char mapName[64] = "my_map";
static bool moveHeld[6] = {};
static int cameraButton = 0;
static const char* modalNames[] = {
  "Select/Move",
  "Brush",
  "Clip",
  "Rotate",
  "Sweep",
  "Scale",
  "Shear",
  "Vertex",
  "Edge",
  "Face",
  "Control Point", "Sculpt", "Bezier Bend", "Polygon Cut", "Polygon Spawn", "Spin", "Rotate Grid", "Plant Brush"};
static int pointerView = 0;
static quintptr_t selectionClickTime;
static float selectionClickX, selectionClickY, selectionDownX, selectionDownY;
static int selectionClickView = -1;
static bool selectionClickCtrl, selectionClickShift, selectionClickAlt;
static void pointer(const char* phase, float x, float y)
{
  char b[160];
  std::snprintf(
    b,
    sizeof b,
    "ftebroom_pointer %s %g %g %i %i %i\n",
    phase,
    x,
    y,
    altHeld ? 1 : 0,
    pointerView,
    (ctrlHeld ? 1 : 0) | (shiftHeld ? 2 : 0));
  command(b);
}
static void cancelGesture()
{
  pointer("cancel", lastX, lastY);
  sceneDrag = false;
}
static void action(const char* cmd)
{
  cancelGesture();
  command(cmd);
}
static void cacheProjectIndexed();
static void cacheProjectRemember();
#include <filesystem>
namespace {
static bool jamEditing();
static std::filesystem::path jamPreviewRuntime();
static bool jamDocumentResources(std::string& source);
}
#include "ftebroom_assets.h"
static bool bbBeforeDocument(const std::string& next);
namespace {
static bool jamAcceptDocument(const std::string& next);
static void jamRouteDocument(std::string& next);
static void jamDocumentLoaded();
static bool jamSaveCommand();
static bool jamCanSaveTo(const std::filesystem::path& destination, const std::string& name);
static void jamSaved(bool success);
static bool jamBeforeCompile(bool allowLeaks);
static std::string jamCompiler(const char* name);
static bool jamPreviewBeforeCompile();
static bool jamConfirmDocument();
}
#include "ftebroom_document.h"
#include "ftebroom_wall_browser.h"
// Camera persistence depends on document paths and platform file helpers.
#include "ftebroom_camera.h"
#include "ftebroom_clipboard.h"
#include "ftebroom_transform.h"
#include "ftebroom_workspace.h"
// View projection and picking use the central docking node's rectangle.
#include "ftebroom_views.h"
// Actions refer to the resource dialog state declared above.
#include "ftebroom_organization.h"
// Entity panels share organization command quoting.
#include "ftebroom_entities.h"
static bool terrainCreateWindow;
// Context menus share entity and organization panels.
#include "ftebroom_placement_state.h"
#include "ftebroom_context.h"
#include "ftebroom_issues.h"
#include "ftebroom_run.h"
// View filters share entity definitions and read-only UI telemetry.
#include "ftebroom_view_options.h"
#include "ftebroom_build.h"
#include "ftebroom_terrain.h"
#include "ftebroom_map_panel.h"
#include "ftebroom_bb_host.h"
#include "ftebroom_model_viewer.h"
#include "ftebroom_mod_files.h"
#include "ftebroom_desktop.h"
#include "ftebroom_shader_pack.h"
#include "ftebroom_update.h"
#include "ftebroom_jam.h"
#include "ftebroom_jam_world.h"
#include "ftebroom_jam_ui.h"
#include "ftebroom_jam_qa.h"
#include "ftebroom_cache_maintenance.h"
#include "ftebroom_bsp_model.h"
// Actions may focus the entity inspector.
#include "ftebroom_generators.h"
#include "ftebroom_settle.h"
#include "ftebroom_array.h"
#include "ftebroom_spawn_master.h"
#include "ftebroom_unity.h"
static void worldOpen();
#include "ftebroom_plant_editor.h"
#include "ftebroom_character_editor.h"
#include "ftebroom_plugins.h"
namespace {
void jamWorldLabels()
{
  if (!jamWorld.active || jamPose.avatars.empty()) return;
  const auto now=std::chrono::steady_clock::now();
  for (int view=0;view<viewLayout;view++) {
    rbviewport::Projection projection;
    if (viewRects[view].type || !pluginProjection(view,projection)) continue;
    const auto rect=viewRects[view];
    auto* draw=ImGui::GetBackgroundDrawList();
    draw->PushClipRect({rect.x,rect.y},{rect.x+rect.w,rect.y+rect.h},true);
    for (const auto& avatar:jamPose.avatars) {
      const auto& name=avatar.nickname;
      const auto& pose=avatar.pose;
      if(name.empty())continue;
      rbviewport::V point{pose[0],pose[1],pose[2]+22};
      ImVec2 where;
      if (!projection.project(point,where.x,where.y)) continue;
      const auto size=ImGui::CalcTextSize(name.c_str());
      if (const auto* message=jamChatBubble(avatar.account,now)) {
        auto* font=ImGui::GetFont();
        const auto fontSize=ImGui::GetFontSize();
        const float wrap=std::min(250*uiScale(),rect.w*.72f);
        const auto bubble=font->CalcTextSizeA(fontSize,FLT_MAX,wrap,message->text.c_str());
        const float x=std::clamp(where.x-bubble.x*.5f,rect.x+8.f,
                                std::max(rect.x+8.f,rect.x+rect.w-bubble.x-8.f));
        const float y=where.y-bubble.y-14*uiScale();
        draw->AddRectFilled({x-6,y-4},{x+bubble.x+6,y+bubble.y+5},IM_COL32(13,33,46,248),6);
        draw->AddText(font,fontSize,{x,y},IM_COL32(237,249,248,255),message->text.c_str(),nullptr,wrap);
      }
      where.x-=size.x*.5f;
      draw->AddRectFilled({where.x-4,where.y-2},{where.x+size.x+4,where.y+size.y+2},IM_COL32(13,24,40,232),4);
      draw->AddText(where,IM_COL32(219,249,245,255),name.c_str());
    }
    draw->PopClipRect();
  }
}
} // namespace

#include "ftebroom_placement.h"
#include "ftebroom_character_placement.h"
#include "ftebroom_plant_brush.h"
#include "ftebroom_world_architect.h"
#include "ftebroom_texture_folders.h"
#include "ftebroom_prefabs.h"
#include "ftebroom_entity_list.h"
#include "ftebroom_fullscreen.h"
#include "ftebroom_resolution.h"
#include "ftebroom_texture_studio.h"
#include "ftebroom_actions.h"
#include "ftebroom_preferences.h"
#include "ftebroom_shapes.h"
#include "ftebroom_tutorial.h"
#include "ftebroom_browser132_tests.h"
static bool softLightGallery=false;
static void softLightGalleryPanel(){
  if(!softLightGallery)return;
  ImGui::SetNextWindowSize({600*uiScale(),590*uiScale()},ImGuiCond_FirstUseEver);
  if(ImGui::Begin("Interface controls",&softLightGallery)){
    ImGui::TextUnformatted("Modern Light");ImGui::TextDisabled("Soft surfaces / clear focus / compact controls");
    uiSectionHeading("Properties");static char name[128]="Stone arch";static float position[3]={16,32,64},amount=.45f,color[3]={.3f,.5f,.47f};static bool checked=true;static int option=0;
    ImGui::InputText("Name",name,sizeof name);ImGui::InputFloat3("Position",position);ImGui::SliderFloat("Intensity",&amount,0,1);
    ImGui::Combo("Mode",&option,"Object\0Face\0Vertex\0");ImGui::ColorEdit3("Tint",color);
    ImGui::Checkbox("Visible",&checked);ImGui::SameLine();ImGui::RadioButton("Selected",true);
    if(ImGui::BeginTabBar("Tabs")){if(ImGui::BeginTabItem("Materials")){ImGui::TextUnformatted("Material inspector");ImGui::EndTabItem();}if(ImGui::BeginTabItem("Entity")){ImGui::TextUnformatted("Entity inspector");ImGui::EndTabItem();}ImGui::EndTabBar();}
    if(ImGui::TreeNode("Hierarchy")){ImGui::Selectable("World",true);ImGui::Selectable("Group");ImGui::TreePop();}
    ImGui::Button("Apply");ImGui::SameLine();ImGui::Button("Cancel");ImGui::SameLine();ImGui::BeginDisabled();ImGui::Button("Unavailable");ImGui::EndDisabled();
    ImGui::ProgressBar(.65f);ImGui::TextLink("Documentation");
    if(ImGui::Button("Context menu"))ImGui::OpenPopup("Control menu");if(ImGui::BeginPopup("Control menu")){ImGui::MenuItem("Duplicate");ImGui::MenuItem("Rename");ImGui::Separator();ImGui::MenuItem("Delete");ImGui::EndPopup();}
  }ImGui::End();
}
static void drawClipPoints()
{
  if ((int)cvars->GetFloat("ftebroom_tool") == 2)
  {
    auto overlay = ImGui::GetForegroundDrawList();
    auto clipRect = viewRects[viewFocus];
    overlay->PushClipRect(
      {clipRect.x, clipRect.y}, {clipRect.x + clipRect.w, clipRect.y + clipRect.h});
    ImVec2 previousPoint;
    for (int i = 0; i < (int)cvars->GetFloat("ftebroom_clip_points"); ++i)
    {
      char name[64], position[128];
      float x = 0, y = 0;
      std::snprintf(name, sizeof name, "ftebroom_clip_point_%i", i);
      cvars->GetString(name, position, sizeof position);
      if (std::sscanf(position, "%f %f", &x, &y) == 2)
      {
        overlay->AddCircleFilled({x, y}, 5, IM_COL32(255, 140, 30, 255));
        overlay->AddText(
          {x + 8, y - 12}, IM_COL32(255, 190, 70, 255), std::to_string(i + 1).c_str());
        if (i)
          overlay->AddLine(previousPoint, {x, y}, IM_COL32(255, 140, 30, 255), 2);
        previousPoint = {x, y};
      }
    }
    if (cvars->GetFloat("ftebroom_clip_hover_valid"))
    {
      char hover[128];
      float x = 0, y = 0;
      cvars->GetString("ftebroom_clip_hover", hover, sizeof hover);
      if (std::sscanf(hover, "%f %f", &x, &y) == 2)
        overlay->AddCircle({x, y}, 7, IM_COL32(255, 140, 30, 255), 0, 2);
    }
    overlay->PopClipRect();
  }
}

static void panel(float w, float h)
{
  auto& io = ImGui::GetIO();
  io.DisplaySize = {w, h};
  auto now = core->GetMilliseconds();
  io.DeltaTime = lastTime ? std::max(.001f, (now - lastTime) / 1000.f) : 1.f / 60;
  lastTime = now;
  uiLoad();
  uiJamTheme=jamEditing() || jamModeActive();
  uiApplyScale(w, h);
#ifndef _WIN32
  linuxPlatformPump(ctrlHeld);
  io.MouseDrawCursor = false;
#endif
  const bool startupCheck=recentWindow&&recentStage==WelcomeStage::Updates&&welcomeCheckingAutomatically();
  if(runUiNavigation()||plantFocused()||worldArchitectFocused()||textureStudioFocused()||jamModeActive()||startupCheck)io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;else io.ConfigFlags&=~ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::NewFrame();
  jamTick();
  jamWorldTick();
  jamWorldNotifications();
  characterModeTick();
  characterDocumentActionsTick();
  if(startupCheck && !jamModeActive()){
    brushNudgeRepeat.next={};
    uiHasScene=false;
    recentPanel();
    uiCursorUpdate(false,uiCursorPercent/100.f);
    render();
    return;
  }
  if(jamModeActive()){
    brushNudgeRepeat.next={};
    if(sceneDrag)cancelGesture();
    cameraEnd();
    viewSplitDrag=0;
    uiHasScene=false;
    std::fill(std::begin(moveHeld),std::end(moveHeld),false);
    cvars->SetFloat("ftebroom_forward",0);
    cvars->SetFloat("ftebroom_right",0);
    cvars->SetFloat("ftebroom_up",0);
    jamPanel();
    jamChatPanel(true);
    jamEditorDialog();
    jamQaTick();
    uiCursorUpdate(false,uiCursorPercent/100.f);
    cvars->SetFloat("ftebroom_text_input",io.WantTextInput&&input->HasMenuFocus());
    render();
    return;
  }
  placementWidgets=nlohmann::json::object();
  browser132QaBegin();
  if(tourActive){
    brushNudgeRepeat.next={};
    uiHasScene=true;uiScenePos={0,0};uiSceneSize={w,h};popupOpen=false;viewCompute(w,h);
    if(io.WantTextInput||sceneDrag)std::fill(std::begin(moveHeld),std::end(moveHeld),false);
    cvars->SetFloat("ftebroom_forward",float(moveHeld[0])-float(moveHeld[1]));cvars->SetFloat("ftebroom_right",float(moveHeld[3])-float(moveHeld[2]));cvars->SetFloat("ftebroom_up",float(moveHeld[4])-float(moveHeld[5]));
    drawClipPoints();tourPanel(w,h);uiCursorUpdate(sceneLook,uiCursorPercent/100.f);render();return;
  }
  const float menuHeight = ImGui::GetFrameHeight();
  const float statusHeight = ImGui::GetTextLineHeight() + std::max(16 * uiScale(),2*ImGui::GetStyle().WindowPadding.y);
  const bool softChrome=uiModern();
  const float margin=softChrome?ModernChrome::margin*uiScale():0;
  const float gap=softChrome?ModernChrome::gutter*uiScale():0;
  const float workspaceY=menuHeight+(softChrome?6*uiScale():0);
  const float statusY=h-statusHeight-margin;
  uiWorkspace(w,h,workspaceY,statusHeight,margin,gap,modFilesOpen&&!jamEditing(),modFilesRequestFocus&&!jamEditing());
  if (!jamEditing()) projectSetup();
  tourOfferPanel();
  modPreviewPanel();
  viewCompute(w, h);
  viewOverlay();
  jamViewportToolbar();
  jamChatPanel(false);
  jamWorldLabels();
  if ((int)cvars->GetFloat("ftebroom_tool") == 1)
  {
    auto overlay = ImGui::GetForegroundDrawList();
    auto rect = viewRects[viewFocus];
    overlay->PushClipRect({rect.x, rect.y}, {rect.x + rect.w, rect.y + rect.h});
    int count = std::min(256, (int)cvars->GetFloat("ftebroom_shape_points"));
    for (int i = 0; i < count; ++i)
    {
      char name[64], data[128];
      float x, y;
      std::snprintf(name, sizeof name, "ftebroom_shape_point_%i", i);
      cvars->GetString(name, data, sizeof data);
      if (std::sscanf(data, "%f %f", &x, &y) == 2)
        overlay->AddCircleFilled({x, y}, 4, IM_COL32(255, 225, 55, 255));
    }
    char hover[128];
    float x, y;
    cvars->GetString("ftebroom_shape_hover", hover, sizeof hover);
    if (std::sscanf(hover, "%f %f", &x, &y) == 2)
      overlay->AddCircle({x, y}, 7, IM_COL32(255, 225, 55, 200), 0, 2);
    overlay->PopClipRect();
  }
  if (
    (int)cvars->GetFloat("ftebroom_tool") == 5
    || (int)cvars->GetFloat("ftebroom_tool") == 6)
  {
    auto overlay = ImGui::GetForegroundDrawList();
    auto rect = viewRects[viewFocus];
    overlay->PushClipRect({rect.x, rect.y}, {rect.x + rect.w, rect.y + rect.h});
    int count = std::min(26, (int)cvars->GetFloat("ftebroom_scale_handles"));
    for (int i = 0; i < count; ++i)
    {
      char name[64], data[128];
      float x, y;
      std::snprintf(name, sizeof name, "ftebroom_scale_handle_%i", i);
      cvars->GetString(name, data, sizeof data);
      if (std::sscanf(data, "%f %f", &x, &y) == 2)
        overlay->AddRectFilled(
          {x - 4, y - 4}, {x + 4, y + 4}, IM_COL32(255, 225, 55, 255));
    }
    overlay->PopClipRect();
  }
  if (
    (int)cvars->GetFloat("ftebroom_tool") >= 7
    && (int)cvars->GetFloat("ftebroom_tool") <= 10)
  {
    auto overlay = ImGui::GetForegroundDrawList();
    auto rect = viewRects[viewFocus];
    overlay->PushClipRect({rect.x, rect.y}, {rect.x + rect.w, rect.y + rect.h});
    int count = std::min(2048, (int)cvars->GetFloat("ftebroom_vertex_handles"));
    for (int i = 0; i < count; ++i)
    {
      char name[64], data[128];
      float x, y;
      int selected, hovered, visible;
      std::snprintf(name, sizeof name, "ftebroom_vertex_handle_%i", i);
      cvars->GetString(name, data, sizeof data);
      if (
        std::sscanf(data, "%f %f %i %i %i", &x, &y, &selected, &hovered, &visible) != 5
        || !visible)
        continue;
      overlay->AddCircleFilled(
        {x, y}, 4, selected ? IM_COL32(255, 65, 65, 255) : IM_COL32(255, 225, 55, 255));
      if (hovered)
      {
        overlay->AddCircle({x, y}, 8, IM_COL32(255, 65, 65, 255), 0, 2);
        char coordinates[128]{};
        cvars->GetString("ftebroom_vertex_coordinates", coordinates, sizeof coordinates);
        overlay->AddText(
          {x + 12, y - ImGui::GetTextLineHeight()},
          IM_COL32(255, 225, 55, 255),
          coordinates);
      }
    }
    char lasso[128];
    char added[128];
    float newX, newY;
    cvars->GetString("ftebroom_vertex_new", added, sizeof added);
    if (std::sscanf(added, "%f %f", &newX, &newY) == 2)
      overlay->AddCircle({newX, newY}, 6, IM_COL32(255, 225, 55, 180), 0, 2);
    float x1, y1, x2, y2;
    cvars->GetString("ftebroom_vertex_lasso", lasso, sizeof lasso);
    if (std::sscanf(lasso, "%f %f %f %f", &x1, &y1, &x2, &y2) == 4)
      overlay->AddRect(
        {std::min(x1, x2), std::min(y1, y2)},
        {std::max(x1, x2), std::max(y1, y2)},
        IM_COL32(255, 225, 55, 255));
    overlay->PopClipRect();
  }
  drawClipPoints();
  if (io.WantTextInput || popupOpen || sceneDrag || ctrlHeld || (modEmbedded && modPlay))
    std::fill(std::begin(moveHeld), std::end(moveHeld), false);
  cvars->SetFloat("ftebroom_forward", float(moveHeld[0]) - float(moveHeld[1]));
  cvars->SetFloat("ftebroom_right", float(moveHeld[3]) - float(moveHeld[2]));
  cvars->SetFloat("ftebroom_up", float(moveHeld[4]) - float(moveHeld[5]));
  cameraTick();
  ImGui::BeginDisabled(modEmbedded);
  if(softChrome)ImGui::PushStyleColor(ImGuiCol_WindowBg,ModernChrome::transparent);
  const bool mainMenuVisible=ImGui::BeginMainMenuBar();
  if(softChrome)ImGui::PopStyleColor();
  if (mainMenuVisible)
  {
    actionMenus();
    if (!jamEditing()) {pluginsMenu();assetsMenu();}
    if (jamEditing()) jamEditorMenu();
    else if(jamEnabled() && ImGui::MenuItem("Mapping Jams")) {jamRecordTelemetry("button","open_mapping_jams");jamLocal.open=true;}
    if (ImGui::BeginMenu("Workspace"))
    {
      if (!jamEditing()) ImGui::MenuItem("Mod file manager",nullptr,&modFilesOpen);
      if (ImGui::MenuItem("Appearance..."))
        {preferencesRequest = true;preferencesAppearanceRequest=true;}
      if (ImGui::MenuItem("Lock panels", nullptr, &uiLocked))
        uiSaveAppearance();
      if (ImGui::MenuItem("Reset panel layout"))
        uiReset = true;
      ImGui::EndMenu();
    }
    ImGui::TextDisabled("   ReyondBroom %s",editorVersion().c_str());
    ImGui::EndMainMenuBar();
  }
  viewOptionsToolbar();
  uiSoftPanelBegin("Tools",nullptr,uiPanelFlags()&~ImGuiWindowFlags_HorizontalScrollbar);
  uiToolStripBegin();
  uiToolStripSurface();
  const auto toolsArea=ImGui::GetContentRegionAvail();
  auto* toolsWindow=ImGui::GetCurrentWindow();
  const bool horizontalTools=uiToolsHorizontal(toolsWindow);
  const bool compactRail=softChrome&&!horizontalTools&&toolsArea.x<124*uiScale();
  if(horizontalTools)
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4*uiScale(),ImGui::GetStyle().ItemSpacing.y});
  const float toolsRight=ImGui::GetCursorScreenPos().x+toolsArea.x;
  const float toolsLeft=ImGui::GetCursorPosX();
  const float toolHeight=std::round((compactRail?30.f:34.f)*uiScale());
  const float toolWidth=toolHeight;
  const ImVec2 toolSize{toolWidth,toolHeight};
  const ImVec2 toolPadding{ImGui::GetStyle().FramePadding.x,std::max(0.f,(toolHeight-ImGui::GetFontSize())*.5f)};
  bool toolsFirst=true;
  auto toolFlow=[&](float width){
    if(horizontalTools&&!toolsFirst&&ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+width<=toolsRight)
      ImGui::SameLine();
    if(softChrome&&!horizontalTools)ImGui::SetCursorPosX(toolsLeft+std::max(0.f,(toolsArea.x-width)*.5f));
    toolsFirst=false;
  };
  using BrushTool=BrushIcons::Tool;
  const std::pair<BrushTool,const char*> primaryTools[]={
    {BrushTool::Move,"Select/Move"},{BrushTool::Brush,"Brush"},{BrushTool::Clip,"Clip"},
    {BrushTool::Vertex,"Vertex"},{BrushTool::Edge,"Edge"},{BrushTool::Face,"Face"},
    {BrushTool::ControlPoint,"Control Point"},{BrushTool::Rotate,"Rotate"},{BrushTool::Scale,"Scale"}
  };
  const std::pair<BrushTool,const char*> additionalTools[]={
    {BrushTool::Sweep,"Sweep"},{BrushTool::Shear,"Shear"},
    {BrushTool::Sculpt,"Sculpt"},{BrushTool::Bend,"Bezier Bend"},{BrushTool::PolygonCut,"Polygon Cut"},
    {BrushTool::PolygonSpawn,"Polygon Spawn"},{BrushTool::Spin,"Spin"},{BrushTool::RotateGrid,"Rotate Grid"}
  };
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,toolPadding);
  auto editTool=[&](ToolbarEditAction action){
    toolFlow(toolWidth);
    actionToolButton(action,toolSize);
  };
  for(auto edit:{ToolbarEditAction::Undo,ToolbarEditAction::Redo,ToolbarEditAction::Delete}){
    editTool(edit);
  }
  const auto brushTool=[&](BrushTool symbol,const char* name){
    const int tool=static_cast<int>(symbol);
    if(gameClassic()&&symbol==BrushTool::ControlPoint)return;
    bool active = (int)cvars->GetFloat("ftebroom_tool") == tool;
    const Action* entry = nullptr;
    for (auto& a : actions)
      if (std::string(a.id) == std::string("Menu/Tools/") + name)
        entry = &a;
    if (active)
      ImGui::PushStyleColor(ImGuiCol_Button, uiActiveToolColor());
    ImGui::PushID(tool);
    toolFlow(toolWidth);
    if (BrushIcons::button("##tool",symbol,toolSize))
    {
      sceneDrag = sceneLook = false;
      if (entry)
        executeAction(*entry);
      else
        command("ftebroom_tool_deactivate\n");
    }
    if (active)
      ImGui::PopStyleColor();
    if(ImGui::IsItemHovered()){
      const char* shortcut=entry?entry->shortcutText.c_str():"";
      if(tool==0)
        ImGui::SetTooltip("%s %s\n%s",uiTr(name),shortcut,uiTr("Right-click for tool settings"));
      else ImGui::SetTooltip("%s %s",uiTr(name),shortcut);
    }
    if(runUiLive&&tool!=0)runUiRecordGlobal(std::string("tools/")+name);
    if(tool==0&&!modEmbedded){
      runUiRecordGlobal("tools/default-move");
      ImGui::SetNextWindowSizeConstraints({330*uiScale(),0},{FLT_MAX,FLT_MAX});
      if(ImGui::BeginPopupContextItem("##default-move-options")){
        defaultMoveOptions();
        ImGui::EndPopup();
      }
    }
    ImGui::PopID();
  };
  for(auto [symbol,name]:primaryTools)brushTool(symbol,name);
  toolFlow(toolWidth);
  const auto extraDirection=horizontalTools
    ? (extraToolsExpanded?ImGuiDir_Left:ImGuiDir_Right)
    : (extraToolsExpanded?ImGuiDir_Up:ImGuiDir_Down);
  if(ImGui::ArrowButtonEx("##extra-tools",extraDirection,toolSize))extraToolsExpanded=!extraToolsExpanded;
  runUiRecordGlobal("tools-extra-toggle");
  if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",uiTr(extraToolsExpanded?"Fewer tools":"More tools"));
  if(extraToolsExpanded){
    brushTool(additionalTools[0].first,additionalTools[0].second);
    brushTool(additionalTools[1].first,additionalTools[1].second);
    editTool(ToolbarEditAction::FlipHorizontal);
    editTool(ToolbarEditAction::FlipVertical);
    for(size_t i=2;i<std::size(additionalTools);++i)brushTool(additionalTools[i].first,additionalTools[i].second);
  }
  if(!horizontalTools)ImGui::Separator();
  const bool snapInteger=cvars->GetFloat("ftebroom_auto_integer_snap")!=0;
  toolFlow(toolWidth);
  if(snapInteger)ImGui::PushStyleColor(ImGuiCol_Button,uiActiveToolColor());
  if(ImGui::Button("##integer-snap",toolSize))
    cvars->SetFloat("ftebroom_auto_integer_snap",!snapInteger);
  if(snapInteger)ImGui::PopStyleColor();
  const auto snapButton=ImGui::GetItemRectMin();
  const ImVec2 snapCenter{snapButton.x+toolWidth*.5f,snapButton.y+toolHeight*.5f};
  auto* snapDraw=ImGui::GetWindowDrawList();
  const auto snapColor=ImGui::GetColorU32(ImGuiCol_Text);
  const float cross=8*uiScale(),point=3.5f*uiScale(),stroke=1.5f*uiScale();
  const ImVec2 snapDiamond[]={{snapCenter.x,snapCenter.y-point},{snapCenter.x+point,snapCenter.y},
    {snapCenter.x,snapCenter.y+point},{snapCenter.x-point,snapCenter.y}};
  snapDraw->AddPolyline(snapDiamond,4,snapColor,ImDrawFlags_Closed,stroke);
  for(const ImVec2 axis: {ImVec2{1,0},ImVec2{-1,0},ImVec2{0,1},ImVec2{0,-1}})
    snapDraw->AddLine({snapCenter.x+axis.x*point,snapCenter.y+axis.y*point},
      {snapCenter.x+axis.x*cross,snapCenter.y+axis.y*cross},snapColor,stroke);
  if(cvars->GetFloat("ftebroom_skip_setup"))entityTestItem("integer_snap");
  runUiRecordGlobal("tools/Integer snap");
  if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",uiTr("Automatically snap edited brush vertices to integer coordinates"));
  for (auto name : {"ftebroom_texture_lock", "ftebroom_uv_lock"})
  {
    bool uv = std::string(name) == "ftebroom_uv_lock";
    bool on = cvars->GetFloat(name) != 0;
    if (on)
      ImGui::PushStyleColor(ImGuiCol_Button, uiActiveToolColor());
    toolFlow(toolWidth);
    if (FteIcons::button(uv ? "##UV" : "##TL",uv?12:11,toolSize))
      cvars->SetFloat(name, !on);
    runUiRecordGlobal(uv?"tools/UV Lock":"tools/Texture Lock");
    if (on)
      ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip(
        "%s",
        uv ? "UV Lock (stored preference; advanced transforms pending)"
           : "Texture Lock: keep texture attached while moving");
  }
  ImGui::EndDisabled();
  buildToolbar(toolSize,toolFlow,horizontalTools,compactRail,std::max(1.f,toolsArea.x));
  ImGui::BeginDisabled(modEmbedded);
  auto viewportControls=[&](bool strip){
    auto begin=[&](const char* id,const char* value,float width){
      if(!strip){
        ImGui::SetNextItemWidth(-FLT_MIN);
        return uiToolDropdown([&]{return ImGui::BeginCombo(id,value);});
      }
      width=std::min(width,std::max(1.f,toolsArea.x));
      toolFlow(width);
      return uiToolValueCombo(id,value,{width,toolHeight});
    };
    auto choice=[&](const char* id,int& value,const auto& choices,float minimum){
      float width=minimum*uiScale();
      for(const char* label:choices)
        width=std::max(width,ImGui::CalcTextSize(label).x+20*uiScale());
      if(!begin(id,uiTr(choices[value]),width))return false;
      bool changed=false;
      for(int i=0;i<IM_ARRAYSIZE(choices);++i){
        const bool selected=value==i;
        if(ImGui::Selectable(choices[i],selected)&&!selected){value=i;changed=true;}
        if(selected)ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
      return changed;
    };
    const float grid=cvars->GetFloat("ca_grid");
    char gridLabel[96]{};
    std::snprintf(gridLabel,sizeof gridLabel,"%s %g",uiTr("Grid"),grid);
    char longestGridLabel[96]{};
    std::snprintf(longestGridLabel,sizeof longestGridLabel,"%s 0.125",uiTr("Grid"));
    const float gridWidth=std::max({70*uiScale(),ImGui::CalcTextSize(gridLabel).x+20*uiScale(),
      ImGui::CalcTextSize(longestGridLabel).x+20*uiScale()});
    if(begin("##Grid",gridLabel,gridWidth)){
      for(int i=0;i<12;++i){
        const float step=std::ldexp(1.f,i-3);
        char label[16]{};
        std::snprintf(label,sizeof label,"%g",step);
        if(ImGui::Selectable(label,grid==step))cvars->SetFloat("ca_grid",step);
        if(grid==step)ImGui::SetItemDefaultFocus();
      }
      ImGui::EndCombo();
    }
    runUiRecordGlobal("tools/Grid");
    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",gridLabel);
    const char* views[]={"Perspective","YZ (side)","XZ (front)","XY (top)"};
    int view=std::clamp(int(cvars->GetFloat("ca_brush_view")),0,3);
    if(choice("##View",view,views,100)){
      cancelGesture();
      viewTypes[viewFocus]=view;
      viewActivate(viewFocus);
    }
    runUiRecordGlobal("tools/View");
    if(ImGui::IsItemHovered())
      ImGui::SetTooltip("%s\n%s",uiTr(views[view]),view?"View plane / hold Shift during drag: axis":"XY plane / Alt: Z");
    const char* layouts[]={"1 view","2 views","3 views","4 views"};
    int layoutChoice=std::clamp(viewLayout-1,0,3);
    if(choice("##Layout",layoutChoice,layouts,70))
      viewSetLayout(layoutChoice+1);
    runUiRecordGlobal("tools/Layout");
    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",uiTr(layouts[layoutChoice]));
  };
  if(!horizontalTools&&toolsArea.x<210*uiScale()){
    toolFlow(toolWidth);
    if(compileButton("Grid, View and Layout",1,true,toolSize))ImGui::OpenPopup("##viewport-controls");
    ImGui::SetNextWindowSizeConstraints({220*uiScale(),0},{FLT_MAX,FLT_MAX});
    if(ImGui::BeginPopup("##viewport-controls")){
      viewportControls(false);
      ImGui::EndPopup();
    }
  }else viewportControls(true);
  ImGui::PopStyleVar();
  ImGui::EndDisabled();
  int currentTool = (int)cvars->GetFloat("ftebroom_tool");
  ImGui::BeginDisabled(modEmbedded);
  if(currentTool==0&&!modEmbedded){
    static bool shapeExpanded=false;
    toolFlow(toolWidth);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,toolPadding);
    const bool expanded=compactRail?ImGui::IsPopupOpen("##shape-move"):shapeExpanded;
    if(ImGui::ArrowButtonEx("##shape-move-toggle",expanded?ImGuiDir_Up:ImGuiDir_Down,toolSize)){
      if(compactRail)ImGui::OpenPopup("##shape-move");
      else shapeExpanded=!shapeExpanded;
    }
    ImGui::PopStyleVar();
    runUiRecordGlobal("tools-shape-toggle");
    if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",uiTr("Shape / move"));
    if(compactRail){
      ImGui::SetNextWindowSizeConstraints({330*uiScale(),0},{FLT_MAX,FLT_MAX});
      if(ImGui::BeginPopup("##shape-move")){
        defaultMoveOptions();
        ImGui::EndPopup();
      }
    }else if(shapeExpanded){
      defaultMoveOptions(horizontalTools);
    }
  }
  bool optionsVisible=true;
  if(compactRail) {
    uiToolStripEnd(true);
    optionsVisible=false;
    if(currentTool!=0){
    ImGui::Dummy({0,8*uiScale()});
    toolFlow(toolWidth);
    uiToolStripBegin();
    ImGui::PushStyleColor(ImGuiCol_Button,uiModernPalette().nav);
    if(compileButton("Tool options",1,true,toolSize))ImGui::OpenPopup("##rail-tool-options");
    if(cvars->GetFloat("ftebroom_skip_setup"))entityTestItem("rail_options");
    ImGui::PopStyleColor();
    uiToolStripEnd();
    ImGui::SetNextWindowSizeConstraints({300*uiScale(),0},{390*uiScale(),std::max(100.f,h-80*uiScale())});
    optionsVisible=ImGui::BeginPopup("##rail-tool-options");
    if(optionsVisible)uiSectionHeading("Tool options");
    }
  }
  if(optionsVisible&&currentTool!=0) {
  if(horizontalTools)toolFlow(190*uiScale());else ImGui::Separator();
  if (currentTool == 2)
  {
    ImGui::TextWrapped("Clip");
    if(horizontalTools)toolOptionFlow(200*uiScale());
    int keep = (int)cvars->GetFloat("ftebroom_clip_keep");
    ImGui::SetNextItemWidth(horizontalTools?150 * uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if (uiToolCombo(toolOptionLabel(horizontalTools,"Keep"), &keep, "Front\0Both sides\0Back\0"))
      cvars->SetFloat("ftebroom_clip_keep", keep);
    if(horizontalTools)toolOptionFlow(200*uiScale());
    if (ImGui::Button("Apply (Enter)"))
      command("ftebroom_tool_key apply\n");
    if(horizontalTools)toolOptionFlow(200*uiScale());
    ImGui::Text("Points: %g / 3", cvars->GetFloat("ftebroom_clip_points"));
  }
  else if (currentTool == 3 || currentTool == 16)
  {
    if(ImGui::Button("Pick center"))action("ftebroom_rotate_center pick\n");
    if(cvars->GetFloat("ftebroom_rotate_pick_center"))ImGui::TextWrapped("Click a point in the viewport");
    static float center[3] = {};
    ImGui::SetNextItemWidth(horizontalTools?200:std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    ImGui::InputFloat3(toolOptionLabel(horizontalTools,"Center"), center, "%.2f");
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
      char text[160];
      std::snprintf(
        text,
        sizeof text,
        "ftebroom_rotate_center %.9g %.9g %.9g\n",
        center[0],
        center[1],
        center[2]);
      action(text);
    }
    else if (!ImGui::IsItemActive())
    {
      center[0] = cvars->GetFloat("ftebroom_rotate_center_x");
      center[1] = cvars->GetFloat("ftebroom_rotate_center_y");
      center[2] = cvars->GetFloat("ftebroom_rotate_center_z");
    }
    if(horizontalTools)toolOptionFlow(200*uiScale());
    if (ImGui::Button(currentTool==16?"Reset grid":"Reset center"))
      action(currentTool==16?"ftebroom_grid_rotate reset\n":"ftebroom_rotate_center reset\n");
    if(horizontalTools)toolOptionFlow(200*uiScale());
    float step = cvars->GetFloat(currentTool==16?"ftebroom_grid_rotate_step":"ftebroom_rotate_step");
    ImGui::SetNextItemWidth(horizontalTools?65:std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(currentTool==16) {
      int degrees=std::clamp((int)std::round(step),1,180);
      if(ImGui::InputInt(toolOptionLabel(horizontalTools,"Step (degrees)"),&degrees,0,0))cvars->SetFloat("ftebroom_grid_rotate_step",std::clamp(degrees,1,180));
      step=std::clamp(degrees,1,180);
    } else if(ImGui::InputFloat(toolOptionLabel(horizontalTools,"Angle"), &step, 0, 0, "%.2f") && std::isfinite(step) && step>0 && step<=360)
      cvars->SetFloat("ftebroom_rotate_step",step);
    if(horizontalTools)toolOptionFlow(200*uiScale());
    static int axis = 2;
    ImGui::SetNextItemWidth(horizontalTools?55:std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    uiToolCombo(toolOptionLabel(horizontalTools,"Axis"), &axis, "X\0Y\0Z\0");
    if(horizontalTools)toolOptionFlow(200*uiScale());
    if (ImGui::Button("Apply"))
    {
      char text[200];
      std::snprintf(
        text,
        sizeof text,
        "ftebroom_rotate %d %d %d %.9g %.9g %.9g %.9g\n",
        axis == 0,
        axis == 1,
        axis == 2,
        step,
        center[0],
        center[1],
        center[2]);
      if(currentTool==16)std::snprintf(text,sizeof text,"ftebroom_grid_rotate %d %d\n",axis,(int)std::round(step));
      action(text);
    }
    if(horizontalTools)toolOptionFlow(200*uiScale());
    bool properties = cvars->GetFloat("ftebroom_rotate_entity_properties") != 0;
    if (currentTool!=16 && ImGui::Checkbox("Entity angles", &properties))
      cvars->SetFloat("ftebroom_rotate_entity_properties", properties);
  }
  else if (currentTool == 1)
  {
    ImGui::Text("Brush | %g points", cvars->GetFloat("ftebroom_shape_points"));
    if(horizontalTools)toolOptionFlow(200*uiScale());
    if (ImGui::Button("Create brush (Enter)"))
      command("ftebroom_tool_key apply\n");
    if(horizontalTools)toolOptionFlow(200*uiScale());
    ImGui::TextWrapped(
      "3D faces: click / rectangle / double-click | Shift: extrude polygon");
  }
  else if (currentTool == 5)
  {
    static int mode = 0;
    static float scale[3] = {1, 1, 1};
    ImGui::SetNextItemWidth(horizontalTools?110:std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if (uiToolCombo(toolOptionLabel(horizontalTools,"##scale-mode"), &mode, "By factors\0To size\0"))
      scale[0] = scale[1] = scale[2] = mode ? 128.f : 1.f;
    if(horizontalTools)toolOptionFlow(200*uiScale());
    ImGui::SetNextItemWidth(horizontalTools?220:std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    ImGui::InputFloat3(toolOptionLabel(horizontalTools,"##scale-values"), scale, "%.3f");
    if(horizontalTools)toolOptionFlow(200*uiScale());
    if (ImGui::Button("Apply"))
    {
      char text[180];
      std::snprintf(
        text,
        sizeof text,
        "ftebroom_scale %s %.9g %.9g %.9g\n",
        mode ? "size" : "factors",
        scale[0],
        scale[1],
        scale[2]);
      action(text);
    }
    if(horizontalTools)toolOptionFlow(200*uiScale());
    ImGui::TextWrapped("Shift: proportional | Alt: from center");
  }
  else if(currentTool==13||currentTool==14)
  {
    bool spawn=currentTool==14,changed=false;
    if(!spawn){int depth=(int)cvars->GetFloat("ftebroom_polygon_depth");bool keep=cvars->GetFloat("ftebroom_polygon_keep")!=0;
      ImGui::SetNextItemWidth(horizontalTools?110*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));if(ImGui::InputInt(toolOptionLabel(horizontalTools,"Depth (grid steps; 0 = through)"),&depth)){cvars->SetFloat("ftebroom_polygon_depth",std::clamp(depth,0,4096));changed=true;}
      if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Checkbox("Keep cutout",&keep)){cvars->SetFloat("ftebroom_polygon_keep",keep);changed=true;}
    }
    ImGui::TextWrapped(spawn?"Click a planar outline; close it by clicking the first point. Height = grid size.":"Click a planar cut outline; close it by clicking the first point. Drag handles to edit.");
    if(ImGui::Button("Close contour"))command("ftebroom_polygon close\n");if(horizontalTools)toolOptionFlow(200*uiScale());
    if(ImGui::Button(spawn?"Spawn / Enter":"Cut / Enter"))command("ftebroom_polygon apply\n");if(horizontalTools)toolOptionFlow(200*uiScale());
    if(ImGui::Button("Backspace"))command("ftebroom_polygon back\n");if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Button("Reset"))command("ftebroom_polygon reset\n");
    if(changed)command("ftebroom_polygon preview\n");
  }
  else if(currentTool==15)
  {
    int segments=(int)cvars->GetFloat("ftebroom_spin_segments");float flex=cvars->GetFloat("ftebroom_spin_flex"),scale=cvars->GetFloat("ftebroom_spin_scale");bool settings=false;
    ImGui::SetNextItemWidth(horizontalTools?100*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));settings|=ImGui::InputInt(toolOptionLabel(horizontalTools,"Segments"),&segments);
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));settings|=ImGui::DragFloat(toolOptionLabel(horizontalTools,"Flex"),&flex,.01f,-1,1,"%.2f");
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));settings|=ImGui::DragFloat(toolOptionLabel(horizontalTools,"End scale"),&scale,.01f,.05f,8,"%.3f");
    if(settings){char cmd[128];std::snprintf(cmd,sizeof cmd,"ftebroom_spin settings %d %.9g %.9g\n",std::clamp(segments,1,64),std::clamp(flex,-1.f,1.f),std::clamp(scale,.05f,8.f));command(cmd);}
    int mode=(int)cvars->GetFloat("ftebroom_spin_mode"),component=(int)cvars->GetFloat("ftebroom_spin_component");
    ImGui::SetNextItemWidth(horizontalTools?95*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));if(uiToolCombo(toolOptionLabel(horizontalTools,"Drag"),&mode,"Move\0Scale\0Rotate\0"))cvars->SetFloat("ftebroom_spin_mode",mode);
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?75*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));if(uiToolCombo(toolOptionLabel(horizontalTools,"Constraint"),&component,"All\0X\0Y\0Z\0"))cvars->SetFloat("ftebroom_spin_component",component);
    static float values[2][3]{};const char* labels[]={"Endpoint offset","End rotation"};const char* ops[]={"point","rotation"};const char* names[2][3]={{"ftebroom_spin_x","ftebroom_spin_y","ftebroom_spin_z"},{"ftebroom_spin_rx","ftebroom_spin_ry","ftebroom_spin_rz"}};
    for(int i=0;i<2;i++){
      ImGui::SetNextItemWidth(horizontalTools?260*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));ImGui::InputFloat3(toolOptionLabel(horizontalTools,labels[i]),values[i],"%.3f");
      if(ImGui::IsItemDeactivatedAfterEdit()){char cmd[160];std::snprintf(cmd,sizeof cmd,"ftebroom_spin %s %.9g %.9g %.9g\n",ops[i],values[i][0],values[i][1],values[i][2]);command(cmd);}
      else if(!ImGui::IsItemActive())for(int a=0;a<3;a++)values[i][a]=cvars->GetFloat(names[i][a]);
    }
    ImGui::BeginDisabled(!cvars->GetFloat("ftebroom_spin_valid"));if(ImGui::Button("Apply Spin"))command("ftebroom_spin apply\n");ImGui::EndDisabled();
    if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Button("Default"))command("ftebroom_spin reset\n");if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Button("Cancel Spin"))command("ftebroom_spin cancel\n");
    ImGui::TextWrapped("Drag the endpoint | Alt: vertical | Ctrl: grid | Ctrl+Z/Y: settings history");
  }
  else if(currentTool==12)
  {
    int axis=(int)cvars->GetFloat("ftebroom_bend_axis"),segments=(int)cvars->GetFloat("ftebroom_bend_segments"),subdivisions=(int)cvars->GetFloat("ftebroom_bend_subdivisions");
    bool joints=cvars->GetFloat("ftebroom_bend_joints")!=0,settings=false;
    ImGui::SetNextItemWidth(horizontalTools?65*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));settings|=uiToolCombo(toolOptionLabel(horizontalTools,"Axis"),&axis,"X\0Y\0Z\0");
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));settings|=ImGui::InputInt(toolOptionLabel(horizontalTools,"Path segments"),&segments);
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));settings|=ImGui::InputInt(toolOptionLabel(horizontalTools,"Subdivisions"),&subdivisions);
    settings|=ImGui::Checkbox("Keep joints",&joints);
    if(settings){char cmd[160];std::snprintf(cmd,sizeof cmd,"ftebroom_bend settings %d %d %d %d\n",axis,std::clamp(segments,1,32),std::clamp(subdivisions,0,6),int(joints));command(cmd);}
    if(horizontalTools)toolOptionFlow(200*uiScale());int mode=(int)cvars->GetFloat("ftebroom_bend_mode"),component=(int)cvars->GetFloat("ftebroom_bend_component");
    ImGui::SetNextItemWidth(horizontalTools?95*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));if(uiToolCombo(toolOptionLabel(horizontalTools,"Drag"),&mode,"Move\0Scale\0Rotate\0"))cvars->SetFloat("ftebroom_bend_mode",mode);
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?75*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));if(uiToolCombo(toolOptionLabel(horizontalTools,"Constraint"),&component,"All\0X\0Y\0Z\0"))cvars->SetFloat("ftebroom_bend_component",component);
    int handle=(int)cvars->GetFloat("ftebroom_bend_handle");ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(ImGui::InputInt(toolOptionLabel(horizontalTools,"Control point"),&handle))command(("ftebroom_bend handle "+std::to_string(std::clamp(handle,0,segments))+"\n").c_str());
    static float values[3][3]{};const char* keys[]={"point","scale","rotation"};const char* labels[]={"Position","Scale","Rotation (degrees)"};
    for(int i=0;i<3;++i){ImGui::SetNextItemWidth(horizontalTools?260*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));ImGui::InputFloat3(toolOptionLabel(horizontalTools,labels[i]),values[i],"%.3f");
      if(ImGui::IsItemDeactivatedAfterEdit()){char cmd[160];std::snprintf(cmd,sizeof cmd,"ftebroom_bend %s %.9g %.9g %.9g\n",keys[i],values[i][0],values[i][1],values[i][2]);command(cmd);}
      else if(!ImGui::IsItemActive()){char value[160];cvars->GetString((std::string("ftebroom_bend_")+keys[i]).c_str(),value,sizeof value);std::sscanf(value,"%f %f %f",&values[i][0],&values[i][1],&values[i][2]);}
    }
    ImGui::BeginDisabled(!cvars->GetFloat("ftebroom_bend_valid"));if(ImGui::Button("Apply Bend"))command("ftebroom_bend apply\n");ImGui::EndDisabled();
    if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Button("Reset path"))command("ftebroom_bend reset\n");if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Button("Cancel Bend"))command("ftebroom_bend cancel\n");
  }
  else if(currentTool==11)
  {
    int mode=(int)cvars->GetFloat("ftebroom_sculpt_mode");
    ImGui::SetNextItemWidth(horizontalTools?110*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(uiToolCombo(toolOptionLabel(horizontalTools,"Mode"),&mode,"Raise\0Lower\0Smooth\0"))cvars->SetFloat("ftebroom_sculpt_mode",mode);
    float radius=cvars->GetFloat("ftebroom_sculpt_radius"),intensity=cvars->GetFloat("ftebroom_sculpt_intensity");
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?95*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(ImGui::DragFloat(toolOptionLabel(horizontalTools,"Radius"),&radius,1,1,4096,"%.1f"))cvars->SetFloat("ftebroom_sculpt_radius",std::clamp(radius,1.f,4096.f));
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?95*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(ImGui::DragFloat(toolOptionLabel(horizontalTools,"Intensity"),&intensity,.1f,.1f,1024,"%.1f"))cvars->SetFloat("ftebroom_sculpt_intensity",std::clamp(intensity,.1f,1024.f));
    bool protect=cvars->GetFloat("ftebroom_sculpt_prevent_collapse")!=0;
    if(ImGui::Checkbox("Prevent collapse",&protect))cvars->SetFloat("ftebroom_sculpt_prevent_collapse",protect);
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::TextWrapped("Drag over existing vertices | Esc: cancel stroke");
    ImGui::TextWrapped("A large flat face has no vertices in its middle. Increase Radius to reach its corners, or select it and subdivide it first.");
    if(ImGui::Button("Subdivide selected brushes...")){generatorWindow=6;generatorPreview=false;}
  }
  else if(currentTool==plantBrushTool)
  {
    if(placementButton("Plant Brush","plant-brush/tools"))plantBrushShow();
  }
  else if(currentTool==4)
  {
    bool rebuild=false;
    int segments=(int)cvars->GetFloat("ftebroom_sweep_segments"),iterations=(int)cvars->GetFloat("ftebroom_sweep_iterations");
    ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(ImGui::InputInt(toolOptionLabel(horizontalTools,"Segments"),&segments)){cvars->SetFloat("ftebroom_sweep_segments",std::clamp(segments,1,64));rebuild=true;}
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?90*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(ImGui::InputInt(toolOptionLabel(horizontalTools,"Iterations"),&iterations)){cvars->SetFloat("ftebroom_sweep_iterations",std::clamp(iterations,1,32));rebuild=true;}
    char path[32];cvars->GetString("ftebroom_sweep_path",path,sizeof path);
    int mode=std::string(path)=="arc"?1:(std::string(path)=="sbend"?2:0);
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?95*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    if(uiToolCombo(toolOptionLabel(horizontalTools,"Path"),&mode,"Straight\0Arc\0S-bend\0")){cvars->SetString("ftebroom_sweep_path",mode==1?"arc":(mode==2?"sbend":"straight"));rebuild=true;}
    bool integer=cvars->GetFloat("ftebroom_sweep_integer")!=0;
    if(ImGui::Checkbox("Snap to integer grid",&integer)){cvars->SetFloat("ftebroom_sweep_integer",integer);rebuild=true;}
    if(horizontalTools)toolOptionFlow(200*uiScale());if(ImGui::Button("Reset"))command("ftebroom_sweep reset\n");
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::BeginDisabled(cvars->GetFloat("ftebroom_sweep_valid")==0);
    if(ImGui::Button("Perform Sweep (Enter)"))command("ftebroom_sweep apply\n");ImGui::EndDisabled();
    static float offset[3]={0,0,0},scale=1;
    ImGui::SetNextItemWidth(horizontalTools?220*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));
    ImGui::InputFloat3(toolOptionLabel(horizontalTools,"Cap offset"),offset,"%.2f");
    if(ImGui::IsItemDeactivatedAfterEdit())
    {char cmd[180];std::snprintf(cmd,sizeof cmd,"ftebroom_sweep move %.9g %.9g %.9g\n",offset[0],offset[1],offset[2]);command(cmd);}
    else if(!ImGui::IsItemActive()){char value[128];cvars->GetString("ftebroom_sweep_offset",value,sizeof value);std::sscanf(value,"%f %f %f",&offset[0],&offset[1],&offset[2]);}
    if(horizontalTools)toolOptionFlow(200*uiScale());ImGui::SetNextItemWidth(horizontalTools?70*uiScale():std::max(40.f,ImGui::GetContentRegionAvail().x*.58f));ImGui::InputFloat(toolOptionLabel(horizontalTools,"Scale"),&scale,0,0,"%.3f");
    if(ImGui::IsItemDeactivatedAfterEdit()){char cmd[100];std::snprintf(cmd,sizeof cmd,"ftebroom_sweep scale %.9g\n",scale);command(cmd);}
    else if(!ImGui::IsItemActive())scale=cvars->GetFloat("ftebroom_sweep_scale");
    if(rebuild)command("ftebroom_sweep rebuild\n");
  }
  else if (currentTool == 6)
  {
    ImGui::TextWrapped("Shear | Drag a side handle | Alt: vertical | Esc: cancel");
  }
  else if(currentTool==10)
    {
      static int rows=3,columns=3;
      const int currentRows=(int)cvars->GetFloat("ftebroom_patch_rows"),currentColumns=(int)cvars->GetFloat("ftebroom_patch_columns");
      uiSectionHeading("Patch control grid");
      ImGui::BeginDisabled(currentRows<3 || currentColumns<3);
      ImGui::InputInt(toolOptionLabel(horizontalTools,"Rows"),&rows,2,2);
      if(ImGui::IsItemDeactivatedAfterEdit())
        command(("ftebroom_patch_resize 1 "+std::to_string(std::clamp(rows|1,3,31))+"\n").c_str());
      else if(!ImGui::IsItemActive()) rows=currentRows;
      ImGui::InputInt(toolOptionLabel(horizontalTools,"Columns"),&columns,2,2);
      if(ImGui::IsItemDeactivatedAfterEdit())
        command(("ftebroom_patch_resize 0 "+std::to_string(std::clamp(columns|1,3,31))+"\n").c_str());
      else if(!ImGui::IsItemActive()) columns=currentColumns;
      ImGui::EndDisabled();
      ImGui::TextWrapped("Increase preserves the surface. Decrease approximates it. Delete does not remove control points.");
    }
  else if (currentTool >= 7 && currentTool <= 9)
  {
    ImGui::Text(
      "%s | %g selected",
      modalNames[currentTool],
      cvars->GetFloat("ftebroom_handle_count"));
    if(horizontalTools)toolOptionFlow(200*uiScale());
    ImGui::TextWrapped(
      "Drag handles | Ctrl: toggle | Alt: vertical | Delete: remove | Esc: cancel");
  }
  else
  {
    ImGui::Text("%s | framework only", modalNames[std::clamp(currentTool, 0, 16)]);
    if(horizontalTools)toolOptionFlow(200*uiScale());
    if (currentTool == 1)
      ImGui::Text(
        "Points: %g | Esc clears points", cvars->GetFloat("ftebroom_shape_points"));
    else
      ImGui::TextWrapped("Geometry editing is scheduled in a later task");
  }
  if(compactRail)ImGui::EndPopup();
  }
  if(horizontalTools)ImGui::PopStyleVar();
  if(!compactRail)uiToolStripEnd();
  if(horizontalTools&&!toolsWindow->SkipItems){
    const float contentHeight=toolsWindow->DC.CursorMaxPos.y+toolsWindow->Scroll.y-toolsWindow->Pos.y+toolsWindow->WindowPadding.y;
    uiToolsFitHeight(toolsWindow,contentHeight,uiScale());
    if(runUiLive)runUiGlobalRects["tools-layout"]={{"horizontal",true},{"contentHeight",contentHeight},{"x",toolsWindow->Pos.x},{"y",toolsWindow->Pos.y},{"height",toolsWindow->Size.y},{"width",toolsWindow->Size.x},{"scrollX",toolsWindow->ScrollMax.x},{"scrollY",toolsWindow->ScrollMax.y}};
  }
  ImGui::End();
  if (selectMapTab)
    ImGui::SetNextWindowFocus();
  if(uiSoftPanelBegin("Map",nullptr,uiPanelFlags()))mapInspector();
  ImGui::End();
  entityPanel();
  if (
    selectMaterialTab
    || (cvars->GetFloat("ftebroom_test_material_tab") && cvars->GetFloat("ftebroom_skip_setup")))
    ImGui::SetNextWindowFocus();
  materialDropVisible=false;
  if (uiSoftPanelBegin("Face",nullptr,uiPanelFlags()))
    materialBrowser();
  ImGui::End();
  if (!jamEditing()) plantBrushPanel();
  selectMapTab = selectMaterialTab = false;
  char selectionStatus[192]={}, statusText[512]={};
  cvars->GetString("ftebroom_selection_status",selectionStatus,sizeof selectionStatus);
  if(selectionStatus[0])
    std::snprintf(statusText,sizeof statusText,"%s",selectionStatus);
  else
    std::snprintf(statusText,sizeof statusText,uiTr("%s | Grid %g | Selected: %g | %s"),
      modalNames[std::clamp(currentTool,0,plantBrushTool)],
      cvars->GetFloat("ca_grid"),cvars->GetFloat("ftebroom_selection_count"),
      currentTool==plantBrushTool?uiTr("Drag on a surface in the 3D view."):
      sceneDrag?(altHeld?"Z constraint | Esc cancels":"XY constraint | Esc cancels"):
      currentTool==2?"Place 2 or 3 points | Enter applies | Ctrl+Enter changes side | Esc removes last point":
      "Click selects | Drag creates / moves | Shift+Esc exits tool");
  if(!uiStatusInFiles || jamEditing()){
    auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove;
    if(softChrome)flags|=ImGuiWindowFlags_NoBackground;
    ImGui::SetNextWindowDockID(uiStatusDock,ImGuiCond_Always);
    if(!uiStatusDock){
      flags|=ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoSavedSettings;
      ImGui::SetNextWindowPos({margin,statusY});
      ImGui::SetNextWindowSize({std::max(1.f,w-2*margin),statusHeight});
    }
    if(ImGui::Begin(uiStatusName,nullptr,flags)){
      if(softChrome)
        uiSoftSurface(ImGui::GetBackgroundDrawList(),ImGui::GetCurrentWindow()->Rect(),11*uiScale());
      browserQaWindow("files/standalone-status");
      editorStatusLine(statusText,selectionStatus[0]!=0);
    }
    ImGui::End();
  }
  issuesPanel();
  viewOptionsPanel();
  if (!jamEditing()) runPanel();
  runMissingPanel();
  if (!jamEditing()) {buildPanel();bspModelPanel();}
  else cvars->SetString("ftebroom_brush_model_preview","");
  ImGui::EndDisabled();
  runUiConfirmClose();
  buildOverlay();
  buildLeakDialog();
  modControlsPanel();
  ImGui::BeginDisabled(modEmbedded);
  if (!jamEditing()) placementTick();
  sceneContextPanel();
  documentFileBrowser();
  documentDialogs();
  jamEditorDialog();
  if (!jamEditing()) recentPanel();
  jamQaTick();
  cameraPositionDialog();
  selectLineDialog();
  replaceMaterialDialog();
  moveObjectsDialog();
  actionReferenceWindow();
  static int chosenProfile=-1;
  if (preferencesRequest)
  {
    chosenProfile=gameProfile;uiResolutionRead();
    ImGui::OpenPopup("Preferences");
    preferencesRequest = false;
  }
  if (uiDialog("Preferences", {640, 620}))
  {
    if(ImGui::BeginTabBar("Preference pages"))
    {
    if(ImGui::BeginTabItem("View",nullptr,preferencesAppearanceRequest?ImGuiTabItemFlags_SetSelected:0))
    {
    preferencesAppearanceRequest=false;
    uiPreferences();
    if(ImGui::CollapsingHeader("Resolution"))uiResolutionControls();
    if(ImGui::CollapsingHeader("Brightness"))displayBrightnessControls();
    if(ImGui::CollapsingHeader("Service materials"))serviceOpacityControls();
    bool legacy = cvars->GetFloat("ftebroom_drag_mode") != 0;
    if (ImGui::Checkbox("Drag unselected brushes to move (legacy)", &legacy))
      cvars->SetFloat("ftebroom_drag_mode", legacy);
    bool wheelGrid = cvars->GetFloat("ftebroom_wheel_grid") != 0;
    if (ImGui::Checkbox("Plain wheel changes grid (legacy)", &wheelGrid))
      cvars->SetFloat("ftebroom_wheel_grid", wheelGrid);
    bool wheelInvert = cvars->GetFloat("ftebroom_wheel_invert") != 0;
    if (ImGui::Checkbox("Invert wheel direction", &wheelInvert))
      cvars->SetFloat("ftebroom_wheel_invert", wheelInvert);
    bool hover = cvars->GetFloat("ftebroom_hover_highlight") != 0;
    if (ImGui::Checkbox("Highlight hovered objects", &hover))
      cvars->SetFloat("ftebroom_hover_highlight", hover);
    bool dimensions = cvars->GetFloat("ftebroom_selection_dimensions") != 0;
    if (ImGui::Checkbox("Show selection dimensions", &dimensions))
      cvars->SetFloat("ftebroom_selection_dimensions", dimensions);
    bool spikes = cvars->GetFloat("ftebroom_selection_spikes") != 0;
    if (ImGui::Checkbox("Show alignment guides on hover", &spikes))
      cvars->SetFloat("ftebroom_selection_spikes", spikes);
    viewPreferences();
    float gridOpacity=cvars->GetFloat("ftebroom_grid_alpha");
    if(ImGui::SliderFloat("Grid brightness",&gridOpacity,0,1))cvars->SetFloat("ftebroom_grid_alpha",gridOpacity);
    ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Mouse"))
    {
    cameraPreferences();
    ImGui::EndTabItem();
    }
    bool colorsTab=ImGui::BeginTabItem("Colors");runUiRecordGlobal("preferences-colors-tab");
    if(colorsTab)
    {
      for(auto setting:{std::pair{"2D brush edges","ftebroom_color_brush_edges"},std::pair{"3D brush edges","ftebroom_color_brush_edges_3d"},std::pair{"2D viewport background","ftebroom_color_2d_background"},std::pair{"3D background without sky","ftebroom_color_3d_background"},std::pair{"2D grid","ftebroom_grid_color_2d"},std::pair{"3D grid","ftebroom_grid_color"},std::pair{"Entity bounds","ftebroom_color_entity_bounds"},std::pair{"Entity links","ftebroom_color_entity_links"},std::pair{"Selected entity links","ftebroom_color_selected_entity_links"},std::pair{"Selected geometry","ftebroom_color_selected"},std::pair{"Locked geometry","ftebroom_color_locked"},std::pair{"Hovered geometry","ftebroom_color_hover"}})
      {
        char text[128]={};float color[3]={};cvars->GetString(setting.second,text,sizeof text);std::sscanf(text,"%f %f %f",&color[0],&color[1],&color[2]);
        if(ImGui::ColorEdit3(setting.first,color)){std::snprintf(text,sizeof text,"%.6g %.6g %.6g",color[0],color[1],color[2]);cvars->SetString(setting.second,text);if(!std::strcmp(setting.second,"ftebroom_color_entity_bounds"))cvars->SetFloat("ftebroom_entity_bounds_class_colors",0);preferencesSave();}
        runUiRecordGlobal(std::string("preference-color-")+setting.second);
      }
      bool classColors=cvars->GetFloat("ftebroom_entity_bounds_class_colors")!=0;
      if(ImGui::Checkbox("Use entity class colors for bounds",&classColors))cvars->SetFloat("ftebroom_entity_bounds_class_colors",classColors);
      ImGui::EndTabItem();
    }
    bool profileTab=!jamEditing() && ImGui::BeginTabItem("Game profile");if(!jamEditing())runUiRecordGlobal("preferences-profile-tab");if(profileTab)
    {
      int& chosen=chosenProfile;if(chosen<0)chosen=gameProfile;
      ImGui::Text("Active: %s",gameProfileName());
      ImGui::Combo("Profile",&chosen,gameProfileNames);runUiRecordGlobal("preferences-profile-combo");
      ImGui::TextWrapped("Switching closes the current map and opens the selected game's starter scene. Unsaved changes can be saved first.");
      ImGui::BeginDisabled(chosen==gameProfile||assetsLoading||gameProfileLocked);
      bool switchProfile=ImGui::Button("Switch profile");runUiRecordGlobal("preferences-profile-switch");if(switchProfile && preferencesSave()){documentRequest("__profile:"+std::to_string(chosen));ImGui::CloseCurrentPopup();}
      ImGui::EndDisabled();
      ImGui::TextWrapped("Authoring directory: %s",*baseq3?baseq3:"Not configured");
      ImGui::BeginDisabled(assetsLoading||(chosen!=gameProfile&&gameProfileLocked));
      bool openResources=ImGui::Button("Game / resources...");runUiRecordGlobal("preferences-profile-resources");
      if(openResources && shortcutConflicts().empty() && preferencesSave()){
        if(chosen!=gameProfile)documentRequest("__profile:"+std::to_string(chosen)+":resources");else setupNeeded=true;
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndDisabled();
      ImGui::EndTabItem();
    }
    if(!jamEditing() && ImGui::BeginTabItem("Backups"))
    {
    preferencesBackups();
    ImGui::EndTabItem();
    }
    bool keyboardTab=ImGui::BeginTabItem("Keyboard");runUiRecordGlobal("preferences-keyboard-tab");if(keyboardTab){preferencesKeyboard();ImGui::EndTabItem();}
    if(ImGui::BeginTabItem("Update"))
    {
      ImGui::Text("ReyondBroom %s",editorVersion().c_str());
      ImGui::TextLinkOpenURL("Check published releases","https://github.com/reyond9079/ReyondBroom/releases");
      updatePanel();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
    }
    if(!preferenceError.empty())ImGui::TextWrapped("%s",preferenceError.c_str());
    bool canClosePreferences=shortcutConflicts().empty() && captureShortcut.empty();
    ImGui::BeginDisabled(!canClosePreferences);
    bool closePreferences=ImGui::Button("Close");runUiRecordGlobal("preferences-close");
    if ((closePreferences || ImGui::IsKeyPressed(ImGuiKey_Escape)) && canClosePreferences && preferencesSave())
      ImGui::CloseCurrentPopup();
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  ImGui::EndDisabled();
  popupOpen = ImGui::IsPopupOpen(
    nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  tracePanel();
  terrainPanel();
  if (!jamEditing()) {
    shaderPackPanel();
    modFilesPanel(statusText,selectionStatus[0]!=0);
    modelViewerPanel();bbBenchTick();plantPanel();characterPanel();worldPanel();textureStudioPanel();
    plantBrushHover();
    pluginsPanel();pluginPreviewDraw();
    textureFolderPanel();prefabPanel();
  } else {
    modFilesVisible=false;
    modelCueStop();
    if (soundStudio.playing || soundStudio.queued) soundStudioStop();
    if (soundStudio.control) soundStudio.control->cancelled=true;
    soundStudio.playWhenReady=false;
  }
  softLightGalleryPanel();
  symmetryPanel();generatorPanel();arrayPanel();settlePanel();spawnMasterPanel();unityPanel();entityListPanel();
  importDialog();
  desktopAttach();
  uiFullscreenTick();
  uiResolutionDialog();
#ifndef _WIN32
  linuxPlatformTestPanel();
#endif
  uiCursorUpdate(sceneLook||modelEditCameraCaptured||modCaptured,uiCursorPercent/100.f);
  uiReachableWindows();
  if(brushNudgeRepeat.key)
    tickBrushNudge(input->HasMenuFocus() && !popupOpen && !io.WantTextInput &&
      !sceneDrag && !sceneLook && !viewSplitDrag && !modEmbedded && !pluginViewportCapture &&
      !runUiNavigation() && !plantFocused() && !worldArchitectFocused() && !textureStudioFocused() &&
      !imageEditUI.focused && !(soundEditorOpen && soundState.focused) &&
      viewHit(lastX,lastY)==viewFocus && !uiBlocksScene(lastX,lastY));
  cvars->SetFloat("ftebroom_text_input",io.WantTextInput&&input->HasMenuFocus()&&!sceneLook&&!modelEditCameraCaptured&&!modCaptured);
  placementWriteQa();
  browser132QaWrite();
  runUiWriteLive(); // Include widgets drawn after Compile, such as Preferences.
  render();
  modEmbedTick(w,h);
  uiSaveLayout();
}
static qboolean QDECL
event(int type, int key, int unicode, float x, float y, float w, float h)
{
  initialize();
  if(type==2 && key==brushNudgeRepeat.key)brushNudgeRepeat={};
  auto& io = ImGui::GetIO();
  const bool inJam = jamModeActive() || (recentWindow&&recentStage==WelcomeStage::Updates&&welcomeCheckingAutomatically());
  if(runUiLive&&(type==1||type==2)){
    if(runUiInputTrace.size()>=100)runUiInputTrace.erase(runUiInputTrace.begin());
    runUiInputTrace.push_back({{"type",type},{"key",key},{"unicode",unicode},{"ctrlCode",input->GetKeyCode("ctrl",nullptr)},{"backspaceCode",input->GetKeyCode("backspace",nullptr)},{"ctrl",io.KeyCtrl},{"active",ImGui::GetActiveID()},{"nav",runUiNavigation()}});
  }
  if(!inJam && modelEditorInput(type,key,x,y)){
    if(type==0){io.AddMousePosEvent(modelEditCameraCursor.x,modelEditCameraCursor.y);panel(w,h);}
    return qtrue;
  }
  // Restore absolute mode only after our existing menu regains focus.
  if (cameraCursorPending && input->HasMenuFocus())
  {
    input->SetMenuFocus(qtrue, "", 0, 0, 1);
    cameraCursorPending = false;
    io.AddMousePosEvent(lastX, lastY);
  }
  // Engine patch delivers unbounded relative deltas as event type 3.
  if (type == 3)
  {
    if (inJam) return qtrue;
    if(modEmbedded && modCaptured){modMouseX+=x;modMouseY+=y;return qtrue;}
    if (sceneLook)
    {
      if (cameraButton == 1)
      {
        sceneContextDX += x;
        sceneContextDY += y;
        if (sceneContextDX * sceneContextDX + sceneContextDY * sceneContextDY >= 16)
          sceneContextCandidate = false;
      }
      cameraInput(cameraButton == 2 ? "pan" : "look", x, y);
    }
    return qtrue;
  }
  if (sceneLook)
  {
    x = lastX;
    y = lastY;
  }
  io.AddMousePosEvent(x, y);
  cvars->SetFloat("ftebroom_mouse_x", x);
  cvars->SetFloat("ftebroom_mouse_y", y);
  viewCompute(w, h);
  if (viewSplitDrag && type == 0)
  {
    if (viewSplitDrag == 1)
      viewSplitX = std::clamp((x - viewArea.x) / std::max(16.f, viewArea.w), .2f, .8f);
    else
      viewSplitY = std::clamp((y - viewArea.y) / std::max(16.f, viewArea.h), .2f, .8f);
    viewCompute(w, h);
  }
  if (type == 2 && key == mouseKeys[0] && viewSplitDrag)
  {
    viewSplitDrag = 0;
    viewSave();
    io.AddMouseButtonEvent(0, false);
    return qtrue;
  }
  if (
    type == 1 && key == mouseKeys[0] && !inJam && !popupOpen && !sceneDrag && !sceneLook
    && !uiBlocksScene(x, y))
  {
    viewSplitDrag = viewDivider(x, y, w, h);
    if (viewSplitDrag)
      return qtrue;
  }
  int hit = viewHit(x, y);
  bool inScene = !inJam && hit >= 0 && !popupOpen && !viewSplitDrag
                 && !uiBlocksScene(x, y, type == 2 && key == mouseKeys[0]);
  if(type==1||type==2){
    bool down=type==1;int mask=key==mouseKeys[0]?1:key==mouseKeys[1]?2:key==mouseKeys[2]?4:0;
    if(mask){if(down){pluginButtonsDown|=mask;pluginButtonsPressed|=mask;}else{pluginButtonsDown&=~mask;pluginButtonsReleased|=mask;}}
    for(int digit=0;digit<10;digit++){char name[2]={char('0'+digit),0};if(key==input->GetKeyCode(name,nullptr)){if(down)pluginDigitKeys|=1u<<digit;else pluginDigitKeys&=~(1u<<digit);}}
    if(!inJam&&pluginViewportCapture&&key==input->GetKeyCode("escape",nullptr)){if(down)pluginViewportRelease(true);return qtrue;}
    if(pluginViewportCapture&&inScene&&!io.WantTextInput){
      if((mask==1||mask==2)&&!(mask==2&&altHeld)){io.AddMouseButtonEvent(mask==1?0:1,down);return qtrue;}
      if(key==input->GetKeyCode("1",nullptr)||key==input->GetKeyCode("3",nullptr))return qtrue;
    }
  }
  if(!inJam && type==1 && key==input->GetKeyCode("escape",nullptr)
     && cvars->GetFloat("ftebroom_bsp_preview") && !textureStudioFocused() && !popupOpen && !io.WantTextInput && captureShortcut.empty()) {
    cameraEnd();buildEdit();return qtrue;
  }
  if(!inJam && modEmbedded && (type==1 || type==2)) {
    if(modControlCapture>=0){if(type==1 && key>0 && key<1024){
      if(key!=input->GetKeyCode("escape",nullptr)){int previous=modControls[modControlCapture].key;for(auto& binding:modControls)if(binding.key==key)binding.key=previous;modControls[modControlCapture].key=key;}
      modControlCapture=-1;}return qtrue;}
    if(key==input->GetKeyCode("escape",nullptr)){if(type==1){if(modMenuOpen)modMenuOpen=false;else modOpenControls();}return qtrue;}
  }
  if(!inJam && modEmbedded && modPlay && (type==1 || type==2)){
    if(cvars->GetFloat("ftebroom_test_mod_input")){char trace[96];std::snprintf(trace,sizeof trace,"FTEBROOM_MOD_KEY %d %d captured=%d\n",key,type,modCaptured?1:0);core->Print(trace);}
    if(modCaptured){
      if(key==input->GetKeyCode("escape",nullptr)){if(type==1)modReleaseInput();return qtrue;}
      modQueueKey(key,unicode,type==1);return qtrue;
    }
    if(inScene && !modMenuOpen && type==1 && key==mouseKeys[0]){
      lastX=x;lastY=y;modCaptured=true;sceneLook=true;
      cvars->SetFloat("ftebroom_camera_captured",1);
      input->SetMenuFocus(qtrue,nullptr,0,0,1);return qtrue;
    }
    if(inScene)return qtrue;
  }
  if (inScene && !sceneDrag && !sceneLook && (!io.WantTextInput||(type==1&&key==mouseKeys[1])))
  {
    if (type == 1 && (key == mouseKeys[0] || key == mouseKeys[1] || key == mouseKeys[2]))
      viewFocusArmed = true;
    if (viewFocusArmed)
      viewActivate(hit);
  }
  pointerView = viewFocus;
  if (type == 0)
  {
    if (!sceneLook)
    {
      lastX = x;
      lastY = y;
    }
    panel(w, h);
  }
  if (type == 1 || type == 2)
  {
    bool down = type == 1;
    if (key == input->GetKeyCode("shift", nullptr))
    {
      shiftHeld = down;
      cvars->SetFloat("ftebroom_shift", down);
    }
    if (key == input->GetKeyCode("ctrl", nullptr))
    {
      ctrlHeld = down;
      cvars->SetFloat("ftebroom_ctrl", down);
    }
    for (int i = 0; i < 5; i++)
      if (key == mouseKeys[i])
        io.AddMouseButtonEvent(i, down);
    if (key == input->GetKeyCode("alt", nullptr))
    {
      // Flush the last constrained sample before releasing Alt, even if mouse
      // movement and key-up arrive between two rendered frames.
      if(!down&&altHeld&&sceneDrag)pointer("move",x,y);
      altHeld = down;
      io.AddKeyEvent(ImGuiMod_Alt, down);
      cvars->SetFloat("ftebroom_alt", down);
    }
    if(!inJam&&tourActive&&tourKey(key,down,inScene,hit))return qtrue;
    if (!inJam&&preferencesCaptureKey(key,down)) return qtrue;
    if (modEmbedded && inScene && key == mouseKeys[0])return qtrue;
    if (key == mouseKeys[0])
    {
      if(!down && inScene)if(auto payload=ImGui::GetDragDropPayload();payload&&payload->IsDataType("FTEBROOM_MATERIAL")) {
        viewActivate(hit);sceneDrag=false;
        auto material=std::string((const char*)payload->Data);selectedMaterial=material;
        if(material.rfind("textures/",0)==0)material.erase(0,9);
        cvars->SetString("ca_newbrushtexture",material.c_str());
        command(("ftebroom_material_drop "+organizationQuote(material)+" "+std::to_string(x)+" "+std::to_string(y)+"\n").c_str());return qtrue;
      }
      if(!down && inScene)if(auto payload=ImGui::GetDragDropPayload();payload&&payload->IsDataType("FTEBROOM_PREFAB")) {
        try {if(payload->DataSize==sizeof(int)*2){auto ids=(const int*)payload->Data;viewActivate(hit);prefabInsert(ids[0],ids[1],x,y);}}
        catch(const std::exception& e){prefabError=e.what();}return qtrue;
      }
      if(!down && inScene)if(auto payload=ImGui::GetDragDropPayload();payload&&payload->IsDataType("FTEBROOM_MOD_FILE")) {
        try {
          auto path=std::filesystem::u8path((const char*)payload->Data);modFileValidate(path);auto ext=path.extension().u8string();std::transform(ext.begin(),ext.end(),ext.begin(),::tolower);
          if(ext==".map"){viewActivate(hit);modFileImportMap(path,x,y);}
          if(ext==".bbmodel"){bbOpen(path.u8string());}else if(modelFile(path)||ext==".bsp") {viewActivate(hit);auto relative=modFileModelPath(path);command(modelDropText(path,x,y).c_str());}
        }catch(const std::exception& e){modFilesError=e.what();}return qtrue;
      }
      if (!down && inScene)
        if (
          auto payload = ImGui::GetDragDropPayload();
          payload && payload->IsDataType("FTE_ENTITY"))
        {
          viewActivate(hit);
          char query[1024];
          std::snprintf(
            query,
            sizeof query,
            "ftebroom_entity_drop %s %g %g\n",
            organizationQuote((const char*)payload->Data).c_str(),
            x,
            y);
          command(query);
          cvars->SetString("ftebroom_entity_ghost", "");
          return qtrue;
        }
      if (down && inScene && !sceneLook)
      {
        if(plantBrushActive()&&(viewRects[hit].type!=0||!plantBrushBeforeStroke()))return qtrue;
        const auto now = core->GetMilliseconds();
        unsigned interval = 500;
#ifdef _WIN32
        interval = GetDoubleClickTime();
#endif
        const float dx = x - selectionClickX, dy = y - selectionClickY;
        const bool twice =
          selectionClickView == viewFocus && now - selectionClickTime <= interval
          && dx * dx + dy * dy <= 16 && selectionClickCtrl == ctrlHeld
          && selectionClickShift == shiftHeld && selectionClickAlt == altHeld
          && cvars->GetFloat("ftebroom_tool") >= 0
          && cvars->GetFloat("ftebroom_tool") <= 2;
        selectionDownX = x;
        selectionDownY = y;
        if (twice)
        {
          pointer("dblclick", x, y);
          selectionClickView = -1;
        }
        else
        {
          sceneDrag = true;
          pointer("down", x, y);
        }
      }
      if (!down && sceneDrag)
      {
        pointer("up", x, y);
        const float dx = x - selectionDownX, dy = y - selectionDownY;
        selectionClickView = dx * dx + dy * dy < 16 ? viewFocus : -1;
        selectionClickTime = core->GetMilliseconds();
        selectionClickX = x;
        selectionClickY = y;
        selectionClickCtrl = ctrlHeld;
        selectionClickShift = shiftHeld;
        selectionClickAlt = altHeld;
        sceneDrag = false;
      }
    }
    if (key == mouseKeys[1] || key == mouseKeys[2])
    {
      if (down && inScene && (!io.WantTextInput||key==mouseKeys[1]) && !sceneLook)
      {
        cancelGesture();
        sceneLook = true;
        lastX = x;
        lastY = y;
        cameraButton = key == mouseKeys[2] ? 2 : 1;
        if (cameraButton == 1 && !modEmbedded)
          sceneContextBegin(x, y);
        cvars->SetFloat("ftebroom_camera_captured", 1);
        if (cameraButton == 1)
          cameraInput("begin");
        else
          cameraInput("end");
        input->SetMenuFocus(qtrue, nullptr, 0, 0, 1);
      }
      if (
        !down
        && ((key == mouseKeys[1] && cameraButton == 1) || (key == mouseKeys[2] && cameraButton == 2)))
      {
        sceneContextRelease();
        cameraEnd();
        cameraButton = 0;
      }
    }
    if (down && (key == wheelUp || key == wheelDown))
    {
      if(sceneLook&&cameraButton==1)sceneContextCandidate=false;
      if ((inScene || sceneLook) && !sceneDrag && !io.WantTextInput && !popupOpen)
      {
        if (ctrlHeld && !altHeld && !shiftHeld && !sceneLook)
        {
          char drill[128];
          std::snprintf(
            drill,
            sizeof drill,
            "ftebroom_pointer drill %g %g %d %d\n",
            x,
            y,
            key == wheelUp ? 1 : -1,
            viewFocus);
          command(drill);
        }
        else if (
          modEmbedded || sceneLook || shiftHeld
          || (cvars->GetFloat("ca_brush_view") != 0 && !(ctrlHeld && altHeld))
          || (!(ctrlHeld && altHeld) && !cvars->GetFloat("ftebroom_wheel_grid")))
        {
          cameraInput("wheel", 0, 0, key == wheelUp ? 1 : -1);
        }
        else
        {
          char gridCommand[96];
          std::snprintf(
            gridCommand,
            sizeof gridCommand,
            "ftebroom_grid wheel %d %d\n",
            key == wheelUp ? 1 : -1,
            ctrlHeld && altHeld);
          if (!io.WantTextInput)
            command(gridCommand);
        }
      }
      else
        io.AddMouseWheelEvent(0, key == wheelUp ? 1.f : -1.f);
    }
    struct Key
    {
      const char* name;
      ImGuiKey code;
    };
    static const Key keys[] = {
      {"escape", ImGuiKey_Escape},
      {"backspace", ImGuiKey_Backspace},
      {"enter", ImGuiKey_Enter},
      {"tab", ImGuiKey_Tab},
      {"space", ImGuiKey_Space},
      {"del", ImGuiKey_Delete},
      {"ins", ImGuiKey_Insert},
      {"leftarrow", ImGuiKey_LeftArrow},
      {"uparrow", ImGuiKey_UpArrow},
      {"downarrow", ImGuiKey_DownArrow},

      {"rightarrow", ImGuiKey_RightArrow},
      {"home", ImGuiKey_Home},
      {"end", ImGuiKey_End},
      {"ctrl", ImGuiMod_Ctrl},
      {"shift", ImGuiMod_Shift},
      {"a", ImGuiKey_A},
      {"c", ImGuiKey_C},
      {"v", ImGuiKey_V},
      {"x", ImGuiKey_X},
      {"h", ImGuiKey_H},
      {"z", ImGuiKey_Z},
      {"y", ImGuiKey_Y}};
    for (auto k : keys)
      if (key == input->GetKeyCode(k.name, nullptr))
        io.AddKeyEvent(k.code, down);
    if (down && unicode >= 32 && unicode <= 0x10ffff && !(unicode >= 0xd800 && unicode <= 0xdfff) && !sceneLook)
      io.AddInputCharacter((unsigned int)unicode);
    if (!inJam && !soundKeyboardEvent(key, down))
    {
      if (down && textureStudioFocused())
        dispatchFlightKey(key, inScene || sceneLook || textureStudioDocked());
      else if (!down || (!runUiNavigation() && !plantFocused() && !worldArchitectFocused() && !imageEditUI.focused))
        dispatchAction(key, down, inScene, hit, tourActive && tourStep == tourGridStep);
    }
  }
  return qtrue;
}
static void openPanel()
{
  inspector = true;
  input->SetMenuFocus(qtrue, "", 0, 0, 1);
}
static void mapReady()
{
  static std::string loadedAlias;
  entitySelectionEpoch = organizationReadEpoch = -1;
  ++organizationMapEpoch;
  cvars->SetFloat("ftebroom_map_instance",organizationMapEpoch);sceneContextPending=false;
  placementCancel(contextPlacement);placementCancel(plantPlacement);placementCancel(modelPlacement);placementCancel(modelNewPlacement);
  cameraEnd();
  cameraMapReady();
  char loadedName[256];
  if (cvars->GetString("mapname", loadedName, sizeof loadedName))
  {
    auto name = std::filesystem::path(loadedName).stem().string();
    if (safeName(name.c_str()))
    {
      documentUntitled = (name.rfind("_ftebroom_new_", 0) == 0 || name=="_ftebroom_profile_start") || ((name=="start" || name=="start-quake1") && pendingDocumentFile.empty());
      documentName = documentUntitled ? "untitled" : name;
      if (name == pendingDocumentAlias && !pendingDocumentFile.empty())
      {
        documentFile = pendingDocumentFile;
        documentName = documentFile.stem().u8string();
      }
      else if(loadedAlias!=name || documentFile.empty()) {
        documentFile = documentUntitled ? std::filesystem::path{}
                                        : documentPath("maps/" + name + ".map");
        // A mapedit command may load a map from the mounted game's directory
        // or archive. Resolve the read source, rather than the editor's writable
        // game directory, so compilation variables refer to the actual map.
        char source[4096]{};
        if(!documentUntitled&&files->NativePath(("maps/"+name+".map").c_str(),(fs_relative)4,source,sizeof source)){
          auto path=std::filesystem::u8path(source);
          if(ftebroom::pak::exists(path))documentFile=path;
        }
      }
      if(loadedAlias!=name)++documentGeneration;
      loadedAlias=name;
      if(name=="reyond-island-sample"&&gameProfile==1)command("in 0.35 ftebroom_camera_restore 0 -300 180 6 90 0 90\n");
      if(!documentFile.empty())documentName=documentFile.stem().u8string();
      pendingDocumentFile.clear();
      pendingDocumentAlias.clear();
      traceAutoLoad();
      if (recoveryOpening && documentFile == recoveryFile)
      {
        documentUntitled = true;
        documentName = recoverySource.empty() ? "recovered" : recoverySource.stem().u8string();
        documentFile.clear(); recoveryOpening = false;
      }
    }
    std::snprintf(mapName, sizeof mapName, "%s", documentName.c_str());
  }
  if(tourActive){documentUntitled=true;documentFile.clear();documentName="untitled";tourMapReady();}
  jamDocumentLoaded();
  if (jamEditing()) {
    if (pluginViewportCapture) pluginViewportRelease(true);
    if (cvars->GetFloat("ftebroom_tool")==plantBrushTool) command("ftebroom_tool_toggle default\n");
  }
  std::snprintf(mapName, sizeof mapName, "%s", documentName.c_str());
  documentIndexLines(documentFile);
  if(!documentUntitled&&!jamEditing()){recentRemember(documentFile,gameProfile);cacheProjectRemember();}
  if(!documentFile.empty())fileBrowserFolder=documentFile.parent_path();
  cvars->SetString("ftebroom_document_path",documentFile.u8string().c_str());
  cvars->SetString("ftebroom_document_title",documentName.c_str());
  lastBackup = std::chrono::steady_clock::now();
  sceneDrag = sceneLook = false;
  std::fill(std::begin(moveHeld), std::end(moveHeld), false);
  brushNudgeRepeat={};
  ctrlHeld = shiftHeld = altHeld = false;
  cvars->SetFloat("ftebroom_shift", 0);
  cvars->SetFloat("ftebroom_ctrl", 0);
  cvars->SetFloat("ftebroom_alt", 0);
  cvars->SetFloat("ftebroom_forward", 0);
  cvars->SetFloat("ftebroom_right", 0);
  cvars->SetFloat("ftebroom_up", 0);
  openPanel();
  core->Print("ReyondBroom: permanent workspace restored for map.\n");
}
static void profileStartMap(){
  if(!pendingDocumentFile.empty())return;gameProfileLoad();
  if(gameClassic()){
    try{auto scene=mapModsPrepareScene(q1Read(documentPath("maps/start-quake1.map")));std::ofstream(documentPath("maps/_ftebroom_profile_start.map"),std::ios::binary)<<documentMetadata(scene);command("mapedit maps/_ftebroom_profile_start.map\n");}
    catch(const std::exception& error){documentError=error.what();}
  }else command("mapedit maps/start.map\n");
}
// Read-only, opt-in input QA must keep advancing while the console owns focus.
// The normal ImGui snapshots pause there and cannot acknowledge console input.
static void inputQaTick()
{
  if(!ready || !cvars->GetFloat("ftebroom_input_qa") || !input->GetKeyDest)return;
  static uint64_t sequence=0;
#ifdef _WIN32
  const int pid=_getpid();
#else
  const int pid=getpid();
#endif
  try {
    nlohmann::json state{{"pid",pid},{"sequence",++sequence},{"milliseconds",core->GetMilliseconds()},
      {"destination",input->GetKeyDest()}};
    std::ofstream out(documentPath("native-input-live.json"),std::ios::binary);
    out<<state.dump();
  }catch(...){/* QA output never changes editor state or interrupts a frame. */}
}
static void QDECL actionFocusTick(int)
{
  inputQaTick();
  libreTick();shaderPackTick();
  updateTick();
  clipboardPump();
  documentTick();
  // Compiler jobs must advance even while the UI is occluded or another menu owns focus.
  if(ready){mapModsTick();documentWadsTick();mapModsQaTick();runTick();buildTick();modPreviewTick();if(!jamEditing()){pluginsTick();bbImportTick();}}
  if (!ready || input->HasMenuFocus())
    return;
  modelEditorCameraEnd(false);
  if(modCaptured)modReleaseInput();
  ctrlHeld = shiftHeld = altHeld = false;
  std::fill(std::begin(moveHeld), std::end(moveHeld), false);
  brushNudgeRepeat={};
  cvars->SetFloat("ftebroom_ctrl", 0);
  cvars->SetFloat("ftebroom_shift", 0);
  cvars->SetFloat("ftebroom_alt", 0);
  cvars->SetFloat("ftebroom_forward", 0);
  cvars->SetFloat("ftebroom_right", 0);
  cvars->SetFloat("ftebroom_up", 0);
  if (sceneDrag || sceneLook)
  {
    cancelGesture();
    // Do not reclaim menu focus from a console or another menu.
    cameraCursorPending = sceneLook;
    sceneLook = false;
    cvars->SetFloat("ftebroom_camera_captured", 0);
    command("ftebroom_camera_input end 0 0 0 0\n");
  }
  ImGui::GetIO().ClearInputKeys();
}
static void invokeActionCommand()
{
  char id[256];
  commands->Argv(1, id, sizeof id);
  initActions();
  for (auto& a : actions)
    if (std::string(a.id) == id)
    {
      if (actionMatches(a.context, currentActionContext()))
        executeAction(a);
      else
        core->Print("ReyondBroom: action is unavailable in the current context\\n");
      return;
    }
  core->Print("ReyondBroom: unknown action\\n");
}
static void uiActionCommand()
{
  char name[64];
  commands->Argv(1, name, sizeof name);
  initActions();
  std::string cmd = std::string("ftebroom_ui ") + name;
  for (auto& a : actions)
    if (a.command && cmd == a.command)
    {
      executeAction(a);
      return;
    }
}
static void testViewLayout()
{
  if (!cvars->GetFloat("ftebroom_skip_setup") || commands->IsInsecure())
    return;
  auto expect = [](bool ok, const char* name) {
    core->Print(
      (std::string(ok ? "FTEBROOM_LAYOUT_PASS " : "FTEBROOM_LAYOUT_FAIL ") + name + "\n")
        .c_str());
  };
  for (int count = 1; count <= 4; count++)
  {
    viewSetLayout(count);
    viewCompute(1280, 800);
    bool valid = true;
    for (int i = 0; i < count; i++)
    {
      auto r = viewRects[i];
      valid &= r.w > 0 && r.h > 0 && viewHit(r.x + r.w * .5f, r.y + r.h * .5f) == i;
    }
    expect(valid, ("rectangles_" + std::to_string(count)).c_str());
  }
  viewSetLayout(1);
  viewAction("cycle");
  expect(viewTypes[0] == 3, "cycle_single_xy");
  viewAction("cycle");
  viewAction("cycle");
  viewAction("cycle");
  expect(viewTypes[0] == 0, "cycle_single_wrap");
  for(int count=2;count<=4;count++)for(int active=0;active<count;active++){
    viewSetLayout(count);viewActivate(active);
    int before[4];std::copy(viewTypes,viewTypes+4,before);
    viewAction("cycle");
    bool valid=viewTypes[active]!=(before[active]);
    for(int other=0;other<count;other++)if(other!=active)valid&=viewTypes[other]==before[other];
    expect(valid,("cycle_layout_"+std::to_string(count)+"_pane_"+std::to_string(active)).c_str());
    for(int repeat=0;repeat<3;repeat++)viewAction("cycle");
    expect(std::equal(viewTypes,viewTypes+4,before),("cycle_wrap_"+std::to_string(count)+"_pane_"+std::to_string(active)).c_str());
  }
  viewSetLayout(4);
  viewActivate(2);
  viewAction("maximize");
  viewCompute(1280, 800);
  expect(viewRects[2].w == viewArea.w && viewRects[0].w == 0, "maximize");
  viewAction("maximize");
  viewCompute(1280, 800);
  expect(viewRects[0].w > 0 && viewRects[2].w < viewArea.w, "restore");
  viewFocusArmed = true;
  viewActivate(0);
  auto r = viewRects[3];
  event(0, 0, 0, r.x + r.w * .5f, r.y + r.h * .5f, 1280, 800);
  expect(viewFocus == 3, "hover_focus");
  sceneDrag = true;
  auto r0 = viewRects[0];
  event(0, 0, 0, r0.x + 40, r0.y + 40, 1280, 800);
  expect(viewFocus == 3, "drag_focus_locked");
  sceneDrag = false;
  float sx = viewArea.x + viewArea.w * viewSplitX;
  float dividerY = viewArea.y + 40;
  float targetX = viewArea.x + viewArea.w * .65f;
  event(1, mouseKeys[0], 0, sx, dividerY, 1280, 800);
  event(0, 0, 0, targetX, dividerY, 1280, 800);
  event(2, mouseKeys[0], 0, targetX, dividerY, 1280, 800);
  expect(viewSplitX > .55f && !sceneDrag && !viewSplitDrag, "divider_drag");
  viewSplitX = viewSplitY = .5f;
  viewActivate(0);
  viewCompute(1280, 800);
}
static void testFilePath()
{
  if (!cvars->GetFloat("ftebroom_skip_setup") || commands->IsInsecure())
    return;
  char mode[32] = {}, path[4096] = {};
  commands->Argv(1, mode, sizeof mode);
  commands->Argv(2, path, sizeof path);
  if (std::string(mode) == "open")
    documentRequest("@" + std::string(path));
  else if (std::string(mode) == "save")
    documentSave(documentName, false, std::filesystem::u8path(path));
  else if (std::string(mode) == "export")
    documentSave(documentName, false, std::filesystem::u8path(path), true);
  else if (std::string(mode) == "exportcheck")
  {
    const bool ok = std::filesystem::exists(std::filesystem::u8path(path))
                    && documentFile != std::filesystem::u8path(path)
                    && documentError.empty() && !savingDocument;
    core->Print(
      ok ? "FTEBROOM_EXPORT_PASS native_destination_preserves_document\n"
         : "FTEBROOM_EXPORT_FAIL native_destination_preserves_document\n");
  }
  else if (std::string(mode) == "current")
    documentSave(documentName);
  else if (std::string(mode) == "view")
    viewActivate(std::clamp(std::atoi(path), 0, viewLayout - 1));
  else if (std::string(mode) == "name")
    std::snprintf(fileBrowserName, sizeof fileBrowserName, "%s", path);
  else if (std::string(mode) == "browserclick")
  {
    char phase[16]{};
    commands->Argv(3, phase, sizeof phase);
    auto found = fileBrowserTestItems.find(path);
    if (found != fileBrowserTestItems.end())
      event(
        std::atoi(phase), mouseKeys[0], 0, found->second.x, found->second.y, 1280, 800);
    else
      core->Print("FTEBROOM_BROWSER_FAIL missing item\n");
  }
  else if (std::string(mode) == "entityclick")
  {
    auto found = entityTestItems.find(path);
    if (found != entityTestItems.end())
    {
      event(1, mouseKeys[0], 0, found->second.x, found->second.y, 1280, 800);
      event(2, mouseKeys[0], 0, found->second.x, found->second.y, 1280, 800);
    }
    else
      core->Print("FTEBROOM_ENTITY_UI_FAIL missing item\n");
  }
  else if (std::string(mode) == "materialtab") selectMaterialTab=true;
  else if (std::string(mode) == "materialclick") {
    auto found=materialTestItems.find(path);
    if(found!=materialTestItems.end()) {
      event(1,mouseKeys[0],0,found->second.x,found->second.y,1280,800);
      event(2,mouseKeys[0],0,found->second.x,found->second.y,1280,800);
    } else core->Print("FTEBROOM_UI_FAIL missing material field\n");
  }
  else if (std::string(mode) == "state") {
    auto line=std::string("FTEBROOM_PATH_STATE default=")+documentDefaultFolder().u8string()+" map="+documentFile.u8string()+" baseq3="+baseq3+" setup="+(setupNeeded?"1":"0")+"\n";
    core->Print(line.c_str());
  }
  else if (std::string(mode) == "uitext")
    ImGui::GetIO().AddInputCharactersUTF8(path);
  else if (std::string(mode) == "selectiontap")
  {
    auto prefix = std::string("ftebroom_test_pick_") + path;
    float x = cvars->GetFloat((prefix + "_x").c_str()),
          y = cvars->GetFloat((prefix + "_y").c_str());
    event(1, mouseKeys[0], 0, x, y, 1280, 800);
    event(2, mouseKeys[0], 0, x, y, 1280, 800);
  }
  else if (std::string(mode) == "tap")
  {
    char y[32] = {};
    commands->Argv(3, y, sizeof y);
    event(1, mouseKeys[0], 0, std::atof(path), std::atof(y), 1280, 800);
    event(2, mouseKeys[0], 0, std::atof(path), std::atof(y), 1280, 800);
  }
  else if (std::string(mode) == "event")
  {
    char phase[16] = {}, x[32] = {}, y[32] = {};
    commands->Argv(3, phase, sizeof phase);
    commands->Argv(4, x, sizeof x);
    commands->Argv(5, y, sizeof y);
    event(
      std::atoi(phase),
      input->GetKeyCode(path, nullptr),
      0,
      std::atof(x),
      std::atof(y),
      1280,
      800);
  }
  else if (std::string(mode) == "click")
  {
    char y[32] = {}, phase[32] = {};
    commands->Argv(3, y, sizeof y);
    commands->Argv(4, phase, sizeof phase);
    event(std::atoi(phase), mouseKeys[0], 0, std::atof(path), std::atof(y), 1280, 800);
  }
}
static void testCameraInput()
{
  if (!cvars->GetFloat("ftebroom_skip_setup") || commands->IsInsecure())
    return;
  char state[16];
  commands->Argv(1, state, sizeof state);
  event(state[0] == '1' ? 1 : 2, input->GetKeyCode("w", nullptr), 0, 640, 400, 1280, 800);
}
static void testNavigationInput()
{
  if (!cvars->GetFloat("ftebroom_skip_setup") || commands->IsInsecure())
    return;
  auto expect = [](bool ok, const char* name) {
    core->Print(
      (std::string(ok ? "FTEBROOM_NATIVE_CAMERA_PASS " : "FTEBROOM_NATIVE_CAMERA_FAIL ")
       + name + "\n")
        .c_str());
  };
  auto key = [&](const char* name, bool down) {
    event(down ? 1 : 2, input->GetKeyCode(name, nullptr), 0, 640, 400, 1280, 800);
  };
  std::fill(std::begin(moveHeld), std::end(moveHeld), false);
  auto& io = ImGui::GetIO();
  bool oldText = io.WantTextInput;
  io.WantTextInput = true;
  key("q", true);
  key("w", true);
  key("mouse2", true);
  expect(!moveHeld[0] && !moveHeld[4] && !sceneLook, "text_guard");
  key("mouse2", false);
  key("q", false);
  key("w", false);
  io.WantTextInput = false;
  key("shift", true);
  key("w", true);
  expect(moveHeld[0], "shift_flight");
  key("w", false);
  key("shift", false);
  key("alt", true);
  key("q", true);
  expect(moveHeld[4], "alt_vertical_flight");
  key("q", false);
  key("alt", false);
  key("ctrl", true);
  key("x", true);
  expect(!moveHeld[5], "ctrl_guard");
  key("x", false);
  key("ctrl", false);
  sceneContextPending = false;
  key("mouse2", true);
  expect(sceneLook && cameraButton == 1, "right_capture");
  event(3, 0, 0, 4000, -2000, 1280, 800);
  key("mouse2", false);
  expect(!sceneLook, "right_release");
  expect(!sceneContextPending,"relative_drag_does_not_open_context");
  key("mouse2",true);key("w",true);key("w",false);key("mouse2",false);
  expect(!sceneContextPending,"flight_tap_does_not_open_context");
  key("mouse3", true);
  expect(sceneLook && cameraButton == 2, "middle_capture");
  event(3, 0, 0, 100, 20, 1280, 800);
  key("escape", true);
  key("escape", false);
  expect(!sceneLook, "escape_release");
  key("mouse3", false);
  key("mouse2", true);
  key("w", true);
  input->SetMenuFocus(qfalse, "", 0, 0, 1);
  actionFocusTick(0);
  expect(
    !sceneLook && cameraCursorPending && !moveHeld[0]
      && !cvars->GetFloat("ftebroom_forward"),
    "focus_loss");
  openPanel();
  key("mouse2", false);
  expect(!cameraCursorPending, "focus_return");
  key("w", false);
  sceneContextPending = false;
  key("mouse2", true);
  key("mouse2", false);
  expect(sceneContextPending, "right_click_context_menu");
  sceneContextPending = false;
  key("mouse2", true);
  event(3, 0, 0, 20, 0, 1280, 800);
  event(3, 0, 0, -20, 0, 1280, 800);
  key("mouse2", false);
  expect(!sceneContextPending, "out_and_back_drag_not_context_menu");
  io.WantTextInput = oldText;
}
static void testEditorInput()
{
  if (!cvars->GetFloat("ftebroom_skip_setup") || commands->IsInsecure())
    return;
  char chord[128], guard[32];
  commands->Argv(1, chord, sizeof chord);
  commands->Argv(2, guard, sizeof guard);
  std::string name = chord;
  bool savedText = ImGui::GetIO().WantTextInput, savedPopup = popupOpen;
  if (std::string(guard) == "text")
    ImGui::GetIO().WantTextInput = true;
  if (std::string(guard) == "popup")
    popupOpen = true;
  ImVec2 pointer =
    std::string(guard) == "ui" ? ImGui::GetIO().MousePos
      : ImVec2(viewRects[viewFocus].x + viewRects[viewFocus].w * .5f,
               viewRects[viewFocus].y + viewRects[viewFocus].h * .5f);
  std::vector<int> mods;
  for (auto mod : {"Ctrl+", "Alt+", "Shift+"})
  {
    auto pos = name.find(mod);
    if (pos == std::string::npos)
      continue;
    const char* key = mod[0] == 'C' ? "ctrl" : mod[0] == 'A' ? "alt" : "shift";
    int code = input->GetKeyCode(key, nullptr);
    mods.push_back(code);
    event(1, code, 0, pointer.x, pointer.y, 1280, 800);
    name.erase(pos, std::strlen(mod));
  }
  int code = input->GetKeyCode(name.c_str(), nullptr);
  char textCode[32]={};commands->Argv(3,textCode,sizeof textCode);int unicode=std::atoi(textCode);
  event(1, code, unicode, pointer.x, pointer.y, 1280, 800);
  event(2, code, 0, pointer.x, pointer.y, 1280, 800);
  for (auto it = mods.rbegin(); it != mods.rend(); ++it)
    event(2, *it, 0, pointer.x, pointer.y, 1280, 800);
  ImGui::GetIO().WantTextInput = savedText;
  popupOpen = savedPopup;
}
#include "ftebroom_workspace_tests.h"
#include "ftebroom_desktop_tests.h"
static void testUVInput()
{
  if(!cvars->GetFloat("ftebroom_skip_setup"))return;
  if(!uvTestDragReady){core->Print("FTEBROOM_UV_NATIVE_FAIL no_canvas_target\n");return;}
  ImVec2 point=uvTestDragPoint;auto& io=ImGui::GetIO();bool trickle=io.ConfigInputTrickleEventQueue;io.ConfigInputTrickleEventQueue=false;
  event(0,0,0,point.x,point.y,1280,800);event(0,0,0,point.x,point.y,1280,800);
  auto expect=[](bool ok,const char* name){core->Print((std::string(ok?"FTEBROOM_UV_NATIVE_PASS ":"FTEBROOM_UV_NATIVE_FAIL ")+name+"\n").c_str());};
  std::vector<std::pair<ImGuiWindow*,float>> scrollPositions;
  for(auto window:ImGui::GetCurrentContext()->Windows)
    if(window->Active)scrollPositions.emplace_back(window,window->Scroll.y);
  const auto originalZoom=uvTestZoom;
  for(int direction:{1,-1}) {
    event(1,direction>0?wheelUp:wheelDown,0,point.x,point.y,1280,800);
    event(2,direction>0?wheelUp:wheelDown,0,point.x,point.y,1280,800);
    event(0,0,0,point.x,point.y,1280,800);
    event(0,0,0,point.x,point.y,1280,800);
    expect(direction>0?uvTestZoom>originalZoom:std::abs(uvTestZoom-originalZoom)<1e-8,"canvas_wheel_zoom");
    bool stationary=true;
    for(auto entry:scrollPositions)stationary=stationary&&std::abs(entry.first->Scroll.y-entry.second)<.01f;
    expect(stationary,"canvas_wheel_does_not_scroll_inspector");
  }
  event(1,mouseKeys[0],0,point.x,point.y,1280,800);event(0,0,0,point.x,point.y,1280,800);
  event(0,0,0,point.x+13,point.y+7,1280,800);
  event(2,mouseKeys[0],0,point.x+13,point.y+7,1280,800);event(0,0,0,point.x+13,point.y+7,1280,800);
  io.ConfigInputTrickleEventQueue=trickle;core->Print("FTEBROOM_UV_NATIVE_PASS canvas_drag_dispatched\n");
}
static void testModControls()
{
  if(!cvars->GetFloat("ftebroom_skip_setup"))return;
  char value[16]={};commands->Argv(1,value,sizeof value);int stage=std::atoi(value);
  auto expect=[](bool ok,const char* name){core->Print((std::string(ok?"FTEBROOM_CONTROLS_PASS ":"FTEBROOM_CONTROLS_FAIL ")+name+"\n").c_str());};
  if(stage==0){expect(modEmbedded,"embedded_preview");modOpenControls();expect(modMenuOpen&&!modCaptured,"escape_releases_input");}
  else if(stage==1){expect(modMenuOpen&&modMenuDrawn,"imgui_menu_visible");
    modControlsApply();expect(modInputQueue.find("bind ")!=std::string::npos&&modInputQueue.find("set sensitivity")!=std::string::npos,"controls_queued");}
  else {modMenuOpen=false;modControlCapture=-1;}
}
static void shutdownEditor()
{
  cvars->SetFloat("ftebroom_text_input",0);
  // Release the child window and tool process before waiting on editor jobs.
  modEmbedEnd();
  if(runActive)runStop();
  characterShutdown();
  textureStudioShutdown();
  plantShutdown();
  if(worldArchitect.work)worldArchitect.work->cancel=true;worldRelease();
  pluginsShutdown();
  settleCancel=true;if(settleJob.valid())settleJob.wait();
  textureFolderCancel=true;if(textureFolderJob.valid())textureFolderJob.wait();
  soundStop();
  soundStudioStop();
  modelCueStop();
  if(soundStudio.control)soundStudio.control->cancelled=true;
  if(soundStudio.waveformControl)soundStudio.waveformControl->cancelled=true;
  if(soundStudio.job.valid())soundStudio.job.wait();
  if(soundStudio.waveformJob.valid())soundStudio.waveformJob.wait();
  if(soundStudio.fileJob.valid())soundStudio.fileJob.wait();
  if(modelCues.loading.valid())modelCues.loading.wait();
  if(soundState.control)soundState.control->cancel=true;
  soundState.capture.end();
  if(soundState.job.valid())soundState.job.wait();
  desktopDetach();
  cameraSave();
  cacheMaintenanceStop();
  jamBackgroundShutdown();
  if (ready)
  {
    ImGui::GetIO().WantSaveIniSettings = true;
    uiSaveLayout();
    clearThumbnails();
    clearEntityPreviews();
    clearFileImages();
    ImGui::DestroyContext();
    draw->UnloadImage(atlas);
    ready = false;
  }
}
static void QDECL videoChanged(int width,int height,qboolean restarted)
{
  if(!ready || !restarted)return;
  // Renderer handles have expired; do not unload them in the new renderer.
  thumbnailCache.clear();entityPreviews.clear();++entityPreviewGeneration;fileImages.clear();++fileImageGeneration;
  imageEditUI.invalidatePreview();
  bbImages.clear();bbImageRevisions.clear();bbImageTimes.clear();bbCheckerReady=false;bbRenderRevision=0;
  modelViewerImage=0;modelViewerSkinTexture=0;modelViewerSkinTextureIndex=-1;
  characterEditor.uploaded=false;
  characterEditor.materialUploads.clear();
  studioVideoChanged();
  plantVideoChanged();
  uploadFontAtlas();
  ImGui::GetIO().DisplaySize={float(width),float(height)};
  core->Print("ReyondBroom: restored ImGui atlas after renderer restart.\n");
}
extern "C" qboolean NATIVEEXPORT FTEPlug_Init(plugcorefuncs_t* api)
{
  core = api;
  commands =
    (plugcmdfuncs_t*)core->GetEngineInterface(plugcmdfuncs_name, sizeof(*commands));
  cvars = (plugcvarfuncs_t*)core->GetEngineInterface(plugcvarfuncs_name, sizeof(*cvars));
  draw = (plug2dfuncs_t*)core->GetEngineInterface(plug2dfuncs_name, sizeof(*draw));
  input =
    (pluginputfuncs_t*)core->GetEngineInterface(pluginputfuncs_name, sizeof(*input));
  files = (plugfsfuncs_t*)core->GetEngineInterface(plugfsfuncs_name, sizeof(*files));
  if (!commands || !cvars || !draw || !input || !files)
  {
    core->Print("ReyondBroom: incompatible FTE plugin API.\n");
    return qfalse;
  }
  for (int i = 0; i < 5; ++i)
  {
    char name[16];
    std::snprintf(name, sizeof name, "mouse%d", i + 1);
    mouseKeys[i] = input->GetKeyCode(name, nullptr);
  }
  wheelUp = input->GetKeyCode("mwheelup", nullptr);
  wheelDown = input->GetKeyCode("mwheeldown", nullptr);
  core->ExportFunction("MenuEvent", (funcptr_t)event);
  core->ExportFunction("Shutdown", (funcptr_t)shutdownEditor);
  core->ExportFunction("UpdateVideo", (funcptr_t)videoChanged);
  core->ExportFunction("Tick", (funcptr_t)actionFocusTick);
  commands->AddCommand(
    "ftebroom_actions_dump", dumpActions, "Dump action ids, contexts and shortcuts.");
  commands->AddCommand(
    "ftebroom_action", invokeActionCommand, "Run a context-aware editor action by id.");
  commands->AddCommand(
    "ftebroom_test_clipboard_native",
    clipboardTestCommand,
    "Test clipboard integration while preserving its previous contents.");
  commands->AddCommand(
    "ftebroom_clipboard_ready",
    clipboardReady,
    "Transfer selected MAP text to the system clipboard.");
  commands->AddCommand(
    "ftebroom_test_workspace",
    testWorkspace,
    "Test workspace appearance and input routing.");
  commands->AddCommand("ftebroom_test_qc_bridge",testQCBridge,"Check direct CSQC inspector queries.");
  commands->AddCommand(
    "ftebroom_definitions", definitionsLoadCommand, "Load entity definitions.");
  commands->AddCommand("ftebroom_ui", uiActionCommand, "Run an editor UI action.");
  commands->AddCommand(
    "ftebroom_assets_ready", assetsReady, "Index mounted project assets.");
  commands->AddCommand("reyond_shader_pack",shaderPackCommand,"Manage the optional FTE Custom shader pack.");
  commands->AddCommand("ftebroom_start_map",profileStartMap,"Open the starter for the selected game profile.");
  commands->AddCommand("ftebroom_build_placeholders",buildRemapPlaceholders,"Refresh generated material previews after loading a compile result.");
  commands->AddCommand(
    "ftebroom_project", loadProjectCommand, "Load Quake 3 assets from a baseq3 folder.");
  commands->AddCommand(
    "ftebroom_test_layout", testViewLayout, "Test viewport layouts and focus routing.");
  commands->AddCommand(
    "ftebroom_test_camera",
    testCameraInput,
    "Test editor input routing in automated runs.");
  commands->AddCommand(
    "ftebroom_test_navigation",
    testNavigationInput,
    "Test camera guards and capture lifecycle.");
  commands->AddCommand(
    "ftebroom_test_key",
    testEditorInput,
    "Exercise editor key routing in automated tests.");
  commands->AddCommand(
    "ftebroom_map_ready", mapReady, "Restore editor focus after map loading.");
  commands->AddCommand(
    "ftebroom_test_filepath",
    testFilePath,
    "Test external map paths in disposable installations.");
  commands->AddCommand(
    "ftebroom_save_finish", documentSaveFinished, "Complete a verified map save.");
  commands->AddCommand("ftebroom_obj_finish", objSaveFinished, "Complete OBJ export.");
  commands->AddCommand("ftebroom_test_trace_files", testTraceFiles, "Test diagnostic files in disposable runs.");
  commands->AddCommand("ftebroom_test_preferences", testPreferences, "Test preferences in disposable runs.");
  commands->AddCommand("ftebroom_test_preferences_reload", testPreferencesReload, "Test saved preferences after restart.");
  commands->AddCommand("ftebroom_test_backups", testBackups, "Test backup rotation in disposable runs.");
  commands->AddCommand("ftebroom_test_mod_controls",testModControls,"Test embedded controls menu.");
  commands->AddCommand("ftebroom_test_uv_input", testUVInput, "Test UV canvas pointer routing.");
  commands->AddCommand("ftebroom_test_run", testRunProfiles, "Test run profiles in disposable runs.");
  commands->AddCommand("ftebroom_world_architect",worldCommand,"Open World Architect.");
  commands->AddCommand("ftebroom_texture_studio",textureStudioCommand,"Open Texture Studio.");
  commands->AddCommand("ftebroom_plant",plantCommand,"Open the native Plant Editor or select a plant preset.");
  commands->AddCommand("ftebroom_character",characterCommand,"Open Character Creator in an offline project.");
  commands->AddCommand("ftebroom_test_desktop",testDesktop,"Test desktop integration in disposable installations.");
#ifndef _WIN32
  commands->AddCommand("ftebroom_drop_hex",linuxDropCommand,"Import a local desktop WAD drop.");
#endif
  commands->AddCommand("ftebroom_test_leak",testLeakBuild,"Test automatic leak discovery in disposable runs.");
  commands->AddCommand("ftebroom_test_build", testBuild, "Test BSP preview in disposable runs.");
  commands->AddCommand(
    "ftebroom_save", documentSaveCommand, "Save the current document.");
  commands->AddCommand("ftebroom", openPanel, "Open the ReyondBroom editor panel.");
  cacheMaintenanceStart();
  core->Print("ReyondBroom: native module loaded. Type ftebroom.\n");
  return qtrue;
}
