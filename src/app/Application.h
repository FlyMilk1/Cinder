#pragma once

#include "HeliosRender.h"
#include "network/IsotopeClient.h"
#include "physics/PhysicsTypes.h"
#include "platform/Win32Window.h"
#include "ui/ImGuiLayer.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>

struct AppConfig
{
	UINT width = 1280;
	UINT height = 720;
	std::wstring title = L"Cinder - HeliosRender DXR + Isotope 3D Physics";
	std::string scenePath;
	double durationSeconds = -1.0; // < 0 runs interactively until closed

	std::string isotopeUrl = "ws://localhost:6464/ws";
	std::string isotopeSceneId; // Empty uses scene file's physics.scene_id
	bool connectToIsotope = true;
	bool createSceneOnConnect = true;
	bool autoStepSimulation = true;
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
	void syncPhysicsToScene();
	void connectIsotopeFromUi();
	void renderUI();

private:
	AppConfig config;
	Win32Window window;
	DXRenderer renderer;
	Scene scene;
	CameraSceneObject* mainCamera = nullptr;
	std::unique_ptr<Movement> movement;
	ImGuiLayer imguiLayer;

	CinderPhysics::PhysicsSceneConfig physicsSceneConfig;
	CinderNetwork::IsotopeClient isotopeClient;
	CinderPhysics::SceneSnapshot latestPhysicsSnapshot;
	bool hasPhysicsSnapshot = false;
	bool networkInitialized = false;
	std::unordered_map<std::string, GeometrySceneObject*> geometryByName;

	std::array<char, 256> isotopeUrlInput{};
	std::array<char, 128> isotopeSceneIdInput{};
	bool uiCreateSceneOnConnect = true;
	bool uiAutoStep = true;
	bool uiOverrideCellSize = false;
	float uiCellSize = 2.5f;

	bool rendererInitialized = false;
	bool showDemoWindow = false;
	float backgroundColor[3] = { 0.08f, 0.11f, 0.18f };
};
