#pragma once
#include "scene/objects/GeometrySceneObject.h"
#include <string>
#include <vector>

class MeshLoader
{
public:
	/// <summary>
	/// Loads a 3D mesh from a supported file format (.obj, .fbx, .gltf, .glb, .stl).
	/// </summary>
	static bool loadMesh(const std::string& filePath, Mesh& outMesh, std::string* outError = nullptr);

	/// <summary>
	/// Returns true if the file path extension is supported by MeshLoader.
	/// </summary>
	static bool isSupportedFormat(const std::string& filePath);

	/// <summary>
	/// Returns the list of supported lowercase file extensions (including leading dot).
	/// </summary>
	static std::vector<std::string> getSupportedExtensions();
};
