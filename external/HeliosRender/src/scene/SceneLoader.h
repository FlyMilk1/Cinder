#pragma once
#include "scene/Scene.h"
#include <document.h>
#include <string>

class SceneLoader
{
public:
	SceneLoader() = default;
	~SceneLoader() = default;

	/// <summary>
	/// Loads a scene from the specified file path into the provided scene object.
	/// Objects may specify a 3D model file path ("path", "file_path", or "model_path")
	/// or legacy inline vertices/triangles.
	/// </summary>
	/// <param name="filePath">Path to the .crtscene file</param>
	/// <param name="scene">Scene object to load the data into</param>
	/// <returns>True if the scene was loaded successfully, false otherwise</returns>
	static bool loadScene(const std::string& filePath, Scene* scene);

private:
	static bool loadDocument(const std::string& fileName, rapidjson::Document& outDoc);
	static bool loadFloat3(const rapidjson::Value& val, DirectX::XMFLOAT3& outVec);
	static bool loadMesh(const rapidjson::Value::ConstArray& arrayVertices, const rapidjson::Value::ConstArray& arrayIndices, Mesh& outMesh, const Material& material = Material());
};
