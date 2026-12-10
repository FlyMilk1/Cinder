#include "app/Application.h"

#include "imgui.h"
#include "physics/PhysicsSceneLoader.h"
#include "physics/PhysicsUtil.h"
#include "utils/AssetLocator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;

namespace
{
	template <size_t N>
	void copyStringToBuffer(const std::string& src, std::array<char, N>& dst)
	{
		dst.fill('\0');
		const size_t len = (std::min)(src.size(), N - 1);
		std::memcpy(dst.data(), src.data(), len);
		dst[len] = '\0';
	}

	bool float3Changed(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b, float eps = 1e-6f)
	{
		return std::fabs(a.x - b.x) > eps ||
			std::fabs(a.y - b.y) > eps ||
			std::fabs(a.z - b.z) > eps;
	}
}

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
		else if ((arg == "--isotope-url" || arg == "--ws-url") && i + 1 < argc)
		{
			parsed.isotopeUrl = argv[++i];
		}
		else if (arg == "--scene-id" && i + 1 < argc)
		{
			parsed.isotopeSceneId = argv[++i];
		}
		else if (arg == "--passive")
		{
			parsed.autoStepSimulation = false;
		}
		else if (arg == "--subscribe-only")
		{
			parsed.createSceneOnConnect = false;
			parsed.autoStepSimulation = false;
		}
		else if (arg == "--offline")
		{
			parsed.connectToIsotope = false;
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

	std::string physicsLoadError;
	if (!CinderPhysics::PhysicsSceneLoader::loadFromFile(scenePath.string(), physicsSceneConfig, &physicsLoadError))
	{
		std::cerr << "[WARN] Could not parse physics rigidbodies from scene (" << physicsLoadError
			<< "). Running without Isotope rigidbody definitions." << std::endl;
	}

	if (!config.isotopeSceneId.empty())
	{
		physicsSceneConfig.sceneId = config.isotopeSceneId;
	}

	geometryByName.clear();
	for (SceneObject* obj : scene.getSceneObjectsByType(ObjectType::GEOMETRY))
	{
		if (auto* geoObj = dynamic_cast<GeometrySceneObject*>(obj))
		{
			geometryByName[geoObj->getName()] = geoObj;
		}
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

	networkInitialized = CinderNetwork::IsotopeClient::initializeNetwork();
	if (!networkInitialized)
	{
		std::cerr << "[WARN] Failed to initialize network subsystem." << std::endl;
	}

	copyStringToBuffer(config.isotopeUrl, isotopeUrlInput);
	copyStringToBuffer(physicsSceneConfig.sceneId, isotopeSceneIdInput);
	uiCreateSceneOnConnect = config.createSceneOnConnect;
	uiAutoStep = config.autoStepSimulation;

	if (networkInitialized && config.connectToIsotope)
	{
		connectIsotopeFromUi();
	}

	return true;
}

void Application::shutdown()
{
	isotopeClient.disconnect();

	if (networkInitialized)
	{
		CinderNetwork::IsotopeClient::shutdownNetwork();
		networkInitialized = false;
	}

	imguiLayer.shutdown(renderer);
	movement.reset();

	if (rendererInitialized)
	{
		renderer.cleanUp();
		rendererInitialized = false;
	}

	window.destroy();
}

void Application::connectIsotopeFromUi()
{
	if (!networkInitialized)
	{
		networkInitialized = CinderNetwork::IsotopeClient::initializeNetwork();
		if (!networkInitialized)
		{
			return;
		}
	}

	CinderNetwork::IsotopeClientConfig clientConfig{};
	clientConfig.url = isotopeUrlInput.data();
	clientConfig.sceneConfig = physicsSceneConfig;
	if (isotopeSceneIdInput[0] != '\0')
	{
		clientConfig.sceneConfig.sceneId = isotopeSceneIdInput.data();
	}
	if (uiOverrideCellSize)
	{
		clientConfig.sceneConfig.cellSize = static_cast<double>(uiCellSize);
	}
	clientConfig.createSceneOnConnect = uiCreateSceneOnConnect;
	clientConfig.autoStep = uiAutoStep;

	hasPhysicsSnapshot = false;
	isotopeClient.connect(clientConfig);
}

void Application::syncPhysicsToScene()
{
	CinderPhysics::SceneSnapshot snapshot{};
	if (!isotopeClient.consumeInterpolatedSnapshot(snapshot))
	{
		return;
	}

	bool anyTransformChanged = false;
	for (const auto& [bodyId, bodyState] : snapshot.bodies)
	{
		const auto it = geometryByName.find(bodyId);
		if (it == geometryByName.end() || !it->second)
		{
			continue;
		}

		GeometrySceneObject* geoObj = it->second;
		if (bodyState.position.isFinite())
		{
			const DirectX::XMFLOAT3 nextPos{
				static_cast<float>(bodyState.position.x),
				static_cast<float>(bodyState.position.y),
				static_cast<float>(bodyState.position.z)
			};
			if (float3Changed(geoObj->getPosition(), nextPos))
			{
				geoObj->setPosition(nextPos);
				anyTransformChanged = true;
			}
		}

		if (bodyState.hasOrientation && bodyState.orientation.isFinite())
		{
			const CinderPhysics::Vec3 rpy =
				CinderPhysics::PhysicsUtil::quaternionToRollPitchYaw(bodyState.orientation);
			const DirectX::XMFLOAT3 nextRot{
				static_cast<float>(rpy.x),
				static_cast<float>(rpy.y),
				static_cast<float>(rpy.z)
			};
			if (float3Changed(geoObj->getRotation(), nextRot))
			{
				geoObj->setRotation(nextRot);
				anyTransformChanged = true;
			}
		}
		else if (bodyState.rotation.isFinite())
		{
			const DirectX::XMFLOAT3 nextRot{
				static_cast<float>(bodyState.rotation.x),
				static_cast<float>(bodyState.rotation.y),
				static_cast<float>(bodyState.rotation.z)
			};
			if (float3Changed(geoObj->getRotation(), nextRot))
			{
				geoObj->setRotation(nextRot);
				anyTransformChanged = true;
			}
		}
	}

	latestPhysicsSnapshot = std::move(snapshot);
	hasPhysicsSnapshot = true;

	if (anyTransformChanged && rendererInitialized)
	{
		renderer.updateSceneVerticesVB(&scene);
	}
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

	const CinderNetwork::IsotopeClientStats stats = isotopeClient.getStats();

	ImGui::Begin("Isotope 3D Physics (Live)");

	ImVec4 statusColor(0.75f, 0.75f, 0.75f, 1.0f);
	if (stats.connectionState == CinderNetwork::ConnectionState::Connected)
	{
		statusColor = ImVec4(0.20f, 0.85f, 0.55f, 1.0f);
	}
	else if (stats.connectionState == CinderNetwork::ConnectionState::Connecting)
	{
		statusColor = ImVec4(0.95f, 0.75f, 0.20f, 1.0f);
	}
	else if (stats.connectionState == CinderNetwork::ConnectionState::Error)
	{
		statusColor = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
	}

	ImGui::TextColored(statusColor, "Status: %s%s",
		CinderNetwork::connectionStateToString(stats.connectionState),
		stats.sceneReady ? " (Scene Live)" : "");

	ImGui::InputText("Server URL", isotopeUrlInput.data(), isotopeUrlInput.size());
	ImGui::InputText("Scene ID", isotopeSceneIdInput.data(), isotopeSceneIdInput.size());
	ImGui::Checkbox("Create Scene On Connect", &uiCreateSceneOnConnect);
	ImGui::SameLine();
	if (ImGui::Checkbox("Auto-Step", &uiAutoStep))
	{
		isotopeClient.setAutoStep(uiAutoStep);
	}

	ImGui::Checkbox("Override Grid Cell Size", &uiOverrideCellSize);
	ImGui::BeginDisabled(!uiOverrideCellSize);
	ImGui::DragFloat("Grid Cell Size", &uiCellSize, 0.05f, 0.1f, 100.0f, "%.2f");
	ImGui::EndDisabled();
	if (uiCellSize < 0.1f)
	{
		uiCellSize = 0.1f;
	}
	if (hasPhysicsSnapshot && latestPhysicsSnapshot.effectiveCellSize.has_value())
	{
		ImGui::Text("Server effective cell size: %.2f", *latestPhysicsSnapshot.effectiveCellSize);
	}

	if (ImGui::Button("Connect / Reconnect"))
	{
		connectIsotopeFromUi();
	}
	ImGui::SameLine();
	if (ImGui::Button("Disconnect"))
	{
		isotopeClient.disconnect();
	}
	ImGui::SameLine();
	const bool isConnected = stats.connectionState == CinderNetwork::ConnectionState::Connected;
	ImGui::BeginDisabled(!isConnected);
	if (ImGui::Button("Reset Scene"))
	{
		isotopeClient.setCellSize(uiOverrideCellSize ? std::optional<double>(uiCellSize) : physicsSceneConfig.cellSize);
		isotopeClient.recreateScene();
	}
	ImGui::SameLine();
	bool paused = stats.paused;
	if (ImGui::Checkbox("Pause", &paused))
	{
		isotopeClient.setPaused(paused);
	}
	ImGui::EndDisabled();

	if (!stats.lastError.empty())
	{
		ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.45f, 1.0f), "Last Error: %s", stats.lastError.c_str());
	}

	ImGui::Separator();
	ImGui::Text("Active Scene: %s (%s)",
		stats.sceneId.empty() ? "-" : stats.sceneId.c_str(),
		hasPhysicsSnapshot ? latestPhysicsSnapshot.sceneType.c_str() : "Scene3D");
	ImGui::Text("Ticks: %llu  |  Broadcasts: %llu  |  Snapshots: %llu  |  Buffer Queue: %zu",
		static_cast<unsigned long long>(stats.tickCount),
		static_cast<unsigned long long>(stats.broadcastCount),
		static_cast<unsigned long long>(stats.snapshotVersion),
		stats.queuedSnapshotBuffers);
	if (stats.lastRttMs >= 0.0)
	{
		ImGui::Text("Server RTT: %.2f ms", stats.lastRttMs);
	}
	else
	{
		ImGui::TextUnformatted("Server RTT: -");
	}

	if (hasPhysicsSnapshot && !latestPhysicsSnapshot.bodies.empty())
	{
		ImGui::Separator();
		ImGui::Text("Live Rigidbodies (%zu)", latestPhysicsSnapshot.bodies.size());

		std::vector<const CinderPhysics::RigidBodyState*> sortedBodies;
		sortedBodies.reserve(latestPhysicsSnapshot.bodies.size());
		for (const auto& [id, body] : latestPhysicsSnapshot.bodies)
		{
			if (geometryByName.find(id) != geometryByName.end())
			{
				sortedBodies.push_back(&body);
			}
		}
		std::sort(sortedBodies.begin(), sortedBodies.end(),
			[](const CinderPhysics::RigidBodyState* a, const CinderPhysics::RigidBodyState* b) {
				if (a->isStatic != b->isStatic)
				{
					return !a->isStatic; // dynamic bodies first
				}
				return a->id < b->id;
			});

		if (ImGui::BeginTable("IsotopeBodiesTable", 4,
			ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("Object");
			ImGui::TableSetupColumn("Position (x, y, z)");
			ImGui::TableSetupColumn("Velocity (x, y, z)");
			ImGui::TableSetupColumn("Type");
			ImGui::TableHeadersRow();

			for (const CinderPhysics::RigidBodyState* body : sortedBodies)
			{
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(body->id.c_str());

				ImGui::TableSetColumnIndex(1);
				ImGui::Text("(%.2f, %.2f, %.2f)", body->position.x, body->position.y, body->position.z);

				ImGui::TableSetColumnIndex(2);
				ImGui::Text("(%.2f, %.2f, %.2f)", body->velocity.x, body->velocity.y, body->velocity.z);

				ImGui::TableSetColumnIndex(3);
				ImGui::TextUnformatted(body->isStatic ? "Static" : "Dynamic");
			}
			ImGui::EndTable();
		}
	}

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

		syncPhysicsToScene();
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
