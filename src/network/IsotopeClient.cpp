#include "network/IsotopeClient.h"
#include "network/IsotopeProtocol.h"
#include "physics/PhysicsUtil.h"

#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <limits>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace CinderNetwork
{
	namespace
	{
		using SteadyClock = std::chrono::steady_clock;
		constexpr auto kInFlightTimeout = std::chrono::milliseconds(2000);
		constexpr size_t kMaxCompletedSnapshotBuffers = 3;
		constexpr double kIdleGapThresholdSeconds = 0.25;
	}

	const char* connectionStateToString(ConnectionState state)
	{
		switch (state)
		{
		case ConnectionState::Disconnected: return "Disconnected";
		case ConnectionState::Connecting:   return "Connecting";
		case ConnectionState::Connected:    return "Connected";
		case ConnectionState::Error:        return "Error";
		default:                            return "Unknown";
		}
	}

	struct IsotopeClient::Impl
	{
		ix::WebSocket webSocket;

		mutable std::mutex stateMutex;
		std::condition_variable stepCv;
		std::thread stepThread;

		IsotopeClientConfig config{};
		ConnectionState connectionState = ConnectionState::Disconnected;
		std::string activeSceneId;
		std::string lastError;

		bool running = false;
		bool stopRequested = false;
		bool sceneReady = false;
		bool subscribed = false;
		bool autoStep = true;
		bool paused = false;

		bool stepInFlight = false;
		std::string inFlightUpdateReqId;
		SteadyClock::time_point inFlightSentAt{};

		uint64_t requestCounter = 0;
		uint64_t tickCount = 0;
		uint64_t broadcastCount = 0;
		double lastRttMs = -1.0;
		std::unordered_map<std::string, SteadyClock::time_point> pendingRequestTimes;

		mutable std::mutex snapshotMutex;
		CinderPhysics::SceneSnapshot latestSnapshot{};
		std::deque<CinderPhysics::SnapshotBuffer> snapshotQueue;
		uint64_t snapshotVersion = 0;
		uint64_t lastConsumedVersion = 0;
		uint64_t lastInterpolatedSequence = 0;
		SteadyClock::time_point lastSnapshotChangeTime{};
		uint8_t recentFramesPerSnapshot = 1;

		std::string nextRequestIdLocked()
		{
			++requestCounter;
			const std::string reqId = "cinder_" + std::to_string(requestCounter);
			pendingRequestTimes[reqId] = SteadyClock::now();
			if (pendingRequestTimes.size() > 256)
			{
				pendingRequestTimes.clear();
				pendingRequestTimes[reqId] = SteadyClock::now();
			}
			return reqId;
		}

		void resetSnapshotsLocked()
		{
			latestSnapshot = CinderPhysics::SceneSnapshot{};
			snapshotQueue.clear();
			snapshotVersion = 0;
			lastConsumedVersion = 0;
			lastInterpolatedSequence = 0;
			lastSnapshotChangeTime = {};
			recentFramesPerSnapshot = 1;
		}

		void publishSnapshotLocked(CinderPhysics::SceneSnapshot&& snapshot, bool resetQueue = false)
		{
			const auto now = SteadyClock::now();

			if (resetQueue)
			{
				snapshotQueue.clear();
				lastInterpolatedSequence = 0;
				lastSnapshotChangeTime = now;
				recentFramesPerSnapshot = 1;
			}
			else if (snapshotVersion > 0 &&
				!snapshotQueue.empty() &&
				CinderPhysics::PhysicsUtil::areSnapshotsEqual(latestSnapshot, snapshot))
			{
				return;
			}

			++snapshotVersion;
			snapshot.sequence = snapshotVersion;
			latestSnapshot = snapshot;

			if (snapshotQueue.empty())
			{
				CinderPhysics::SnapshotBuffer firstBuffer{};
				firstBuffer.snapshotA = std::move(snapshot);
				firstBuffer.hasSnapshotA = true;
				firstBuffer.framesSinceLastChange = 0;
				snapshotQueue.push_back(std::move(firstBuffer));
				lastSnapshotChangeTime = now;
				return;
			}

			CinderPhysics::SnapshotBuffer& currentBuffer = snapshotQueue.back();
			if (lastSnapshotChangeTime != SteadyClock::time_point{})
			{
				const double elapsedSeconds =
					std::chrono::duration<double>(now - lastSnapshotChangeTime).count();
				if (elapsedSeconds > kIdleGapThresholdSeconds)
				{
					currentBuffer.framesSinceLastChange =
						(std::max)(static_cast<uint8_t>(1), recentFramesPerSnapshot);
				}
				else if (currentBuffer.framesSinceLastChange > 0)
				{
					const int blended =
						(static_cast<int>(recentFramesPerSnapshot) +
						 static_cast<int>(currentBuffer.framesSinceLastChange) + 1) / 2;
					recentFramesPerSnapshot =
						static_cast<uint8_t>(std::clamp(blended, 1, 16));
				}
			}

			currentBuffer.snapshotB = snapshot;
			currentBuffer.hasSnapshotB = true;

			CinderPhysics::SnapshotBuffer nextBuffer{};
			nextBuffer.snapshotA = std::move(snapshot);
			nextBuffer.hasSnapshotA = true;
			nextBuffer.framesSinceLastChange = 0;
			snapshotQueue.push_back(std::move(nextBuffer));

			lastSnapshotChangeTime = now;

			while (snapshotQueue.size() > kMaxCompletedSnapshotBuffers + 1)
			{
				snapshotQueue.pop_front();
			}
		}

		void publishSnapshot(CinderPhysics::SceneSnapshot&& snapshot, bool resetQueue = false)
		{
			std::lock_guard<std::mutex> lock(snapshotMutex);
			publishSnapshotLocked(std::move(snapshot), resetQueue);
		}

		void handleOpen()
		{
			std::string initialPayload;

			{
				std::lock_guard<std::mutex> lock(stateMutex);
				connectionState = ConnectionState::Connected;
				lastError.clear();
				sceneReady = false;
				subscribed = false;
				stepInFlight = false;
				inFlightUpdateReqId.clear();
				activeSceneId = config.sceneConfig.sceneId;

				if (config.createSceneOnConnect)
				{
					const std::string reqId = nextRequestIdLocked();
					initialPayload = IsotopeProtocol::buildCreateSceneRequest(config.sceneConfig, reqId, true);
				}
				else if (!activeSceneId.empty())
				{
					const std::string subReqId = nextRequestIdLocked();
					initialPayload = IsotopeProtocol::buildSubscribeRequest(activeSceneId, subReqId);
				}
			}

			if (!initialPayload.empty())
			{
				webSocket.sendText(initialPayload);
			}
			stepCv.notify_all();
		}

		void handleMessage(const std::string& rawJson)
		{
			IsotopeMessage msg{};
			std::string parseError;
			if (!IsotopeProtocol::parseMessage(rawJson, msg, &parseError))
			{
				std::lock_guard<std::mutex> lock(stateMutex);
				lastError = parseError;
				return;
			}

			bool shouldNotifyStepLoop = false;
			std::string followUpPayload;

			{
				std::lock_guard<std::mutex> lock(stateMutex);

				if (!msg.requestId.empty())
				{
					const auto it = pendingRequestTimes.find(msg.requestId);
					if (it != pendingRequestTimes.end())
					{
						const auto elapsed = std::chrono::duration<double, std::milli>(SteadyClock::now() - it->second);
						lastRttMs = elapsed.count();
						pendingRequestTimes.erase(it);
					}

					if (stepInFlight && msg.requestId == inFlightUpdateReqId)
					{
						stepInFlight = false;
						inFlightUpdateReqId.clear();
						shouldNotifyStepLoop = true;
					}
				}

				switch (msg.kind)
				{
				case IsotopeMessageKind::ResponseOk:
					lastError.clear();
					if (msg.action == "create_scene")
					{
						if (!msg.sceneId.empty())
						{
							activeSceneId = msg.sceneId;
						}
						subscribed = true;
						sceneReady = true;
						tickCount = 0;
						shouldNotifyStepLoop = true;
					}
					else if (msg.action == "subscribe")
					{
						if (!msg.sceneId.empty())
						{
							activeSceneId = msg.sceneId;
						}
						subscribed = true;
						if (!sceneReady && !activeSceneId.empty())
						{
							const std::string getReqId = nextRequestIdLocked();
							followUpPayload = IsotopeProtocol::buildGetSceneRequest(activeSceneId, getReqId);
						}
						shouldNotifyStepLoop = true;
					}
					else if (msg.action == "get_scene")
					{
						if (!msg.sceneId.empty())
						{
							activeSceneId = msg.sceneId;
						}
						sceneReady = true;
						shouldNotifyStepLoop = true;
					}
					else if (msg.action == "update" || msg.action == "update_scene" || msg.action == "step")
					{
						++tickCount;
						sceneReady = true;
						shouldNotifyStepLoop = true;
					}
					break;

				case IsotopeMessageKind::ResponseError:
					lastError = msg.errorMessage.empty() ? "Unknown Isotope error" : msg.errorMessage;
					if (msg.action == "update" || msg.action == "update_scene" || msg.action == "step")
					{
						stepInFlight = false;
						inFlightUpdateReqId.clear();
						shouldNotifyStepLoop = true;
					}
					break;

				case IsotopeMessageKind::EventSceneUpdated:
					if (activeSceneId.empty() || msg.sceneId == activeSceneId)
					{
						if (activeSceneId.empty())
						{
							activeSceneId = msg.sceneId;
						}
						++broadcastCount;
						sceneReady = true;
						shouldNotifyStepLoop = true;
					}
					break;

				case IsotopeMessageKind::EventRigidBodyCreated:
				case IsotopeMessageKind::EventRigidBodyRemoved:
					if (activeSceneId.empty() || msg.sceneId == activeSceneId)
					{
						++broadcastCount;
					}
					break;

				case IsotopeMessageKind::Unknown:
				default:
					break;
				}
			}

			if (msg.hasScene &&
				(msg.kind == IsotopeMessageKind::ResponseOk || msg.kind == IsotopeMessageKind::EventSceneUpdated))
			{
				const bool resetQueue =
					(msg.kind == IsotopeMessageKind::ResponseOk && msg.action == "create_scene");
				publishSnapshot(std::move(msg.scene), resetQueue);
			}
			else if (msg.kind == IsotopeMessageKind::EventRigidBodyCreated && msg.hasRigidBody)
			{
				std::lock_guard<std::mutex> lock(snapshotMutex);
				const std::string key = msg.rigidBodyId.empty() ? msg.rigidBody.id : msg.rigidBodyId;
				if (!key.empty())
				{
					CinderPhysics::SceneSnapshot updated = latestSnapshot;
					updated.bodies[key] = std::move(msg.rigidBody);
					publishSnapshotLocked(std::move(updated));
				}
			}
			else if (msg.kind == IsotopeMessageKind::EventRigidBodyRemoved && !msg.rigidBodyId.empty())
			{
				std::lock_guard<std::mutex> lock(snapshotMutex);
				if (latestSnapshot.bodies.find(msg.rigidBodyId) != latestSnapshot.bodies.end())
				{
					CinderPhysics::SceneSnapshot updated = latestSnapshot;
					updated.bodies.erase(msg.rigidBodyId);
					publishSnapshotLocked(std::move(updated));
				}
			}

			if (!followUpPayload.empty())
			{
				webSocket.sendText(followUpPayload);
			}

			if (shouldNotifyStepLoop)
			{
				stepCv.notify_one();
			}
		}

		void handleClose(const ix::WebSocketCloseInfo& closeInfo)
		{
			{
				std::lock_guard<std::mutex> lock(stateMutex);
				sceneReady = false;
				subscribed = false;
				stepInFlight = false;
				inFlightUpdateReqId.clear();
				pendingRequestTimes.clear();

				if (stopRequested)
				{
					connectionState = ConnectionState::Disconnected;
				}
				else
				{
					connectionState = ConnectionState::Connecting;
					if (!closeInfo.reason.empty())
					{
						lastError = "Closed: " + closeInfo.reason;
					}
				}
			}
			stepCv.notify_all();
		}

		void handleError(const ix::WebSocketErrorInfo& errorInfo)
		{
			{
				std::lock_guard<std::mutex> lock(stateMutex);
				sceneReady = false;
				subscribed = false;
				stepInFlight = false;
				inFlightUpdateReqId.clear();
				pendingRequestTimes.clear();

				if (!stopRequested)
				{
					connectionState = ConnectionState::Error;
					lastError = errorInfo.reason.empty() ? "WebSocket connection error" : errorInfo.reason;
				}
			}
			stepCv.notify_all();
		}

		void runStepLoop()
		{
			auto nextTickTime = SteadyClock::now();
			auto lastActivityTime = SteadyClock::now();

			while (true)
			{
				std::string payloadToSend;
				bool isUpdatePayload = false;

				{
					std::unique_lock<std::mutex> lock(stateMutex);

					const bool canStep =
						connectionState == ConnectionState::Connected &&
						sceneReady &&
						autoStep &&
						!paused &&
						!activeSceneId.empty();

					const bool canKeepAlive =
						connectionState == ConnectionState::Connected &&
						config.keepAliveIntervalSeconds > 0;

					if (!canStep)
					{
						if (stopRequested)
						{
							break;
						}
						if (canKeepAlive)
						{
							const auto keepAliveDue = lastActivityTime + std::chrono::seconds(config.keepAliveIntervalSeconds);
							if (SteadyClock::now() < keepAliveDue)
							{
								stepCv.wait_until(lock, keepAliveDue);
								continue;
							}
							const std::string pingReqId = nextRequestIdLocked();
							payloadToSend = IsotopeProtocol::buildPingRequest(pingReqId);
							lastActivityTime = SteadyClock::now();
						}
						else
						{
							stepCv.wait(lock, [this]() {
								return stopRequested ||
									(connectionState == ConnectionState::Connected &&
									 ((sceneReady && autoStep && !paused && !activeSceneId.empty()) ||
									  config.keepAliveIntervalSeconds > 0));
							});
							continue;
						}
					}
					else
					{
						if (stopRequested)
						{
							break;
						}

						const double clampedDt = std::clamp(config.sceneConfig.timeStep, 0.001, 1.0);
						const auto interval = std::chrono::duration_cast<SteadyClock::duration>(
							std::chrono::duration<double>(clampedDt));

						const auto now = SteadyClock::now();
						if (stepInFlight)
						{
							if (now - inFlightSentAt < kInFlightTimeout)
							{
								stepCv.wait_until(lock, inFlightSentAt + kInFlightTimeout);
								continue;
							}
							// Timeout guard: clear stale in-flight state and recover
							stepInFlight = false;
							inFlightUpdateReqId.clear();
						}

						if (now < nextTickTime)
						{
							stepCv.wait_until(lock, nextTickTime);
							continue;
						}

						nextTickTime = std::max(now, nextTickTime + interval);
						if (now - nextTickTime > interval * 4)
						{
							nextTickTime = now + interval;
						}

						const std::string reqId = nextRequestIdLocked();
						inFlightUpdateReqId = reqId;
						inFlightSentAt = now;
						stepInFlight = true;
						lastActivityTime = now;
						payloadToSend = IsotopeProtocol::buildUpdateRequest(activeSceneId, clampedDt, reqId);
						isUpdatePayload = true;
					}
				}

				if (!payloadToSend.empty())
				{
					const auto sendInfo = webSocket.sendText(payloadToSend);
					if (!sendInfo.success && isUpdatePayload)
					{
						std::lock_guard<std::mutex> lock(stateMutex);
						stepInFlight = false;
						inFlightUpdateReqId.clear();
					}
				}
			}
		}
	};

	IsotopeClient::IsotopeClient()
		: impl(std::make_unique<Impl>())
	{
	}

	IsotopeClient::~IsotopeClient()
	{
		disconnect();
	}

	bool IsotopeClient::initializeNetwork()
	{
		return ix::initNetSystem();
	}

	void IsotopeClient::shutdownNetwork()
	{
		ix::uninitNetSystem();
	}

	bool IsotopeClient::connect(const IsotopeClientConfig& config)
	{
		disconnect();

		if (config.url.empty())
		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			impl->connectionState = ConnectionState::Error;
			impl->lastError = "Isotope WebSocket URL is empty.";
			return false;
		}

		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			impl->config = config;
			impl->activeSceneId = config.sceneConfig.sceneId;
			impl->connectionState = ConnectionState::Connecting;
			impl->lastError.clear();
			impl->running = true;
			impl->stopRequested = false;
			impl->sceneReady = false;
			impl->subscribed = false;
			impl->autoStep = config.autoStep;
			impl->paused = false;
			impl->stepInFlight = false;
			impl->inFlightUpdateReqId.clear();
			impl->tickCount = 0;
			impl->broadcastCount = 0;
			impl->lastRttMs = -1.0;
			impl->pendingRequestTimes.clear();
		}

		{
			std::lock_guard<std::mutex> lock(impl->snapshotMutex);
			impl->resetSnapshotsLocked();
		}

		impl->webSocket.setUrl(config.url);
		impl->webSocket.disablePerMessageDeflate();
		// Disable raw RFC 6455 Ping frames on connect because Agoo can drop
		// frames coalesced with an immediate heartbeat; we use Isotope's JSON
		// {"action":"ping"} keepalive when idle instead.
		impl->webSocket.setPingInterval(-1);
		impl->webSocket.enableAutomaticReconnection();
		impl->webSocket.setMinWaitBetweenReconnectionRetries(500);
		impl->webSocket.setMaxWaitBetweenReconnectionRetries(5000);

		Impl* rawImpl = impl.get();
		impl->webSocket.setOnMessageCallback([rawImpl](const ix::WebSocketMessagePtr& msg) {
			if (!msg)
			{
				return;
			}
			switch (msg->type)
			{
			case ix::WebSocketMessageType::Open:
				rawImpl->handleOpen();
				break;
			case ix::WebSocketMessageType::Message:
				rawImpl->handleMessage(msg->str);
				break;
			case ix::WebSocketMessageType::Close:
				rawImpl->handleClose(msg->closeInfo);
				break;
			case ix::WebSocketMessageType::Error:
				rawImpl->handleError(msg->errorInfo);
				break;
			case ix::WebSocketMessageType::Ping:
			case ix::WebSocketMessageType::Pong:
			case ix::WebSocketMessageType::Fragment:
			default:
				break;
			}
		});

		impl->stepThread = std::thread([rawImpl]() {
			rawImpl->runStepLoop();
		});

		impl->webSocket.start();
		return true;
	}

	void IsotopeClient::disconnect()
	{
		if (!impl)
		{
			return;
		}

		std::string deletePayload;
		bool wasRunning = false;

		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			wasRunning = impl->running;
			impl->stopRequested = true;

			if (wasRunning &&
				impl->config.deleteSceneOnDisconnect &&
				impl->connectionState == ConnectionState::Connected &&
				impl->sceneReady &&
				!impl->activeSceneId.empty())
			{
				deletePayload = IsotopeProtocol::buildDeleteSceneRequest(impl->activeSceneId);
			}
		}

		impl->stepCv.notify_all();

		if (impl->stepThread.joinable())
		{
			impl->stepThread.join();
		}

		if (wasRunning)
		{
			if (!deletePayload.empty())
			{
				impl->webSocket.sendText(deletePayload);
			}
			impl->webSocket.stop();
			impl->webSocket.setOnMessageCallback(nullptr);
		}

		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			impl->running = false;
			impl->stopRequested = false;
			impl->connectionState = ConnectionState::Disconnected;
			impl->sceneReady = false;
			impl->subscribed = false;
			impl->stepInFlight = false;
			impl->inFlightUpdateReqId.clear();
			impl->pendingRequestTimes.clear();
		}
	}

	bool IsotopeClient::recreateScene()
	{
		std::string payload;
		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			if (impl->connectionState != ConnectionState::Connected)
			{
				return false;
			}
			impl->sceneReady = false;
			impl->stepInFlight = false;
			impl->inFlightUpdateReqId.clear();
			impl->tickCount = 0;
			const std::string reqId = impl->nextRequestIdLocked();
			payload = IsotopeProtocol::buildCreateSceneRequest(impl->config.sceneConfig, reqId, true);
		}

		{
			std::lock_guard<std::mutex> lock(impl->snapshotMutex);
			impl->snapshotQueue.clear();
			impl->lastInterpolatedSequence = 0;
			impl->lastSnapshotChangeTime = {};
			impl->recentFramesPerSnapshot = 1;
		}

		const auto sendInfo = impl->webSocket.sendText(payload);
		return sendInfo.success;
	}

	void IsotopeClient::setCellSize(std::optional<double> cellSize)
	{
		std::lock_guard<std::mutex> lock(impl->stateMutex);
		impl->config.sceneConfig.cellSize = cellSize;
	}

	void IsotopeClient::setAutoStep(bool enabled)
	{
		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			impl->autoStep = enabled;
		}
		impl->stepCv.notify_all();
	}

	bool IsotopeClient::isAutoStepEnabled() const
	{
		std::lock_guard<std::mutex> lock(impl->stateMutex);
		return impl->autoStep;
	}

	void IsotopeClient::setPaused(bool paused)
	{
		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			impl->paused = paused;
		}
		impl->stepCv.notify_all();
	}

	bool IsotopeClient::isPaused() const
	{
		std::lock_guard<std::mutex> lock(impl->stateMutex);
		return impl->paused;
	}

	bool IsotopeClient::consumeLatestSnapshot(CinderPhysics::SceneSnapshot& outSnapshot)
	{
		std::lock_guard<std::mutex> lock(impl->snapshotMutex);
		if (impl->snapshotVersion == impl->lastConsumedVersion)
		{
			return false;
		}
		outSnapshot = impl->latestSnapshot;
		impl->lastConsumedVersion = impl->snapshotVersion;
		return true;
	}

	bool IsotopeClient::getLatestSnapshot(CinderPhysics::SceneSnapshot& outSnapshot) const
	{
		std::lock_guard<std::mutex> lock(impl->snapshotMutex);
		if (impl->snapshotVersion == 0)
		{
			return false;
		}
		outSnapshot = impl->latestSnapshot;
		return true;
	}

	bool IsotopeClient::consumeInterpolatedSnapshot(CinderPhysics::SceneSnapshot& outSnapshot)
	{
		std::lock_guard<std::mutex> lock(impl->snapshotMutex);
		if (impl->snapshotQueue.empty())
		{
			return false;
		}

		CinderPhysics::SnapshotBuffer& openBuffer = impl->snapshotQueue.back();
		if (!openBuffer.hasSnapshotB &&
			openBuffer.framesSinceLastChange < (std::numeric_limits<uint8_t>::max)())
		{
			++openBuffer.framesSinceLastChange;
		}

		while (impl->snapshotQueue.size() >= 3 &&
			impl->snapshotQueue.front().isComplete() &&
			impl->snapshotQueue.front().framesSinceLastChange == 0 &&
			impl->snapshotQueue[1].isComplete())
		{
			impl->snapshotQueue.pop_front();
		}

		CinderPhysics::SnapshotBuffer& front = impl->snapshotQueue.front();
		if (!front.isComplete())
		{
			if (front.hasSnapshotA && impl->lastInterpolatedSequence != front.snapshotA.sequence)
			{
				outSnapshot = front.snapshotA;
				impl->lastInterpolatedSequence = front.snapshotA.sequence;
				return true;
			}
			return false;
		}

		const uint8_t frameCount =
			(std::max)(static_cast<uint8_t>(1), front.framesSinceLastChange);
		if (front.currentFrame < frameCount)
		{
			++front.currentFrame;
		}

		outSnapshot = CinderPhysics::PhysicsUtil::getSnapshotInterpolated(front, front.currentFrame);

		if (front.currentFrame >= frameCount)
		{
			impl->lastInterpolatedSequence = front.snapshotB.sequence;
			impl->snapshotQueue.pop_front();
		}
		else
		{
			impl->lastInterpolatedSequence = 0;
		}

		return true;
	}

	IsotopeClientStats IsotopeClient::getStats() const
	{
		IsotopeClientStats stats{};
		{
			std::lock_guard<std::mutex> lock(impl->stateMutex);
			stats.connectionState = impl->connectionState;
			stats.url = impl->config.url;
			stats.sceneId = impl->activeSceneId;
			stats.sceneReady = impl->sceneReady;
			stats.subscribed = impl->subscribed;
			stats.autoStep = impl->autoStep;
			stats.paused = impl->paused;
			stats.tickCount = impl->tickCount;
			stats.broadcastCount = impl->broadcastCount;
			stats.lastRttMs = impl->lastRttMs;
			stats.lastError = impl->lastError;
		}
		{
			std::lock_guard<std::mutex> lock(impl->snapshotMutex);
			stats.snapshotVersion = impl->snapshotVersion;
			stats.queuedSnapshotBuffers = impl->snapshotQueue.size();
		}
		return stats;
	}
}
