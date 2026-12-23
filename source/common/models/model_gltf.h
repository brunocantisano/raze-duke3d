#pragma once

#include "model.h"
#include "gltf_rig.h"

//
// glTF 2.0 binary (.glb) model with skeletal animation.
//
// Frame numbers handed out by FindFrame encode which clip to play:
//   0                 rest pose
//   1 + clip * 2      clip, looping
//   2 + clip * 2      clip, played once and held on its last pose
// Frame names in .def files are "ClipName" (loop), "ClipName:once" or "rest".
//

// raze-duke3d: what went wrong while loading the player's models, for a message
// that is easier to find than the console.
extern TArray<FString> ModelProblems;

class FGLTFModel : public FModel
{
public:
	FGLTFModel() = default;

	bool Load(const char* fn, int lumpnum, const char* buffer, int length) override;
	int FindFrame(const char* name, bool nodefault) override;
	void RenderFrame(FModelRenderer* renderer, FGameTexture* skin, int frame, int frame2, double inter, FTranslationID translation, const FTextureID* surfaceskinids, const TArray<VSMatrix>& boneData, int boneStartPosition) override;
	void BuildVertexBuffer(FModelRenderer* renderer) override;
	void AddSkins(uint8_t* hitlist, const FTextureID* surfaceskinids) override;

	// Bone matrices for a frame code (see above) at animTime seconds since the
	// animation started.
	// hiddenNodes: bones collapsed together with their children (see GltfRig::Rig::Pose).
	// onlyBone: everything but this bone and its children is collapsed.
	void CalculatePose(int frame, double animTime, TArray<VSMatrix>& bones, const std::vector<int>* hiddenNodes = nullptr, int onlyBone = -1) const;
	int NumBones() const { return rig.NumBones(); }
	int FindBone(const char* name) const { return rig.FindNode(name); }
	const std::vector<std::string>& BoneNames() const { return rig.nodeNames; }
	const std::vector<GltfRig::Clip>& Clips() const { return rig.clips; }
	// Guesses bones by their usual names (Mixamo, Blender, ...): "" if none.
	FString GuessRightHandBone() const;
	// the upper arm the given hand hangs from
	FString GuessArmBone(const char* hand) const;
	// position of a bone for a frame code (see above) at animTime seconds
	bool BonePosition(int frame, double animTime, int bone, FVector3& pos) const;

	// Rest pose bounds in model space (glTF: +Y up).
	FVector3 BoundsMin() const { return FVector3(rig.boundsMin[0], rig.boundsMin[1], rig.boundsMin[2]); }
	FVector3 BoundsMax() const { return FVector3(rig.boundsMax[0], rig.boundsMax[1], rig.boundsMax[2]); }

private:
	void CreateTextures();

	GltfRig::Rig rig;
	TArray<FTextureID> meshSkins;
	bool texturesCreated = false;
};
