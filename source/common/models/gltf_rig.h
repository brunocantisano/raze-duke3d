#pragma once
//
// gltf_rig: engine-independent loader for binary glTF 2.0 (.glb) models
// with skinning and skeletal animation. It turns a .glb file into a single
// vertex/index list where every vertex is attached to up to four "bones",
// and computes the bone matrices for any animation clip at any time.
//
// Meshes that are not skinned are attached rigidly to their own node, so
// props parented to animated nodes (e.g. a weapon held in a hand) follow the
// animation as well.
//
// All matrices are 4x4, column-major (OpenGL convention), in glTF scene space
// (right-handed, +Y up, 1 unit = 1 meter by convention).
//
// This file has no dependencies on the rest of the engine so it can be unit
// tested on its own (see tools/gltftest/gltftest.cpp).
//

#include <cstdint>
#include <string>
#include <vector>

namespace GltfRig
{

struct Vertex
{
	float pos[3];
	float normal[3];
	float uv[2];
	uint8_t joint[4];
	uint8_t weight[4];	// sums to 255
};

struct Mesh
{
	uint32_t firstIndex;
	uint32_t numIndices;
	int image;			// index into Rig::images, -1 if the material has no base color texture
	float color[4];		// base color factor
};

struct Image
{
	std::string name;
	std::string mimeType;
	std::vector<uint8_t> data;	// encoded PNG/JPEG bytes
};

struct Channel
{
	int node;
	int path;			// 0 = translation, 1 = rotation, 2 = scale
	int interpolation;	// 0 = linear, 1 = step, 2 = cubic spline
	std::vector<float> times;
	std::vector<float> values;	// 3 or 4 floats per key (cubic spline: in-tangent, value, out-tangent)
};

struct Clip
{
	std::string name;
	float duration = 0;
	std::vector<Channel> channels;
};

class Rig
{
public:
	// Parses a .glb (or a .gltf whose buffers are embedded as data URIs).
	bool Load(const void* data, size_t length, std::string& error);

	std::vector<Vertex> vertices;
	std::vector<uint32_t> indices;
	std::vector<Mesh> meshes;
	std::vector<Image> images;
	std::vector<Clip> clips;

	// Rest pose bounding box in scene space.
	float boundsMin[3] = { 0, 0, 0 };
	float boundsMax[3] = { 0, 0, 0 };

	// Number of matrices Pose() writes (one per bone).
	int NumBones() const { return (int)bones.size(); }

	// Finds a clip by name (case insensitive). Returns -1 if not found.
	int FindClip(const char* name) const;

	// Writes NumBones() matrices (16 floats each) for clip at time seconds.
	// clip < 0 gives the rest pose. Time is clamped to the clip's range.
	// hiddenNodes (optional): nodes collapsed to a point together with
	// everything below them, e.g. the head when the model is seen from inside.
	// onlyNode (optional): the opposite, everything that is not this node or
	// below it collapses to its position, e.g. to show nothing but an arm.
	void Pose(int clip, float time, float* outMatrices, const std::vector<int>* hiddenNodes = nullptr, std::vector<float>* outGlobals = nullptr, int onlyNode = -1) const;

	// Position of a node in scene space for clip at time (clip < 0: rest pose).
	bool NodePosition(int clip, float time, int node, float out[3]) const;

	// Finds a node (bone) by name (case insensitive). Returns -1 if not found.
	int FindNode(const char* name) const;
	int ParentNode(int node) const { return node >= 0 && node < (int)nodes.size() ? nodes[node].parent : -1; }

	// Number of distinct joint names: for diagnostics.
	std::vector<std::string> nodeNames;

private:
	struct Node
	{
		int parent = -1;
		bool hasMatrix = false;
		float matrix[16];
		float t[3] = { 0, 0, 0 };
		float r[4] = { 0, 0, 0, 1 };
		float s[3] = { 1, 1, 1 };
	};
	struct Bone
	{
		int node;
		float inverseBind[16];
	};

	std::vector<Node> nodes;
	std::vector<Bone> bones;
	std::vector<int> skeleton;	// joint nodes of the skin the animations move
	friend class SkinJoints;

	void ComputeBounds();
};

}
