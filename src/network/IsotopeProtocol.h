#pragma once

#include "physics/PhysicsTypes.h"

#include <optional>
#include <string>

namespace CinderNetwork
{
	enum class IsotopeMessageKind
	{
		Unknown,
		ResponseOk,
		ResponseError,
		EventSceneUpdated,
		EventRigidBodyCreated,
		EventRigidBodyRemoved
	};

	struct IsotopeMessage
	{
		IsotopeMessageKind kind = IsotopeMessageKind::Unknown;
		std::string action;
		std::string eventName;
		std::string requestId;
		std::string sceneId;
		std::string errorMessage;

		bool hasScene = false;
		CinderPhysics::SceneSnapshot scene{};

		bool hasRigidBody = false;
		std::string rigidBodyId;
		CinderPhysics::RigidBodyState rigidBody{};
	};

	class IsotopeProtocol
	{
	public:
		static std::string buildCreateSceneRequest(
			const CinderPhysics::PhysicsSceneConfig& config,
			const std::string& requestId = {},
			bool subscribe = true);

		static std::string buildSubscribeRequest(
			const std::string& sceneId,
			const std::string& requestId = {});

		static std::string buildUnsubscribeRequest(
			const std::string& sceneId,
			const std::string& requestId = {});

		static std::string buildGetSceneRequest(
			const std::string& sceneId,
			const std::string& requestId = {});

		static std::string buildUpdateRequest(
			const std::string& sceneId,
			double timeStep,
			const std::string& requestId = {});

		static std::string buildDeleteSceneRequest(
			const std::string& sceneId,
			const std::string& requestId = {});

		static std::string buildPingRequest(
			const std::string& requestId = {});

		static bool parseMessage(
			const std::string& rawJson,
			IsotopeMessage& outMessage,
			std::string* outError = nullptr);
	};
}
