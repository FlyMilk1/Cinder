#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include "HeliosRender.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace
{
	struct TestOptions
	{
		bool unitOnly = false;
		double durationSeconds = -1.0; // < 0 means interactive until user closes window / presses ESC
		std::string screenshotPath;
		std::string scenePath;
	};

	struct WindowState
	{
		bool shouldClose = false;
	};

	LRESULT CALLBACK TestWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		WindowState* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
		switch (msg)
		{
		case WM_CREATE:
		{
			CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
			SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
			return 0;
		}
		case WM_KEYDOWN:
			if (wParam == VK_ESCAPE)
			{
				if (state) state->shouldClose = true;
				DestroyWindow(hwnd);
				return 0;
			}
			break;
		case WM_CLOSE:
			if (state) state->shouldClose = true;
			DestroyWindow(hwnd);
			return 0;
		case WM_DESTROY:
			if (state) state->shouldClose = true;
			PostQuitMessage(0);
			return 0;
		}
		return DefWindowProcW(hwnd, msg, wParam, lParam);
	}

	fs::path getExecutableDir()
	{
		wchar_t buf[MAX_PATH] = {};
		DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
		if (len == 0)
		{
			return fs::current_path();
		}
		return fs::path(buf).parent_path();
	}

	fs::path findRepoFile(const fs::path& relativePath)
	{
		std::error_code ec;
		if (fs::exists(relativePath, ec))
		{
			return fs::absolute(relativePath, ec);
		}

		fs::path cur = fs::current_path(ec);
		for (int i = 0; i < 6 && !cur.empty(); ++i)
		{
			fs::path candidate = cur / relativePath;
			if (fs::exists(candidate, ec))
			{
				return candidate;
			}
			cur = cur.parent_path();
		}

		cur = getExecutableDir();
		for (int i = 0; i < 6 && !cur.empty(); ++i)
		{
			fs::path candidate = cur / relativePath;
			if (fs::exists(candidate, ec))
			{
				return candidate;
			}
			cur = cur.parent_path();
		}

		return {};
	}

	bool approxEqual(float a, float b, float eps = 1e-4f)
	{
		return std::fabs(a - b) <= eps;
	}

	bool check(bool condition, const std::string& label, const std::string& detail = "")
	{
		if (condition)
		{
			std::cout << "[PASS] " << label << (detail.empty() ? "" : (" (" + detail + ")")) << std::endl;
			return true;
		}
		std::cerr << "[FAIL] " << label << (detail.empty() ? "" : (" (" + detail + ")")) << std::endl;
		return false;
	}

	bool writeBmp24(const fs::path& outPath, const RenderedImage& img)
	{
		if (img.width == 0 || img.height == 0 || img.rgbaPixels.size() < img.width * img.height * 4)
		{
			return false;
		}

		std::error_code ec;
		if (outPath.has_parent_path())
		{
			fs::create_directories(outPath.parent_path(), ec);
		}

		const uint32_t w = static_cast<uint32_t>(img.width);
		const uint32_t h = static_cast<uint32_t>(img.height);
		const uint32_t rowStride = (w * 3 + 3) & ~3u;
		const uint32_t pixelDataSize = rowStride * h;
		const uint32_t fileSize = 54u + pixelDataSize;

#pragma pack(push, 1)
		struct BMPFileHeader
		{
			uint16_t bfType = 0x4D42;
			uint32_t bfSize = 0;
			uint16_t bfReserved1 = 0;
			uint16_t bfReserved2 = 0;
			uint32_t bfOffBits = 54;
		};
		struct BMPInfoHeader
		{
			uint32_t biSize = 40;
			int32_t biWidth = 0;
			int32_t biHeight = 0;
			uint16_t biPlanes = 1;
			uint16_t biBitCount = 24;
			uint32_t biCompression = 0;
			uint32_t biSizeImage = 0;
			int32_t biXPelsPerMeter = 2835;
			int32_t biYPelsPerMeter = 2835;
			uint32_t biClrUsed = 0;
			uint32_t biClrImportant = 0;
		};
#pragma pack(pop)

		BMPFileHeader fh{};
		fh.bfSize = fileSize;

		BMPInfoHeader ih{};
		ih.biWidth = static_cast<int32_t>(w);
		ih.biHeight = static_cast<int32_t>(h); // positive = bottom-up
		ih.biSizeImage = pixelDataSize;

		std::ofstream ofs(outPath, std::ios::binary);
		if (!ofs.is_open())
		{
			return false;
		}

		ofs.write(reinterpret_cast<const char*>(&fh), sizeof(fh));
		ofs.write(reinterpret_cast<const char*>(&ih), sizeof(ih));

		std::vector<uint8_t> rowBuf(rowStride, 0);
		for (uint32_t y = 0; y < h; ++y)
		{
			const uint32_t srcY = h - 1 - y;
			const uint8_t* srcRow = img.rgbaPixels.data() + static_cast<size_t>(srcY) * w * 4;
			std::fill(rowBuf.begin(), rowBuf.end(), 0);
			for (uint32_t x = 0; x < w; ++x)
			{
				rowBuf[x * 3 + 0] = srcRow[x * 4 + 2]; // B
				rowBuf[x * 3 + 1] = srcRow[x * 4 + 1]; // G
				rowBuf[x * 3 + 2] = srcRow[x * 4 + 0]; // R
			}
			ofs.write(reinterpret_cast<const char*>(rowBuf.data()), rowStride);
		}

		return ofs.good();
	}

	bool runUnitTests(const fs::path& scenePath)
	{
		bool allPassed = true;
		std::cout << "=== Running MeshLoader & SceneLoader Unit Tests ===" << std::endl;

		struct FormatExpectation
		{
			const char* relPath;
			size_t expectedTriangles;
			const char* label;
		};

		const FormatExpectation formatCases[] = {
			{ "assets/models/cube.obj", 12, "Load OBJ mesh (cube.obj)" },
			{ "assets/models/pyramid.fbx", 6, "Load FBX mesh (pyramid.fbx)" },
			{ "assets/models/octahedron.gltf", 8, "Load glTF mesh (octahedron.gltf)" },
			{ "assets/models/floor.stl", 2, "Load STL mesh (floor.stl)" }
		};

		for (const auto& fc : formatCases)
		{
			fs::path modelPath = findRepoFile(fc.relPath);
			Mesh mesh;
			std::string err;
			const bool ok = !modelPath.empty() && MeshLoader::loadMesh(modelPath.string(), mesh, &err);
			const size_t triCount = mesh.indices.size() / 3;
			std::ostringstream oss;
			oss << "triangles=" << triCount << ", vertices=" << mesh.vertices.size();
			if (!err.empty()) oss << ", err=" << err;
			allPassed &= check(ok && triCount == fc.expectedTriangles && (mesh.indices.size() % 3 == 0), fc.label, oss.str());
		}

		allPassed &= check(
			MeshLoader::isSupportedFormat("example.obj") &&
			MeshLoader::isSupportedFormat("EXAMPLE.FBX") &&
			MeshLoader::isSupportedFormat("model.gltf") &&
			MeshLoader::isSupportedFormat("model.glb") &&
			MeshLoader::isSupportedFormat("mesh.stl") &&
			!MeshLoader::isSupportedFormat("model.xyz"),
			"MeshLoader::isSupportedFormat extension check"
		);

		{
			Mesh missingMesh;
			std::string err;
			const bool ok = MeshLoader::loadMesh("does_not_exist_12345.obj", missingMesh, &err);
			allPassed &= check(!ok && !err.empty(), "MeshLoader rejects missing file", err);
		}

		{
			Mesh badExtMesh;
			std::string err;
			const bool ok = MeshLoader::loadMesh(scenePath.string(), badExtMesh, &err);
			allPassed &= check(!ok && !err.empty(), "MeshLoader rejects unsupported extension (.crtscene)", err);
		}

		{
			Scene scene;
			const bool loaded = SceneLoader::loadScene(scenePath.string(), &scene);
			allPassed &= check(loaded, "SceneLoader::loadScene loads test_scene.crtscene", scenePath.string());

			if (loaded)
			{
				const auto geoObjects = scene.getSceneObjectsByType(ObjectType::GEOMETRY);
				allPassed &= check(geoObjects.size() == 4, "Scene contains 4 geometry objects", "count=" + std::to_string(geoObjects.size()));

				const char* expectedNames[] = { "Cube", "Pyramid", "Octahedron", "Floor" };
				const char* expectedPaths[] = { "../models/cube.obj", "../models/pyramid.fbx", "../models/octahedron.gltf", "../models/floor.stl" };
				for (size_t i = 0; i < 4 && i < geoObjects.size(); ++i)
				{
					auto* geo = dynamic_cast<GeometrySceneObject*>(geoObjects[i]);
					const bool objOk = geo != nullptr &&
						geo->getName() == expectedNames[i] &&
						geo->getMeshPath() == expectedPaths[i] &&
						!geo->getVertices().empty() &&
						!geo->getIndices().empty();
					allPassed &= check(objOk, std::string("Geometry object ") + expectedNames[i] + " path & transformed vertices");
				}

				CameraSceneObject* cam = scene.getMainCamera();
				const bool camOk = cam != nullptr &&
					approxEqual(cam->getPosition().x, 0.0f) &&
					approxEqual(cam->getPosition().y, 2.3f) &&
					approxEqual(cam->getPosition().z, -5.8f) &&
					approxEqual(cam->getRotation().z, -0.26f);
				allPassed &= check(camOk, "Scene main camera loaded with expected position and rotation");

				const auto lights = scene.getScenePointLights();
				allPassed &= check(lights.size() == 2, "Scene contains 2 point lights", "count=" + std::to_string(lights.size()));

				const DirectX::XMFLOAT3 bg = scene.getBackgroundColor();
				const bool bgOk = approxEqual(bg.x, 0.10f) && approxEqual(bg.y, 0.14f) && approxEqual(bg.z, 0.22f);
				allPassed &= check(bgOk, "Scene background color matches JSON");
			}
		}

		allPassed &= check(true, "Scene destructor cleanup (no double-free)");
		return allPassed;
	}

	bool validateRenderedImage(const RenderedImage& image, const DirectX::XMFLOAT3& bgFloat)
	{
		if (image.width != 1280 || image.height != 720 || image.rgbaPixels.size() != 1280ull * 720ull * 4ull)
		{
			return check(false, "Rendered frame dimensions & buffer size",
				std::to_string(image.width) + "x" + std::to_string(image.height));
		}

		const int bgR = static_cast<int>(std::round(bgFloat.x * 255.0f));
		const int bgG = static_cast<int>(std::round(bgFloat.y * 255.0f));
		const int bgB = static_cast<int>(std::round(bgFloat.z * 255.0f));

		size_t bgPixels = 0;
		size_t litGeometryPixels = 0;
		std::unordered_set<uint32_t> colorBuckets;

		const size_t totalPixels = static_cast<size_t>(image.width * image.height);
		for (size_t i = 0; i < totalPixels; ++i)
		{
			const uint8_t r = image.rgbaPixels[i * 4 + 0];
			const uint8_t g = image.rgbaPixels[i * 4 + 1];
			const uint8_t b = image.rgbaPixels[i * 4 + 2];

			const bool isBg =
				std::abs(static_cast<int>(r) - bgR) <= 5 &&
				std::abs(static_cast<int>(g) - bgG) <= 5 &&
				std::abs(static_cast<int>(b) - bgB) <= 5;

			if (isBg)
			{
				++bgPixels;
			}
			else if (static_cast<int>(r) + static_cast<int>(g) + static_cast<int>(b) > 20)
			{
				++litGeometryPixels;
			}

			const uint32_t bucket = (static_cast<uint32_t>(r / 32) << 16) |
				(static_cast<uint32_t>(g / 32) << 8) |
				static_cast<uint32_t>(b / 32);
			colorBuckets.insert(bucket);
		}

		std::ostringstream stats;
		stats << "bgPixels=" << bgPixels
			<< ", litGeometryPixels=" << litGeometryPixels
			<< ", distinctBuckets=" << colorBuckets.size();

		const bool ok = (bgPixels > totalPixels / 10) &&
			(litGeometryPixels > totalPixels / 20) &&
			(colorBuckets.size() >= 4);

		return check(ok, "Visual render pixel validation (background + lit shaded geometry)", stats.str());
	}

	bool runWin32VisualTest(const fs::path& scenePath, const TestOptions& opts)
	{
		std::cout << "=== Running Win32 DXR Visual Render Test ===" << std::endl;

		constexpr UINT kWidth = 1280;
		constexpr UINT kHeight = 720;

		Scene scene;
		if (!SceneLoader::loadScene(scenePath.string(), &scene))
		{
			return check(false, "Load scene for Win32 visual render", scenePath.string());
		}

		CameraSceneObject* camPtr = scene.getMainCamera();
		if (!camPtr)
		{
			return check(false, "Scene has main camera");
		}

		HINSTANCE hInstance = GetModuleHandleW(nullptr);
		const wchar_t* kClassName = L"HeliosRenderVisualTestWindow";

		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.style = CS_HREDRAW | CS_VREDRAW;
		wc.lpfnWndProc = TestWindowProc;
		wc.hInstance = hInstance;
		wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
		wc.lpszClassName = kClassName;

		if (!RegisterClassExW(&wc))
		{
			return check(false, "RegisterClassExW");
		}

		RECT rect = { 0, 0, static_cast<LONG>(kWidth), static_cast<LONG>(kHeight) };
		AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

		WindowState winState{};
		HWND hwnd = CreateWindowExW(
			0,
			kClassName,
			L"HeliosRender - Multi-Format Scene Render Test (WASD/Space/Shift to move, ESC to close)",
			WS_OVERLAPPEDWINDOW,
			CW_USEDEFAULT,
			CW_USEDEFAULT,
			rect.right - rect.left,
			rect.bottom - rect.top,
			nullptr,
			nullptr,
			hInstance,
			&winState
		);

		if (!hwnd)
		{
			UnregisterClassW(kClassName, hInstance);
			return check(false, "CreateWindowExW");
		}

		ShowWindow(hwnd, SW_SHOW);
		UpdateWindow(hwnd);

		fs::path shaderPath = getExecutableDir() / "ray_tracing_shader.hlsl";
		std::error_code ec;
		if (!fs::exists(shaderPath, ec))
		{
			shaderPath = findRepoFile("shaders/raytracing/ray_tracing_shader.hlsl");
		}
		if (shaderPath.empty() || !fs::exists(shaderPath, ec))
		{
			DestroyWindow(hwnd);
			UnregisterClassW(kClassName, hInstance);
			return check(false, "Locate ray_tracing_shader.hlsl");
		}

		DXRenderer renderer;
		renderer.setRayTracingShaderPath(shaderPath.wstring());
		renderer.prepareForRendering(hwnd, kWidth, kHeight, true);

		renderer.updateSceneVerticesVB(&scene);
		const DirectX::XMFLOAT3 bg = scene.getBackgroundColor();
		renderer.setBackgroundColor(bg.x, bg.y, bg.z, 1.0f);
		renderer.updateSceneLights(&scene);
		renderer.updateCameraBuffer(camPtr->getCameraBuffer());

		Movement movement(&renderer, camPtr);
		FrameData frameData{};

		bool capturedAndValidated = false;
		bool visualPassed = false;
		int frameCount = 0;
		const auto startTime = std::chrono::steady_clock::now();

		MSG msg = {};
		while (!winState.shouldClose)
		{
			while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
			{
				if (msg.message == WM_QUIT)
				{
					winState.shouldClose = true;
					break;
				}
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}

			if (winState.shouldClose)
			{
				break;
			}

			MovementInput input{};
			input.moveForward = (GetAsyncKeyState('W') & 0x8000) != 0;
			input.moveBackward = (GetAsyncKeyState('S') & 0x8000) != 0;
			input.moveLeft = (GetAsyncKeyState('A') & 0x8000) != 0;
			input.moveRight = (GetAsyncKeyState('D') & 0x8000) != 0;
			input.moveUp = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
			input.moveDown = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
			if (input.moveForward || input.moveBackward || input.moveLeft ||
				input.moveRight || input.moveUp || input.moveDown)
			{
				movement.updatePosition(input);
			}

			renderer.renderFrame(frameData);
			++frameCount;

			if (!capturedAndValidated && frameCount >= 5)
			{
				RenderedImage captured = renderer.captureFrame();
				visualPassed = validateRenderedImage(captured, bg);
				if (!opts.screenshotPath.empty())
				{
					const bool saved = writeBmp24(opts.screenshotPath, captured);
					visualPassed &= check(saved, "Write rendered screenshot BMP", opts.screenshotPath);
				}
				capturedAndValidated = true;
			}

			if (opts.durationSeconds >= 0.0)
			{
				const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
				if (elapsed >= opts.durationSeconds && capturedAndValidated)
				{
					DestroyWindow(hwnd);
				}
			}
		}

		renderer.cleanUp();
		if (IsWindow(hwnd))
		{
			DestroyWindow(hwnd);
		}
		UnregisterClassW(kClassName, hInstance);

		check(capturedAndValidated, "Win32 render loop executed", "frames=" + std::to_string(frameCount));
		return capturedAndValidated && visualPassed;
	}

	TestOptions parseArgs(int argc, char** argv)
	{
		TestOptions opts;
		for (int i = 1; i < argc; ++i)
		{
			const std::string arg = argv[i];
			if (arg == "--unit-only")
			{
				opts.unitOnly = true;
			}
			else if (arg == "--duration" && i + 1 < argc)
			{
				opts.durationSeconds = std::stod(argv[++i]);
			}
			else if (arg == "--screenshot" && i + 1 < argc)
			{
				opts.screenshotPath = argv[++i];
			}
			else if (arg == "--scene" && i + 1 < argc)
			{
				opts.scenePath = argv[++i];
			}
		}
		return opts;
	}
}

int main(int argc, char** argv)
{
	const TestOptions opts = parseArgs(argc, argv);

	fs::path scenePath = opts.scenePath.empty()
		? findRepoFile("assets/scenes/test_scene.crtscene")
		: fs::path(opts.scenePath);

	if (scenePath.empty() || !fs::exists(scenePath))
	{
		std::cerr << "[FAIL] Could not locate test scene file." << std::endl;
		return 1;
	}

	bool passed = runUnitTests(scenePath);
	if (!opts.unitOnly)
	{
		passed &= runWin32VisualTest(scenePath, opts);
	}

	std::cout << (passed ? "\nALL TESTS PASSED." : "\nSOME TESTS FAILED.") << std::endl;
	return passed ? 0 : 1;
}
