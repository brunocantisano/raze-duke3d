//
// gltf_rig: engine-independent loader for binary glTF 2.0 (.glb) models
// with skinning and skeletal animation. See gltf_rig.h.
//
// Copyright(C) 2026 the raze-duke3d contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 2 of the License, or
// (at your option) any later version.
//

#include "gltf_rig.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#define CGLTF_IMPLEMENTATION
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4996 4244 4267)
#endif
#include "cgltf.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace GltfRig
{

//===========================================================================
//
// small matrix helpers (column-major 4x4)
//
//===========================================================================

static void MatIdentity(float* m)
{
	memset(m, 0, 16 * sizeof(float));
	m[0] = m[5] = m[10] = m[15] = 1.f;
}

// r = a * b (r may not alias a or b)
static void MatMul(const float* a, const float* b, float* r)
{
	for (int c = 0; c < 4; c++)
	{
		for (int row = 0; row < 4; row++)
		{
			float sum = 0;
			for (int k = 0; k < 4; k++) sum += a[k * 4 + row] * b[c * 4 + k];
			r[c * 4 + row] = sum;
		}
	}
}

static void MatFromTRS(const float* t, const float* q, const float* s, float* m)
{
	float x = q[0], y = q[1], z = q[2], w = q[3];
	float xx = x * x, yy = y * y, zz = z * z;
	float xy = x * y, xz = x * z, yz = y * z;
	float wx = w * x, wy = w * y, wz = w * z;

	m[0] = (1 - 2 * (yy + zz)) * s[0];
	m[1] = (2 * (xy + wz)) * s[0];
	m[2] = (2 * (xz - wy)) * s[0];
	m[3] = 0;
	m[4] = (2 * (xy - wz)) * s[1];
	m[5] = (1 - 2 * (xx + zz)) * s[1];
	m[6] = (2 * (yz + wx)) * s[1];
	m[7] = 0;
	m[8] = (2 * (xz + wy)) * s[2];
	m[9] = (2 * (yz - wx)) * s[2];
	m[10] = (1 - 2 * (xx + yy)) * s[2];
	m[11] = 0;
	m[12] = t[0];
	m[13] = t[1];
	m[14] = t[2];
	m[15] = 1;
}

static void MatTransformPoint(const float* m, const float* p, float* out)
{
	for (int i = 0; i < 3; i++)
		out[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
}

static void QuatNormalize(float* q)
{
	float len = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (len > 0) for (int i = 0; i < 4; i++) q[i] /= len;
	else { q[0] = q[1] = q[2] = 0; q[3] = 1; }
}

static void QuatSlerp(const float* a, const float* b, float t, float* out)
{
	float bb[4] = { b[0], b[1], b[2], b[3] };
	float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
	if (d < 0) { d = -d; for (auto& v : bb) v = -v; }
	float ka, kb;
	if (d > 0.9995f)
	{
		ka = 1 - t;
		kb = t;
	}
	else
	{
		float theta = acosf(d);
		float st = sinf(theta);
		ka = sinf((1 - t) * theta) / st;
		kb = sinf(t * theta) / st;
	}
	for (int i = 0; i < 4; i++) out[i] = a[i] * ka + bb[i] * kb;
	QuatNormalize(out);
}

//===========================================================================
//
// Load
//
//===========================================================================

struct CgltfDeleter
{
	cgltf_data* data = nullptr;
	~CgltfDeleter() { if (data) cgltf_free(data); }
};

static int NodeIndex(const cgltf_data* data, const cgltf_node* node)
{
	return node ? int(node - data->nodes) : -1;
}

// Turns the joints of a file's skins into the list of bones the shader gets.
// Vertices store bone numbers in a byte, so there can be 256 at most. Exporters
// often write the same skeleton once per mesh, and full skeletons have many
// joints that move nothing, so the plain sum of all joints is much larger than
// what is needed. When the copies are separate nodes, the animations only move
// one of them (three.js does this to Mixamo characters made of several meshes),
// so the others have to follow it for the meshes to stay together. If the bones still do not fit, those that move the least are
// merged into their parents.
class SkinJoints
{
	struct Joint
	{
		const cgltf_skin* skin;
		int index;				// in skin->joints
		float weight = 0;		// how much it moves
		int bone = -1;
	};
	const cgltf_data* data;
	const cgltf_skin* mainSkin = nullptr;	// the one the animations move
	std::vector<Joint> used;
	std::map<std::pair<const cgltf_skin*, int>, int> lookup;	// file's joint -> used

	static int Clamp(const cgltf_skin* skin, cgltf_uint j) { return j < skin->joints_count ? (int)j : 0; }

	void Use(const cgltf_skin* skin, int index, float weight)
	{
		auto it = lookup.find({ skin, index });
		if (it == lookup.end())
		{
			it = lookup.insert({ { skin, index }, (int)used.size() }).first;
			used.push_back({ skin, index });
		}
		used[it->second].weight += weight;
	}

	static bool SameMatrix(const float* a, const float* b)
	{
		for (int k = 0; k < 16; k++) if (fabsf(a[k] - b[k]) > 1e-4f * std::max(1.f, fabsf(b[k]))) return false;
		return true;
	}

	// The node that moves this joint: its counterpart in the animated skeleton
	// if this is a copy of it, i.e. same name and same bind matrix.
	int MovingNode(const cgltf_skin* skin, int index, const float* inverseBind) const
	{
		const cgltf_node* node = skin->joints[index];
		if (mainSkin && skin != mainSkin)
		{
			for (size_t i = 0; i < mainSkin->joints_count; i++)
			{
				const cgltf_node* other = mainSkin->joints[i];
				if (other == node) break;
				if (!SameName(other, node)) continue;
				float ib[16];
				InverseBind(mainSkin, (int)i, ib);
				if (SameMatrix(ib, inverseBind)) return NodeIndex(data, other);
			}
		}
		return NodeIndex(data, node);
	}

	static void InverseBind(const cgltf_skin* skin, int index, float* out)
	{
		MatIdentity(out);
		if (skin->inverse_bind_matrices) cgltf_accessor_read_float(skin->inverse_bind_matrices, index, out, 16);
	}

	static bool SameName(const cgltf_node* a, const cgltf_node* b)
	{
		return a->name && b->name && *a->name && strcmp(a->name, b->name) == 0;
	}

	// The closest ancestor that belongs to the same skin, -1 if there is none.
	// The copies of a skeleton can be nested in each other, so an ancestor also
	// counts if it is a copy of one of this skin's joints.
	static int ParentJoint(const cgltf_skin* skin, int index)
	{
		const cgltf_node* self = skin->joints[index];
		for (const cgltf_node* n = self->parent; n; n = n->parent)
		{
			if (SameName(n, self)) continue;
			for (size_t i = 0; i < skin->joints_count; i++) if (skin->joints[i] == n || SameName(skin->joints[i], n)) return (int)i;
		}
		return -1;
	}

public:
	explicit SkinJoints(const cgltf_data* d) : data(d)
	{
		std::vector<bool> animated(data->nodes_count);
		for (size_t a = 0; a < data->animations_count; a++)
		{
			auto& anim = data->animations[a];
			for (size_t c = 0; c < anim.channels_count; c++)
				if (anim.channels[c].target_node) animated[NodeIndex(data, anim.channels[c].target_node)] = true;
		}
		size_t most = 0;
		for (size_t s = 0; s < data->skins_count; s++)
		{
			auto& skin = data->skins[s];
			size_t count = 0;
			for (size_t i = 0; i < skin.joints_count; i++) if (animated[NodeIndex(data, skin.joints[i])]) count++;
			if (count > most)
			{
				most = count;
				mainSkin = &skin;
			}
		}
	}

	std::vector<int> MainSkeleton() const
	{
		std::vector<int> nodes;
		if (mainSkin) for (size_t i = 0; i < mainSkin->joints_count; i++) nodes.push_back(NodeIndex(data, mainSkin->joints[i]));
		return nodes;
	}

	void AddMesh(const cgltf_mesh* mesh, const cgltf_skin* skin)
	{
		for (size_t p = 0; p < mesh->primitives_count; p++)
		{
			const cgltf_primitive& prim = mesh->primitives[p];
			const cgltf_accessor* ajnt = cgltf_find_accessor(&prim, cgltf_attribute_type_joints, 0);
			const cgltf_accessor* awgt = cgltf_find_accessor(&prim, cgltf_attribute_type_weights, 0);
			if (!ajnt || !awgt)
			{
				Use(skin, 0, 1);
				continue;
			}
			for (size_t v = 0; v < ajnt->count; v++)
			{
				cgltf_uint j[4] = {};
				float w[4] = {};
				cgltf_accessor_read_uint(ajnt, v, j, 4);
				cgltf_accessor_read_float(awgt, v, w, 4);
				if (w[0] + w[1] + w[2] + w[3] <= 0) w[0] = 1;
				for (int k = 0; k < 4; k++) if (w[k] > 0) Use(skin, Clamp(skin, j[k]), w[k]);
			}
		}
	}

	bool MakeBones(std::vector<Rig::Bone>& bones, size_t limit)
	{
		// Same node and same bind matrix: the same bone, written once per skin.
		size_t first = bones.size();
		std::vector<float> weights;
		for (auto& u : used)
		{
			Rig::Bone b;
			InverseBind(u.skin, u.index, b.inverseBind);
			b.node = MovingNode(u.skin, u.index, b.inverseBind);
			for (size_t i = first; i < bones.size() && u.bone < 0; i++)
			{
				if (bones[i].node == b.node && SameMatrix(bones[i].inverseBind, b.inverseBind)) u.bone = (int)i;
			}
			if (u.bone < 0)
			{
				u.bone = (int)bones.size();
				bones.push_back(b);
			}
			weights.resize(bones.size());
			weights[u.bone] += u.weight;
		}
		if (bones.size() <= limit) return true;

		// Too many: move the joints of the least important bone to their parents
		// and count again.
		int least = -1;
		for (size_t i = first; i < bones.size(); i++)
		{
			if (least >= 0 && weights[i] >= weights[least]) continue;
			bool movable = true;
			for (auto& u : used) if (u.bone == (int)i && ParentJoint(u.skin, u.index) < 0) movable = false;
			if (movable) least = (int)i;
		}
		if (least < 0) return false;

		std::map<std::pair<const cgltf_skin*, int>, int> redirect;
		for (auto& u : used) if (u.bone == least) redirect[{ u.skin, u.index }] = ParentJoint(u.skin, u.index);
		auto oldUsed = std::move(used);
		auto oldLookup = std::move(lookup);
		used.clear();
		lookup.clear();
		auto target = [&](const Joint& u)
		{
			auto it = redirect.find({ u.skin, u.index });
			return it == redirect.end() ? u.index : it->second;
		};
		for (auto& u : oldUsed) Use(u.skin, target(u), u.weight);
		for (auto& l : oldLookup)
		{
			auto& u = oldUsed[l.second];
			lookup[l.first] = lookup.at({ u.skin, target(u) });
		}
		bones.resize(first);
		return MakeBones(bones, limit);
	}

	int Bone(const cgltf_skin* skin, cgltf_uint j) const
	{
		return used[lookup.at({ skin, Clamp(skin, j) })].bone;
	}
};

bool Rig::Load(const void* buffer, size_t length, std::string& error)
{
	cgltf_options options = {};
	CgltfDeleter holder;

	cgltf_result res = cgltf_parse(&options, buffer, length, &holder.data);
	if (res != cgltf_result_success)
	{
		error = "not a valid glTF/GLB file";
		return false;
	}
	cgltf_data* data = holder.data;

	// Compressed geometry would load as empty data and draw nothing.
	for (size_t i = 0; i < data->extensions_required_count; i++)
	{
		std::string ext = data->extensions_required[i];
		if (ext == "KHR_draco_mesh_compression" || ext == "EXT_meshopt_compression" || ext == "KHR_meshopt_compression")
		{
			error = "compressed geometry (" + ext + ") is not supported, export the model without compression";
			return false;
		}
	}

	res = cgltf_load_buffers(&options, data, nullptr);
	if (res != cgltf_result_success)
	{
		error = "could not load the model's buffers (external .bin files are not supported, use .glb)";
		return false;
	}
	if (cgltf_validate(data) != cgltf_result_success)
	{
		error = "the glTF file failed validation";
		return false;
	}

	// Nodes
	nodes.resize(data->nodes_count);
	nodeNames.resize(data->nodes_count);
	for (size_t i = 0; i < data->nodes_count; i++)
	{
		const cgltf_node& src = data->nodes[i];
		Node& n = nodes[i];
		n.parent = NodeIndex(data, src.parent);
		nodeNames[i] = src.name ? src.name : "";
		if (src.has_matrix)
		{
			n.hasMatrix = true;
			memcpy(n.matrix, src.matrix, sizeof(n.matrix));
		}
		if (src.has_translation) memcpy(n.t, src.translation, sizeof(n.t));
		if (src.has_rotation) memcpy(n.r, src.rotation, sizeof(n.r));
		if (src.has_scale) memcpy(n.s, src.scale, sizeof(n.s));
	}

	// Images (only those embedded in the file)
	std::map<const cgltf_image*, int> imageIndex;
	for (size_t i = 0; i < data->images_count; i++)
	{
		const cgltf_image& src = data->images[i];
		Image img;
		img.name = src.name ? src.name : "";
		img.mimeType = src.mime_type ? src.mime_type : "";
		if (src.buffer_view)
		{
			const uint8_t* p = cgltf_buffer_view_data(src.buffer_view);
			if (p) img.data.assign(p, p + src.buffer_view->size);
		}
		else if (src.uri && strncmp(src.uri, "data:", 5) == 0)
		{
			const char* comma = strchr(src.uri, ',');
			if (comma && comma - src.uri >= 7 && strncmp(comma - 7, ";base64", 7) == 0)
			{
				const char* b64 = comma + 1;
				size_t b64len = strlen(b64);
				size_t size = b64len / 4 * 3;
				while (b64len > 0 && b64[b64len - 1] == '=') { b64len--; size--; }
				void* out = nullptr;
				if (cgltf_load_buffer_base64(&options, size, b64, &out) == cgltf_result_success)
				{
					img.data.assign((uint8_t*)out, (uint8_t*)out + size);
					options.memory.free_func ? options.memory.free_func(options.memory.user_data, out) : free(out);
				}
			}
		}
		imageIndex[&src] = (int)images.size();
		images.push_back(std::move(img));
	}

	// Collect mesh nodes of the default scene (or of every root if there is no scene)
	std::vector<int> meshNodes;
	{
		std::vector<int> stack;
		const cgltf_scene* scene = data->scene ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
		if (scene)
		{
			for (size_t i = 0; i < scene->nodes_count; i++) stack.push_back(NodeIndex(data, scene->nodes[i]));
		}
		else
		{
			for (size_t i = 0; i < data->nodes_count; i++) if (!data->nodes[i].parent) stack.push_back((int)i);
		}
		while (!stack.empty())
		{
			int ni = stack.back();
			stack.pop_back();
			const cgltf_node& n = data->nodes[ni];
			if (n.mesh) meshNodes.push_back(ni);
			for (size_t c = 0; c < n.children_count; c++) stack.push_back(NodeIndex(data, n.children[c]));
		}
		std::sort(meshNodes.begin(), meshNodes.end());
	}
	if (meshNodes.empty())
	{
		error = "the file contains no meshes";
		return false;
	}

	// Bones: the joints that move at least one vertex, plus one per unskinned
	// mesh node.
	SkinJoints joints(data);
	std::map<int, int> rigidBone;
	for (int ni : meshNodes)
	{
		const cgltf_node& n = data->nodes[ni];
		if (n.skin) joints.AddMesh(n.mesh, n.skin);
		else
		{
			Bone b;
			b.node = ni;
			MatIdentity(b.inverseBind);
			rigidBone[ni] = (int)bones.size();
			bones.push_back(b);
		}
	}
	if (!joints.MakeBones(bones, 256))
	{
		error = "the model has more than 256 bones";
		return false;
	}

	skeleton = joints.MainSkeleton();

	// Geometry
	for (int ni : meshNodes)
	{
		const cgltf_node& n = data->nodes[ni];
		const cgltf_mesh* mesh = n.mesh;
		bool skinned = n.skin != nullptr;

		for (size_t p = 0; p < mesh->primitives_count; p++)
		{
			const cgltf_primitive& prim = mesh->primitives[p];
			if (prim.type != cgltf_primitive_type_triangles) continue;

			const cgltf_accessor *apos = nullptr, *anrm = nullptr, *auv = nullptr, *ajnt = nullptr, *awgt = nullptr;
			for (size_t a = 0; a < prim.attributes_count; a++)
			{
				const cgltf_attribute& at = prim.attributes[a];
				switch (at.type)
				{
				case cgltf_attribute_type_position: apos = at.data; break;
				case cgltf_attribute_type_normal: anrm = at.data; break;
				case cgltf_attribute_type_texcoord: if (at.index == 0) auv = at.data; break;
				case cgltf_attribute_type_joints: if (at.index == 0) ajnt = at.data; break;
				case cgltf_attribute_type_weights: if (at.index == 0) awgt = at.data; break;
				default: break;
				}
			}
			if (!apos) continue;

			uint32_t firstVertex = (uint32_t)vertices.size();
			size_t count = apos->count;
			vertices.resize(firstVertex + count);
			for (size_t v = 0; v < count; v++)
			{
				Vertex& vert = vertices[firstVertex + v];
				memset(&vert, 0, sizeof(vert));
				cgltf_accessor_read_float(apos, v, vert.pos, 3);
				if (anrm) cgltf_accessor_read_float(anrm, v, vert.normal, 3);
				else vert.normal[1] = 1;
				if (auv) cgltf_accessor_read_float(auv, v, vert.uv, 2);

				if (skinned && ajnt && awgt)
				{
					cgltf_uint j[4] = {};
					float w[4] = {};
					cgltf_accessor_read_uint(ajnt, v, j, 4);
					cgltf_accessor_read_float(awgt, v, w, 4);
					float total = w[0] + w[1] + w[2] + w[3];
					if (total <= 0) { w[0] = 1; w[1] = w[2] = w[3] = 0; total = 1; }
					int sum = 0, biggest = 0;
					for (int k = 0; k < 4; k++)
					{
						// joints without influence may have no bone
						vert.joint[k] = w[k] > 0 ? (uint8_t)joints.Bone(n.skin, j[k]) : 0;
						vert.weight[k] = (uint8_t)std::clamp((int)lrintf(w[k] / total * 255.f), 0, 255);
						sum += vert.weight[k];
						if (vert.weight[k] > vert.weight[biggest]) biggest = k;
					}
					// make the weights add up to exactly 255
					vert.weight[biggest] = (uint8_t)std::clamp(vert.weight[biggest] + 255 - sum, 0, 255);
				}
				else
				{
					// rigid: follow the mesh node (or, for a skinned mesh missing weights, its first joint)
					vert.joint[0] = (uint8_t)(skinned ? joints.Bone(n.skin, 0) : rigidBone[ni]);
					vert.weight[0] = 255;
				}
			}

			Mesh m;
			m.firstIndex = (uint32_t)indices.size();
			if (prim.indices)
			{
				for (size_t i = 0; i < prim.indices->count; i++)
				{
					size_t idx = cgltf_accessor_read_index(prim.indices, i);
					indices.push_back(firstVertex + (uint32_t)std::min(idx, count - 1));
				}
			}
			else
			{
				for (size_t i = 0; i < count; i++) indices.push_back(firstVertex + (uint32_t)i);
			}
			m.numIndices = (uint32_t)indices.size() - m.firstIndex;
			m.numIndices -= m.numIndices % 3;
			m.image = -1;
			m.color[0] = m.color[1] = m.color[2] = m.color[3] = 1.f;
			if (prim.material && prim.material->has_pbr_metallic_roughness)
			{
				const auto& pbr = prim.material->pbr_metallic_roughness;
				memcpy(m.color, pbr.base_color_factor, sizeof(m.color));
				if (pbr.base_color_texture.texture && pbr.base_color_texture.texture->image)
				{
					auto it = imageIndex.find(pbr.base_color_texture.texture->image);
					if (it != imageIndex.end() && !images[it->second].data.empty()) m.image = it->second;
				}
			}
			if (m.numIndices > 0) meshes.push_back(m);
		}
	}
	if (meshes.empty())
	{
		error = "the file contains no triangle meshes";
		return false;
	}

	// Animations
	for (size_t a = 0; a < data->animations_count; a++)
	{
		const cgltf_animation& src = data->animations[a];
		Clip clip;
		clip.name = src.name && *src.name ? src.name : ("anim" + std::to_string(a));
		for (size_t c = 0; c < src.channels_count; c++)
		{
			const cgltf_animation_channel& ch = src.channels[c];
			if (!ch.target_node || !ch.sampler) continue;
			int comps;
			Channel out;
			switch (ch.target_path)
			{
			case cgltf_animation_path_type_translation: out.path = 0; comps = 3; break;
			case cgltf_animation_path_type_rotation: out.path = 1; comps = 4; break;
			case cgltf_animation_path_type_scale: out.path = 2; comps = 3; break;
			default: continue;	// morph target weights are not supported
			}
			out.node = NodeIndex(data, ch.target_node);
			switch (ch.sampler->interpolation)
			{
			case cgltf_interpolation_type_step: out.interpolation = 1; break;
			case cgltf_interpolation_type_cubic_spline: out.interpolation = 2; break;
			default: out.interpolation = 0; break;
			}
			const cgltf_accessor* in = ch.sampler->input;
			const cgltf_accessor* val = ch.sampler->output;
			if (!in || !val || in->count == 0) continue;
			size_t keys = in->count;
			size_t perKey = out.interpolation == 2 ? 3 : 1;
			if (val->count < keys * perKey) continue;
			out.times.resize(keys);
			for (size_t k = 0; k < keys; k++) cgltf_accessor_read_float(in, k, &out.times[k], 1);
			out.values.resize(keys * perKey * comps);
			for (size_t k = 0; k < keys * perKey; k++) cgltf_accessor_read_float(val, k, &out.values[k * comps], comps);
			clip.duration = std::max(clip.duration, out.times.back());
			clip.channels.push_back(std::move(out));
		}
		clips.push_back(std::move(clip));
	}

	ComputeBounds();
	return true;
}

//===========================================================================
//
//
//
//===========================================================================

int Rig::FindClip(const char* name) const
{
	for (size_t i = 0; i < clips.size(); i++)
	{
		const std::string& n = clips[i].name;
		if (n.size() != strlen(name)) continue;
		bool same = true;
		for (size_t c = 0; c < n.size() && same; c++)
			same = tolower((unsigned char)n[c]) == tolower((unsigned char)name[c]);
		if (same) return (int)i;
	}
	return -1;
}

int Rig::FindNode(const char* name) const
{
	size_t len = strlen(name);
	auto matches = [&](const std::string& n)
	{
		if (n.size() != len) return false;
		for (size_t c = 0; c < len; c++) if (tolower((unsigned char)n[c]) != tolower((unsigned char)name[c])) return false;
		return true;
	};
	// Copies of the skeleton have the same names: the animated one goes first.
	for (int i : skeleton) if (matches(nodeNames[i])) return i;
	for (size_t i = 0; i < nodeNames.size(); i++) if (matches(nodeNames[i])) return (int)i;
	return -1;
}

//===========================================================================
//
// Pose
//
//===========================================================================

static void SampleChannel(const Channel& ch, float time, float* out)
{
	int comps = ch.path == 1 ? 4 : 3;
	size_t keys = ch.times.size();
	size_t stride = ch.interpolation == 2 ? 3 : 1;
	auto value = [&](size_t key) { return &ch.values[(key * stride + (stride == 3 ? 1 : 0)) * comps]; };

	if (keys == 1 || time <= ch.times[0])
	{
		memcpy(out, value(0), comps * sizeof(float));
		return;
	}
	if (time >= ch.times[keys - 1])
	{
		memcpy(out, value(keys - 1), comps * sizeof(float));
		return;
	}
	size_t k1 = std::upper_bound(ch.times.begin(), ch.times.end(), time) - ch.times.begin();
	size_t k0 = k1 - 1;
	float t0 = ch.times[k0], t1 = ch.times[k1];
	float dt = t1 - t0;
	float f = dt > 0 ? (time - t0) / dt : 0;

	if (ch.interpolation == 1)
	{
		memcpy(out, value(k0), comps * sizeof(float));
		return;
	}
	if (ch.interpolation == 2)
	{
		const float* v0 = value(k0);
		const float* b0 = &ch.values[(k0 * 3 + 2) * comps];	// out-tangent of k0
		const float* a1 = &ch.values[(k1 * 3 + 0) * comps];	// in-tangent of k1
		const float* v1 = value(k1);
		float f2 = f * f, f3 = f2 * f;
		float h00 = 2 * f3 - 3 * f2 + 1, h10 = f3 - 2 * f2 + f, h01 = -2 * f3 + 3 * f2, h11 = f3 - f2;
		for (int c = 0; c < comps; c++)
			out[c] = h00 * v0[c] + h10 * dt * b0[c] + h01 * v1[c] + h11 * dt * a1[c];
		if (comps == 4) QuatNormalize(out);
		return;
	}
	if (comps == 4)
	{
		QuatSlerp(value(k0), value(k1), f, out);
	}
	else
	{
		const float* a = value(k0);
		const float* b = value(k1);
		for (int c = 0; c < comps; c++) out[c] = a[c] + (b[c] - a[c]) * f;
	}
}

void Rig::Pose(int clipIndex, float time, float* outMatrices, const std::vector<int>* hiddenNodes, std::vector<float>* outGlobals, int onlyNode) const
{
	size_t n = nodes.size();
	std::vector<float> t(n * 3), r(n * 4), s(n * 3);
	std::vector<uint8_t> animated(n, 0);
	for (size_t i = 0; i < n; i++)
	{
		memcpy(&t[i * 3], nodes[i].t, 3 * sizeof(float));
		memcpy(&r[i * 4], nodes[i].r, 4 * sizeof(float));
		memcpy(&s[i * 3], nodes[i].s, 3 * sizeof(float));
	}
	if (clipIndex >= 0 && clipIndex < (int)clips.size())
	{
		const Clip& clip = clips[clipIndex];
		time = std::clamp(time, 0.f, clip.duration);
		for (const Channel& ch : clip.channels)
		{
			if (ch.node < 0 || ch.node >= (int)n) continue;
			float* dest = ch.path == 0 ? &t[ch.node * 3] : ch.path == 1 ? &r[ch.node * 4] : &s[ch.node * 3];
			SampleChannel(ch, time, dest);
			animated[ch.node] = 1;
		}
	}

	// global transforms, parents first (computed on demand)
	std::vector<float> global(n * 16);
	std::vector<uint8_t> done(n, 0);
	std::vector<int> chain;
	for (size_t i = 0; i < n; i++)
	{
		if (done[i]) continue;
		chain.clear();
		for (int c = (int)i; c >= 0 && !done[c]; c = nodes[c].parent) chain.push_back(c);
		for (auto it = chain.rbegin(); it != chain.rend(); ++it)
		{
			int c = *it;
			float local[16];
			if (nodes[c].hasMatrix && !animated[c]) memcpy(local, nodes[c].matrix, sizeof(local));
			else MatFromTRS(&t[c * 3], &r[c * 4], &s[c * 3], local);
			int p = nodes[c].parent;
			if (p >= 0) MatMul(&global[p * 16], local, &global[c * 16]);
			else memcpy(&global[c * 16], local, sizeof(local));
			done[c] = 1;
		}
	}

	if (outGlobals) *outGlobals = global;

	if (hiddenNodes && !hiddenNodes->empty())
	{
		// A hidden node and everything below it shrink to the hidden node's
		// position: zero rotation/scale, keep the translation.
		std::vector<int> hiddenBy(n, -1);
		for (int h : *hiddenNodes) if (h >= 0 && h < (int)n) hiddenBy[h] = h;
		for (size_t i = 0; i < n; i++)
		{
			int top = -1;
			for (int c = (int)i; c >= 0; c = nodes[c].parent) if (hiddenBy[c] >= 0) top = c;	// topmost hidden ancestor
			if (top < 0) continue;
			float* g = &global[i * 16];
			const float* tg = &global[top * 16];
			float tx = tg[12], ty = tg[13], tz = tg[14];
			memset(g, 0, 16 * sizeof(float));
			g[12] = tx; g[13] = ty; g[14] = tz; g[15] = 1;
		}
	}

	if (onlyNode >= 0 && onlyNode < (int)n)
	{
		const float tx = global[onlyNode * 16 + 12], ty = global[onlyNode * 16 + 13], tz = global[onlyNode * 16 + 14];
		for (size_t i = 0; i < n; i++)
		{
			int c = (int)i;
			while (c >= 0 && c != onlyNode) c = nodes[c].parent;
			if (c >= 0) continue;
			float* g = &global[i * 16];
			memset(g, 0, 16 * sizeof(float));
			g[12] = tx; g[13] = ty; g[14] = tz; g[15] = 1;
		}
	}

	for (size_t b = 0; b < bones.size(); b++)
	{
		MatMul(&global[bones[b].node * 16], bones[b].inverseBind, outMatrices + b * 16);
	}
}

bool Rig::NodePosition(int clip, float time, int node, float out[3]) const
{
	if (node < 0 || node >= (int)nodes.size()) return false;
	std::vector<float> mats(std::max<size_t>(bones.size(), 1) * 16), globals;
	Pose(clip, time, mats.data(), nullptr, &globals);
	out[0] = globals[node * 16 + 12];
	out[1] = globals[node * 16 + 13];
	out[2] = globals[node * 16 + 14];
	return true;
}

//===========================================================================
//
//
//
//===========================================================================

void Rig::ComputeBounds()
{
	std::vector<float> mats(bones.size() * 16);
	Pose(-1, 0, mats.data());
	bool first = true;
	for (const Vertex& v : vertices)
	{
		float p[3] = { 0, 0, 0 };
		for (int k = 0; k < 4; k++)
		{
			if (v.weight[k] == 0) continue;
			float tp[3];
			MatTransformPoint(&mats[v.joint[k] * 16], v.pos, tp);
			for (int c = 0; c < 3; c++) p[c] += tp[c] * (v.weight[k] / 255.f);
		}
		for (int c = 0; c < 3; c++)
		{
			if (first || p[c] < boundsMin[c]) boundsMin[c] = p[c];
			if (first || p[c] > boundsMax[c]) boundsMax[c] = p[c];
		}
		first = false;
	}
}

}
