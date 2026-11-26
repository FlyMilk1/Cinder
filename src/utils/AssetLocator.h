#pragma once

#include <filesystem>
#include <string>

namespace AssetLocator
{
	std::filesystem::path getExecutableDir();
	std::filesystem::path findFile(const std::filesystem::path& relativePath);
	std::filesystem::path resolveScenePath(const std::string& overridePath = {});
	std::filesystem::path resolveRayTracingShaderPath();
}
