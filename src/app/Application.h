#pragma once

#include "HeliosRender.h"
#include "platform/Win32Window.h"
#include "ui/ImGuiLayer.h"

#include <memory>
#include <string>

struct AppConfig
{
	UINT width = 1280;
	UINT height = 720;
	std::wstring title = L"Cinder - HeliosRender DXR + Dear ImGui";
	std::string scenePath;
	double durationSeconds = -1.0; // < 0 runs interactively until closed
};

class Application
{
public:
	explicit Application(AppConfig config = {});
	~Application();

	Application(const Application&) = delete;
	Application& operator=(const Application&) = delete;

	static AppConfig parseCommandLine(int argc, char* argv[]);
	int run();

private:
	bool initialize();
	void shutdown();
	void handleCameraInput();
	void renderUI();

private:
	AppConfig config;
	Win32Window window;
	DXRenderer renderer;
	Scene scene;
	CameraSceneObject* mainCamera = nullptr;
	std::unique_ptr<Movement> movement;
	ImGuiLayer imguiLayer;

	bool rendererInitialized = false;
	bool showDemoWindow = true;
	float backgroundColor[3] = { 0.0f, 0.2f, 0.4f };
};
