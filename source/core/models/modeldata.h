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



// raze-duke3d: first person ("hands") model of a playable character.
struct FirstPersonWeapon
{
	int idleFrame = -1;		// model frame codes, -1 = not set
	int fireFrame = -1;
};

struct FirstPersonModel
{
	int modelid = -1;		// index into modelDescs, -1 = none
	// Placement: with a hand bone ('mao', or found by name when no 'posicao'
	// is given) the hand goes to 'position'; otherwise the model's feet do.
	FVector3 position = { -3, 0, -40 };	// forward, right, up from the eye, in game units
	bool hasPosition = false;
	FString handBone;		// bone placed at 'position', "" = none
	bool handAuto = true;	// look for a right hand bone if handBone is empty
	float height = 48;		// rest pose height in game units (used when scale is 0)
	float scale = 0;		// game units per model unit, 0 = use height
	float yaw = 0, pitch = 0;	// extra rotation in degrees
	bool automatic = false;	// guessed from the body model (no primeirapessoa block)
	bool idleStill = false;	// hold the first moment of the idle animation
	FString onlyBone;		// show only this bone and what hangs from it, "" = everything
	TArray<FString> hiddenBones;
	TMap<FName, FirstPersonWeapon> weapons;	// weapon name -> animations, "*" = any weapon
};

// raze-duke3d: a character the player can choose to play as (see the
// 'personagem' command in personagens.def). Its tile frames replace the
// global ones while it is the active character.
struct PlayableCharacter
{
	FString name;
	TMap<unsigned, ModelTileFrame> frames;
	FirstPersonModel firstPerson;
};

// raze-duke3d: filled in by the game's weapon drawer for every frame in which
// the first person model of the active character should replace the 2D weapon.
// The renderer draws it on top of the 3D scene and clears 'active' afterwards.
struct HudModelRequest
{
	bool active = false;
	int frameCode = 0;		// animation to play (see FGLTFModel::FindFrame)
	int idleFrameCode = 0;	// the weapon's idle animation: the hand is placed where it is in it
	FVector2 offset;		// weapon bob/lowering in 320x200 screen pixels (+y = down)
	int shade = 0;
	int palette = 0;
	struct sectortype* sector = nullptr;
};
inline HudModelRequest hudModelRequest;

struct ModelManager
{
	TArray<ModelDescriptor> modelDescs;
	TMap<unsigned, ModelTileFrame> frameMap;

	// raze-duke3d: playable characters
	TArray<PlayableCharacter> characters;
	int activeCharacter = -1;
	FString wantedCharacter;
	int FindCharacter(const char* name) const;
	PlayableCharacter* AddCharacter(const char* name);
	void SelectCharacter(const char* name);
	PlayableCharacter* ActiveCharacter() { return (unsigned)activeCharacter < characters.Size() ? &characters[activeCharacter] : nullptr; }
	// frame code of the first person animation for a weapon, -1 if the active
	// character has no first person model or nothing for that weapon.
	int FirstPersonFrame(FName weapon, bool firing, bool anyWeapon = true);

	// While a model block of a character is parsed, the tile frames it
	// defines are collected here instead of going live.
	TMap<unsigned, ModelTileFrame>* collectFrames = nullptr;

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
		return GetModel(tilenum, pal) != nullptr;
	}
	ModelTileFrame* GetModel(FTextureID tilenum, int pal)
	{
		auto key = FrameMapKey(tilenum, pal);
		if (auto ch = ActiveCharacter())
		{
			if (auto f = ch->frames.CheckKey(key)) return f;
		}
		return frameMap.CheckKey(key);
	}
};


inline ModelManager modelManager;
