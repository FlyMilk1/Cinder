#include "app/Application.h"

#include "imgui.h"
#include "utils/AssetLocator.h"

#include <chrono>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

Application::Application(AppConfig configIn)
	: config(std::move(configIn))
{
}

Application::~Application()
{
	shutdown();
}

AppConfig Application::parseCommandLine(int argc, char* argv[])
{
	AppConfig parsed;
	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (arg == "--scene" && i + 1 < argc)
		{
			parsed.scenePath = argv[++i];
		}
		else if (arg == "--duration" && i + 1 < argc)
		{
			parsed.durationSeconds = std::stod(argv[++i]);
		}
	}
	return parsed;
}

bool Application::initialize()
{
	std::error_code ec;
	const fs::path scenePath = AssetLocator::resolveScenePath(config.scenePath);
	if (scenePath.empty() || !fs::exists(scenePath, ec))
	{
		std::cerr << "[FAIL] Could not locate scene file." << std::endl;
		return false;
	}

	const fs::path shaderPath = AssetLocator::resolveRayTracingShaderPath();
	if (shaderPath.empty() || !fs::exists(shaderPath, ec))
	{
		std::cerr << "[FAIL] Could not locate ray_tracing_shader.hlsl." << std::endl;
		return false;
	}

	if (!SceneLoader::loadScene(scenePath.string(), &scene))
	{
		std::cerr << "[FAIL] Could not load scene: " << scenePath << std::endl;
		return false;
	}

	mainCamera = scene.getMainCamera();
	if (!mainCamera)
	{
		std::cerr << "[FAIL] Scene has no main camera." << std::endl;
		return false;
	}

	window.setMessageHandler(&ImGuiLayer::handleWindowMessage);
	window.setShouldHandleEscape([this]() { return !imguiLayer.wantCaptureKeyboard(); });

	if (!window.create(config.title, config.width, config.height))
	{
		std::cerr << "[FAIL] Failed to create Win32 window." << std::endl;
		return false;
	}

	renderer.setRayTracingShaderPath(shaderPath.wstring());
	renderer.prepareForRendering(window.getHandle(), config.width, config.height, true);
	rendererInitialized = true;

	renderer.updateSceneVerticesVB(&scene);
	const DirectX::XMFLOAT3 initialBg = scene.getBackgroundColor();
	backgroundColor[0] = initialBg.x;
	backgroundColor[1] = initialBg.y;
	backgroundColor[2] = initialBg.z;
	renderer.setBackgroundColor(backgroundColor[0], backgroundColor[1], backgroundColor[2], 1.0f);
	renderer.updateSceneLights(&scene);
	renderer.updateCameraBuffer(mainCamera->getCameraBuffer());

	movement = std::make_unique<Movement>(&renderer, mainCamera);

	if (!imguiLayer.initialize(window.getHandle(), renderer))
	{
		std::cerr << "[FAIL] Failed to initialize ImGuiLayer." << std::endl;
		return false;
	}

	return true;
}

void Application::shutdown()
{
	imguiLayer.shutdown(renderer);
	movement.reset();

	if (rendererInitialized)
	{
		renderer.cleanUp();
		rendererInitialized = false;
	}

	window.destroy();
}

void Application::handleCameraInput()
{
	if (!movement || imguiLayer.wantCaptureKeyboard())
	{
		return;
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
		movement->updatePosition(input);
	}
}

void Application::renderUI()
{
	if (showDemoWindow)
	{
		ImGui::ShowDemoWindow(&showDemoWindow);
	}

	const ImGuiIO& io = ImGui::GetIO();
	const DirectX::XMFLOAT3 camPos = mainCamera->getPosition();

	ImGui::Begin("HeliosRender + ImGui");
	ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);
	ImGui::Text("Camera Position: (%.2f, %.2f, %.2f)", camPos.x, camPos.y, camPos.z);
	if (ImGui::ColorEdit3("Background Color", backgroundColor))
	{
		renderer.setBackgroundColor(backgroundColor[0], backgroundColor[1], backgroundColor[2], 1.0f);
	}
	ImGui::Checkbox("Show ImGui Demo Window", &showDemoWindow);
	ImGui::Separator();
	ImGui::TextUnformatted("Controls: WASD / Space / Shift to move camera, ESC to exit");
	ImGui::End();
}

int Application::run()
{
	if (!initialize())
	{
		shutdown();
		return 1;
	}

	FrameData frameData{};
	const auto startTime = std::chrono::steady_clock::now();

	while (!window.shouldClose())
	{
		window.pollMessages();
		if (window.shouldClose())
		{
			break;
		}

		if (window.isMinimized())
		{
			Sleep(10);
			continue;
		}

		handleCameraInput();

		imguiLayer.beginFrame();
		renderUI();
		imguiLayer.endFrame();

		renderer.renderFrame(frameData);

		if (config.durationSeconds >= 0.0)
		{
			const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
			if (elapsed >= config.durationSeconds)
			{
				window.requestClose();
			}
		}
	}

	shutdown();
	return 0;
}
