void fb_terrain_create(vector position,string material);
// SPDX-License-Identifier: GPL-2.0-or-later
vector fb_entity_drop_position(string classname,vector pixel)
{
    vector depth=[0,0,cvar("ftebroom_plane")];if(cvar("ca_brush_view") && fb_visual_has_bounds)depth=fb_visual_max;
    vector point,normal='0 0 1';
    if(fb_pick(pixel)>0){point=fb_hits[0].point;normal=fb_hits[0].normal;}
    else point=fb_view_plane_point(pixel,cvar("ca_brush_view"),depth);
    vector low='-8 -8 -8',high='8 8 8';
    for(int d=0;d<fb_entity_definition_count;d++)if(fb_entity_definitions[d].classname==classname){low=fb_entity_definitions[d].mins;high=fb_entity_definitions[d].maxs;break;}
    float support=0;for(int a=0;a<3;a++){if(normal[a]>=0)support+=normal[a]*low[a];else support+=normal[a]*high[a];}
    vector origin=fb_snap(point-normal*support);float penetration=point*normal-(origin*normal+support);if(penetration>0)origin+=normal*penetration;
    return origin;
}
string fb_context_vector(vector p){return sprintf("%.9g %.9g %.9g",p_x,p_y,p_z);}
void fb_context_query(vector pixel)
{
    fb_document_tick();cvar_set("ftebroom_context_group","0");cvar_set("ftebroom_context_entity","0");cvar_set("ftebroom_context_brush_entity","0");cvar_set("ftebroom_context_layer","-1");cvar_set("ftebroom_context_material","");cvar_set("ftebroom_context_class","");
    int groups=0;
    for(int n=2;n<fb_node_count;n++)
        if(fb_nodes[n].kind==FB_NODE_GROUP && fb_selection_target(n)==n && fb_selection_selected(n))groups++;
    cvar_set("ftebroom_context_selected_groups",itos(groups));
    cvar_set("ftebroom_context_open_group",itos(fb_open_group));
    cvar_set("ftebroom_context_world_brushes",itos(fb_export_world_brush_selection()));
    cvar_set("ftebroom_context_hit","0");
    vector point=fb_view_plane_point(pixel,cvar("ca_brush_view"),[0,0,cvar("ftebroom_plane")]),normal='0 0 1';
    if(cvar("ca_brush_view")){fb_view_axes(cvar("ca_brush_view"));normal=fb_view_normal;}
    int count=fb_pick(pixel);
    for(int h=0;h<count;h++) {
        fb_hit_t hit=fb_hits[h];if(hit.kind==FB_HIT_HANDLE)continue;
        cvar_set("ftebroom_context_hit","1");
        point=hit.point;if(vlen(hit.normal)>.1)normal=normalize(hit.normal);
        if(hit.node>=0){
            int layer=fb_nodes[hit.node].layer;
            int layerId=0;
            if(layer>=2)layerId=fb_nodes[layer].id;
            cvar_set("ftebroom_context_layer",itos(layerId));
        }
        if(hit.kind==FB_HIT_BRUSH && hit.face>0 && hit.face<=64){
            static brushface_t faces[64];
            int faceCount=brush_get(hit.model,hit.id,faces,64,__NULL__);
            if(hit.face<=faceCount)cvar_set("ftebroom_context_material",faces[hit.face-1].shadername);
        }
        if(hit.node>=0)for(int n=hit.node,steps=0;n>=2 && steps++<fb_node_count;n=fb_nodes[n].parent) {
            if(fb_nodes[n].kind==FB_NODE_GROUP && !cvar("ftebroom_context_group"))cvar_set("ftebroom_context_group",itos(fb_nodes[n].id));
            if(fb_nodes[n].kind==FB_NODE_LAYER)cvar_set("ftebroom_context_layer",itos(fb_nodes[n].id));
            if(fb_nodes[n].kind==FB_NODE_ENTITY){cvar_set("ftebroom_context_class",fb_nodes[n].fields["classname"]);cvar_set("ftebroom_context_entity",itos(fb_nodes[n].id));if(!fb_selection_leaf(n))cvar_set("ftebroom_context_brush_entity","1");}
        }
        break;
    }
    cvar_set("ftebroom_context_point",sprintf("%.9g %.9g %.9g",point_x,point_y,point_z));cvar_set("ftebroom_context_normal",fb_context_vector(normal));cvar_set("ftebroom_context_active_layer",itos(fb_active_layer));cvar_set("ftebroom_context_grid",ftos(cvar("ftebroom_grid_snap")?fb_grid():0));cvar_set("ftebroom_context_grid_origin",fb_context_vector(autocvar_ftebroom_grid_origin));
    cvar_set("ftebroom_context_basis0",fb_context_vector(fb_grid_direction_world('1 0 0')));cvar_set("ftebroom_context_basis1",fb_context_vector(fb_grid_direction_world('0 1 0')));cvar_set("ftebroom_context_basis2",fb_context_vector(fb_grid_direction_world('0 0 1')));
    cvar_set("ftebroom_context_serial",ftos(cvar("ftebroom_context_serial")+1));
}
void fb_entity_move_to(int id)
{
    fb_tool_refresh();fb_document_tick();int node=fb_organize_node(id);if(node<2 || fb_nodes[node].kind!=FB_NODE_ENTITY || fb_selection_leaf(node))return;
    int count=selectedbrushcount;selbrush_t *items=memalloc(count*sizeof(selbrush_t));memcpy(items,selectedbrushes,count*sizeof(selbrush_t));
    fb_tx_begin("Move Brushes to Entity");int model=fb_organize_model(id),valid=model!=0;
    for(int b=0;b<count && valid;b++)if(items[b].model!=model)valid=fb_organize_move_brush(items[b].model,items[b].id,model,FALSE);
    if(valid){fb_organize_cleanup();fb_tx_commit();}else fb_tx_cancel();memfree(items);
}
void fb_entity_select_class(string classname)
{
    string name=strzone(classname);fb_document_tick();fb_tx_begin("Select Entity Class");fb_selection_clear();
    for(int n=2;n<fb_node_count;n++)if(fb_nodes[n].kind==FB_NODE_ENTITY && fb_nodes[n].fields["classname"]==name && fb_pick_allowed(n,0))fb_selection_set(n,TRUE);
    fb_tx_commit();strunzone(name);
}
void fb_entity_drop_preview()
{
    string classname=cvar_string("ftebroom_entity_ghost");if(classname=="")return;
    vector mn=getproperty(VF_MIN),sz=getproperty(VF_SIZE);if(curmousepos_x<mn_x || curmousepos_y<mn_y || curmousepos_x>=mn_x+sz_x || curmousepos_y>=mn_y+sz_y)return;
    vector point=fb_entity_drop_position(classname,curmousepos),low='-8 -8 -8',high='8 8 8';
    for(int d=0;d<fb_entity_definition_count;d++)if(fb_entity_definitions[d].classname==classname){low=fb_entity_definitions[d].mins;high=fb_entity_definitions[d].maxs;break;}
    fb_visual_box(point+low,point+high,'1 0.8 0',0.7,FALSE);
}
// Immutable world-space placement protocol. IDs survive selection changes and
// map history; a missing linked entity is never recreated by a later Save.
void fb_authoring_save()
{
    string request=strzone(argv(1)),guid=strzone(argv(3)),model=strzone(argv(4)),source=strzone(argv(5));
    int epoch=stoi(argv(2)),create=stoi(argv(6)),layer=stoi(argv(8));vector origin=stov(argv(7));
    string optin=strzone(argv(9)),status="stale";
    string classname="func_model";
    if(argv(11)=="misc_model")classname="misc_model";
    if(argv(11)=="cycler")classname="cycler";float normalization=stof(argv(10));
    if(epoch==cvar("ftebroom_map_instance")){
        fb_tool_refresh();fb_document_tick();int id=-1,matches=0;
        for(int n=2;n<fb_node_count;n++)if(fb_nodes[n].kind==FB_NODE_ENTITY)if(fb_nodes[n].fields["_reyondbroom_placement"]==guid){id=fb_nodes[n].id;matches++;}
        if(matches>1 || (create && matches))status="ambiguous";
        else if(id<0 && !create)status="missing";
        else {
            int parent=fb_organize_node(layer);
            if(parent<1 && layer)status="invalid-layer";
            else if(!fb_geom_point(origin))status="invalid-position";
            else {
                fb_tx_begin(id<0?"Create authoring model":"Update authoring model");
                if(id<0){
                    id=terrain_edit(TEREDIT_ENT_ADD,"");
                    fb_tx_entity_set(id,sprintf("\"classname\" \"%s\"\n\"origin\" \"%.9g %.9g %.9g\"\n",classname,origin_x,origin_y,origin_z),HIST_ENTITY);
                    fb_organize_parent(id,parent<1?1:parent);fb_selection_clear();fb_entity_select(id,TRUE);
                }
                float oldNormalization=1,oldScale=1;string scaleKey="modelscale";int migrateClass=FALSE;
                for(int n=2;n<fb_node_count;n++)if(fb_nodes[n].kind==FB_NODE_ENTITY && fb_nodes[n].id==id){
                    migrateClass=classname!="func_model" && fb_nodes[n].fields["classname"]=="func_model";
                    if(fb_nodes[n].fields["_reyondbroom_normalization"]!="")oldNormalization=stof(fb_nodes[n].fields["_reyondbroom_normalization"]);
                    if(fb_nodes[n].fields["modelscale"]!="")oldScale=stof(fb_nodes[n].fields["modelscale"]);
                    if(fb_nodes[n].fields["scale"]!=""){oldScale=stof(fb_nodes[n].fields["scale"]);scaleKey="scale";}
                }
                if(migrateClass)fb_tx_set_key(id,"classname",classname,HIST_ENTITY);
                if(normalization>0 && oldNormalization>0){fb_tx_set_key(id,scaleKey,ftos(oldScale*normalization/oldNormalization),HIST_ENTITY);fb_tx_set_key(id,"_reyondbroom_normalization",ftos(normalization),HIST_ENTITY);}
                fb_tx_set_key(id,"model",model,HIST_ENTITY);
                fb_tx_set_key(id,"_reyondbroom_authoring","1",HIST_ENTITY);
                fb_tx_set_key(id,"_reyondbroom_placement",guid,HIST_ENTITY);
                fb_tx_set_key(id,"_reyondbroom_source",source,HIST_ENTITY);
                fb_tx_set_key(id,"_reyondbroom_fte_q1",optin,HIST_ENTITY);
                fb_tx_commit();status="ok";
            }
        }
    }
    cvar_set("ftebroom_placement_status",status);cvar_set("ftebroom_placement_ack",request);
    strunzone(request);strunzone(guid);strunzone(model);strunzone(source);strunzone(optin);
}
float fb_context_command()
{
    if(argv(0)=="ftebroom_authoring_save"){fb_authoring_save();return TRUE;}
    if(argv(0)=="ftebroom_sound_emitter"){
        int profile=stoi(argv(2));
        if(stoi(argv(1))!=cvar("ftebroom_map_instance") || profile!=cvar("ftebroom_game_profile") ||
           (profile!=0 && profile!=3 && profile!=4) || cvar("ftebroom_bsp_preview"))return TRUE;
        string name=profile==4?"ambient_generic":"target_speaker";
        string key=profile==4?"message":"noise";
        float looping=argv(5)=="1";
        vector position=stov(argv(3));
        string path=argv(4),prefix=profile==0?"sound/rb/":"rb/";
        int length=strlen(path);
        if(length<=strlen(prefix)+4 || length>=64 || substring(path,0,strlen(prefix))!=prefix ||
           substring(path,length-4,4)!=".wav" || strstrofs(path,"..",0)>=0 || strstrofs(path,"//",0)>=0)
            return TRUE;
        for(int i=0;i<length;i++){
            int ch=str2chr(path,i);
            if(!(ch>='a' && ch<='z') && !(ch>='0' && ch<='9') && ch!='/' && ch!='-' && ch!='_' && ch!='.')
                return TRUE;
        }
        for(int axis=0;axis<3;axis++)
            if(!fb_geom_finite(position[axis]) || fabs(position[axis])>autocvar_ftebroom_world_bound)return TRUE;
        path=strzone(path);
        fb_tx_begin("Create sound emitter");
        int previous=fb_selected_entity();
        fb_entity_create(name,FALSE,position);
        if(fb_selected_entity()>0 && fb_selected_entity()!=previous){
            fb_entity_property("set","origin",fb_context_vector(position));
            fb_entity_property("set",key,path);
            if(profile==4){
                fb_entity_property("set","health","8");
                fb_entity_property("set","spawnflags",looping?"0":"48");
            }else if(looping) fb_entity_property("set","spawnflags","1");
            fb_tx_commit();
        }else fb_tx_cancel();
        strunzone(path);
        return TRUE;
    }
    if(argv(0)=="ftebroom_entity_at_cursor") {
        string classname=strzone(argv(1));vector cursorPosition=fb_entity_drop_position(classname,curmousepos);
        fb_entity_create(classname,FALSE,cursorPosition);strunzone(classname);return TRUE;
    }

    if(argv(0)=="ftebroom_context"){fb_context_query([stof(argv(1)),stof(argv(2)),0]);return TRUE;}
    if(argv(0)=="ftebroom_terrain_position") {vector point=fb_entity_drop_position("func_model",[stof(argv(1)),stof(argv(2)),0]);cvar_set("ftebroom_terrain_origin",vtos(point));return TRUE;}
    if(argv(0)=="ftebroom_terrain_create") {fb_terrain_create(stov(argv(1)),argv(2));return TRUE;}
    if(argv(0)=="ftebroom_model_drop") {
        string model=strzone(argv(1)),modelClass="func_model";if(argv(4)=="misc_model"||argv(4)=="cycler"||argv(4)=="cycler_sprite")modelClass=argv(4);
        vector modelPixel=[stof(argv(2)),stof(argv(3)),0];
        vector modelPosition=fb_entity_drop_position(modelClass,modelPixel);float authoring=argv(5)=="authoring";
        string modelOptin=strzone(argv(8)),modelSource=strzone(argv(10));float modelNormalization=stof(argv(9));
        if(!fb_geom_finite(modelNormalization)||modelNormalization<=0)modelNormalization=1;
        if(authoring){vector low=stov(argv(6)),high=stov(argv(7)),modelContact,normal='0 0 1';if(fb_pick(modelPixel)>0){modelContact=fb_hits[0].point;normal=fb_hits[0].normal;}else modelContact=fb_view_plane_point(modelPixel,cvar("ca_brush_view"),[0,0,cvar("ftebroom_plane")]);float support=0;for(int a=0;a<3;a++)support+=normal[a]*(normal[a]>=0?low[a]:high[a]);modelPosition=fb_snap(modelContact-normal*support);modelPosition+=normal*(modelContact*normal-modelPosition*normal-support);}

        for(int axis=0;axis<3;axis++)if(!fb_geom_finite(modelPosition[axis])||fabs(modelPosition[axis])>autocvar_ftebroom_world_bound){strunzone(model);strunzone(modelOptin);strunzone(modelSource);return TRUE;}
        fb_tx_begin("Import model");fb_entity_create(modelClass,FALSE,modelPosition);
        fb_entity_property("set","model",model);
        if(authoring){
            fb_entity_property("set","_reyondbroom_authoring","1");
            if(modelOptin=="fte-q1")fb_entity_property("set","_reyondbroom_fte_q1","1");
            fb_entity_property("set","modelscale",ftos(modelNormalization));
            fb_entity_property("set","_reyondbroom_normalization",ftos(modelNormalization));
            if(modelSource!="")fb_entity_property("set","_reyondbroom_source",modelSource);
            fb_entity_property("set","origin",sprintf("%g %g %g",modelPosition_x,modelPosition_y,modelPosition_z));
        }
        fb_tx_commit();strunzone(model);strunzone(modelOptin);strunzone(modelSource);return TRUE;
    }
    if(argv(0)=="ftebroom_entity_drop"){
        string name=strzone(argv(1));vector pixel=[stof(argv(2)),stof(argv(3)),0];vector position=fb_entity_drop_position(name,pixel);fb_entity_create(name,FALSE,position);strunzone(name);return TRUE;
    }
    if(argv(0)=="ftebroom_entity_move_to"){fb_entity_move_to(stoi(argv(1)));return TRUE;}
    if(argv(0)=="ftebroom_entity_select_class"){fb_entity_select_class(argv(1));return TRUE;}
    return FALSE;
}
