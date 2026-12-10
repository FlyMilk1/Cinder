#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace CinderPhysics
{
	struct Vec3
	{
		double x = 0.0;
		double y = 0.0;
		double z = 0.0;

		bool isFinite() const
		{
			return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
		}
	};

	struct Quat
	{
		double x = 0.0;
		double y = 0.0;
		double z = 0.0;
		double w = 1.0;

		bool isFinite() const
		{
			return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::isfinite(w);
		}
	};

	enum class ColliderType
	{
		None,
		Box,
		Sphere
	};

	struct ColliderConfig
	{
		ColliderType type = ColliderType::None;
		double width = 1.0;
		double height = 1.0;
		double depth = 1.0;
		double radius = 0.5;
	};

	struct RigidBodyConfig
	{
		std::string id;
		bool isStatic = false;
		bool isInfiniteMass = false;
		double mass = 1.0;
		double bounciness = 0.0;
		double drag = 0.0;
		bool useGravity = true;
		bool syncToVisual = true;

		Vec3 position{};
		Vec3 rotation{};
		Quat orientation{};
		bool hasOrientation = false;
		Vec3 velocity{};
		Vec3 acceleration{};
		Vec3 angularVelocity{};
		Vec3 angularAcceleration{};
		ColliderConfig collider{};
	};

	struct PhysicsSceneConfig
	{
		std::string sceneId = "cinder_test_scene";
		std::string dimension = "3d";
		double timeStep = 1.0 / 60.0;
		std::optional<double> cellSize;
		Vec3 gravity{ 0.0, -9.8, 0.0 };
		std::vector<RigidBodyConfig> bodies;
	};

	struct RigidBodyState
	{
		std::string id;
		bool isStatic = false;
		double mass = 1.0;
		double bounciness = 0.0;
		double drag = 0.0;

		Vec3 position{};
		Vec3 rotation{};
		Quat orientation{};
		bool hasOrientation = false;
		Vec3 velocity{};
		Vec3 acceleration{};
		Vec3 angularVelocity{};
		std::string colliderType;
	};

	struct SceneSnapshot
	{
		std::string sceneId;
		std::string sceneType = "Scene3D";
		std::optional<double> cellSize;
		std::optional<double> effectiveCellSize;
		uint64_t sequence = 0;
		std::unordered_map<std::string, RigidBodyState> bodies;
	};

	struct SnapshotBuffer
	{
		SceneSnapshot snapshotA{};
		SceneSnapshot snapshotB{};
		bool hasSnapshotA = false;
		bool hasSnapshotB = false;
		uint8_t framesSinceLastChange = 0;
		uint8_t currentFrame = 0;

		bool isComplete() const
		{
			return hasSnapshotA && hasSnapshotB;
		}
	};
}
