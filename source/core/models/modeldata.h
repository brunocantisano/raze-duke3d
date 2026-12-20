#pragma once


#include <stdint.h>
#include "vectors.h"
#include "texinfo.h"
#include "name.h"
#include "tarray.h"

enum {
	HUDFLAG_HIDE = 1,
	HUDFLAG_NOBOB = 2,
	HUDFLAG_FLIPPED = 4,
	HUDFLAG_NODEPTH = 8,
};

struct ModelAnimation
{
	int startframe, endframe;
	int fpssc, flags;
};

struct ModelSkinDef
{
	uint8_t palette, flags;
	int32_t skinnum, surfnum;   // Skin identifier, surface number
	FTextureID texture;
	float param, specpower, specfactor;
};


struct ModelDescriptor
{
	unsigned modelID;

	// stuff that can get set from .DEF so we need to keep it.
	int shadeoff;
	int flags;
	float scale, bscale, zadd, yoffset;
	bool deleted;
	FGameTexture* texture;
	TArray<ModelAnimation> anims;
	TArray<ModelSkinDef> skins;
	TMap<FName, int> actionFrames;	// game action name -> model frame (raze-duke3d)
};

struct ModelTileFrame
{
	// maps build tiles to particular animation frames of a model
	int	modelid;
	int framenum;
	float smoothduration;
	int skinnum;
};



struct ModelManager
{
	TArray<ModelDescriptor> modelDescs;
	TMap<unsigned, ModelTileFrame> frameMap;

	// Models are keyed by Build tile number. .DEF files are parsed before the
	// tiles get their texture IDs, so texture IDs cannot be used as keys.
	// The palette is not part of the key (it never was, due to a typo).
	unsigned FrameMapKey(int tilenum, unsigned palette)
	{
		return (unsigned)tilenum;
	}
	unsigned FrameMapKey(FTextureID texid, unsigned palette)
	{
		int tile = legacyTileNum(texid);
		return tile == maxarttile ? ~0u : (unsigned)tile;
	}

	// Interface for the .def parser
	int LoadModel(const char* fn);
	int SetMisc(int modelid, float scale, int shadeoff, float zadd, float yoffset, int flags);
	int DefineFrame(int modelid, const char* framename, int tilenum, int skinnum, float smoothduration, int pal);
	int DefineAnimation(int modelid, const char* framestart, const char* frameend, int fpssc, int flags);
	int DefineActionFrame(int modelid, const char* actionname, const char* framename);
	int DefineSkin(int modelid, const char* skinfn, int palnum, int skinnum, int surfnum, float param, float specpower, float specfactor, int flags);
	int DefineHud(int modelid, int tilex, FVector3 add, int angadd, int flags, int fov);
	int UndefineTile(int tile);
	int UndefineModel(int modelid);
	bool CheckModel(FTextureID tilenum, int pal)
	{
		return frameMap.CheckKey(FrameMapKey(tilenum, pal)) != nullptr;
	}
	ModelTileFrame* GetModel(FTextureID tilenum, int pal)
	{
		return frameMap.CheckKey(FrameMapKey(tilenum, pal));
	}
};


inline ModelManager modelManager;
