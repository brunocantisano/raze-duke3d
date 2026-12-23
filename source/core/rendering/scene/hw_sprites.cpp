// 
//---------------------------------------------------------------------------
//
// Copyright(C) 2002-2016 Christoph Oelckers
// All rights reserved.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Lesser General Public License as published by
// the Free Software Foundation, either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Lesser General Public License for more details.
//
// You should have received a copy of the GNU Lesser General Public License
// along with this program.  If not, see http://www.gnu.org/licenses/
//
//--------------------------------------------------------------------------
//
/*
** gl_sprite.cpp
** Sprite/Particle rendering
**
*/

#include "matrix.h"
//#include "models.h"
#include "vectors.h"
#include "texturemanager.h"
#include "basics.h"
#include "texinfo.h"

//#include "hw_models.h"
#include "hw_drawstructs.h"
#include "hw_drawinfo.h"
#include "hw_portal.h"
#include "flatvertices.h"
#include "hw_cvars.h"
#include "hw_clock.h"
#include "hw_material.h"
#include "hw_dynlightdata.h"
#include "hw_lightbuffer.h"
#include "hw_renderstate.h"
#include "hw_models.h"
#include "hw_viewpointbuffer.h"
#include "hw_voxels.h"
#include "buildtiles.h"
#include "model.h"
#include "model_gltf.h"
#include "models/modeldata.h"
#include "hw_bonebuffer.h"
#include "gamecontrol.h"
#include "c_cvars.h"
#include "c_dispatch.h"

CVARD(Bool, r_glb, true, CVAR_ARCHIVE, "draw GLB models attached to tiles in .def files")
CVARD(Float, r_glb_yawoffset, 0.f, CVAR_ARCHIVE, "extra rotation in degrees applied to GLB models (use if your models face the wrong way)")
CVARD(Bool, r_glb_mirror, true, CVAR_ARCHIVE, "mirror GLB models along their depth axis to convert glTF's right-handed space")

//==========================================================================
//
// 
//
//==========================================================================

void HWSprite::DrawSprite(HWDrawInfo* di, FRenderState& state, bool translucent)
{
	bool additivefog = false;
	bool foglayer = false;

	if (translucent)
	{
		// The translucent pass requires special setup for the various modes.

		// for special render styles brightmaps would not look good - especially for subtractive.
		if (RenderStyle.BlendOp != STYLEOP_Add)
		{
			state.EnableBrightmap(false);
		}

		state.SetRenderStyle(RenderStyle);
		state.SetTextureMode(RenderStyle);
		state.AlphaFunc(Alpha_Greater, alphaThreshold);

		if (RenderStyle.BlendOp == STYLEOP_Add && RenderStyle.DestAlpha == STYLEALPHA_One)
		{
			additivefog = true;
		}
	}

#if 0
	if (dynlightindex == -1)	// only set if we got no light buffer index. This covers all cases where sprite lighting is used.
	{
		float out[3] = {};
		//di->GetDynSpriteLight(gl_light_sprites ? actor : nullptr, gl_light_particles ? particle : nullptr, out);
		//state.SetDynLight(out[0], out[1], out[2]);
	}
#endif


	if (RenderStyle.Flags & STYLEF_FadeToBlack)
	{
		fade = 0;
		additivefog = true;
	}

	if (RenderStyle.BlendOp == STYLEOP_RevSub || RenderStyle.BlendOp == STYLEOP_Sub)
	{
		if (!modelframe)
		{
			// non-black fog with subtractive style needs special treatment
			if (fade != 0)
			{
				foglayer = true;
				// Due to the two-layer approach we need to force an alpha test that lets everything pass
				state.AlphaFunc(Alpha_Greater, 0);
			}
		}
		else RenderStyle.BlendOp = STYLEOP_Fuzz;	// subtractive with models is not going to work.
	}

	SetLightAndFog(di, state, fade, palette, shade, visibility, alpha);


	if (modelframe == 0)
	{
		state.SetMaterial(texture, UF_Texture, 0, CLAMP_XY, TRANSLATION(Translation_Remap + curbasepal, palette).index(), -1);
		state.SetNormal(0, 0, 0);


		if (screen->BuffersArePersistent())
		{
			CreateVertices(di);
		}
		state.SetLightIndex(-1);
		state.Draw(DT_TriangleStrip, vertexindex, 4);

		if (foglayer)
		{
			bool foggy = (GlobalMapFog || (fade & 0xffffff));
			auto ShadeDiv = lookups.tables[palette].ShadeFactor;
			if (ShadeDiv >= 1 / 1000.f && foggy)
			{
				// If we get here we know that we have colored fog and no fixed colormap.
				float density = GlobalMapFog ? GlobalFogDensity : 350.f - Scale(numshades - shade, 150, numshades);
				state.SetFog((GlobalMapFog) ? GlobalMapFog : fade, density * hw_density);
				state.SetTextureMode(TM_FOGLAYER);
				state.SetRenderStyle(STYLE_Translucent);
				state.Draw(DT_TriangleStrip, vertexindex, 4);
				state.SetTextureMode(TM_NORMAL);
			}
		}
	}
	else
	{
		FHWModelRenderer mr(state, dynlightindex);
		if (modelframe < 0)
		{
			state.mModelMatrix = rotmat;

			auto model = voxel->model;
			state.SetDepthFunc(DF_LEqual);
			state.EnableTexture(true);
			model->BuildVertexBuffer(&mr);
			bool mirrored = ((Sprite->cstat & CSTAT_SPRITE_XFLIP) != 0) ^ ((Sprite->cstat & CSTAT_SPRITE_YFLIP) != 0) ^ portalState.isMirrored();
			mr.BeginDrawModel(RenderStyle, 0, rotmat, mirrored);
			TArray<VSMatrix> a;
			mr.SetupFrame(model, 0, 0, 0, a, -1);
			model->RenderFrame(&mr, TexMan.GetGameTexture(model->GetPaletteTexture()), 0, 0, 0.f, TRANSLATION(Translation_Remap + curbasepal, palette), nullptr, a, -1);
			mr.EndDrawModel(RenderStyle, 0);
			state.SetDepthFunc(DF_Less);
			state.SetVertexBuffer(screen->mVertexData);

		}
		else if (model)
		{
			model->BuildVertexBuffer(&mr);
			mr.BeginDrawModel(RenderStyle, 0, rotmat, false);
			state.SetCulling(Cull_None);	// glTF winding is not reliable after mirroring, draw both sides
			TArray<VSMatrix> nobones;
			model->RenderFrame(&mr, modelSkin, 0, 0, 0.f, NO_TRANSLATION, nullptr, nobones, boneStart);
			mr.EndDrawModel(RenderStyle, 0);
			state.SetDepthFunc(DF_Less);
		}
		state.SetObjectColor(0xffffffff);
		state.SetVertexBuffer(screen->mVertexData);
	}

	if (translucent)
	{
		state.EnableBrightmap(true);
		state.SetRenderStyle(STYLE_Translucent);
		state.SetTextureMode(TM_NORMAL);
	}

	state.SetObjectColor(0xffffffff);
	state.SetAddColor(0);
	state.EnableTexture(true);
	state.SetDynLight(0, 0, 0);
}


//==========================================================================
//
// 
//
//==========================================================================

void HWSprite::CalculateVertices(HWDrawInfo* di, FVector3* v, DVector3* vp)
{
	const auto& HWAngles = di->Viewpoint.HWAngles;

#if 0 // maybe later, it's a bit more tricky with Build.
	// [BB] Billboard stuff
	const bool drawWithXYBillboard = false;
	const bool drawBillboardFacingCamera = false;


	// [Nash] check for special sprite drawing modes
	if (drawWithXYBillboard || drawBillboardFacingCamera)
	{
		// Compute center of sprite
		float xcenter = (x1 + x2) * 0.5;
		float ycenter = (y1 + y2) * 0.5;
		float zcenter = (z1 + z2) * 0.5;
		float xx = -xcenter + x;
		float zz = -zcenter + z;
		float yy = -ycenter + y;
		Matrix3x4 mat;
		mat.MakeIdentity();
		mat.Translate(xcenter, zcenter, ycenter); // move to sprite center

												  // Order of rotations matters. Perform yaw rotation (Y, face camera) before pitch (X, tilt up/down).
		if (drawBillboardFacingCamera)
		{
			// [CMB] Rotate relative to camera XY position, not just camera direction,
			// which is nicer in VR
			float xrel = xcenter - vp->X;
			float yrel = ycenter - vp->Y;
			float absAngleDeg = RAD2DEG(atan2(-yrel, xrel));
			float counterRotationDeg = 270. - HWAngles.Yaw.Degrees; // counteracts existing sprite rotation
			float relAngleDeg = counterRotationDeg + absAngleDeg;

			mat.Rotate(0, 1, 0, relAngleDeg);
		}

		// [fgsfds] calculate yaw vectors
		float yawvecX = 0, yawvecY = 0, rollDegrees = 0;
		float angleRad = (270. - HWAngles.Yaw).Radians();

		if (drawWithXYBillboard)
		{
			// Rotate the sprite about the vector starting at the center of the sprite
			// triangle strip and with direction orthogonal to where the player is looking
			// in the x/y plane.
			mat.Rotate(-sin(angleRad), 0, cos(angleRad), -HWAngles.Pitch.Degrees);
		}

		mat.Translate(-xcenter, -zcenter, -ycenter); // retreat from sprite center
		v[0] = mat * FVector3(x1, z1, y1);
		v[1] = mat * FVector3(x2, z1, y2);
		v[2] = mat * FVector3(x1, z2, y1);
		v[3] = mat * FVector3(x2, z2, y2);
	}
	else // traditional "Y" billboard mode
#endif
	{
		v[0] = FVector3(x1, z1, y1);
		v[1] = FVector3(x2, z1, y2);
		v[2] = FVector3(x1, z2, y1);
		v[3] = FVector3(x2, z2, y2);
	}
}

//==========================================================================
//
// 
//
//==========================================================================

void HWSprite::CreateVertices(HWDrawInfo* di)
{
	if (modelframe == 0)
	{
		FVector3 v[4];
		CalculateVertices(di, v, &di->Viewpoint.Pos);
		auto vert = screen->mVertexData->AllocVertices(4);
		auto vp = vert.first;
		vertexindex = vert.second;

		vp[0].Set(v[0][0], v[0][1], v[0][2], ul, vt);
		vp[1].Set(v[1][0], v[1][1], v[1][2], ur, vt);
		vp[2].Set(v[2][0], v[2][1], v[2][2], ul, vb);
		vp[3].Set(v[3][0], v[3][1], v[3][2], ur, vb);
	}
}

//==========================================================================
//
// 
//
//==========================================================================

inline void HWSprite::PutSprite(HWDrawInfo* di, bool translucent)
{
	if (translucent && texture && (hw_int_useindexedcolortextures || !checkTranslucentReplacement(texture->GetID(), palette))) alphaThreshold = texture->alphaThreshold;
	else alphaThreshold = 0;

	/*
	if (modelframe == 1 && gl_light_sprites)
	{
		hw_GetDynModelLight(actor, lightdata);
		dynlightindex = screen->mLights->UploadLights(lightdata);
	}
	else*/
		dynlightindex = -1;

	rendered_sprites++;
	vertexindex = -1;
	if (!screen->BuffersArePersistent())
	{
		CreateVertices(di);
	}
	di->AddSprite(this, translucent);
}

//==========================================================================
//
// 
//
//==========================================================================

void HWSprite::Process(HWDrawInfo* di, tspritetype* spr, sectortype* sector, int thruportal)
{
	if (spr == nullptr)
		return;

	auto tex = TexMan.GetGameTexture(spr->spritetexture());
	if (!tex || !tex->isValid()) return;

	texture = tex;
	Sprite = spr;

	modelframe = 0;
	dynlightindex = -1;
	shade = spr->shade;
	palette = spr->pal;
	fade = lookups.getFade(sector->floorpal);	// fog is per sector.
	visibility = sectorVisibility(sector);

	SetSpriteTranslucency(spr, alpha, RenderStyle);

	x = spr->pos.X;
	z = -spr->pos.Z;
	y = -spr->pos.Y;
	auto vp = di->Viewpoint;

	if ((vp.Pos.XY() - DVector2(x, y)).LengthSquared() < 0.125) return;

	if (modelframe == 0)
	{
		int flags = spr->cstat;

		int xsize, ysize, tilexoff, tileyoff;
		const TileOffs* tofs;

		if (hw_hightile && (tofs = GetHiresOffset(spr->spritetexture())))
		{
			xsize = tofs->xsize;
			ysize = tofs->ysize;
			tilexoff = tofs->xoffs;
			tileyoff = tofs->yoffs;
		}
		else
		{
			xsize = (int)tex->GetDisplayWidth();
			ysize = (int)tex->GetDisplayHeight();
			tilexoff = (int)tex->GetDisplayLeftOffset();
			tileyoff = (int)tex->GetDisplayTopOffset();

		}

		int heinum = 0; // tspriteGetSlope(tspr); // todo: slope sprites

		if (heinum == 0)
		{
			tilexoff += spr->xoffset;
			tileyoff += spr->yoffset;
		}

		// convert to render space.
		float sx = (float)spr->scale.X * 0.8f; // weird Build fuckery. Face sprites are rendered at 80% width only.
		float sy = (float)spr->scale.Y;
		float width = xsize * sx;
		float height = ysize * sy;
		float xoff = tilexoff * sx;
		float yoff = tileyoff * sy;

		if (xsize & 1) xoff -= sx * 0.5f;  // Odd xspans (taken from polymost as-is)

		if (spr->cstat & CSTAT_SPRITE_YCENTER)
		{
			yoff -= height * 0.5f;
			if (ysize & 1) yoff -= sy * 0.5f;  // Odd yspans (taken from polymost as-is)
		}

		if (flags & CSTAT_SPRITE_XFLIP) xoff = -xoff;
		//if (flags & CSTAT_SPRITE_YFLIP) yoff = -yoff; According to Polymost this must not be done.

		ul = (spr->cstat & CSTAT_SPRITE_XFLIP) ? 0.f : 1.f;
		ur = (spr->cstat & CSTAT_SPRITE_XFLIP) ? 1.f : 0.f;
		vt = (spr->cstat & CSTAT_SPRITE_YFLIP) ? 0.f : 1.f;
		vb = (spr->cstat & CSTAT_SPRITE_YFLIP) ? 1.f : 0.f;
		if (tex->isHardwareCanvas()) std::swap(vt, vb);

		float viewvecX = vp.ViewVector.X;
		float viewvecY = vp.ViewVector.Y;

		x = spr->pos.X;
		y = -spr->pos.Y;
		z = -spr->pos.Z;

		x1 = x - viewvecY * (xoff - (width * 0.5f));
		x2 = x - viewvecY * (xoff + (width * 0.5f));
		y1 = y + viewvecX * (xoff - (width * 0.5f));
		y2 = y + viewvecX * (xoff + (width * 0.5f));

		z1 = z + yoff;
		z2 = z + height + yoff;
		if (z1 < z2)
		{
			// Make sure that z1 is the higher one. Some utilities expect it to be oriented this way.
			std::swap(z1, z2);
			std::swap(vt, vb);
		}
	}
	else
	{
		x1 = x2 = x;
		y1 = y2 = y;
		z1 = z2 = z;
		texture = nullptr;
	}

	depth = (float)((x - vp.Pos.X) * vp.TanCos + (y - vp.Pos.Y) * vp.TanSin);

#if 0 // huh?
	if ((texture && texture->GetTranslucency()) || (RenderStyle.Flags & STYLEF_RedIsAlpha) || (modelframe && spr->RenderStyle != DefaultRenderStyle()))
	{
		if (hw_styleflags == STYLEHW_Solid)
		{
			RenderStyle.SrcAlpha = STYLEALPHA_Src;
			RenderStyle.DestAlpha = STYLEALPHA_InvSrc;
		}
		hw_styleflags = STYLEHW_NoAlphaTest;
	}
#endif

	PutSprite(di, true);
}


//==========================================================================
//
// 
//
//==========================================================================

bool HWSprite::ProcessVoxel(HWDrawInfo* di, voxmodel_t* vox, tspritetype* spr, sectortype* sector, bool rotate)
{
	Sprite = spr;
	auto ownerActor = spr->ownerActor;

	texture = nullptr;
	modelframe = -1;
	dynlightindex = -1;
	shade = spr->shade;
	palette = spr->pal;
	fade = lookups.getFade(sector->floorpal);	// fog is per sector.
	visibility = sectorVisibility(sector);
	voxel = vox;

	auto ang = spr->Angles.Yaw + ownerActor->sprext.rot.Yaw;
	if ((spr->clipdist & TSPR_MDLROTATE) || rotate)
	{
		int myclock = (PlayClock << 3) + MulScale(4 << 3, (int)di->Viewpoint.TicFrac, 16);
		ang += DAngle::fromBuild(myclock);
	}


	if (!vox || (spr->cstat & CSTAT_SPRITE_ALIGNMENT_MASK) == CSTAT_SPRITE_ALIGNMENT_FLOOR) return false;

	SetSpriteTranslucency(spr, alpha, RenderStyle);


	FVector3 scalevec = { voxel->scale, voxel->scale, voxel->scale };
	FVector3 translatevec = { 0, 0, voxel->zadd * voxel->scale };

	float basescale = voxel->bscale;
	float sprxscale = (float)spr->scale.X * 0.8f * basescale;
	if ((spr->ownerActor->spr.cstat & CSTAT_SPRITE_ALIGNMENT_MASK) == CSTAT_SPRITE_ALIGNMENT_WALL)
	{
		sprxscale *= 1.25f;
		auto rvec = ownerActor->sprext.rot.Yaw.ToVector();
		translatevec.Y -= spr->xoffset * rvec.X / 64;
		translatevec.X += spr->xoffset * rvec.Y / 64;
	}

	if (spr->cstat & CSTAT_SPRITE_YFLIP) 
	{ 
		scalevec.Z = -scalevec.Z; 
		translatevec.Z = -translatevec.Z; 
	}
	if (spr->cstat & CSTAT_SPRITE_XFLIP)
	{
		scalevec.X = -scalevec.X;
		translatevec.X = -translatevec.X;
		translatevec.Y = -translatevec.Y;
	}

	scalevec.X *= sprxscale; 
	translatevec.X *= sprxscale; 
	scalevec.Y *= sprxscale; 
	translatevec.Y *= sprxscale;
	float sprzscale = (float)spr->scale.Y * basescale;
	scalevec.Z *= sprzscale; 
	translatevec.Z *= sprzscale;

	float zpos = (float)(spr->pos.Z + ownerActor->sprext.position_offset.Z);
	float zscale = ((spr->cstat & CSTAT_SPRITE_YFLIP) && (spr->ownerActor->spr.cstat & CSTAT_SPRITE_ALIGNMENT_MASK) != 0) ? -1.f : 1.f;
	zpos -= (spr->yoffset * spr->scale.Y) * zscale * basescale;

	x = (spr->pos.X + ownerActor->sprext.position_offset.X);
	z = -zpos;
	y = -(spr->pos.Y + ownerActor->sprext.position_offset.Y);

	float zoff = voxel->siz.Z * .5f;
	if (!(spr->cstat & CSTAT_SPRITE_YCENTER))
		zoff += voxel->piv.Z;
	else if ((spr->cstat & CSTAT_SPRITE_ALIGNMENT_MASK) != CSTAT_SPRITE_ALIGNMENT_SLAB)
	{
		zoff += voxel->piv.Z;
		zoff -= voxel->siz.Z * .5f;
	}
	if (spr->cstat & CSTAT_SPRITE_YFLIP) zoff = voxel->siz.Z - zoff;

	rotmat.loadIdentity();
	rotmat.translate(x + translatevec.X, z - translatevec.Z, y - translatevec.Y);
	rotmat.rotate(ang.Degrees() - 90., 0, 1, 0);
	rotmat.scale(scalevec.X, scalevec.Z, scalevec.Y);
	// Apply pivot last
	rotmat.translate(-voxel->piv.X, zoff, voxel->piv.Y);



	auto vp = di->Viewpoint;
	depth = (float)((x - vp.Pos.X) * vp.TanCos + (y - vp.Pos.Y) * vp.TanSin);
	PutSprite(di, spriteHasTranslucency(Sprite));
	return true;
}

//==========================================================================
//
// 3D models attached to tiles through .def files.
// Only GLB models are drawn here; the model is scaled so that its rest pose
// is as tall as the sprite it replaces, with its feet on the sprite's base.
//
//==========================================================================

struct ModelAnimTrack
{
	int frameCode;
	double startTime;
};
static TMap<DCoreActor*, ModelAnimTrack> modelAnimTracks;

static FGameTexture* FindModelSkin(const ModelDescriptor& desc, int skinnum, int pal)
{
	const ModelSkinDef* best = nullptr;
	for (auto& sk : desc.skins)
	{
		if (sk.skinnum != skinnum || sk.surfnum != 0) continue;
		if (sk.palette == pal) { best = &sk; break; }
		if (sk.palette == 0) best = &sk;
	}
	return best ? TexMan.GetGameTexture(best->texture, true) : nullptr;
}

bool HWSprite::ProcessModel(HWDrawInfo* di, ModelTileFrame* mframe, tspritetype* spr, sectortype* sector)
{
	if (mframe == nullptr || (unsigned)mframe->modelid >= modelManager.modelDescs.Size()) return false;
	auto& desc = modelManager.modelDescs[mframe->modelid];
	if (desc.deleted || desc.modelID >= Models.Size()) return false;
	auto glb = dynamic_cast<FGLTFModel*>(Models[desc.modelID]);
	if (glb == nullptr) return false;	// other model formats are not drawn yet, fall back to the sprite
	if ((spr->cstat & CSTAT_SPRITE_ALIGNMENT_MASK) == CSTAT_SPRITE_ALIGNMENT_FLOOR) return false;
	if (spr->scale.X == 0 || spr->scale.Y == 0) return true;	// invisible (e.g. the sprite shadow Duke makes for models)

	auto ownerActor = spr->ownerActor;
	Sprite = spr;
	texture = nullptr;
	voxel = nullptr;
	modelframe = 1;
	model = glb;
	modelFrameCode = mframe->framenum;
	if (ownerActor && desc.actionFrames.CountUsed() > 0)
	{
		// an animation tied to the actor's current game action wins over the tile's
		auto code = desc.actionFrames.CheckKey(ownerActor->GetAnimationName());
		if (code) modelFrameCode = *code;
	}
	modelSkin = FindModelSkin(desc, mframe->skinnum, spr->pal);
	dynlightindex = -1;
	shade = spr->shade + desc.shadeoff;
	palette = spr->pal;
	fade = lookups.getFade(sector->floorpal);	// fog is per sector.
	visibility = sectorVisibility(sector);
	SetSpriteTranslucency(spr, alpha, RenderStyle);

	// animation time, restarted whenever this actor switches to another animation
	double now = (PlayClock + di->Viewpoint.TicFrac * 4) / 120.;
	double animTime = now;
	if (ownerActor)
	{
		if (modelAnimTracks.CountUsed() > 8192) modelAnimTracks.Clear();
		auto track = modelAnimTracks.CheckKey(ownerActor);
		if (track == nullptr || track->frameCode != modelFrameCode || track->startTime > now)
		{
			modelAnimTracks.Insert(ownerActor, { modelFrameCode, now });
			animTime = 0;
		}
		else animTime = now - track->startTime;
	}
	TArray<VSMatrix> bones;
	glb->CalculatePose(modelFrameCode, animTime, bones);
	boneStart = screen->mBones->UploadBones(bones);
	static bool warnedBones = false;
	if (boneStart < 0 && bones.Size() > 0 && !warnedBones)
	{
		warnedBones = true;
		Printf(TEXTCOLOR_ORANGE "GLB: could not upload bones (%d) for the model\n", bones.SSize());
	}

	// size: as tall as the actor's base sprite
	auto baseTex = ownerActor ? ownerActor->spr.spritetexture() : spr->spritetexture();
	auto tex = TexMan.GetGameTexture(baseTex);
	double tileHeight = tex && tex->isValid() ? tex->GetDisplayHeight() : 64.;
	FVector3 bmin = glb->BoundsMin(), bmax = glb->BoundsMax();
	double modelHeight = max(double(bmax.Y - bmin.Y), 1e-4);
	double bscale = desc.bscale > 0 ? desc.bscale : 1.;
	double worldHeight = tileHeight * spr->scale.Y * bscale;
	float s = float(worldHeight / modelHeight);

	auto ang = spr->Angles.Yaw;
	if (ownerActor) ang += ownerActor->sprext.rot.Yaw;
	if (spr->clipdist & TSPR_MDLROTATE)
	{
		int myclock = (PlayClock << 3) + MulScale(4 << 3, (int)di->Viewpoint.TicFrac, 16);
		ang += DAngle::fromBuild(myclock);
	}

	DVector3 offset = ownerActor ? ownerActor->sprext.position_offset : DVector3(0, 0, 0);
	double zpos = spr->pos.Z + offset.Z;
	if (spr->cstat & CSTAT_SPRITE_YCENTER) zpos += worldHeight * 0.5;
	zpos -= desc.zadd * s;

	x = float(spr->pos.X + offset.X);
	z = float(-zpos);
	y = float(-(spr->pos.Y + offset.Y));

	rotmat.loadIdentity();
	rotmat.translate(x, z, y);
	rotmat.rotate(ang.Degrees() - 90. + r_glb_yawoffset, 0, 1, 0);
	rotmat.scale(s, s, r_glb_mirror ? -s : s);
	rotmat.translate(0, -bmin.Y, 0);

	auto vp = di->Viewpoint;
	depth = (float)((x - vp.Pos.X) * vp.TanCos + (y - vp.Pos.Y) * vp.TanSin);
	PutSprite(di, spriteHasTranslucency(Sprite));
	return true;
}

//==========================================================================
//
// raze-duke3d: first person model of the active playable character.
//
// The game's weapon drawer fills in hudModelRequest; the model is posed and
// its bones uploaded while the main scene is created, and it is drawn on top
// of the finished scene, placed relative to the camera.
//
//==========================================================================

bool hw_hudModelWanted;
// where the hand goes when the .def gives no 'posicao' (forward, right, up from the eye)
static const FVector3 FirstPersonHandDefault(14, 7, -9);

// Live adjustment of the first person model, added to the values in personagens.def.
CVARD(Float, pp_frente, 0.f, 0, "first person model: move forward (game units, added to 'posicao')")
CVARD(Float, pp_direita, 0.f, 0, "first person model: move right (game units, added to 'posicao')")
CVARD(Float, pp_cima, 0.f, 0, "first person model: move up (game units, added to 'posicao')")
CVARD(Float, pp_tamanho, 1.f, 0, "first person model: size multiplier")
CVARD(Float, pp_giro, 0.f, 0, "first person model: extra yaw in degrees (added to 'giro')")
CVARD(Float, pp_inclinacao, 0.f, 0, "first person model: extra pitch in degrees (added to 'inclinacao')")

CCMD(pp_mostrar)
{
	auto ch = modelManager.ActiveCharacter();
	if (!ch || ch->firstPerson.modelid < 0)
	{
		Printf("Nenhum personagem com primeirapessoa escolhido.\n");
		return;
	}
	auto& fp = ch->firstPerson;
	Printf("Copie para o bloco primeirapessoa de \"%s\" no personagens.def:\n", ch->name.GetChars());
	FVector3 pos = fp.position;
	bool hand = fp.handBone.IsNotEmpty() || (fp.handAuto && !fp.hasPosition);
	if (hand && !fp.hasPosition) pos = FirstPersonHandDefault;
	if (fp.handBone.IsNotEmpty()) Printf("    mao \"%s\"\n", fp.handBone.GetChars());
	Printf("    posicao %g %g %g\n", pos.X + pp_frente, pos.Y + pp_direita, pos.Z + pp_cima);
	if (fp.scale > 0) Printf("    escala %g\n", fp.scale * pp_tamanho);
	else Printf("    altura %g\n", fp.height * pp_tamanho);
	Printf("    giro %g\n    inclinacao %g\n", fp.yaw + pp_giro, fp.pitch + pp_inclinacao);
}
static HWSprite hudModelSprite;
static bool hudModelReady;
static int hudModelLastCode = -1;
static double hudModelStart;
static FGLTFModel* hudModelLastModel;

void PrepareHudModel(HWDrawInfo* di)
{
	hudModelReady = false;
	auto& req = hudModelRequest;
	if (!req.active || !r_glb) return;
	auto ch = modelManager.ActiveCharacter();
	if (!ch) return;
	auto& fp = ch->firstPerson;
	if ((unsigned)fp.modelid >= modelManager.modelDescs.Size()) return;
	auto& desc = modelManager.modelDescs[fp.modelid];
	if (desc.deleted || desc.modelID >= Models.Size()) return;
	auto glb = dynamic_cast<FGLTFModel*>(Models[desc.modelID]);
	if (!glb) return;

	// animation time, restarted whenever the animation changes
	double now = (PlayClock + di->Viewpoint.TicFrac * 4) / 120.;
	if (req.frameCode != hudModelLastCode || glb != hudModelLastModel || hudModelStart > now)
	{
		hudModelLastCode = req.frameCode;
		hudModelLastModel = glb;
		hudModelStart = now;
	}

	std::vector<int> hidden;
	for (auto& b : fp.hiddenBones)
	{
		int n = glb->FindBone(b.GetChars());
		if (n >= 0) hidden.push_back(n);
		else
		{
			static TMap<FName, bool> warned;
			FName key(b.GetChars());
			if (!warned.CheckKey(key))
			{
				warned.Insert(key, true);
				Printf(TEXTCOLOR_ORANGE "GLB: primeirapessoa: the model has no bone named '%s'\n", b.GetChars());
			}
		}
	}
	TArray<VSMatrix> bones;
	bool still = fp.idleStill && req.frameCode == req.idleFrameCode;
	int only = fp.onlyBone.IsNotEmpty() ? glb->FindBone(fp.onlyBone.GetChars()) : -1;
	glb->CalculatePose(req.frameCode, still ? 0. : now - hudModelStart, bones, &hidden, only);

	auto& h = hudModelSprite;
	h.boneStart = screen->mBones->UploadBones(bones);
	h.Sprite = nullptr;
	h.texture = nullptr;
	h.voxel = nullptr;
	h.modelframe = 1;
	h.model = glb;
	h.modelFrameCode = req.frameCode;
	h.modelSkin = FindModelSkin(desc, 0, req.palette);
	h.dynlightindex = -1;
	h.shade = req.shade + desc.shadeoff;
	h.palette = req.palette;
	h.fade = req.sector ? lookups.getFade(req.sector->floorpal) : PalEntry(0);
	h.visibility = req.sector ? sectorVisibility(req.sector) : 0;
	h.alpha = 1.f;
	h.RenderStyle = LegacyRenderStyles[STYLE_Normal];

	FVector3 bmin = glb->BoundsMin(), bmax = glb->BoundsMax();
	float s = (fp.scale > 0 ? fp.scale : fp.height / max(bmax.Y - bmin.Y, 1e-4f)) * pp_tamanho;

	// What goes to 'position': the hand (as it is in the idle animation, so
	// that firing animations still move it) or the model's feet.
	FVector3 pivot(0, bmin.Y, 0);
	FVector3 position = fp.position;
	FString handName = fp.handBone;
	if (handName.IsEmpty() && fp.handAuto && !fp.hasPosition) handName = glb->GuessRightHandBone();
	int hand = handName.IsNotEmpty() ? glb->FindBone(handName.GetChars()) : -1;
	if (hand >= 0 && glb->BonePosition(req.idleFrameCode, 0, hand, pivot))
	{
		if (!fp.hasPosition) position = FirstPersonHandDefault;
	}

	// placement in eye space (x = right, y = up, looking down -z), then
	// converted to world space with the inverse of the view matrix.
	const float pixel = 0.15f;	// game units per 320x200 HUD pixel of weapon bob
	VSMatrix local;
	local.loadIdentity();
	local.translate(position.Y + pp_direita + req.offset.X * pixel, position.Z + pp_cima - req.offset.Y * pixel, -(position.X + pp_frente));
	local.rotate(180.f + fp.yaw + pp_giro, 0, 1, 0);
	local.rotate(fp.pitch + pp_inclinacao, 1, 0, 0);
	local.scale(s, s, s);
	local.translate(-pivot.X, -pivot.Y, -pivot.Z);

	VSMatrix view = di->VPUniforms.mViewMatrix;
	VSMatrix toWorld;
	if (!view.inverseMatrix(toWorld)) return;
	toWorld.multMatrix(local);
	h.rotmat = toWorld;
	hudModelReady = true;
}

void DrawHudModel(HWDrawInfo* di, FRenderState& state)
{
	hudModelRequest.active = false;	// the game asks again for the next frame
	if (!hudModelReady) return;
	hudModelReady = false;
	screen->mViewpoints->Bind(state, di->vpIndex);
	state.Clear(CT_Depth);	// drawn over everything else
	state.SetDepthMask(true);
	state.EnableTexture(true);
	hudModelSprite.DrawSprite(di, state, false);
	state.EnableFog(false);
}
