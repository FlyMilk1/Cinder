#include "network/IsotopeProtocol.h"

#include <document.h>
#include <stringbuffer.h>
#include <writer.h>

#include <cmath>
#include <limits>

namespace CinderNetwork
{
	namespace
	{
		using JsonWriter = rapidjson::Writer<rapidjson::StringBuffer>;

		void writeNumberOrSpecial(JsonWriter& writer, double value, bool forceInfinity = false)
		{
			if (forceInfinity || std::isinf(value))
			{
				if (value < 0.0 && !forceInfinity)
				{
					writer.String("-Infinity");
				}
				else
				{
					writer.String("Infinity");
				}
				return;
			}
			if (std::isnan(value))
			{
				writer.String("NaN");
				return;
			}
			writer.Double(value);
		}

		void writeVec3(JsonWriter& writer, const CinderPhysics::Vec3& v)
		{
			writer.StartObject();
			writer.Key("x");
			writeNumberOrSpecial(writer, v.x);
			writer.Key("y");
			writeNumberOrSpecial(writer, v.y);
			writer.Key("z");
			writeNumberOrSpecial(writer, v.z);
			writer.EndObject();
		}

		void writeCollider(JsonWriter& writer, const CinderPhysics::ColliderConfig& collider)
		{
			switch (collider.type)
			{
			case CinderPhysics::ColliderType::Box:
				writer.StartObject();
				writer.Key("type");
				writer.String("BoxCollider");
				writer.Key("width");
				writeNumberOrSpecial(writer, collider.width);
				writer.Key("height");
				writeNumberOrSpecial(writer, collider.height);
				writer.Key("depth");
				writeNumberOrSpecial(writer, collider.depth);
				writer.EndObject();
				break;
			case CinderPhysics::ColliderType::Sphere:
				writer.StartObject();
				writer.Key("type");
				writer.String("SphereCollider");
				writer.Key("radius");
				writeNumberOrSpecial(writer, collider.radius);
				writer.EndObject();
				break;
			case CinderPhysics::ColliderType::None:
			default:
				writer.Null();
				break;
			}
		}

		void writeRigidBody3d(JsonWriter& writer, const CinderPhysics::RigidBodyConfig& body)
		{
			writer.StartObject();
			writer.Key("type");
			writer.String("RigidBody3d");

			writer.Key("mass");
			writeNumberOrSpecial(writer, body.mass, body.isInfiniteMass);

			writer.Key("static");
			writer.Bool(body.isStatic);

			writer.Key("bounciness");
			writeNumberOrSpecial(writer, body.bounciness);

			writer.Key("drag");
			writeNumberOrSpecial(writer, body.drag);

			writer.Key("position");
			writeVec3(writer, body.position);

			writer.Key("rotation");
			writeVec3(writer, body.rotation);

			writer.Key("velocity");
			writeVec3(writer, body.velocity);

			writer.Key("acceleration");
			writeVec3(writer, body.acceleration);

			writer.Key("angular_velocity");
			writeVec3(writer, body.angularVelocity);

			writer.Key("angular_acceleration");
			writeVec3(writer, body.angularAcceleration);

			if (body.collider.type != CinderPhysics::ColliderType::None)
			{
				writer.Key("collider");
				writeCollider(writer, body.collider);
			}

			writer.EndObject();
		}

		void writeOptionalRequestId(JsonWriter& writer, const std::string& requestId)
		{
			if (!requestId.empty())
			{
				writer.Key("request_id");
				writer.String(requestId.c_str(), static_cast<rapidjson::SizeType>(requestId.size()));
			}
		}

		const rapidjson::Value* findMember(const rapidjson::Value& obj, const char* key)
		{
			if (!obj.IsObject())
			{
				return nullptr;
			}
			const auto it = obj.FindMember(key);
			if (it == obj.MemberEnd())
			{
				return nullptr;
			}
			return &it->value;
		}

		std::string valueToIdString(const rapidjson::Value& val)
		{
			if (val.IsString())
			{
				return std::string(val.GetString(), val.GetStringLength());
			}
			if (val.IsInt64())
			{
				return std::to_string(val.GetInt64());
			}
			if (val.IsUint64())
			{
				return std::to_string(val.GetUint64());
			}
			return {};
		}

		bool parseNumberValue(const rapidjson::Value& val, double& outNum)
		{
			if (val.IsNumber())
			{
				outNum = val.GetDouble();
				return true;
			}
			if (val.IsString())
			{
				const std::string s(val.GetString(), val.GetStringLength());
				if (s == "Infinity")
				{
					outNum = std::numeric_limits<double>::infinity();
					return true;
				}
				if (s == "-Infinity")
				{
					outNum = -std::numeric_limits<double>::infinity();
					return true;
				}
				if (s == "NaN")
				{
					outNum = std::numeric_limits<double>::quiet_NaN();
					return true;
				}
			}
			return false;
		}

		bool parseVec3(const rapidjson::Value& val, CinderPhysics::Vec3& outVec)
		{
			if (val.IsObject())
			{
				const auto* xVal = findMember(val, "x");
				const auto* yVal = findMember(val, "y");
				const auto* zVal = findMember(val, "z");
				double x = 0.0, y = 0.0, z = 0.0;
				if (!xVal || !yVal || !parseNumberValue(*xVal, x) || !parseNumberValue(*yVal, y))
				{
					return false;
				}
				if (zVal)
				{
					parseNumberValue(*zVal, z);
				}
				outVec = CinderPhysics::Vec3{ x, y, z };
				return true;
			}
			if (val.IsArray() && val.Size() >= 2)
			{
				double x = 0.0, y = 0.0, z = 0.0;
				if (!parseNumberValue(val[0], x) || !parseNumberValue(val[1], y))
				{
					return false;
				}
				if (val.Size() >= 3)
				{
					parseNumberValue(val[2], z);
				}
				outVec = CinderPhysics::Vec3{ x, y, z };
				return true;
			}
			return false;
		}

		bool parseQuat(const rapidjson::Value& val, CinderPhysics::Quat& outQuat)
		{
			CinderPhysics::Quat q{};
			if (val.IsObject())
			{
				const auto* wVal = findMember(val, "w");
				const auto* xVal = findMember(val, "x");
				const auto* yVal = findMember(val, "y");
				const auto* zVal = findMember(val, "z");
				if (!wVal || !xVal || !yVal || !zVal ||
					!parseNumberValue(*wVal, q.w) ||
					!parseNumberValue(*xVal, q.x) ||
					!parseNumberValue(*yVal, q.y) ||
					!parseNumberValue(*zVal, q.z))
				{
					return false;
				}
			}
			else if (val.IsArray() && val.Size() == 4)
			{
				if (!parseNumberValue(val[0], q.w) ||
					!parseNumberValue(val[1], q.x) ||
					!parseNumberValue(val[2], q.y) ||
					!parseNumberValue(val[3], q.z))
				{
					return false;
				}
			}
			else
			{
				return false;
			}

			if (!q.isFinite())
			{
				return false;
			}

			const double lenSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
			if (lenSq <= 1e-12)
			{
				return false;
			}

			const double invLen = 1.0 / std::sqrt(lenSq);
			outQuat = CinderPhysics::Quat{ q.x * invLen, q.y * invLen, q.z * invLen, q.w * invLen };
			return true;
		}

		bool parseRigidBodyState(
			const rapidjson::Value& obj,
			const std::string& idHint,
			CinderPhysics::RigidBodyState& outState)
		{
			if (!obj.IsObject())
			{
				return false;
			}

			CinderPhysics::RigidBodyState state{};
			state.id = idHint;
			if (const auto* idVal = findMember(obj, "id"))
			{
				const std::string parsedId = valueToIdString(*idVal);
				if (!parsedId.empty())
				{
					state.id = parsedId;
				}
			}

			if (const auto* staticVal = findMember(obj, "static"); staticVal && staticVal->IsBool())
			{
				state.isStatic = staticVal->GetBool();
			}

			if (const auto* massVal = findMember(obj, "mass"))
			{
				parseNumberValue(*massVal, state.mass);
			}

			if (const auto* bounceVal = findMember(obj, "bounciness"))
			{
				parseNumberValue(*bounceVal, state.bounciness);
			}

			if (const auto* dragVal = findMember(obj, "drag"))
			{
				parseNumberValue(*dragVal, state.drag);
			}

			if (const auto* posVal = findMember(obj, "position"))
			{
				parseVec3(*posVal, state.position);
			}

			if (const auto* rotVal = findMember(obj, "rotation"))
			{
				if (rotVal->IsObject() || rotVal->IsArray())
				{
					parseVec3(*rotVal, state.rotation);
				}
				else
				{
					double rz = 0.0;
					if (parseNumberValue(*rotVal, rz))
					{
						state.rotation = CinderPhysics::Vec3{ 0.0, 0.0, rz };
					}
				}
			}

			if (const auto* oriVal = findMember(obj, "orientation"))
			{
				if (parseQuat(*oriVal, state.orientation))
				{
					state.hasOrientation = true;
				}
			}

			if (const auto* velVal = findMember(obj, "velocity"))
			{
				parseVec3(*velVal, state.velocity);
			}

			if (const auto* accVal = findMember(obj, "acceleration"))
			{
				parseVec3(*accVal, state.acceleration);
			}

			if (const auto* angVelVal = findMember(obj, "angular_velocity"))
			{
				if (angVelVal->IsObject() || angVelVal->IsArray())
				{
					parseVec3(*angVelVal, state.angularVelocity);
				}
				else
				{
					double wz = 0.0;
					if (parseNumberValue(*angVelVal, wz))
					{
						state.angularVelocity = CinderPhysics::Vec3{ 0.0, 0.0, wz };
					}
				}
			}

			if (const auto* colVal = findMember(obj, "collider"); colVal && colVal->IsObject())
			{
				if (const auto* typeVal = findMember(*colVal, "type"); typeVal && typeVal->IsString())
				{
					state.colliderType.assign(typeVal->GetString(), typeVal->GetStringLength());
				}
			}

			outState = std::move(state);
			return true;
		}

		bool parseSceneSnapshot(
			const rapidjson::Value& sceneObj,
			const std::string& sceneId,
			CinderPhysics::SceneSnapshot& outSnapshot)
		{
			if (!sceneObj.IsObject())
			{
				return false;
			}

			CinderPhysics::SceneSnapshot snapshot{};
			snapshot.sceneId = sceneId;

			if (const auto* typeVal = findMember(sceneObj, "type"); typeVal && typeVal->IsString())
			{
				snapshot.sceneType.assign(typeVal->GetString(), typeVal->GetStringLength());
			}

			if (const auto* cellVal = findMember(sceneObj, "cell_size"); cellVal && !cellVal->IsNull())
			{
				double cs = 0.0;
				if (parseNumberValue(*cellVal, cs) && std::isfinite(cs))
				{
					snapshot.cellSize = cs;
				}
			}

			if (const auto* effVal = findMember(sceneObj, "effective_cell_size"); effVal && !effVal->IsNull())
			{
				double ecs = 0.0;
				if (parseNumberValue(*effVal, ecs) && std::isfinite(ecs))
				{
					snapshot.effectiveCellSize = ecs;
				}
			}

			if (const auto* bodiesVal = findMember(sceneObj, "rigid_bodies"); bodiesVal && bodiesVal->IsObject())
			{
				for (auto it = bodiesVal->MemberBegin(); it != bodiesVal->MemberEnd(); ++it)
				{
					const std::string key(it->name.GetString(), it->name.GetStringLength());
					CinderPhysics::RigidBodyState bodyState{};
					if (parseRigidBodyState(it->value, key, bodyState))
					{
						snapshot.bodies.emplace(key, std::move(bodyState));
					}
				}
			}

			outSnapshot = std::move(snapshot);
			return true;
		}
	}

	std::string IsotopeProtocol::buildCreateSceneRequest(
		const CinderPhysics::PhysicsSceneConfig& config,
		const std::string& requestId,
		bool subscribe)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("create_scene");

		if (!config.sceneId.empty())
		{
			writer.Key("scene_id");
			writer.String(config.sceneId.c_str(), static_cast<rapidjson::SizeType>(config.sceneId.size()));
		}

		writer.Key("dimension");
		writer.String(config.dimension.c_str(), static_cast<rapidjson::SizeType>(config.dimension.size()));

		writer.Key("subscribe");
		writer.Bool(subscribe);

		if (config.cellSize.has_value() && std::isfinite(*config.cellSize) && *config.cellSize > 0.0)
		{
			writer.Key("cell_size");
			writer.Double(*config.cellSize);
		}

		writeOptionalRequestId(writer, requestId);

		writer.Key("scene");
		writer.StartObject();
		writer.Key("type");
		writer.String("Scene3D");

		writer.Key("rigid_bodies");
		writer.StartObject();
		for (const auto& body : config.bodies)
		{
			writer.Key(body.id.c_str(), static_cast<rapidjson::SizeType>(body.id.size()));
			writeRigidBody3d(writer, body);
		}
		writer.EndObject();

		writer.EndObject();
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	std::string IsotopeProtocol::buildSubscribeRequest(
		const std::string& sceneId,
		const std::string& requestId)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("subscribe");
		writer.Key("scene_id");
		writer.String(sceneId.c_str(), static_cast<rapidjson::SizeType>(sceneId.size()));
		writeOptionalRequestId(writer, requestId);
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	std::string IsotopeProtocol::buildUnsubscribeRequest(
		const std::string& sceneId,
		const std::string& requestId)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("unsubscribe");
		writer.Key("scene_id");
		writer.String(sceneId.c_str(), static_cast<rapidjson::SizeType>(sceneId.size()));
		writeOptionalRequestId(writer, requestId);
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	std::string IsotopeProtocol::buildGetSceneRequest(
		const std::string& sceneId,
		const std::string& requestId)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("get_scene");
		writer.Key("scene_id");
		writer.String(sceneId.c_str(), static_cast<rapidjson::SizeType>(sceneId.size()));
		writeOptionalRequestId(writer, requestId);
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	std::string IsotopeProtocol::buildUpdateRequest(
		const std::string& sceneId,
		double timeStep,
		const std::string& requestId)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("update");
		writer.Key("scene_id");
		writer.String(sceneId.c_str(), static_cast<rapidjson::SizeType>(sceneId.size()));
		writer.Key("time_step");
		writer.Double(timeStep);
		writeOptionalRequestId(writer, requestId);
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	std::string IsotopeProtocol::buildDeleteSceneRequest(
		const std::string& sceneId,
		const std::string& requestId)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("delete_scene");
		writer.Key("scene_id");
		writer.String(sceneId.c_str(), static_cast<rapidjson::SizeType>(sceneId.size()));
		writeOptionalRequestId(writer, requestId);
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	std::string IsotopeProtocol::buildPingRequest(const std::string& requestId)
	{
		rapidjson::StringBuffer sb;
		JsonWriter writer(sb);

		writer.StartObject();
		writer.Key("action");
		writer.String("ping");
		writeOptionalRequestId(writer, requestId);
		writer.EndObject();

		return std::string(sb.GetString(), sb.GetSize());
	}

	bool IsotopeProtocol::parseMessage(
		const std::string& rawJson,
		IsotopeMessage& outMessage,
		std::string* outError)
	{
		rapidjson::Document doc;
		doc.Parse(rawJson.c_str(), rawJson.size());
		if (doc.HasParseError() || !doc.IsObject())
		{
			if (outError)
			{
				*outError = "Invalid JSON message from Isotope server.";
			}
			return false;
		}

		IsotopeMessage msg{};

		if (const auto* reqVal = findMember(doc, "request_id"))
		{
			msg.requestId = valueToIdString(*reqVal);
		}

		if (const auto* sceneIdVal = findMember(doc, "scene_id"))
		{
			msg.sceneId = valueToIdString(*sceneIdVal);
		}

		if (const auto* actionVal = findMember(doc, "action"); actionVal && actionVal->IsString())
		{
			msg.action.assign(actionVal->GetString(), actionVal->GetStringLength());
		}

		if (const auto* eventVal = findMember(doc, "event"); eventVal && eventVal->IsString())
		{
			msg.eventName.assign(eventVal->GetString(), eventVal->GetStringLength());
			if (msg.eventName == "scene_updated")
			{
				msg.kind = IsotopeMessageKind::EventSceneUpdated;
			}
			else if (msg.eventName == "rigidbody_created")
			{
				msg.kind = IsotopeMessageKind::EventRigidBodyCreated;
			}
			else if (msg.eventName == "rigidbody_removed")
			{
				msg.kind = IsotopeMessageKind::EventRigidBodyRemoved;
			}
		}
		else if (const auto* statusVal = findMember(doc, "status"); statusVal && statusVal->IsString())
		{
			const std::string status(statusVal->GetString(), statusVal->GetStringLength());
			if (status == "ok")
			{
				msg.kind = IsotopeMessageKind::ResponseOk;
			}
			else if (status == "error")
			{
				msg.kind = IsotopeMessageKind::ResponseError;
				if (const auto* errVal = findMember(doc, "error"); errVal && errVal->IsString())
				{
					msg.errorMessage.assign(errVal->GetString(), errVal->GetStringLength());
				}
			}
		}

		if (const auto* sceneVal = findMember(doc, "scene"); sceneVal && sceneVal->IsObject())
		{
			msg.hasScene = parseSceneSnapshot(*sceneVal, msg.sceneId, msg.scene);
		}

		if (const auto* rbIdVal = findMember(doc, "rigidbody_id"))
		{
			msg.rigidBodyId = valueToIdString(*rbIdVal);
		}

		if (const auto* rbVal = findMember(doc, "rigid_body"); rbVal && rbVal->IsObject())
		{
			msg.hasRigidBody = parseRigidBodyState(*rbVal, msg.rigidBodyId, msg.rigidBody);
		}

		outMessage = std::move(msg);
		return true;
	}
}
