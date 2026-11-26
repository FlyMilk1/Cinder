#include "scene/SceneLoader.h"
#include "scene/MeshLoader.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <istreamwrapper.h>

namespace
{
	const rapidjson::Value* findMember(const rapidjson::Value& obj, const char* key)
	{
		if (!obj.IsObject())
		{
			return nullptr;
		}
		auto it = obj.FindMember(key);
		if (it == obj.MemberEnd())
		{
			return nullptr;
		}
		return &it->value;
	}

	std::string resolveModelPath(const std::string& sceneFilePath, const std::string& modelPath)
	{
		std::filesystem::path rawPath(modelPath);
		if (rawPath.is_absolute())
		{
			return rawPath.string();
		}

		const std::filesystem::path sceneDir = std::filesystem::path(sceneFilePath).parent_path();
		if (!sceneDir.empty())
		{
			const std::filesystem::path candidate = (sceneDir / rawPath).lexically_normal();
			std::error_code ec;
			if (std::filesystem::exists(candidate, ec))
			{
				return candidate.string();
			}
		}

		return modelPath;
	}

	void deleteUnaddedObjects(std::vector<SceneObject*>& objects)
	{
		for (SceneObject* obj : objects)
		{
			delete obj;
		}
		objects.clear();
	}
}

bool SceneLoader::loadScene(const std::string& filePath, Scene* scene)
{
	if (!scene)
	{
		std::cerr << "SceneLoader::loadScene: scene pointer is null." << std::endl;
		return false;
	}

	rapidjson::Document doc;
	if (!loadDocument(filePath, doc))
	{
		return false;
	}

	// Settings
	if (const rapidjson::Value* settingsVal = findMember(doc, "settings"))
	{
		if (settingsVal->IsObject())
		{
			if (const rapidjson::Value* bgColorVal = findMember(*settingsVal, "background_color"))
			{
				DirectX::XMFLOAT3 bgColor{};
				if (loadFloat3(*bgColorVal, bgColor))
				{
					scene->setBackgroundColor(bgColor);
				}
			}
		}
	}

	// Objects
	if (const rapidjson::Value* objectsVal = findMember(doc, "objects"))
	{
		if (!objectsVal->IsArray())
		{
			std::cerr << "SceneLoader::loadScene: 'objects' must be an array." << std::endl;
			return false;
		}

		std::vector<SceneObject*> geometryObjects;
		for (rapidjson::SizeType objId = 0; objId < objectsVal->Size(); ++objId)
		{
			const rapidjson::Value& object = (*objectsVal)[objId];
			if (!object.IsObject())
			{
				std::cerr << "SceneLoader::loadScene: object entry " << objId << " is not a JSON object." << std::endl;
				deleteUnaddedObjects(geometryObjects);
				return false;
			}

			DirectX::XMFLOAT3 position{ 0.0f, 0.0f, 0.0f };
			if (const rapidjson::Value* posVal = findMember(object, "position"))
			{
				loadFloat3(*posVal, position);
			}
			else if (const rapidjson::Value* originVal = findMember(object, "origin"))
			{
				loadFloat3(*originVal, position);
			}

			DirectX::XMFLOAT3 rotation{ 0.0f, 0.0f, 0.0f };
			if (const rapidjson::Value* rotVal = findMember(object, "rotation"))
			{
				loadFloat3(*rotVal, rotation);
			}

			DirectX::XMFLOAT3 scale{ 1.0f, 1.0f, 1.0f };
			if (const rapidjson::Value* scaleVal = findMember(object, "scale"))
			{
				if (scaleVal->IsNumber())
				{
					const float s = static_cast<float>(scaleVal->GetDouble());
					scale = DirectX::XMFLOAT3(s, s, s);
				}
				else
				{
					loadFloat3(*scaleVal, scale);
				}
			}

			const rapidjson::Value* pathVal = findMember(object, "path");
			if (!pathVal) pathVal = findMember(object, "file_path");
			if (!pathVal) pathVal = findMember(object, "model_path");

			std::string name = "Unnamed";
			if (const rapidjson::Value* nameVal = findMember(object, "name"))
			{
				if (nameVal->IsString())
				{
					name = nameVal->GetString();
				}
			}

			if (pathVal && pathVal->IsString())
			{
				const std::string rawModelPath = pathVal->GetString();
				const std::string resolvedPath = resolveModelPath(filePath, rawModelPath);
				if (name == "Unnamed")
				{
					name = std::filesystem::path(rawModelPath).stem().string();
				}

				Mesh mesh;
				std::string err;
				if (!MeshLoader::loadMesh(resolvedPath, mesh, &err))
				{
					std::cerr << "SceneLoader::loadScene: failed to load model '" << resolvedPath << "': " << err << std::endl;
					deleteUnaddedObjects(geometryObjects);
					return false;
				}

				geometryObjects.push_back(new GeometrySceneObject(
					mesh,
					position,
					rotation,
					name,
					scale,
					rawModelPath
				));
			}
			else
			{
				const rapidjson::Value* verticesVal = findMember(object, "vertices");
				const rapidjson::Value* indicesVal = findMember(object, "triangles");
				if (!verticesVal || !verticesVal->IsArray() || !indicesVal || !indicesVal->IsArray())
				{
					std::cerr << "SceneLoader::loadScene: object entry " << objId << " missing 'path' or inline 'vertices'/'triangles'." << std::endl;
					deleteUnaddedObjects(geometryObjects);
					return false;
				}

				Mesh mesh;
				if (!loadMesh(verticesVal->GetArray(), indicesVal->GetArray(), mesh))
				{
					std::cerr << "SceneLoader::loadScene: invalid inline mesh on object entry " << objId << "." << std::endl;
					deleteUnaddedObjects(geometryObjects);
					return false;
				}

				geometryObjects.push_back(new GeometrySceneObject(
					mesh,
					position,
					rotation,
					name,
					scale
				));
			}
		}
		scene->addSceneObjects(geometryObjects);
	}

	// Camera
	if (const rapidjson::Value* cameraVal = findMember(doc, "camera"))
	{
		if (cameraVal->IsObject())
		{
			CameraSceneObject* mainCamera = scene->getMainCamera();
			if (mainCamera == nullptr)
			{
				auto* newCam = new CameraSceneObject();
				scene->addSceneObjects({ newCam });
				mainCamera = scene->getMainCamera();
			}

			if (const rapidjson::Value* positionVal = findMember(*cameraVal, "position"))
			{
				DirectX::XMFLOAT3 camPos{};
				if (loadFloat3(*positionVal, camPos))
				{
					mainCamera->setPosition(camPos);
				}
			}
			if (const rapidjson::Value* rotationVal = findMember(*cameraVal, "rotation"))
			{
				DirectX::XMFLOAT3 camRot{};
				if (loadFloat3(*rotationVal, camRot))
				{
					mainCamera->setRotation(camRot);
				}
			}
		}
	}

	// Lights
	if (const rapidjson::Value* lightsVal = findMember(doc, "lights"))
	{
		if (lightsVal->IsArray())
		{
			std::vector<SceneObject*> lightObjects;
			for (rapidjson::SizeType lightId = 0; lightId < lightsVal->Size(); ++lightId)
			{
				const rapidjson::Value& light = (*lightsVal)[lightId];
				if (!light.IsObject())
				{
					continue;
				}
				const rapidjson::Value* lightPosVal = findMember(light, "position");
				const rapidjson::Value* intensityVal = findMember(light, "intensity");
				if (!lightPosVal || !intensityVal || !intensityVal->IsNumber())
				{
					continue;
				}
				DirectX::XMFLOAT3 lightPos{};
				if (!loadFloat3(*lightPosVal, lightPos))
				{
					continue;
				}
				const float intensity = static_cast<float>(intensityVal->GetDouble());
				PointLight tempLight{ lightPos, intensity };
				lightObjects.push_back(new LightSceneObject(tempLight));
			}
			scene->addSceneObjects(lightObjects);
		}
	}

	return true;
}

bool SceneLoader::loadDocument(const std::string& fileName, rapidjson::Document& outDoc)
{
	std::ifstream ifs(fileName);
	if (!ifs.is_open())
	{
		std::cerr << "SceneLoader: failed to open scene file: " << fileName << std::endl;
		return false;
	}

	rapidjson::IStreamWrapper isw(ifs);
	outDoc.ParseStream(isw);
	ifs.close();

	if (outDoc.HasParseError() || !outDoc.IsObject())
	{
		std::cerr << "SceneLoader: failed to parse JSON scene file: " << fileName << std::endl;
		return false;
	}

	return true;
}

bool SceneLoader::loadFloat3(const rapidjson::Value& val, DirectX::XMFLOAT3& outVec)
{
	if (!val.IsArray())
	{
		return false;
	}
	const auto arr = val.GetArray();
	if (arr.Size() != 3 || !arr[0].IsNumber() || !arr[1].IsNumber() || !arr[2].IsNumber())
	{
		return false;
	}
	outVec = DirectX::XMFLOAT3{
		static_cast<float>(arr[0].GetDouble()),
		static_cast<float>(arr[1].GetDouble()),
		static_cast<float>(arr[2].GetDouble())
	};
	return true;
}

bool SceneLoader::loadMesh(const rapidjson::Value::ConstArray& arrayVertices, const rapidjson::Value::ConstArray& arrayIndices, Mesh& outMesh, const Material& material)
{
	if (arrayVertices.Size() < 3 || arrayVertices.Size() % 3 != 0 || arrayIndices.Size() < 3 || arrayIndices.Size() % 3 != 0)
	{
		return false;
	}

	std::vector<Vertex> vertices;
	vertices.reserve(arrayVertices.Size() / 3);
	for (rapidjson::SizeType vert = 0; vert + 2 < arrayVertices.Size(); vert += 3)
	{
		if (!arrayVertices[vert].IsNumber() || !arrayVertices[vert + 1].IsNumber() || !arrayVertices[vert + 2].IsNumber())
		{
			return false;
		}
		vertices.push_back(Vertex{
			static_cast<float>(arrayVertices[vert].GetDouble()),
			static_cast<float>(arrayVertices[vert + 1].GetDouble()),
			static_cast<float>(arrayVertices[vert + 2].GetDouble())
		});
	}

	std::vector<unsigned int> indices;
	indices.reserve(arrayIndices.Size());
	for (rapidjson::SizeType i = 0; i < arrayIndices.Size(); ++i)
	{
		if (!arrayIndices[i].IsInt())
		{
			return false;
		}
		const int idx = arrayIndices[i].GetInt();
		if (idx < 0 || static_cast<size_t>(idx) >= vertices.size())
		{
			return false;
		}
		indices.push_back(static_cast<unsigned int>(idx));
	}

	outMesh.vertices = std::move(vertices);
	outMesh.indices = std::move(indices);
	outMesh.material = material;
	return true;
}
