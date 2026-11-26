#pragma once
#include "scene/objects/SceneObject.h"
#include "utils/Vertex.h"
#include <string>
#include <vector>

struct Material {
    DirectX::XMFLOAT3 albedo = DirectX::XMFLOAT3(1.0f, 1.0f, 1.0f);
    float reflectivity = 0.0f;
    float refractiveIndex = 1.0f;
    float roughness = 0.0f;
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;
    Material material;
};
class GeometrySceneObject :
    public SceneObject
{
public:
    GeometrySceneObject(
        const Mesh& mesh,
        const DirectX::XMFLOAT3& position = DirectX::XMFLOAT3(0, 0, 0),
        const DirectX::XMFLOAT3& rotation = DirectX::XMFLOAT3(0, 0, 0),
        const std::string& name = "Unnamed",
        const DirectX::XMFLOAT3& scale = DirectX::XMFLOAT3(1.0f, 1.0f, 1.0f),
        const std::string& meshPath = ""
    );

    /// <summary>
    /// Returns the vertices of the geometry with scale, rotation, and position applied.
    /// </summary>
    std::vector<Vertex> getVertices() const;

    /// <summary>
    /// Returns the indices of the geometry.
    /// </summary>
    std::vector<unsigned int> getIndices() const { return mesh.indices; }

    void setScale(const DirectX::XMFLOAT3& newScale) { scale = newScale; }
    DirectX::XMFLOAT3 getScale() const { return scale; }

    void setMeshPath(const std::string& path) { meshPath = path; }
    const std::string& getMeshPath() const { return meshPath; }

private:
    Mesh mesh;
    DirectX::XMFLOAT3 scale = DirectX::XMFLOAT3(1.0f, 1.0f, 1.0f);
    std::string meshPath;
};
