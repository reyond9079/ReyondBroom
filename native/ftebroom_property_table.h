// SPDX-License-Identifier: GPL-2.0-or-later
#include "ftebroom_map_wad_ui.h"
struct PropertyRow
{
  std::string key, value;
  bool explicitValue = false, complete = true, mixed = false, internal = false;
};
static bool entityPublicProperty(std::string_view key)
{
  return key.rfind("_tb_",0)!=0 && key.rfind("_ftebroom_",0)!=0;
}
static void entityPropertyDescription(const ftebroom::EntityProperty& property);
static void entityClassDefaults(const ftebroom::EntityDefinition& definition)
{
  uiSectionHeading(definition.name.c_str());
  ImGui::TextDisabled("Class defaults");
  if(!ImGui::BeginTable("Class properties",2,
       ImGuiTableFlags_Resizable|ImGuiTableFlags_BordersInner|ImGuiTableFlags_RowBg))return;
  ImGui::TableSetupColumn("Key",ImGuiTableColumnFlags_WidthStretch,.4f);
  ImGui::TableSetupColumn("Value",ImGuiTableColumnFlags_WidthStretch,.6f);
  ImGui::TableHeadersRow();
  const bool testing=cvars->GetFloat("ftebroom_skip_setup")!=0;
  for(const auto& [key,property]:definition.properties){
    if(!entityPublicProperty(key))continue;
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(key.c_str());
    if(ImGui::IsItemHovered() && (property.label!=key || !property.description.empty())) {
      ImGui::BeginTooltip();
      ImGui::PushTextWrapPos(ImGui::GetFontSize()*32.f);
      entityPropertyDescription(property);
      ImGui::PopTextWrapPos();
      ImGui::EndTooltip();
    }
    ImGui::TableSetColumnIndex(1);
    ImGui::TextUnformatted(property.value.c_str());
    if(testing)entityTestItem("class-default/"+key+"="+property.value);
  }
  ImGui::EndTable();
}
static std::set<std::string> protectedPropertyKeys(const std::map<std::string,std::string>& fields)
{
  std::set<std::string> result;
  auto found=fields.find("_tb_protected_properties");
  if(found==fields.end())return result;
  std::string key;bool escaped=false;
  for(char c:found->second)
  {
    if(escaped){key+=c;escaped=false;}
    else if(c=='\\')escaped=true;
    else if(c==';'){if(!key.empty())result.insert(key);key.clear();}
    else key+=c;
  }
  if(!key.empty())result.insert(key);
  return result;
}
static void entityPropertyDescription(const ftebroom::EntityProperty& property)
{
  if (!property.label.empty() && property.label != property.key)
    ImGui::TextWrapped("%s", property.label.c_str());
  if (!property.description.empty())
    ImGui::TextWrapped("%s", property.description.c_str());
}
static void entityPropertyFlags(const std::string& key, const ftebroom::EntityProperty& definition)
{
  for (const auto& choice : definition.choices)
  {
    const auto bit = ftebroom::entityFlagMask(choice.value);
    if (!bit)
      continue;
    bool enabled = false, first = true, mixed = false;
    for (const auto& e : entityProperties)
    {
      std::string value;
      if (auto p = e.second.find(key); p != e.second.end())
        value = p->second;
      else if (auto cls = e.second.find("classname"); cls != e.second.end())
        if (
          auto def = entityDefinitions.find(cls->second);
          def != entityDefinitions.end())
          if (
            auto p = def->second.properties.find(key);
            p != def->second.properties.end())
            value = p->second.value;
      const auto flags = ftebroom::entityFlagMask(value);
      bool current = (flags & bit) != 0;
      if (first)
      {
        enabled = current;
        first = false;
      }
      else
        mixed |= current != enabled;
    }
    ImGui::PushID(choice.value.c_str());
    if (mixed)
      ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
    bool changed = ImGui::Checkbox(choice.label.c_str(), &enabled);
    entityTestItem("flag/"+key+"/"+choice.value);
    if (mixed)
      ImGui::PopItemFlag();
    if (ImGui::IsItemHovered() && !choice.description.empty())
      ImGui::SetTooltip("%s", choice.description.c_str());
    if (changed)
      entityProperty(enabled ? "setflag" : "clearflag", key, std::to_string(bit));
    ImGui::PopID();
  }
}

static void entityPropertyTable()
{
  const bool linked=entitySelectionLinked;
  const bool worldWads=gameWad()&&!jamEditing()&&entityProperties.size()==1&&entityProperties.begin()->first==0;
  const std::string wadKey=worldWads&&entityProperties.begin()->second.count("_wad")&&
    !entityProperties.begin()->second.count("wad")?"_wad":"wad";
  static std::map<std::string, ftebroom::EntityProperty> definitions;
  static std::set<std::string> keys;
  static std::vector<PropertyRow> rows;
  static std::vector<int> now;
  static std::map<std::string, unsigned> protectedCounts;
  static ftebroom::EntityProperty spawnflags;
  static int selectionEpoch=-2, definitionsEpoch=-2, mapEpoch=-2;
  static bool hadWorldWads=false;
  // Aggregation depends on the published data, not the frame rate or camera.
  if(selectionEpoch!=entitySelectionEpoch || definitionsEpoch!=entityDefinitionEpoch || mapEpoch!=organizationMapEpoch || hadWorldWads!=worldWads)
  {
    hadWorldWads=worldWads;
    selectionEpoch=entitySelectionEpoch;definitionsEpoch=entityDefinitionEpoch;mapEpoch=organizationMapEpoch;
    definitions.clear();keys.clear();rows.clear();now.clear();protectedCounts.clear();spawnflags={};
    std::set<std::string> classes;
  for (const auto& entity : entityProperties)
  {
    now.push_back(entity.first);
    auto cls = entity.second.find("classname");
    if (cls != entity.second.end() && classes.insert(cls->second).second)
      if (auto def = entityDefinitions.find(cls->second); def != entityDefinitions.end())
        for (const auto& p : def->second.properties)
        {
          definitions.emplace(p);
          keys.insert(p.first);
        }
    for (const auto& p : entity.second)
      keys.insert(p.first);
    for(const auto& key:protectedPropertyKeys(entity.second)){keys.insert(key);protectedCounts[key]++;}
  }
  if (auto flags = definitions.find("spawnflags"); flags != definitions.end() && flags->second.type=="flags") {
    spawnflags = flags->second;
    for (const auto& classname : classes) {
      const auto type = entityDefinitions.find(classname);
      if (type==entityDefinitions.end()) { spawnflags.choices.clear(); break; }
      const auto field = type->second.properties.find("spawnflags");
      if (field==type->second.properties.end() || field->second.type!="flags") {
        spawnflags.choices.clear();
        break;
      }
      auto& choices=spawnflags.choices;
      choices.erase(std::remove_if(choices.begin(),choices.end(),[&](const auto& choice) {
        const auto& other = field->second.choices;
        return std::none_of(other.begin(),other.end(),[&](const auto& candidate) {
          return candidate.value==choice.value && candidate.label==choice.label;
        });
      }), choices.end());
    }
  }
  if(worldWads)keys.insert(wadKey);
  for (const auto& key : keys)
  {
    if (!entityPublicProperty(key))
      continue;
    PropertyRow row;
    row.key = key;
    bool first = true;
    for (const auto& entity : entityProperties)
    {
      auto found = entity.second.find(key);
      row.explicitValue |= found != entity.second.end();
      row.complete &= found != entity.second.end();
      std::string value;
      if (found != entity.second.end())
        value = found->second;
      else if (auto cls = entity.second.find("classname"); cls != entity.second.end())
        if (
          auto def = entityDefinitions.find(cls->second); def != entityDefinitions.end())
          if (
            auto p = def->second.properties.find(key); p != def->second.properties.end())
            value = p->second.value;
      if (first)
      {
        row.value = value;
        first = false;
      }
      else
        row.mixed |= row.value != value;
      row.internal |= key == "model" && !value.empty() && value[0] == '*';
    }
    rows.push_back(row);
  }
  std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
    return a.explicitValue > b.explicitValue;
  });
  }
  static std::string selected, editing, pending;
  static int column = 0, editColumn = 0, pendingColumn = 0;
  static std::set<std::string> selectedRows;
  static std::array<char, 4096> buffer{};
  static bool focusEdit = false, editDirty = false;
  static std::vector<int> targets;
  static int targetMapEpoch = -1, targetSerial = 0;
  if (targets != now || targetMapEpoch != organizationMapEpoch)
  {
    if (!editing.empty())
      ImGui::ClearActiveID();
    targets = now;
    targetMapEpoch = organizationMapEpoch;
    ++targetSerial;
    selected.clear();
    selectedRows.clear();
    editing.clear();
    pending.clear();
  }
  auto startEdit = [&](const PropertyRow& row, int col) {
    if (row.internal || (jamEditing()&&jamResourceProperty(row.key)) || (col == 0 && row.key == "classname"))
      return;
    selected = editing = row.key;
    column = editColumn = col;
    focusEdit = true;
    editDirty = false;
    std::snprintf(
      buffer.data(),
      buffer.size(),
      "%s",
      col == 0 ? row.key.c_str() : (row.mixed ? "" : row.value.c_str()));
  };
  auto indexOf = [&](const std::string& key) {
    for (int i = 0; i < (int)rows.size(); ++i)
      if (rows[i].key == key)
        return i;
    return -1;
  };
  if (!pending.empty())
    if (int i = indexOf(pending); i >= 0)
    {
      startEdit(rows[i], pendingColumn);
      pending.clear();
    }
  entityPropertyFocused =
    !selected.empty() && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
  bool openMapWads = false;
  auto removeSelected = [&]() {
    std::string list;
    for (const auto& key : selectedRows)
    {
      int i = indexOf(key);
      if (i >= 0 && key != "classname" && !rows[i].internal)
        list += organizationQuote(key) + " ";
    }
    if (!list.empty())
      command(("ftebroom_entity_remove " + list + "\n").c_str());
  };
  if (!spawnflags.choices.empty() && uiInspectorFold("Spawn flags",ImGuiTreeNodeFlags_DefaultOpen)) {
    entityPropertyDescription(spawnflags);
    entityPropertyFlags("spawnflags",spawnflags);
  }
  if (
    editing.empty() && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)
    && !ImGui::IsAnyItemActive())
  {
    int i = indexOf(selected), next = i, nextColumn = column;
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter);
    openMapWads = i >= 0 && worldWads && rows[i].key == wadKey && enter && !ImGui::GetIO().KeyCtrl;
    if (
      ImGui::IsKeyPressed(ImGuiKey_DownArrow)
      || (enter && !ImGui::GetIO().KeyCtrl && !openMapWads))
      ++next;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
      --next;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
      nextColumn = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
      nextColumn = 1;
    if (ImGui::IsKeyPressed(ImGuiKey_Tab))
    {
      int cell = std::max(0, i) * 2 + column + (ImGui::GetIO().KeyShift ? -1 : 1);
      cell = std::clamp(cell, 0, std::max(0, (int)rows.size() * 2 - 1));
      next = cell / 2;
      nextColumn = cell % 2;
    }
    if (!rows.empty() && (next != i || nextColumn != column))
    {
      next = std::clamp(next, 0, (int)rows.size() - 1);
      selected = rows[next].key;
      column = nextColumn;
      if (!ImGui::GetIO().KeyShift)
        selectedRows.clear();
      selectedRows.insert(selected);
    }
    if (i >= 0 && enter && !openMapWads)
      startEdit(rows[i], column);
    if (ImGui::IsKeyPressed(ImGuiKey_Delete))
      removeSelected();
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A))
      for (const auto& row : rows)
        selectedRows.insert(row.key);
  }
  if (
    ImGui::BeginTable(
      "Properties table",
      linked ? 3 : 2,
      ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg))
  {
    ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch, .4f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, .6f);
    if(linked)ImGui::TableSetupColumn("Protected",ImGuiTableColumnFlags_WidthFixed,80*uiScale());
    ImGui::TableHeadersRow();
    for (int i = 0; i < (int)rows.size(); ++i)
    {
      const auto& row = rows[i];
      ImGui::PushID(row.key.c_str());
      ImGui::TableNextRow();
      if (selectedRows.count(row.key) || editing == row.key)
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_Header));
      else if (ImGui::TableGetHoveredRow() == ImGui::TableGetRowIndex())
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_HeaderHovered, .55f));
      if (!row.explicitValue && uiItalicFonts[uiScaleChoice])
        ImGui::PushFont(uiItalicFonts[uiScaleChoice]);
      for (int col = 0; col < 2; ++col)
      {
        ImGui::TableSetColumnIndex(col);
        ImGui::PushID(col);
        if (col==1 && !row.complete)
          ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (editing == row.key && editColumn == col)
        {
          const bool startingEdit = focusEdit;
          if (focusEdit)
          {
            ImGui::SetKeyboardFocusHere();
            focusEdit = false;
          }
          ImGui::SetNextItemWidth(-1);
          const ImGuiID editId = ImGui::GetID("##edit");
          bool enter = ImGui::InputText(
            "##edit", buffer.data(), buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
          entityTestItem((col ? "value/" : "key/") + row.key);
          editDirty |= ImGui::IsItemEdited();
          bool active = ImGui::IsItemActive() || ImGui::IsItemDeactivated();
          bool tab = active && ImGui::IsKeyPressed(ImGuiKey_Tab);
          bool escape = active && ImGui::IsKeyPressed(ImGuiKey_Escape);
          bool done = (!startingEdit && ImGui::IsItemDeactivated()) || enter || tab;
          if (escape)
          {
            if (ImGui::GetActiveID() == editId)
              ImGui::ClearActiveID();
            editing.clear();
          }
          else if (done)
          {
            std::string changed = buffer.data();
            if (col == 0 && changed != row.key)
              entityProperty("rename", row.key, changed);
            if (col == 1 && editDirty && (row.mixed || changed != row.value))
              entityProperty("set", row.key, changed);
            editing.clear();
            // A click on another cell may already own the active ID. Do not
            // clear that ID while committing the field that just lost focus.
            if (ImGui::GetActiveID() == editId)
              ImGui::ClearActiveID();
            if (tab || enter)
            {
              int cell = i * 2 + col + (tab ? (ImGui::GetIO().KeyShift ? -1 : 1) : 2);
              if (cell >= 0 && cell < (int)rows.size() * 2)
              {
                pending = cell / 2 == i && col == 0 ? changed : rows[cell / 2].key;
                pendingColumn = cell % 2;
              }
            }
          }
        }
        else
        {
          std::string label = col == 0 ? row.key : (row.mixed ? "" : row.value);
          label += "##cell";
          if (
            ImGui::Selectable(
              label.c_str(),
              selectedRows.count(row.key) && (selected != row.key || column == col),
              ImGuiSelectableFlags_AllowDoubleClick))
          {
            bool again = selected == row.key && column == col;
            if (ImGui::GetIO().KeyShift && indexOf(selected) >= 0)
            {
              int a = indexOf(selected);
              for (int j = std::min(a, i); j <= std::max(a, i); ++j)
                selectedRows.insert(rows[j].key);
            }
            else if (ImGui::GetIO().KeyCtrl)
            {
              if (!selectedRows.erase(row.key))
                selectedRows.insert(row.key);
            }
            else
            {
              selectedRows.clear();
              selectedRows.insert(row.key);
            }
            selected = row.key;
            column = col;
            if (!ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift)
            {
              if (worldWads && row.key == wadKey)
                openMapWads = true;
              else if (again)
                startEdit(row, col);
            }
          }
          entityTestItem((col ? "value/" : "key/") + row.key);
          if(browserQaEnabled&&worldWads&&row.key==wadKey&&!col)browserQaItem("wad/property");
        }
        if (ImGui::IsItemHovered())
          if (auto def = definitions.find(row.key); def != definitions.end()) {
            const auto& property=def->second;
            if ((!property.label.empty() && property.label!=row.key) || !property.description.empty()) {
              ImGui::BeginTooltip();
              ImGui::PushTextWrapPos(ImGui::GetFontSize()*32.f);
              entityPropertyDescription(property);
              ImGui::PopTextWrapPos();
              ImGui::EndTooltip();
            }
          }
        ImGui::PopID();
        if (col==1 && !row.complete)
          ImGui::PopStyleColor();
      }
      if (!row.explicitValue && uiItalicFonts[uiScaleChoice])
        ImGui::PopFont();
      if(linked)
      {
        ImGui::TableSetColumnIndex(2);
        unsigned protectedCount=protectedCounts[row.key];
        bool value=protectedCount!=0,mixed=value && protectedCount!=entityProperties.size();
        ImGui::BeginDisabled(row.internal || row.key=="classname" || row.key=="model");
        if(mixed)ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
        if(ImGui::Checkbox("##protected",&value))
          command((std::string("ftebroom_protect ")+(value?"on ":"off ")+organizationQuote(row.key)+"\n").c_str());
        if(mixed)ImGui::PopItemFlag();
        ImGui::EndDisabled();
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  cvars->SetString(
    "ftebroom_property_cell", (selected + "/" + std::to_string(column)).c_str());
  cvars->SetString("ftebroom_property_editing", editing.c_str());
  if (
    ImGui::Button("+ New property")
    || (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
  {
    int n = 1;
    while (keys.count("property " + std::to_string(n)))
      ++n;
    pending = "property " + std::to_string(n);
    pendingColumn = 0;
    entityProperty("set", pending, "");
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(selectedRows.empty());
  if (ImGui::Button("- Remove"))
    removeSelected();
  ImGui::EndDisabled();
  if(linked)
  {
    ImGui::SameLine();
    if(ImGui::Button("+ Protected"))
    {
      int n=1;while(keys.count("property "+std::to_string(n)))++n;
      pending="property "+std::to_string(n);pendingColumn=0;
      command(("ftebroom_protect add "+organizationQuote(pending)+"\n").c_str());
    }
  }
  if (ImGui::BeginMenu("Set default properties"))
  {
    for (const char* mode : {"existing", "missing", "all"})
      if (ImGui::MenuItem(mode))
        command((std::string("ftebroom_entity_defaults ") + mode + "\n").c_str());
    ImGui::EndMenu();
  }
  int selectedIndex = indexOf(selected);
  if (selectedIndex < 0)
    return;
  const auto& row = rows[selectedIndex];
  auto definition = definitions.find(selected);
  if (worldWads && selected == wadKey)
  {
    if (openMapWads)
      ImGui::OpenPopup("Map WADs");
    ImGui::SetNextWindowSize({520 * uiScale(), 0}, ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Map WADs", nullptr, ImGuiWindowFlags_NoSavedSettings))
    {
      mapWadEditor(wadKey, row.explicitValue ? row.value : std::string{});
      ImGui::Separator();
      if (ImGui::Button("Close"))
        ImGui::CloseCurrentPopup();
      browserQaItem("wad/close");
      ImGui::EndPopup();
    }
    return;
  }
  uiSectionHeading(selected.c_str());
  if (definition != definitions.end())
    entityPropertyDescription(definition->second);
  if (definition != definitions.end() && definition->second.type == "flags")
  {
    if (selected != "spawnflags")entityPropertyFlags(selected,definition->second);
  }
  else if (definition != definitions.end() && !definition->second.choices.empty())
  {
    if (ImGui::BeginCombo("Choose", row.mixed ? "<multiple values>" : row.value.c_str()))
    {
      for (const auto& choice : definition->second.choices)
        if (ImGui::Selectable(choice.label.c_str(), choice.value == row.value))
          entityProperty("set", selected, choice.value);
      ImGui::EndCombo();
    }
  }
  else if (selected == "_color" || selected == "color" || (definition != definitions.end() && (definition->second.type == "color" || definition->second.type == "color255")))
  {
    static std::string colorKey;
    static int colorTargetSerial = -1;
    static bool bytes = false, active = false;
    static float rgb[3] = {1, 1, 1};
    if (colorKey != selected || colorTargetSerial != targetSerial)
    {
      colorKey = selected;
      colorTargetSerial = targetSerial;
      bytes = definition != definitions.end() && definition->second.type == "color255";
      active = false;
    }
    if (!active)
    {
      rgb[0] = rgb[1] = rgb[2] = 1;
      std::sscanf(row.value.c_str(), "%f %f %f", &rgb[0], &rgb[1], &rgb[2]);
      if (bytes)
        for (float& v : rgb)
          v /= 255;
    }
    auto commit = [&]() {
      std::ostringstream value;
      float factor = bytes ? 255.f : 1.f;
      value << rgb[0] * factor << ' ' << rgb[1] * factor << ' ' << rgb[2] * factor;
      entityProperty("set", selected, value.str());
    };
    if (ImGui::Checkbox("Store bytes (0-255)", &bytes))
      commit();
    bool changed = ImGui::ColorEdit3(
      "Color", rgb, bytes ? ImGuiColorEditFlags_Uint8 : ImGuiColorEditFlags_Float);
    if (changed)
      active = true;
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
      commit();
      active = false;
    }
    ImGui::TextDisabled("Colors used in this map");
    int n = 0;
    for (const auto& color : entityMapColors)
    {
      float c[3] = {1, 1, 1};
      if (std::sscanf(color.c_str(), "%f %f %f", &c[0], &c[1], &c[2]) != 3)
        continue;
      if (std::max({c[0], c[1], c[2]}) > 1)
        for (float& v : c)
          v /= 255;
      ImGui::PushID(n++);
      if (ImGui::ColorButton("##mapcolor", {c[0], c[1], c[2], 1}))
      {
        std::copy(c, c + 3, rgb);
        commit();
      }
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", color.c_str());
      ImGui::PopID();
      if (n % 8)
        ImGui::SameLine();
    }
    if (n % 8)
      ImGui::NewLine();
  }
}
