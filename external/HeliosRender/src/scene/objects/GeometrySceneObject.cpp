#include "scene/objects/GeometrySceneObject.h"

GeometrySceneObject::GeometrySceneObject(
	const Mesh& mesh,
	const DirectX::XMFLOAT3& position,
	const DirectX::XMFLOAT3& rotation,
	const std::string& name,
	const DirectX::XMFLOAT3& scale,
	const std::string& meshPath)
	: mesh(mesh), scale(scale), meshPath(meshPath)
{
	this->position = position;
	this->rotation = rotation;
	this->type = GEOMETRY;
	this->name = name;
}

std::vector<Vertex> GeometrySceneObject::getVertices() const
{
	const DirectX::XMMATRIX scaleMat = DirectX::XMMatrixScaling(scale.x, scale.y, scale.z);
	const DirectX::XMMATRIX rotMat = DirectX::XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z);
	const DirectX::XMMATRIX transMat = DirectX::XMMatrixTranslation(position.x, position.y, position.z);
	const DirectX::XMMATRIX worldMat = scaleMat * rotMat * transMat;

	std::vector<Vertex> transformedVertices;
	transformedVertices.reserve(mesh.vertices.size());

	for (const auto& vertex : mesh.vertices)
	{
		const DirectX::XMVECTOR localPos = DirectX::XMVectorSet(vertex.x, vertex.y, vertex.z, 1.0f);
		const DirectX::XMVECTOR worldPos = DirectX::XMVector3TransformCoord(localPos, worldMat);
		DirectX::XMFLOAT3 outPos{};
		DirectX::XMStoreFloat3(&outPos, worldPos);
		transformedVertices.push_back(Vertex{ outPos.x, outPos.y, outPos.z });
	}
	return transformedVertices;
}
