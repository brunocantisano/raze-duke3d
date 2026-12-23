//
//---------------------------------------------------------------------------
//
// glTF 2.0 binary (.glb) models with skeletal animation
//
// Copyright(C) 2026 the raze-duke3d contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 2 of the License, or
// (at your option) any later version.
//
//---------------------------------------------------------------------------
//

#include <cmath>
#include "filesystem.h"
#include "cmdlib.h"
#include "printf.h"
#include "model_gltf.h"
#include "texturemanager.h"
#include "modelrenderer.h"
#include "image.h"
#include "gametexture.h"

//===========================================================================
//
// A 1x1 PNG of one colour, for meshes that have no texture
//
//===========================================================================

static uint32_t PngCrc(const uint8_t* data, size_t len, uint32_t crc = 0xffffffff)
{
	for (size_t i = 0; i < len; i++)
	{
		crc ^= data[i];
		for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
	}
	return crc;
}

static void PutBE32(TArray<uint8_t>& out, uint32_t v)
{
	out.Push(uint8_t(v >> 24)); out.Push(uint8_t(v >> 16)); out.Push(uint8_t(v >> 8)); out.Push(uint8_t(v));
}

static void PngChunk(TArray<uint8_t>& out, const char* type, const uint8_t* data, uint32_t len)
{
	PutBE32(out, len);
	unsigned start = out.Size();
	for (int i = 0; i < 4; i++) out.Push(uint8_t(type[i]));
	for (uint32_t i = 0; i < len; i++) out.Push(data[i]);
	PutBE32(out, PngCrc(&out[start], out.Size() - start) ^ 0xffffffff);
}

static TArray<uint8_t> MakeSolidPNG(const float* color)
{
	uint8_t rgba[4];
	for (int i = 0; i < 4; i++) rgba[i] = (uint8_t)clamp(int(color[i] * 255.f + 0.5f), 0, 255);

	TArray<uint8_t> png;
	static const uint8_t sig[] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
	for (auto b : sig) png.Push(b);

	const uint8_t ihdr[] = { 0,0,0,1, 0,0,0,1, 8, 6, 0, 0, 0 };	// 1x1, 8 bit RGBA
	PngChunk(png, "IHDR", ihdr, sizeof(ihdr));

	// zlib stream with one stored block: filter byte + 4 bytes of pixel
	uint8_t raw[5] = { 0, rgba[0], rgba[1], rgba[2], rgba[3] };
	uint32_t a = 1, b = 0;
	for (auto c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
	uint8_t idat[] = { 0x78, 0x01, 0x01, 5, 0, 0xfa, 0xff, raw[0], raw[1], raw[2], raw[3], raw[4],
		uint8_t(b >> 8), uint8_t(b), uint8_t(a >> 8), uint8_t(a) };
	PngChunk(png, "IDAT", idat, sizeof(idat));
	PngChunk(png, "IEND", nullptr, 0);
	return png;
}

static FTextureID TextureFromMemory(const char* name, const uint8_t* data, size_t size)
{
	int lump = fileSystem.AddFromBuffer(name, (char*)data, (int)size, -1, 0);
	if (lump < 0) return FNullTextureID();
	FImageSource* image = FImageSource::GetImage(lump, false);
	if (image == nullptr)
	{
		Printf(TEXTCOLOR_ORANGE "GLB: unsupported embedded image '%s' (use PNG or JPEG)\n", name);
		return FNullTextureID();
	}
	auto tex = MakeGameTexture(CreateImageTexture(image), name, ETextureType::Override);
	return TexMan.AddGameTexture(tex);
}

//===========================================================================
//
//
//
//===========================================================================

TArray<FString> ModelProblems;

bool FGLTFModel::Load(const char* path, int lumpnum, const char* buffer, int length)
{
	std::string error;
	if (!rig.Load(buffer, length, error))
	{
		Printf(TEXTCOLOR_RED "GLB: could not load '%s': %s\n", fileSystem.GetFileFullName(lumpnum), error.c_str());
		ModelProblems.Push(FStringf("%s: %s", fileSystem.GetFileFullName(lumpnum), error.c_str()));
		return false;
	}

	FString base = fileSystem.GetFileFullName(lumpnum);
	FString clips;
	for (auto& c : rig.clips)
	{
		if (clips.Len()) clips += ", ";
		clips.AppendFormat("%s (%.2fs)", c.name.c_str(), c.duration);
	}
	Printf("GLB: loaded '%s': %d vertices, %d bones, clips: %s\n", base.GetChars(), (int)rig.vertices.size(), rig.NumBones(), clips.Len() ? clips.GetChars() : "none");
	return true;
}

//===========================================================================
//
// Textures are created on first use, once the texture manager is fully set up.
//
//===========================================================================

void FGLTFModel::CreateTextures()
{
	if (texturesCreated) return;
	texturesCreated = true;

	TArray<FTextureID> imageTextures(rig.images.size(), true);
	for (size_t i = 0; i < rig.images.size(); i++)
	{
		auto& img = rig.images[i];
		FStringf name("%s/image%d%s", mFileName.GetChars(), int(i), img.mimeType == "image/jpeg" ? ".jpg" : ".png");
		imageTextures[i] = img.data.empty() ? FNullTextureID() : TextureFromMemory(name.GetChars(), img.data.data(), img.data.size());
		img.data.clear();
		img.data.shrink_to_fit();
	}

	meshSkins.Resize((unsigned)rig.meshes.size());
	for (size_t i = 0; i < rig.meshes.size(); i++)
	{
		auto& m = rig.meshes[i];
		if (m.image >= 0 && imageTextures[m.image].isValid())
		{
			meshSkins[i] = imageTextures[m.image];
		}
		else
		{
			auto png = MakeSolidPNG(m.color);
			FStringf name("%s/color%d.png", mFileName.GetChars(), int(i));
			meshSkins[i] = TextureFromMemory(name.GetChars(), png.Data(), png.Size());
		}
	}
	int valid = 0;
	for (auto& id : meshSkins) if (id.isValid()) valid++;
	Printf("GLB: drawing '%s' (%d of %d textures ok)\n", mFileName.GetChars(), valid, meshSkins.SSize());
}

//===========================================================================
//
//
//
//===========================================================================

int FGLTFModel::FindFrame(const char* name, bool nodefault)
{
	if (name == nullptr || *name == 0 || !stricmp(name, "rest")) return 0;

	FString clipname = name;
	bool once = false;
	auto colon = clipname.LastIndexOf(':');
	if (colon >= 0)
	{
		FString mode = clipname.Mid(colon + 1);
		if (!mode.CompareNoCase("once")) once = true;
		else if (mode.CompareNoCase("loop")) return FErr_NotFound;
		clipname.Truncate(colon);
	}
	int clip = rig.FindClip(clipname.GetChars());
	if (clip < 0)
	{
		Printf(TEXTCOLOR_ORANGE "GLB: '%s' has no animation named '%s'\n", mFileName.GetChars(), clipname.GetChars());
		return FErr_NotFound;
	}
	return 1 + clip * 2 + (once ? 1 : 0);
}

//===========================================================================
//
//
//
//===========================================================================

static std::string LowerCase(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static bool Has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

FString FGLTFModel::GuessRightHandBone() const
{
	for (auto& n : rig.nodeNames)
	{
		auto l = LowerCase(n);
		bool right = Has(l, "right") || Has(l, "_r") || Has(l, ".r") || Has(l, "direit");
		bool hand = Has(l, "hand") || Has(l, "mao") || Has(l, "wrist") || Has(l, "pulso");
		bool finger = Has(l, "thumb") || Has(l, "index") || Has(l, "middle") || Has(l, "ring") || Has(l, "pinky") || Has(l, "finger");
		if (right && hand && !finger) return n.c_str();
	}
	return "";
}

FString FGLTFModel::GuessArmBone(const char* hand) const
{
	int first = rig.ParentNode(rig.FindNode(hand)), arm = -1;
	// the last "arm" on the way up (forearm, twist bones, upper arm)...
	for (int n = first, steps = 0; n >= 0 && steps < 6; n = rig.ParentNode(n), steps++)
	{
		auto l = LowerCase(rig.nodeNames[n]);
		if ((Has(l, "arm") || Has(l, "brac")) && !Has(l, "armature")) arm = n;
	}
	// ...or the hand's grandparent when the names do not tell
	if (arm < 0) arm = rig.ParentNode(first) >= 0 ? rig.ParentNode(first) : first;
	return arm >= 0 ? rig.nodeNames[arm].c_str() : "";
}

bool FGLTFModel::BonePosition(int frame, double animTime, int bone, FVector3& pos) const
{
	int clip = frame > 0 ? (frame - 1) / 2 : -1;
	if (clip >= (int)rig.clips.size()) clip = -1;
	float t = clip >= 0 && rig.clips[clip].duration > 0 ? (float)fmod(max(animTime, 0.), (double)rig.clips[clip].duration) : 0.f;
	float p[3];
	if (!rig.NodePosition(clip, t, bone, p)) return false;
	pos = FVector3(p[0], p[1], p[2]);
	return true;
}

void FGLTFModel::CalculatePose(int frame, double animTime, TArray<VSMatrix>& bones, const std::vector<int>* hiddenNodes, int onlyBone) const
{
	int clip = -1;
	float t = 0;
	if (frame > 0)
	{
		clip = (frame - 1) / 2;
		bool once = ((frame - 1) & 1) != 0;
		if (clip < (int)rig.clips.size())
		{
			double duration = rig.clips[clip].duration;
			if (duration <= 0) t = 0;
			else if (once) t = (float)min(animTime, duration);
			else t = (float)fmod(max(animTime, 0.), duration);
		}
		else clip = -1;
	}

	int n = rig.NumBones();
	TArray<float> mats(n * 16, true);
	rig.Pose(clip, t, mats.Data(), hiddenNodes, nullptr, onlyBone);
	bones.Resize(n);
	for (int i = 0; i < n; i++) bones[i].loadMatrix(&mats[i * 16]);
}

//===========================================================================
//
//
//
//===========================================================================

void FGLTFModel::BuildVertexBuffer(FModelRenderer* renderer)
{
	CreateTextures();
	if (GetVertexBuffer(renderer->GetType())) return;

	auto vbuf = renderer->CreateVertexBuffer(true, true);
	SetVertexBuffer(renderer->GetType(), vbuf);

	FModelVertex* vertptr = vbuf->LockVertexBuffer((unsigned)rig.vertices.size());
	for (size_t i = 0; i < rig.vertices.size(); i++)
	{
		const auto& src = rig.vertices[i];
		FModelVertex& v = vertptr[i];
		v.Set(src.pos[0], src.pos[1], src.pos[2], src.uv[0], src.uv[1]);
		v.SetNormal(src.normal[0], src.normal[1], src.normal[2]);
		v.SetBoneSelector(src.joint[0], src.joint[1], src.joint[2], src.joint[3]);
		v.SetBoneWeight(src.weight[0], src.weight[1], src.weight[2], src.weight[3]);
	}
	vbuf->UnlockVertexBuffer();

	unsigned int* indxptr = vbuf->LockIndexBuffer((unsigned)rig.indices.size());
	memcpy(indxptr, rig.indices.data(), rig.indices.size() * sizeof(unsigned int));
	vbuf->UnlockIndexBuffer();
}

//===========================================================================
//
//
//
//===========================================================================

void FGLTFModel::RenderFrame(FModelRenderer* renderer, FGameTexture* skin, int frame, int frame2, double inter, FTranslationID translation, const FTextureID* surfaceskinids, const TArray<VSMatrix>& boneData, int boneStartPosition)
{
	renderer->SetupFrame(this, 0, 0, (unsigned)rig.vertices.size(), boneData, boneStartPosition);

	CreateTextures();
	FGameTexture* lastSkin = nullptr;
	for (unsigned i = 0; i < rig.meshes.size(); i++)
	{
		FGameTexture* meshSkin = skin;
		if (!meshSkin)
		{
			if (surfaceskinids && surfaceskinids[i].isValid()) meshSkin = TexMan.GetGameTexture(surfaceskinids[i], true);
			else if (meshSkins[i].isValid()) meshSkin = TexMan.GetGameTexture(meshSkins[i], true);
			else continue;
		}
		if (meshSkin && meshSkin->isValid())
		{
			if (meshSkin != lastSkin)
			{
				renderer->SetMaterial(meshSkin, false, translation);
				lastSkin = meshSkin;
			}
			renderer->DrawElements(rig.meshes[i].numIndices, rig.meshes[i].firstIndex * sizeof(unsigned int));
		}
	}
}

void FGLTFModel::AddSkins(uint8_t* hitlist, const FTextureID* surfaceskinids)
{
	CreateTextures();
	for (unsigned i = 0; i < meshSkins.Size(); i++)
	{
		if (surfaceskinids && surfaceskinids[i].isValid())
			hitlist[surfaceskinids[i].GetIndex()] |= FTextureManager::HIT_Flat;
		else if (meshSkins[i].isValid())
			hitlist[meshSkins[i].GetIndex()] |= FTextureManager::HIT_Flat;
	}
}
