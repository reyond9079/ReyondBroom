string fb_surface_preview_shader(string source,float alpha);
vector fb_material_image_size(string source);
float fb_surface_shade(vector normal);
float fb_surface_opacity(string source,int tags);
float fb_brush_face_opacity(brushface_t *face,int tags);
int fb_filter_face_tags(brushface_t *face,int contents);
int fb_compiler_only_face(brushface_t *face);
float fb_preview_grid_alpha();
float fb_grid();
void fb_preview_face_grid(brushface_t *face,int points,float spacing,float opacity);
vector fb_visual_current_wire;
void(int mod, int id) DrawEngineBrushWireframe =
{
	vector col = '1 0 0';
    if(cvar("ca_brush_view") && !brush_isselected(mod,id)) col=autocvar_ftebroom_color_brush_edges;
    string wire="chop";
    if(cvar("ca_brush_view")) {
        col=fb_visual_current_wire;
        wire="ftebroom/orthowire";
        shaderforname(wire,"{\ncull none\n{\nmap $whiteimage\nblendfunc blend\nrgbgen vertex\nalphagen vertex\nnodepthtest\n}\n}");
    }
	for(int facenum = 0;;)
	{
		int points = brush_getfacepoints(mod, id, ++facenum, &facepoints[0], facepoints.length);
		if (!points)
			break;	//end of face list, I guess

		R_BeginPolygon(wire);
		R_PolygonVertex(facepoints[0], '0 0', col, 1);
		for (int point = 1; point < points; point++)
		{
			R_PolygonVertex(facepoints[point], '0 0', col, 1);
			R_EndPolygon();
			R_PolygonVertex(facepoints[point], '0 0', col, 1);
		}
		R_PolygonVertex(facepoints[0], '0 0', col, 1);
		R_EndPolygon();
	}
};
void(patchvert_t *cp, patchinfo_t info, vector col, float alpha) DrawQCPatchTextured;
void(int mod, int id, float alpha) DrawEngineBrushFaded =
{	//draw one of the engine's brushes, but faded.
	const vector col = '1 1 1';
	static int contents;
	static brushface_t faces[MAX_BRUSHFACES];
	int numfaces = brush_get(mod, id, &faces[0], faces.length, &contents);
	if (!numfaces)	
	{
		numfaces = patch_getmesh(mod, id, __NULL__, 0, __NULL__);	//ask how much space we need
		if (numfaces)
		{
			patchvert_t *v = memalloc(sizeof(*v)*numfaces);
			static patchinfo_t patchinfo;
			patch_getmesh(mod, id, v, numfaces, &patchinfo);	//now we can actually get it
			DrawQCPatchTextured(v, patchinfo, col, alpha);
			memfree(v);
		}
		
		return;
	}

	for(int f = 0; f < numfaces; f++)
	{
		if(fb_compiler_only_face(&faces[f]))continue;
		int points = brush_getfacepoints(mod, id, 1+f, &facepoints[0], facepoints.length);
		if (!points)
			continue;

		//this is unfortunate. the built in shaders expect to use lightmaps. we don't have those.
		//because lightmaps are special things, we end up in a real mess. so lets just make sure there's a shader now, because we can.
		//FIXME: we don't manage to pick up the size of the original wad image
		
        float fadedAlpha=alpha*fb_brush_face_opacity(&faces[f],fb_filter_face_tags(&faces[f],contents));
        string materialname=fb_surface_preview_shader(faces[f].shadername,fadedAlpha);
        vector faceColor=col;if(cvar("ftebroom_classic_map"))faceColor*=fb_surface_shade(faces[f].planenormal);

		vector sz = drawgetimagesize(materialname);
		R_BeginPolygon(materialname, 3);
		for (int point = 0; point < points; point++)
			R_PolygonVertex(facepoints[point], [(facepoints[point] * faces[f].sdir + faces[f].sbias)/sz_x, (facepoints[point] * faces[f].tdir + faces[f].tbias)/sz_y], faceColor, fadedAlpha);
		R_EndPolygon();
	}
};

void(patchvert_t *vert, patchinfo_t info, string shader, vector col, float alpha) DrawQCPatchWireframe =
{
	int x,y,cp;
	R_BeginPolygon(shader);
	for (y = 0, cp = 0; y < info.cpheight; y++, cp++)
		for (x = 0; x < info.cpwidth-1; x++)
		{
			R_PolygonVertex(vert[cp].xyz, [vert[cp].s, vert[cp].t], col, alpha);
			cp++;
			R_PolygonVertex(vert[cp].xyz, [vert[cp].s, vert[cp].t], col, alpha);
			R_EndPolygon();
		}
	for (x = 0; x < info.cpwidth; x++)
		for (y = 0, cp=x; y < info.cpheight-1; y++)
		{
			R_PolygonVertex(vert[cp].xyz, [vert[cp].s, vert[cp].t], col, alpha);
			cp += info.cpwidth;
			R_PolygonVertex(vert[cp].xyz, [vert[cp].s, vert[cp].t], col, alpha);
			R_EndPolygon();
		}
};

void(brushface_t *faces, int numfaces, string shader, vector col, float alpha) DrawQCBrushWireframe =
{
	int f;
	int point, points;
	for(f = 0; f < numfaces;)
	{
		points = brush_calcfacepoints(++f, faces, numfaces, facepoints, MAX_FACEPOINTS);
		if (!points)
			continue;	//should probably warn somehow about this
		R_BeginPolygon(shader);
		R_PolygonVertex(facepoints[0], '0 0', col, alpha);
		for (point = 0; point < points-1; )
		{
			point++;
			R_PolygonVertex(facepoints[point], '0 0', col, alpha);
			R_EndPolygon();
			R_PolygonVertex(facepoints[point], '0 0', col, alpha);
		}
		R_PolygonVertex(facepoints[0], '0 0', col, alpha);
		R_EndPolygon();
	}
};
void(brushface_t *faces, int numfaces, string shader, vector col, float alpha) DrawQCBrushSolid =
{
	int f;
	int point, points;
	float gridAlpha=fb_preview_grid_alpha(),spacing=0;
	if(gridAlpha)spacing=fb_grid();
	for(f = 0; f < numfaces;)
	{
		points = brush_calcfacepoints(++f, faces, numfaces, facepoints, MAX_FACEPOINTS);
		if (!points)
			continue;	//should probably warn somehow about this
		R_BeginPolygon(shader);
		vector faceColor=col;
		if(shader=="ftebroom/shape-preview")
			faceColor*=0.62+0.38*fabs(faces[f-1].planenormal*normalize('0.3 -0.5 1'));
		for (point = 0; point < points; point++)
			R_PolygonVertex(facepoints[point], '0 0', faceColor, alpha);
		R_EndPolygon();
		if(gridAlpha)fb_preview_face_grid(&faces[f-1],points,spacing,gridAlpha);
	}
};
void(brushface_t *faces, int numfaces, vector col, float alpha) DrawQCBrushTextured =
{
	int f;
	int point, points;
	float gridAlpha=fb_preview_grid_alpha(),spacing=0;
	if(gridAlpha)spacing=fb_grid();
	for(f = 0; f < numfaces; f++)
	{
		if(fb_compiler_only_face(&faces[f]))continue;
		points = brush_calcfacepoints(1+f, faces, numfaces, facepoints, MAX_FACEPOINTS);
		if (points)
		{
			//this is unfortunate. the built in shaders expect to use lightmaps. we don't have those.
			//because lightmaps are special things, we end up in a real mess. so lets just make sure there's a shader now, because we can.
			//FIXME: we don't manage to pick up the size of the original wad image
			float faceAlpha=alpha*fb_brush_face_opacity(&faces[f],fb_filter_face_tags(&faces[f],0));
            string materialname=fb_surface_preview_shader(faces[f].shadername,faceAlpha);
            vector faceColor=col;if(cvar("ftebroom_classic_map"))faceColor*=fb_surface_shade(faces[f].planenormal);

			vector sz = drawgetimagesize(materialname);
			R_BeginPolygon(materialname, 3);
			for (point = 0; point < points; point++)
				R_PolygonVertex(facepoints[point], [(facepoints[point] * faces[f].sdir + faces[f].sbias)/sz_x, (facepoints[point] * faces[f].tdir + faces[f].tbias)/sz_y], faceColor, faceAlpha);
			R_EndPolygon();
			if(gridAlpha)fb_preview_face_grid(&faces[f],points,spacing,gridAlpha);
		}
	}
};
void(patchvert_t *cp, patchinfo_t info, vector col, float alpha) DrawQCPatchTextured =
{
	int x, y;

    brushface_t patchFace={0};patchFace.shadername=info.shadername;
    if(fb_compiler_only_face(&patchFace))return;
    alpha*=fb_surface_opacity(info.shadername,fb_filter_face_tags(&patchFace,0));
    string materialname=fb_surface_preview_shader(info.shadername,alpha);

	R_BeginPolygon(materialname);
	for (y = 0; y < info.cpheight-1; y++, cp++)
	for (x = 0; x < info.cpwidth-1; x++, cp++)
	{
#if 1
		R_PolygonVertex(cp[0].xyz, [cp[0].s,cp[0].t], col, alpha);
		R_PolygonVertex(cp[1].xyz, [cp[1].s,cp[1].t], col, alpha);
		R_PolygonVertex(cp[1+info.cpwidth].xyz, [cp[1+info.cpwidth].s,cp[1+info.cpwidth].t], col, alpha);
		R_PolygonVertex(cp[0+info.cpwidth].xyz, [cp[0+info.cpwidth].s,cp[0+info.cpwidth].t], col, alpha);
#else
		R_PolygonVertex(cp[0].xyz, [cp[0].s,cp[0].t], cp[0].rgb, cp[0].a);
		R_PolygonVertex(cp[1].xyz, [cp[1].s,cp[1].t], cp[1].rgb, cp[1].a);
		R_PolygonVertex(cp[1+info.cpwidth].xyz, [cp[1+info.cpwidth].s,cp[1+info.cpwidth].t], cp[1+info.cpwidth].rgb, cp[1+info.cpwidth].a);
		R_PolygonVertex(cp[0+info.cpwidth].xyz, [cp[0+info.cpwidth].s,cp[0+info.cpwidth].t], cp[0+info.cpwidth].rgb, cp[0+info.cpwidth].a);
#endif
		R_EndPolygon();
	}
};

void(vector *p, int points, string shader, vector col, float alpha) DrawAxisExtensions =
{
	R_BeginPolygon(shader);
	for (int point = 0; point < points; point++)
	{
		R_PolygonVertex(p[point] + [ 64, 0, 0], '0 0', col, alpha);
		R_PolygonVertex(p[point] + [-64, 0, 0], '0 0', col, alpha);
		R_EndPolygon();
		R_PolygonVertex(p[point] + [0,  64, 0], '0 0', col, alpha);
		R_PolygonVertex(p[point] + [0, -64, 0], '0 0', col, alpha);
		R_EndPolygon();
		R_PolygonVertex(p[point] + [0, 0,  64], '0 0', col, alpha);
		R_PolygonVertex(p[point] + [0, 0, -64], '0 0', col, alpha);
		R_EndPolygon();
	}
};


void(int brushid) editor_drawbbox =
{
	static vector bbox[2];
	int p = brush_getfacepoints(selectedbrushmodel, brushid, 0, bbox, bbox.length);
	if (p == 2)
	{
		R_BeginPolygon("chop");
#define line(x,y) 			R_PolygonVertex(x, '0 0', '1 0 0', 1);	R_PolygonVertex(y, '0 0', '1 0 0', 1);	R_EndPolygon()
		line(bbox[0], ([bbox[1][0], bbox[0][1], bbox[0][2]]));
		line(bbox[0], ([bbox[0][0], bbox[1][1], bbox[0][2]]));
		line(bbox[0], ([bbox[0][0], bbox[0][1], bbox[1][2]]));
		line(bbox[1], ([bbox[0][0], bbox[1][1], bbox[1][2]]));
		line(bbox[1], ([bbox[1][0], bbox[0][1], bbox[1][2]]));
		line(bbox[1], ([bbox[1][0], bbox[1][1], bbox[0][2]]));

		line(([bbox[1][0], bbox[0][1], bbox[0][2]]), ([bbox[1][0], bbox[1][1], bbox[0][2]]));
		line(([bbox[1][0], bbox[0][1], bbox[0][2]]), ([bbox[1][0], bbox[0][1], bbox[1][2]]));
		line(([bbox[0][0], bbox[1][1], bbox[0][2]]), ([bbox[0][0], bbox[1][1], bbox[1][2]]));
		line(([bbox[0][0], bbox[1][1], bbox[0][2]]), ([bbox[1][0], bbox[1][1], bbox[0][2]]));
		line(([bbox[0][0], bbox[0][1], bbox[1][2]]), ([bbox[0][0], bbox[1][1], bbox[1][2]]));
		line(([bbox[0][0], bbox[0][1], bbox[1][2]]), ([bbox[1][0], bbox[0][1], bbox[1][2]]));
#undef line
	}
};
