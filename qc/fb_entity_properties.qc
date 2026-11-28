// SPDX-License-Identifier: GPL-2.0-or-later
string fb_map_quote(string text);
int fb_plant_brush_is_plant(int node);
var float autocvar_ftebroom_instantiate_defaults=0;
int *fb_property_entities;int fb_property_entity_count,fb_property_epoch;
int fb_ui_attached,fb_ui_linked;
void fb_entity_targets()
{
    static int geometry=-1,selection=-1,revision=-1;
    int current=fb_grid_geometry_epoch;
    if(geometry==fb_grid_geometry_epoch && selection==fb_entity_selection_key() && revision==current)return;
    geometry=fb_grid_geometry_epoch;selection=fb_entity_selection_key();revision=current;
    memfree(fb_property_entities);fb_property_entities=memalloc(max(1,fb_node_count)*sizeof(int));fb_property_entity_count=0;
    if(!selectedbrushcount && !fb_selected_entity_count) {fb_property_entities[fb_property_entity_count++]=0;return;}
    int worldOnly=!fb_selected_entity_count;
    for(int b=0;b<selectedbrushcount;b++)if(selectedbrushes[b].model!=1)worldOnly=FALSE;
    if(worldOnly){fb_property_entities[fb_property_entity_count++]=0;return;}
    // Collect owning entities in one pass instead of scanning every brush per entity.
    int *chosen=memalloc(max(1,fb_node_count)*sizeof(int));
    for(int n=2;n<fb_node_count;n++) {
        if(fb_nodes[n].kind==FB_NODE_ENTITY) {
            if(fb_entity_selected(fb_nodes[n].id))chosen[n]=TRUE;
        }else if(fb_nodes[n].kind>=FB_NODE_BRUSH) {
            int parent=fb_nodes[n].parent;
            if(parent<2)continue;
            if(fb_nodes[parent].kind!=FB_NODE_ENTITY)continue;
            if(brush_isselected(fb_nodes[n].model,fb_nodes[n].id))chosen[parent]=TRUE;
        }
    }
    for(int n=2;n<fb_node_count;n++)if(chosen[n])fb_property_entities[fb_property_entity_count++]=fb_nodes[n].id;
    memfree(chosen);
    if(!fb_property_entity_count) fb_property_entities[fb_property_entity_count++]=0;
}
string fb_entity_inspector_row(int id,string key,string value)
{
    // The inspector edits messages on one line using the same escapes as a MAP.
    if(fb_entity_message_key(key))value=strreplace("\n","\\n",strreplace("\\","\\\\",value));
    return sprintf("p %i \"%s\" \"%s\"\n",id,fb_organize_escape(key),fb_organize_escape(value));
}
void fb_entity_publish()
{
    static string previous="";fb_document_tick();fb_entity_targets();
    int linkedRoot=fb_selection_open_node(),linked=FALSE;
    // QC logical expressions need not short-circuit. Validate the index before
    // reading a node, including the unopened startup document's -1 sentinel.
    int linkedSteps=0;
    while(linkedRoot>=2 && linkedRoot<fb_node_count && linkedSteps++<fb_node_count){
        if(fb_nodes[linkedRoot].fields)if(fb_nodes[linkedRoot].fields["_tb_linked_group_id"]!=""){linked=TRUE;break;}
        linkedRoot=fb_nodes[linkedRoot].parent;
    }
    fb_ui_linked=linked;
    if(!fb_ui_attached)cvar_set("ftebroom_linked_open",itos(linked));
    string signature=sprintf("%i/%i/%i",fb_grid_geometry_epoch,fb_entity_selection_key(),fb_entity_render_epoch);
    if(signature==previous)return;strunzone(previous);previous=strzone(signature);
    ++fb_property_epoch;
    if(fb_ui_attached)return;
    filestream stream=fopen("ftebroom-entity-selection.txt",FILE_WRITE);if((float)stream<0)return;
    for(int i=0;i<fb_property_entity_count;i++) {
        int id=fb_property_entities[i];fputs(stream,sprintf("e %i\n",id));
        int n=fb_entity_tokenize(terrain_edit(TEREDIT_ENT_GET,id));
        for(int k=0;k<n;k+=2) fputs(stream,fb_entity_inspector_row(id,argv(k),argv(k+1)));
    }
    // Usage counts and the document's definition path are independent of selection.
    for(int n=2;n<fb_node_count;n++)if(fb_nodes[n].kind==FB_NODE_ENTITY)fputs(stream,sprintf("u %i \"%s\"\n",fb_nodes[n].id,fb_organize_escape(fb_nodes[n].fields["classname"])));
    for(int n=0;n<fb_node_count;n++) {
        if(n!=0 && fb_nodes[n].kind!=FB_NODE_ENTITY)continue;
        for(int k=0;k<2;k++) {
            string colorName="_color";if(k)colorName="color";
            string mapColor=fb_nodes[n].fields[colorName];
            if(mapColor!="")fputs(stream,sprintf("c 0 \"%s\"\n",fb_organize_escape(mapColor)));
        }
    }
    fputs(stream,strcat("d 0 \"",fb_organize_escape(fb_nodes[0].fields["_tb_def"]),"\"\n"));
    fclose(stream);cvar_set("ftebroom_property_epoch",itos(fb_property_epoch));
}
// Versioned pull API for the native UI. Publication prepares targets in the
// normal editor frame; queries never rebuild the document or alter selection.
// Chunking bounds temporary string work and avoids writing selection to disk.
string ReyondBroom_UIQuery(float operation,float cursor)
{
    if(fb_node_count<2)return "";
    fb_ui_attached=TRUE;
    if(operation==0)return sprintf("RBUI1 %i %i %i %i %i %i",fb_property_epoch,fb_property_entity_count,fb_node_count,fb_grid_geometry_epoch,fb_entity_render_epoch,fb_ui_linked);
    if(operation==7)return strcat("RBMODS1 ",fb_map_quote(fb_nodes[0].fields["_tb_mod"]));
    if(operation==9) {
        string wad=fb_nodes[0].fields["wad"];
        if(isnull(wad))wad=fb_nodes[0].fields["_wad"];
        return strcat("RBWADS1 ",fb_map_quote(wad));
    }
    if(operation==5) {int view=bound(1,(int)cursor,3);return sprintf("RBVIEW1 %.9g %.9g %.9g",fb_view_centers[view][0],fb_view_centers[view][1],fb_view_centers[view][2]);}
    if(operation==6) {if(!fb_visual_has_bounds)return "";return sprintf("RBBOUNDS1 %.9g %.9g %.9g %.9g %.9g %.9g",fb_visual_min_x,fb_visual_min_y,fb_visual_min_z,fb_visual_max_x,fb_visual_max_y,fb_visual_max_z);}
    if(operation==4) {
        int content=history_base_revision;
        for(int record=history-1;record>=history_min;record--) {
            history_t *entry=&historyring[record&(historyring_length-1)];
            if(entry->kind==HIST_SELECTION || entry->kind==HIST_VISIBILITY || entry->kind==HIST_PIVOT)continue;
            content=entry->revision;break;
        }
        return sprintf("RBMAP1 %i",content);
    }
    string result="";int begin=max(0,(int)cursor);
    if(operation==1) {
        for(int entry=begin;entry<min(begin+64,fb_property_entity_count);entry++) {
            int id=fb_property_entities[entry];result=strcat(result,sprintf("e %i\n",id));
            int count=fb_entity_tokenize(terrain_edit(TEREDIT_ENT_GET,id));
            for(int field=0;field<count;field+=2)result=strcat(result,fb_entity_inspector_row(id,argv(field),argv(field+1)));
        }
    }else if(operation==2) {
        for(int node=begin;node<min(begin+128,fb_node_count);node++) {
            if(node!=0 && fb_nodes[node].kind!=FB_NODE_ENTITY)continue;
            if(node>=2)result=strcat(result,sprintf("u %i \"%s\"\n",fb_nodes[node].id,fb_organize_escape(fb_nodes[node].fields["classname"])));
            for(int channel=0;channel<2;channel++) {
                string key="_color";if(channel)key="color";
                string color=fb_nodes[node].fields[key];
                if(color!="")result=strcat(result,sprintf("c 0 \"%s\"\n",fb_organize_escape(color)));
            }
        }
    }else if(operation==3)result=strcat("d 0 \"",fb_organize_escape(fb_nodes[0].fields["_tb_def"]),"\"\n");
    else if(operation==8) {
        for(int node=begin;node<min(begin+128,fb_node_count);node++) {
            if(!fb_plant_brush_is_plant(node))continue;
            result=strcat(result,fb_map_quote(fb_nodes[node].fields["model"])," ",
                fb_map_quote(fb_nodes[node].fields["_reyondbroom_source"]),"\n");
        }
    }
    return result;
}
void fb_entity_property(string operation,string key,string value)
{
    string op=strzone(operation),name=strzone(key),replacement=strzone(value);fb_tool_refresh();fb_document_tick();fb_entity_targets();
    int invalid=op!="set" && op!="remove" && op!="rename" && op!="setflag" && op!="clearflag";
    if(name=="classname" && (op!="set" || replacement==""))invalid=TRUE;
    if(substring(name,0,4)=="_tb_")invalid=TRUE;
    if(op=="rename" && (replacement=="" || strstrofs(replacement,"\"",0)>=0 || strstrofs(replacement,"\n",0)>=0 || replacement=="model" || substring(replacement,0,4)=="_tb_"))invalid=TRUE;
    if(name=="model")for(int i=0;i<fb_property_entity_count;i++) {
        int count=fb_entity_tokenize(terrain_edit(TEREDIT_ENT_GET,fb_property_entities[i]));
        for(int k=0;k<count;k+=2)if(argv(k)=="model" && substring(argv(k+1),0,1)=="*")invalid=TRUE;
    }
    if(invalid || name=="" || strstrofs(name,"\"",0)>=0 || strstrofs(name,"\n",0)>=0 || name=="model" && substring(replacement,0,1)=="*") {
        cvar_set("ftebroom_selection_status","Invalid property key or internal model reference");strunzone(op);strunzone(name);strunzone(replacement);return;
    }
    fb_tx_begin("Entity properties");
    for(int i=0;i<fb_property_entity_count;i++) {
        int id=fb_property_entities[i];string data="";
        hashtable fields=hash_createtab(32,EV_STRING);int count=fb_entity_tokenize(terrain_edit(TEREDIT_ENT_GET,id));
        int hadValue=FALSE;
        for(int k=0;k<count;k+=2) {
            string field=argv(k);
            fields[field]=argv(k+1);
            if(field==name)hadValue=TRUE;
        }
        if(op=="rename" && replacement!="") fields[replacement]=fields[name];
        if(op=="set")
            fields[name]=fb_entity_message_key(name)?fb_entity_message_text(replacement):replacement;
        if((op=="setflag" || op=="clearflag") && !hadValue && (int)fb_entity_defaults!=0)fields[name]=fb_entity_defaults[strcat(fields["classname"],"/",name)];
        if(op=="setflag")fields[name]=itos(stoi(fields[name])|stoi(replacement));
        if(op=="clearflag")fields[name]=itos(stoi(fields[name])&~stoi(replacement));
        for(int k=0;;k++) {
            string current=hash_getkey(fields,k);if isnull(current)break;
            if(current==name && (op=="remove"||op=="rename"))continue;
            data=strcat(data,"\"",fb_organize_escape(current),"\" \"",fb_organize_escape(fields[current]),"\"\n");
        }
        fb_tx_entity_set(id,data,HIST_ENTITY);hash_destroytab(fields);
    }
    fb_tx_commit();strunzone(op);strunzone(name);strunzone(replacement);
}
void fb_entity_create(string classname,int brush,vector position)
{
    string name=strzone(classname);fb_tool_refresh();fb_document_tick();
    if(name=="" || name=="worldspawn" || brush && !selectedbrushcount) {strunzone(name);return;}
    for(int a=0;a<3;a++)if(!fb_geom_finite(position[a])||fabs(position[a])>autocvar_ftebroom_world_bound){strunzone(name);return;}
    int parent=fb_selection_open_node();if(parent<0)parent=fb_organize_node(fb_active_layer);
    fb_tx_begin("Create entity");int id=terrain_edit(TEREDIT_ENT_ADD,"");
    string data=strcat("\"classname\" \"",fb_organize_escape(name),"\"\n");
    if(!brush)data=strcat(data,"\"origin\" \"",vtos(position),"\"\n");
    // GoldSrc requires _light even when optional property defaults are disabled.
    if(!autocvar_ftebroom_instantiate_defaults && (int)fb_entity_defaults!=0)
      if(name=="light" || name=="light_spot" || name=="light_environment") {
        string requiredLight=fb_entity_defaults[strcat(name,"/_light")];
        if(requiredLight!="")data=strcat(data,"\"_light\" \"",fb_organize_escape(requiredLight),"\"\n");
      }
    if(autocvar_ftebroom_instantiate_defaults && (int)fb_entity_defaults!=0) {
        string prefix=strcat(name,"/");
        for(int k=0;;k++) {
            string key=hash_getkey(fb_entity_defaults,k);if isnull(key)break;
            if(substring(key,0,strlen(prefix))!=prefix)continue;
            string property=substring(key,strlen(prefix),-1);
            if(property=="classname" || property=="origin" || property=="model" || substring(property,0,4)=="_tb_")continue;
            data=strcat(data,"\"",fb_organize_escape(property),"\" \"",fb_organize_escape(fb_entity_defaults[key]),"\"\n");
        }
    }
    fb_tx_entity_set(id,data,HIST_ENTITY);fb_organize_parent(id,parent);
    int valid=TRUE;
    if(brush) {
        int destination=fb_organize_model(id),count=selectedbrushcount;
        selbrush_t *selection=memalloc(count*sizeof(selbrush_t));memcpy(selection,selectedbrushes,count*sizeof(selbrush_t));
        if(!destination)valid=FALSE;
        for(int b=0;b<count && valid;b++)valid=fb_organize_move_brush(selection[b].model,selection[b].id,destination,FALSE);
        memfree(selection);fb_organize_cleanup();
    }else {fb_selection_clear();fb_entity_select(id,TRUE);}
    if(valid)valid=fb_tx_commit();else fb_tx_cancel();strunzone(name);
}
void fb_entity_apply_defaults(string mode)
{
    string operation=strzone(mode);fb_tool_refresh();fb_document_tick();fb_entity_targets();
    if(!fb_entity_defaults){strunzone(operation);return;}
    fb_tx_begin("Entity defaults");
    for(int i=0;i<fb_property_entity_count;i++) {
        int id=fb_property_entities[i];hashtable fields=hash_createtab(32,EV_STRING);int count=fb_entity_tokenize(terrain_edit(TEREDIT_ENT_GET,id));
        for(int k=0;k<count;k+=2)fields[argv(k)]=argv(k+1);
        string prefix=strcat(fields["classname"],"/");
        for(int k=0;;k++) {
            string key=hash_getkey(fb_entity_defaults,k);if isnull(key)break;
            if(substring(key,0,strlen(prefix))!=prefix)continue;
            string name=substring(key,strlen(prefix),-1);if(name=="classname" || name=="origin" || name=="model" || substring(name,0,4)=="_tb_")continue;
            string before=hash_get(fields,name,__NULL__);int exists=!isnull(before);
            if(operation=="all" || (operation=="existing" && exists) || (operation=="missing" && !exists))fb_tx_set_key(id,name,fb_entity_defaults[key],HIST_ENTITY);
        }
        hash_destroytab(fields);
    }
    fb_tx_commit();strunzone(operation);
}
float fb_entity_command()
{
    if(argv(0)=="ftebroom_layer_batch") {
        string operation=strzone(argv(1));int count=0;
        if(operation!="layerhidden" && operation!="layerlocked" && operation!="layersort" && operation!="layerremove"){strunzone(operation);return TRUE;}
        while(argv(2+count*2)!="" && count<256)count++;
        int *ids=memalloc(max(1,count)*sizeof(int));string *values=memalloc(max(1,count)*sizeof(string));
        for(int i=0;i<count;i++){ids[i]=stoi(argv(2+i*2));values[i]=strzone(argv(3+i*2));}
        fb_tx_begin("Edit layers");
        for(int i=0;i<count;i++){fb_organize_action(operation,ids[i],values[i]);strunzone(values[i]);}
        fb_tx_commit();memfree(ids);memfree(values);strunzone(operation);return TRUE;
    }
    if(argv(0)=="ftebroom_filter_tag") {cvar_set("ftebroom_hidden_tags",itos((int)cvar("ftebroom_hidden_tags")^stoi(argv(1))));return TRUE;}
    if(argv(0)=="ftebroom_filter_class") {
        string token=strcat("|",argv(1),"|"),hidden=cvar_string("ftebroom_hidden_classes");
        int at=strstrofs(hidden,token,0);
        if(at<0)hidden=strcat(hidden,token);else hidden=strcat(substring(hidden,0,at),substring(hidden,at+strlen(token),-1));
        cvar_set("ftebroom_hidden_classes",hidden);return TRUE;
    }

    if(argv(0)=="ftebroom_entity_remove") {
        int propertyCount=0;while(argv(propertyCount+1)!="" && propertyCount<256)propertyCount++;
        string *names=memalloc(max(1,propertyCount)*sizeof(string));
        for(int i=0;i<propertyCount;i++)names[i]=strzone(argv(i+1));
        fb_tx_begin("Remove entity properties");
        for(int i=0;i<propertyCount;i++){fb_entity_property("remove",names[i],"");strunzone(names[i]);}
        fb_tx_commit();memfree(names);return TRUE;
    }
    if(argv(0)=="ftebroom_entity_defaults"){fb_entity_apply_defaults(argv(1));return TRUE;}
    if(argv(0)=="ftebroom_entity_property") {fb_entity_property(argv(1),argv(2),argv(3));return TRUE;}
    if(argv(0)=="ftebroom_entity_create") {fb_entity_create(argv(1),stoi(argv(2)),stov(argv(3)));return TRUE;}
    if(argv(0)=="ftebroom_entity_definitions_loaded") {fb_entity_definitions_load();editor_ents_reload();fb_grid_geometry_epoch++;return TRUE;}
    if(argv(0)=="ftebroom_entity_definition_path") {string path=strzone(argv(1));fb_tx_set_key(0,"_tb_def",path,HIST_ENTITY);strunzone(path);return TRUE;}
    return FALSE;
}

// Compilation settings edit the same per-map ordered mod list as TrenchBroom.
// One transaction preserves Undo and all unrelated worldspawn properties.
void fb_compile_mods(string replacement)
{
    string mods=strzone(replacement);fb_document_tick();
    if(fb_nodes[0].fields["_tb_mod"]==mods){strunzone(mods);return;}
    string data="";int count=fb_entity_tokenize(terrain_edit(TEREDIT_ENT_GET,0));
    for(int k=0;k<count;k+=2)if(argv(k)!="_tb_mod")data=strcat(data,fb_map_quote(argv(k))," ",fb_map_quote(argv(k+1)),"\n");
    if(mods!="")data=strcat(data,"\"_tb_mod\" ",fb_map_quote(mods),"\n");
    data=strzone(data);fb_tx_begin("Enabled mods");fb_tx_entity_set(0,data,HIST_ENTITY);fb_tx_commit();strunzone(data);strunzone(mods);
}
void fb_attach_wad(string value)
{
    string path=strzone(value);fb_document_tick();
    if(fb_node_count<2){strunzone(path);return;}
    string key="wad";
    if(isnull(fb_nodes[0].fields[key])&&!isnull(fb_nodes[0].fields["_wad"]))key="_wad";
    string list=fb_nodes[0].fields[key];
    string normalized=sprintf(";%s;",strreplace("\\","/",list));
    string entry=sprintf(";%s;",path);
    if(path!=""&&strstrofs(normalized,entry,0)<0) {
        string updated=path;
        if(list!="") {
            if(substring(list,strlen(list)-1,1)==";")updated=sprintf("%s%s",list,path);
            else updated=sprintf("%s;%s",list,path);
        }
        fb_tx_begin("Attach WAD");fb_tx_set_key(0,key,updated,HIST_ENTITY);fb_tx_commit();
    }
    strunzone(path);
}
