#define _CRT_SECURE_NO_WARNINGS
#define TINYOBJLOADER_IMPLEMENTATION
#define TINYOBJLOADER_DISABLE_FAST_FLOAT
#define CGLTF_IMPLEMENTATION

#include "scene/MeshLoader.h"
#include "tiny_obj_loader.h"
#include "cgltf.h"
#include "ufbx.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
	std::string toLowerExtension(const std::string& filePath)
	{
		std::string ext = std::filesystem::path(filePath).extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return ext;
	}

	void setError(std::string* outError, const std::string& msg)
	{
		if (outError)
		{
			*outError = msg;
		}
	}

	bool loadOBJ(const std::string& filePath, Mesh& outMesh, std::string* outError)
	{
		tinyobj::ObjReaderConfig readerConfig;
		readerConfig.triangulate = true;
		readerConfig.mtl_search_path = std::filesystem::path(filePath).parent_path().string();

		tinyobj::ObjReader reader;
		if (!reader.ParseFromFile(filePath, readerConfig))
		{
			std::string err = reader.Error();
			if (err.empty())
			{
				err = "Failed to parse OBJ file: " + filePath;
			}
			setError(outError, err);
			return false;
		}

		const tinyobj::attrib_t& attrib = reader.GetAttrib();
		const std::vector<tinyobj::shape_t>& shapes = reader.GetShapes();
		const std::vector<tinyobj::material_t>& materials = reader.GetMaterials();

		const size_t vertexCount = attrib.vertices.size() / 3;
		if (vertexCount == 0)
		{
			setError(outError, "OBJ file contains no vertices: " + filePath);
			return false;
		}

		outMesh.vertices.reserve(vertexCount);
		for (size_t i = 0; i + 2 < attrib.vertices.size(); i += 3)
		{
			outMesh.vertices.push_back(Vertex{
				attrib.vertices[i],
				attrib.vertices[i + 1],
				attrib.vertices[i + 2]
			});
		}

		for (const auto& shape : shapes)
		{
			size_t indexOffset = 0;
			for (size_t f = 0; f < shape.mesh.num_face_vertices.size(); ++f)
			{
				const size_t fv = static_cast<size_t>(shape.mesh.num_face_vertices[f]);
				for (size_t v = 0; v < fv; ++v)
				{
					const tinyobj::index_t idx = shape.mesh.indices[indexOffset + v];
					if (idx.vertex_index < 0 || static_cast<size_t>(idx.vertex_index) >= vertexCount)
					{
						setError(outError, "OBJ file contains out-of-range vertex index: " + filePath);
						return false;
					}
					outMesh.indices.push_back(static_cast<unsigned int>(idx.vertex_index));
				}
				indexOffset += fv;
			}
		}

		if (!materials.empty())
		{
			outMesh.material.albedo = DirectX::XMFLOAT3(
				materials[0].diffuse[0],
				materials[0].diffuse[1],
				materials[0].diffuse[2]
			);
		}

		if (outMesh.indices.size() < 3 || outMesh.indices.size() % 3 != 0)
		{
			setError(outError, "OBJ file contains no valid triangles: " + filePath);
			return false;
		}

		return true;
	}

	void appendUfbxMesh(const ufbx_mesh* mesh, const ufbx_matrix* transform, Mesh& outMesh)
	{
		if (!mesh || mesh->faces.count == 0 || !mesh->vertex_position.exists)
		{
			return;
		}

		const size_t maxTris = mesh->max_face_triangles > 0 ? mesh->max_face_triangles : 1;
		std::vector<uint32_t> triIndices(maxTris * 3);

		for (size_t fi = 0; fi < mesh->faces.count; ++fi)
		{
			const ufbx_face face = mesh->faces.data[fi];
			const uint32_t numTris = ufbx_triangulate_face(triIndices.data(), triIndices.size(), mesh, face);
			for (uint32_t t = 0; t < numTris * 3; ++t)
			{
				ufbx_vec3 pos = ufbx_get_vertex_vec3(&mesh->vertex_position, triIndices[t]);
				if (transform)
				{
					pos = ufbx_transform_position(transform, pos);
				}
				const unsigned int vertIndex = static_cast<unsigned int>(outMesh.vertices.size());
				outMesh.vertices.push_back(Vertex{
					static_cast<float>(pos.x),
					static_cast<float>(pos.y),
					static_cast<float>(pos.z)
				});
				outMesh.indices.push_back(vertIndex);
			}
		}
	}

	bool loadFBX(const std::string& filePath, Mesh& outMesh, std::string* outError)
	{
		ufbx_load_opts opts = {};
		ufbx_error error = {};
		ufbx_scene* scene = ufbx_load_file(filePath.c_str(), &opts, &error);
		if (!scene)
		{
			std::string msg = error.description.data ? std::string(error.description.data, error.description.length) : ("Failed to parse FBX file: " + filePath);
			setError(outError, msg);
			return false;
		}

		bool loadedAnyNodeMesh = false;
		for (size_t ni = 0; ni < scene->nodes.count; ++ni)
		{
			const ufbx_node* node = scene->nodes.data[ni];
			if (node && node->mesh)
			{
				const ufbx_matrix m = node->geometry_to_world;
				appendUfbxMesh(node->mesh, &m, outMesh);
				loadedAnyNodeMesh = true;
			}
		}

		if (!loadedAnyNodeMesh)
		{
			for (size_t mi = 0; mi < scene->meshes.count; ++mi)
			{
				appendUfbxMesh(scene->meshes.data[mi], nullptr, outMesh);
			}
		}

		ufbx_free_scene(scene);

		if (outMesh.indices.size() < 3 || outMesh.indices.size() % 3 != 0)
		{
			setError(outError, "FBX file contains no valid triangles: " + filePath);
			return false;
		}

		return true;
	}

	void appendCgltfMesh(const cgltf_mesh* mesh, const float m[16], Mesh& outMesh)
	{
		if (!mesh)
		{
			return;
		}

		for (cgltf_size pi = 0; pi < mesh->primitives_count; ++pi)
		{
			const cgltf_primitive& prim = mesh->primitives[pi];
			if (prim.type != cgltf_primitive_type_triangles)
			{
				continue;
			}

			const cgltf_accessor* posAcc = nullptr;
			for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai)
			{
				if (prim.attributes[ai].type == cgltf_attribute_type_position)
				{
					posAcc = prim.attributes[ai].data;
					break;
				}
			}

			if (!posAcc || posAcc->count == 0)
			{
				continue;
			}

			const unsigned int baseVertex = static_cast<unsigned int>(outMesh.vertices.size());
			outMesh.vertices.reserve(outMesh.vertices.size() + posAcc->count);

			for (cgltf_size v = 0; v < posAcc->count; ++v)
			{
				float p[3] = { 0.0f, 0.0f, 0.0f };
				cgltf_accessor_read_float(posAcc, v, p, 3);
				const float tx = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12];
				const float ty = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13];
				const float tz = m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14];
				outMesh.vertices.push_back(Vertex{ tx, ty, tz });
			}

			if (prim.indices)
			{
				outMesh.indices.reserve(outMesh.indices.size() + prim.indices->count);
				for (cgltf_size ii = 0; ii < prim.indices->count; ++ii)
				{
					const cgltf_size idx = cgltf_accessor_read_index(prim.indices, ii);
					if (idx < posAcc->count)
					{
						outMesh.indices.push_back(baseVertex + static_cast<unsigned int>(idx));
					}
				}
			}
			else
			{
				outMesh.indices.reserve(outMesh.indices.size() + posAcc->count);
				for (cgltf_size i = 0; i < posAcc->count; ++i)
				{
					outMesh.indices.push_back(baseVertex + static_cast<unsigned int>(i));
				}
			}
		}
	}

	bool loadGLTF(const std::string& filePath, Mesh& outMesh, std::string* outError)
	{
		cgltf_options options = {};
		cgltf_data* data = nullptr;

		if (cgltf_parse_file(&options, filePath.c_str(), &data) != cgltf_result_success)
		{
			setError(outError, "Failed to parse glTF/GLB file: " + filePath);
			return false;
		}

		if (cgltf_load_buffers(&options, data, filePath.c_str()) != cgltf_result_success)
		{
			cgltf_free(data);
			setError(outError, "Failed to load glTF/GLB buffers: " + filePath);
			return false;
		}

		bool loadedAnyNodeMesh = false;
		for (cgltf_size ni = 0; ni < data->nodes_count; ++ni)
		{
			const cgltf_node* node = &data->nodes[ni];
			if (node->mesh)
			{
				float worldMat[16] = {};
				cgltf_node_transform_world(node, worldMat);
				appendCgltfMesh(node->mesh, worldMat, outMesh);
				loadedAnyNodeMesh = true;
			}
		}

		if (!loadedAnyNodeMesh)
		{
			const float identity[16] = {
				1.0f, 0.0f, 0.0f, 0.0f,
				0.0f, 1.0f, 0.0f, 0.0f,
				0.0f, 0.0f, 1.0f, 0.0f,
				0.0f, 0.0f, 0.0f, 1.0f
			};
			for (cgltf_size mi = 0; mi < data->meshes_count; ++mi)
			{
				appendCgltfMesh(&data->meshes[mi], identity, outMesh);
			}
		}

		cgltf_free(data);

		if (outMesh.indices.size() < 3 || outMesh.indices.size() % 3 != 0)
		{
			setError(outError, "glTF/GLB file contains no valid triangles: " + filePath);
			return false;
		}

		return true;
	}

	bool loadSTL(const std::string& filePath, Mesh& outMesh, std::string* outError)
	{
		std::ifstream ifs(filePath, std::ios::binary | std::ios::ate);
		if (!ifs.is_open())
		{
			setError(outError, "Failed to open STL file: " + filePath);
			return false;
		}

		const std::streamoff endPos = ifs.tellg();
		if (endPos <= 0)
		{
			setError(outError, "STL file is empty: " + filePath);
			return false;
		}
		const uint64_t fileSize = static_cast<uint64_t>(endPos);
		ifs.seekg(0, std::ios::beg);

		bool isBinary = false;
		uint32_t triCount = 0;
		if (fileSize >= 84)
		{
			ifs.seekg(80, std::ios::beg);
			ifs.read(reinterpret_cast<char*>(&triCount), sizeof(uint32_t));
			if (ifs && 84ull + static_cast<uint64_t>(triCount) * 50ull == fileSize)
			{
				isBinary = true;
			}
		}

		if (isBinary)
		{
			ifs.seekg(84, std::ios::beg);
			outMesh.vertices.reserve(static_cast<size_t>(triCount) * 3);
			outMesh.indices.reserve(static_cast<size_t>(triCount) * 3);

			for (uint32_t t = 0; t < triCount; ++t)
			{
				float normal[3] = {};
				float verts[9] = {};
				uint16_t attrCount = 0;
				ifs.read(reinterpret_cast<char*>(normal), sizeof(normal));
				ifs.read(reinterpret_cast<char*>(verts), sizeof(verts));
				ifs.read(reinterpret_cast<char*>(&attrCount), sizeof(attrCount));
				if (!ifs)
				{
					setError(outError, "Unexpected EOF reading binary STL: " + filePath);
					return false;
				}
				for (int v = 0; v < 3; ++v)
				{
					const unsigned int idx = static_cast<unsigned int>(outMesh.vertices.size());
					outMesh.vertices.push_back(Vertex{
						verts[v * 3 + 0],
						verts[v * 3 + 1],
						verts[v * 3 + 2]
					});
					outMesh.indices.push_back(idx);
				}
			}
		}
		else
		{
			ifs.seekg(0, std::ios::beg);
			std::string content(static_cast<size_t>(fileSize), '\0');
			ifs.read(content.data(), static_cast<std::streamsize>(fileSize));

			std::istringstream iss(content);
			std::string token;
			while (iss >> token)
			{
				std::string lowerToken = token;
				std::transform(lowerToken.begin(), lowerToken.end(), lowerToken.begin(),
					[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (lowerToken == "vertex")
				{
					float x = 0.0f, y = 0.0f, z = 0.0f;
					if (!(iss >> x >> y >> z))
					{
						setError(outError, "Malformed vertex in ASCII STL: " + filePath);
						return false;
					}
					const unsigned int idx = static_cast<unsigned int>(outMesh.vertices.size());
					outMesh.vertices.push_back(Vertex{ x, y, z });
					outMesh.indices.push_back(idx);
				}
			}
		}

		if (outMesh.indices.size() < 3 || outMesh.indices.size() % 3 != 0)
		{
			setError(outError, "STL file contains no valid triangles: " + filePath);
			return false;
		}

		return true;
	}
}

bool MeshLoader::loadMesh(const std::string& filePath, Mesh& outMesh, std::string* outError)
{
	outMesh = Mesh{};

	if (filePath.empty())
	{
		setError(outError, "Mesh file path is empty.");
		return false;
	}

	std::error_code ec;
	if (!std::filesystem::exists(filePath, ec) || std::filesystem::is_directory(filePath, ec))
	{
		setError(outError, "Mesh file does not exist: " + filePath);
		return false;
	}

	const std::string ext = toLowerExtension(filePath);
	if (ext == ".obj")
	{
		return loadOBJ(filePath, outMesh, outError);
	}
	if (ext == ".fbx")
	{
		return loadFBX(filePath, outMesh, outError);
	}
	if (ext == ".gltf" || ext == ".glb")
	{
		return loadGLTF(filePath, outMesh, outError);
	}
	if (ext == ".stl")
	{
		return loadSTL(filePath, outMesh, outError);
	}

	setError(outError, "Unsupported mesh format '" + ext + "' for file: " + filePath);
	return false;
}

bool MeshLoader::isSupportedFormat(const std::string& filePath)
{
	const std::string ext = toLowerExtension(filePath);
	const auto supported = getSupportedExtensions();
	return std::find(supported.begin(), supported.end(), ext) != supported.end();
}

std::vector<std::string> MeshLoader::getSupportedExtensions()
{
	return { ".obj", ".fbx", ".gltf", ".glb", ".stl" };
}
