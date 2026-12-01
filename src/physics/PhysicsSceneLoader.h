#pragma once

#include "physics/PhysicsTypes.h"

#include <string>

namespace CinderPhysics
{
	class PhysicsSceneLoader
	{
	public:
		static bool loadFromFile(
			const std::string& filePath,
			PhysicsSceneConfig& outConfig,
			std::string* outError = nullptr);

		static bool loadFromJsonString(
			const std::string& jsonText,
			PhysicsSceneConfig& outConfig,
			std::string* outError = nullptr);
	};
}
