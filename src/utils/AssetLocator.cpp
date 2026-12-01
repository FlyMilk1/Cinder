#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include "utils/AssetLocator.h"

namespace fs = std::filesystem;

namespace AssetLocator
{
	fs::path getExecutableDir()
	{
		wchar_t buf[MAX_PATH] = {};
		const DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
		if (len == 0)
		{
			return fs::current_path();
		}
		return fs::path(buf).parent_path();
	}

	fs::path findFile(const fs::path& relativePath)
	{
		std::error_code ec;
		if (fs::exists(relativePath, ec))
		{
			return fs::absolute(relativePath, ec);
		}

		fs::path cur = fs::current_path(ec);
		for (int i = 0; i < 6 && !cur.empty(); ++i)
		{
			const fs::path candidate = cur / relativePath;
			if (fs::exists(candidate, ec))
			{
				return candidate;
			}
			cur = cur.parent_path();
		}

		cur = getExecutableDir();
		for (int i = 0; i < 6 && !cur.empty(); ++i)
		{
			const fs::path candidate = cur / relativePath;
			if (fs::exists(candidate, ec))
			{
				return candidate;
			}
			cur = cur.parent_path();
		}

		return {};
	}

	fs::path resolveScenePath(const std::string& overridePath)
	{
		std::error_code ec;
		if (!overridePath.empty())
		{
			const fs::path direct(overridePath);
			return fs::exists(direct, ec) ? direct : findFile(direct);
		}

		fs::path scenePath = findFile("assets/scenes/test_scene.crtscene");
		if (scenePath.empty())
		{
			scenePath = findFile("external/HeliosRender/assets/scenes/test_scene.crtscene");
		}
		return scenePath;
	}

	fs::path resolveRayTracingShaderPath()
	{
		std::error_code ec;
		fs::path shaderPath = getExecutableDir() / "ray_tracing_shader.hlsl";
		if (fs::exists(shaderPath, ec))
		{
			return shaderPath;
		}

		return findFile("external/HeliosRender/shaders/raytracing/ray_tracing_shader.hlsl");
	}
}
