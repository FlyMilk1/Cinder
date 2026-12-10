#pragma once

#include "physics/PhysicsTypes.h"

#include <cstdint>
#include <memory>
#include <string>

namespace CinderNetwork
{
	enum class ConnectionState
	{
		Disconnected,
		Connecting,
		Connected,
		Error
	};

	const char* connectionStateToString(ConnectionState state);

	struct IsotopeClientConfig
	{
		std::string url = "wss://isotope.jyonchev.me/ws";
		CinderPhysics::PhysicsSceneConfig sceneConfig{};
		bool createSceneOnConnect = true;
		bool autoStep = true;
		bool deleteSceneOnDisconnect = false;
		int keepAliveIntervalSeconds = 25;
	};

	struct IsotopeClientStats
	{
		ConnectionState connectionState = ConnectionState::Disconnected;
		std::string url;
		std::string sceneId;
		bool sceneReady = false;
		bool subscribed = false;
		bool autoStep = true;
		bool paused = false;
		uint64_t tickCount = 0;
		uint64_t broadcastCount = 0;
		uint64_t snapshotVersion = 0;
		size_t queuedSnapshotBuffers = 0;
		double lastRttMs = -1.0;
		std::string lastError;
	};

	class IsotopeClient
	{
	public:
		IsotopeClient();
		~IsotopeClient();

		IsotopeClient(const IsotopeClient&) = delete;
		IsotopeClient& operator=(const IsotopeClient&) = delete;

		static bool initializeNetwork();
		static void shutdownNetwork();

		bool connect(const IsotopeClientConfig& config);
		void disconnect();
		bool recreateScene();
		// Sets the spatial grid cell size used by subsequent scene (re)creation. nullopt = server default.
		void setCellSize(std::optional<double> cellSize);

		void setAutoStep(bool enabled);
		bool isAutoStepEnabled() const;

		void setPaused(bool paused);
		bool isPaused() const;

		bool consumeLatestSnapshot(CinderPhysics::SceneSnapshot& outSnapshot);
		bool getLatestSnapshot(CinderPhysics::SceneSnapshot& outSnapshot) const;
		bool consumeInterpolatedSnapshot(CinderPhysics::SceneSnapshot& outSnapshot);
		IsotopeClientStats getStats() const;

	private:
		struct Impl;
		std::unique_ptr<Impl> impl;
	};
}
