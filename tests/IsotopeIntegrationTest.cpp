#include "network/IsotopeClient.h"
#include "network/IsotopeProtocol.h"
#include "physics/PhysicsSceneLoader.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <thread>

namespace
{
	int gFailures = 0;

	void expect(bool condition, const std::string& label, const std::string& detail = {})
	{
		if (condition)
		{
			std::cout << "[PASS] " << label;
			if (!detail.empty())
			{
				std::cout << " (" << detail << ")";
			}
			std::cout << "\n";
		}
		else
		{
			++gFailures;
			std::cerr << "[FAIL] " << label;
			if (!detail.empty())
			{
				std::cerr << " (" << detail << ")";
			}
			std::cerr << "\n";
		}
	}

	bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 5000)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
		while (std::chrono::steady_clock::now() < deadline)
		{
			if (predicate())
			{
				return true;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return predicate();
	}
}

int main(int argc, char* argv[])
{
	std::string scenePath = "assets/scenes/test_scene.crtscene";
	std::string wsUrl = "ws://127.0.0.1:16464/ws";

	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (arg == "--scene" && i + 1 < argc)
		{
			scenePath = argv[++i];
		}
		else if (arg == "--ws-url" && i + 1 < argc)
		{
			wsUrl = argv[++i];
		}
	}

	// 1. Test PhysicsSceneLoader against reworked test_scene.crtscene
	CinderPhysics::PhysicsSceneConfig sceneConfig{};
	std::string loadError;
	const bool loaded = CinderPhysics::PhysicsSceneLoader::loadFromFile(scenePath, sceneConfig, &loadError);
	expect(loaded, "PhysicsSceneLoader loads reworked test_scene.crtscene", loadError);
	expect(sceneConfig.dimension == "3d", "Scene dimension is 3d", sceneConfig.dimension);
	expect(sceneConfig.sceneId == "cinder_test_scene", "Scene ID parsed", sceneConfig.sceneId);
	expect(sceneConfig.bodies.size() == 12, "Parsed 7 visual rigidbodies + 5 static boundaries",
		"count=" + std::to_string(sceneConfig.bodies.size()));

	int dynamicCount = 0;
	int staticCount = 0;
	bool gravityAppliedToDynamic = true;
	for (const auto& body : sceneConfig.bodies)
	{
		if (body.isStatic)
		{
			++staticCount;
		}
		else
		{
			++dynamicCount;
			if (std::fabs(body.acceleration.y - (-9.8)) > 1e-6)
			{
				gravityAppliedToDynamic = false;
			}
		}
	}
	expect(dynamicCount == 5, "5 dynamic rigidbodies configured", "dynamic=" + std::to_string(dynamicCount));
	expect(staticCount == 7, "7 static rigidbodies (Floor + CenterBumper + 5 walls)", "static=" + std::to_string(staticCount));
	expect(gravityAppliedToDynamic, "Gravity (-9.8 Y) automatically applied to dynamic bodies");

	// 2. Test IsotopeProtocol serialization & parsing
	const std::string createJson = CinderNetwork::IsotopeProtocol::buildCreateSceneRequest(sceneConfig, "req_test_1", true);
	expect(createJson.find("\"action\":\"create_scene\"") != std::string::npos, "create_scene action serialized");
	expect(createJson.find("\"dimension\":\"3d\"") != std::string::npos, "3D dimension serialized");
	expect(createJson.find("\"type\":\"Scene3D\"") != std::string::npos, "Scene3D type serialized");
	expect(createJson.find("\"mass\":\"Infinity\"") != std::string::npos, "Static bodies serialize mass as Infinity");
	expect(createJson.find("\"type\":\"BoxCollider\"") != std::string::npos, "BoxCollider serialized");
	expect(createJson.find("\"type\":\"SphereCollider\"") != std::string::npos, "SphereCollider serialized");

	{
		const std::string sampleBroadcast =
			R"({"event":"scene_updated","scene_id":"cinder_test_scene","scene":{"type":"Scene3D","cell_size":null,"effective_cell_size":2.5,"rigid_bodies":{"CubeAlpha":{"type":"RigidBody3d","mass":2.0,"static":false,"bounciness":0.86,"drag":0.015,"position":{"x":1.25,"y":2.5,"z":-0.75},"rotation":{"x":0.1,"y":0.2,"z":0.3},"velocity":{"x":0.5,"y":-1.0,"z":0.25},"collider":{"type":"BoxCollider","width":1.2,"height":1.2,"depth":1.2}},"Floor":{"type":"RigidBody3d","mass":"Infinity","static":true,"position":{"x":0.0,"y":-0.3,"z":0.0},"rotation":{"x":0.0,"y":0.0,"z":0.0}}}}})";
		CinderNetwork::IsotopeMessage parsed{};
		std::string parseErr;
		expect(CinderNetwork::IsotopeProtocol::parseMessage(sampleBroadcast, parsed, &parseErr),
			"Parse sample scene_updated broadcast", parseErr);
		expect(parsed.kind == CinderNetwork::IsotopeMessageKind::EventSceneUpdated, "Broadcast event kind recognized");
		expect(parsed.hasScene && parsed.scene.bodies.size() == 2, "Parsed 2 rigidbodies from broadcast");
		expect(std::isinf(parsed.scene.bodies["Floor"].mass), "Parsed Infinity mass for static Floor");
		expect(std::fabs(parsed.scene.bodies["CubeAlpha"].position.x - 1.25) < 1e-9, "Parsed CubeAlpha position.x");
		expect(std::fabs(parsed.scene.bodies["CubeAlpha"].rotation.z - 0.3) < 1e-9, "Parsed CubeAlpha rotation.z");
	}

	// 3. Live End-to-End Test against a running Isotope 3D server
	expect(CinderNetwork::IsotopeClient::initializeNetwork(), "Initialize network subsystem");

	CinderNetwork::IsotopeClient primaryClient;
	CinderNetwork::IsotopeClientConfig primaryCfg{};
	primaryCfg.url = wsUrl;
	primaryCfg.sceneConfig = sceneConfig;
	primaryCfg.createSceneOnConnect = true;
	primaryCfg.autoStep = true;
	primaryCfg.deleteSceneOnDisconnect = true;

	expect(primaryClient.connect(primaryCfg), "Primary IsotopeClient started async connect", wsUrl);

	const bool primaryReady = waitUntil([&]() {
		const auto s = primaryClient.getStats();
		return s.connectionState == CinderNetwork::ConnectionState::Connected && s.sceneReady && s.tickCount >= 20;
	}, 6000);
	const auto statsAfterRun = primaryClient.getStats();
	expect(primaryReady, "Primary client created 3D scene and received >= 20 live physics ticks",
		"ticks=" + std::to_string(statsAfterRun.tickCount) +
		", rttMs=" + std::to_string(statsAfterRun.lastRttMs) +
		", err=" + statsAfterRun.lastError);

	// 4. Attach a second PASSIVE observer client (subscribe-only, autoStep=false)
	CinderNetwork::IsotopeClient passiveObserver;
	CinderNetwork::IsotopeClientConfig observerCfg{};
	observerCfg.url = wsUrl;
	observerCfg.sceneConfig.sceneId = sceneConfig.sceneId;
	observerCfg.createSceneOnConnect = false;
	observerCfg.autoStep = false;

	expect(passiveObserver.connect(observerCfg), "Passive observer client started async connect");

	const bool observerGotBroadcasts = waitUntil([&]() {
		const auto s = passiveObserver.getStats();
		return s.connectionState == CinderNetwork::ConnectionState::Connected &&
			s.subscribed &&
			s.broadcastCount >= 10;
	}, 5000);
	const auto observerStats = passiveObserver.getStats();
	expect(observerGotBroadcasts, "Passive observer received live async scene_updated broadcasts",
		"broadcasts=" + std::to_string(observerStats.broadcastCount));

	// 5. Inspect live physics snapshot from both clients
	CinderPhysics::SceneSnapshot liveSnap{};
	expect(primaryClient.consumeLatestSnapshot(liveSnap), "Primary client delivered fresh snapshot");
	expect(liveSnap.sceneType == "Scene3D", "Live Isotope snapshot is Scene3D", liveSnap.sceneType);
	expect(liveSnap.bodies.size() == 12, "Live snapshot contains all 12 rigidbodies",
		"count=" + std::to_string(liveSnap.bodies.size()));

	if (liveSnap.bodies.count("CubeAlpha") && liveSnap.bodies.count("Floor") && liveSnap.bodies.count("SphereOne"))
	{
		const auto& cube = liveSnap.bodies.at("CubeAlpha");
		const auto& floor = liveSnap.bodies.at("Floor");
		const auto& sphere = liveSnap.bodies.at("SphereOne");

		expect(cube.position.isFinite() && cube.rotation.isFinite(), "CubeAlpha transform is finite");
		expect(std::fabs(cube.position.x - (-2.2)) > 0.05 || std::fabs(cube.position.y - 3.8) > 0.05,
			"CubeAlpha moved under live 3D Isotope physics",
			"pos=(" + std::to_string(cube.position.x) + "," + std::to_string(cube.position.y) + "," + std::to_string(cube.position.z) + ")");
		expect(std::fabs(cube.rotation.y - 0.35) > 0.05, "CubeAlpha rotated under angular_velocity",
			"rotY=" + std::to_string(cube.rotation.y));
		expect(std::fabs(floor.position.y - (-0.3)) < 1e-6, "Static Floor remained stationary");
		expect(cube.position.y >= 0.0 && sphere.position.y >= 0.0,
			"Dynamic bodies stayed above Floor (y >= 0)",
			"cubeY=" + std::to_string(cube.position.y) + ", sphereY=" + std::to_string(sphere.position.y));
		expect(std::fabs(cube.position.x) <= 6.1 && std::fabs(cube.position.z) <= 6.1,
			"Dynamic body stayed inside containment walls");
	}
	else
	{
		expect(false, "Expected CubeAlpha, Floor, SphereOne in live snapshot");
	}

	CinderPhysics::SceneSnapshot observerSnap{};
	expect(passiveObserver.consumeLatestSnapshot(observerSnap), "Passive observer delivered broadcast snapshot");
	expect(observerSnap.bodies.size() == 12, "Passive observer snapshot has all 12 rigidbodies");

	// 6. Test Reset / Recreate Scene while paused
	primaryClient.setPaused(true);
	std::this_thread::sleep_for(std::chrono::milliseconds(60));
	expect(primaryClient.recreateScene(), "Reset/recreate scene request sent");

	const bool resetDone = waitUntil([&]() {
		CinderPhysics::SceneSnapshot snap{};
		if (primaryClient.getLatestSnapshot(snap) && snap.bodies.count("CubeAlpha"))
		{
			const auto& p = snap.bodies.at("CubeAlpha").position;
			return std::fabs(p.x - (-2.2)) < 1e-4 && std::fabs(p.y - 3.8) < 1e-4 && std::fabs(p.z - (-0.5)) < 1e-4;
		}
		return false;
	}, 3000);
	expect(resetDone, "Scene reset restored CubeAlpha to initial coordinates (-2.2, 3.8, -0.5)");

	// 7. Clean disconnect & shutdown
	passiveObserver.disconnect();
	primaryClient.disconnect();
	expect(primaryClient.getStats().connectionState == CinderNetwork::ConnectionState::Disconnected,
		"Primary client cleanly disconnected");
	expect(passiveObserver.getStats().connectionState == CinderNetwork::ConnectionState::Disconnected,
		"Passive observer cleanly disconnected");

	CinderNetwork::IsotopeClient::shutdownNetwork();

	if (gFailures == 0)
	{
		std::cout << "\nALL TESTS PASSED!\n";
		return 0;
	}
	std::cerr << "\n" << gFailures << " TEST(S) FAILED!\n";
	return 1;
}
