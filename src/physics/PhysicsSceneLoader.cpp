#include "physics/PhysicsSceneLoader.h"

#include <document.h>
#include <istreamwrapper.h>

#include <cmath>
#include <fstream>
#include <limits>

namespace CinderPhysics
{
	namespace
	{
		void setError(std::string* outError, const std::string& message)
		{
			if (outError)
			{
				*outError = message;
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

		bool parseNumberValue(const rapidjson::Value& val, double& outNum, bool* outIsInfinite = nullptr)
		{
			if (outIsInfinite)
			{
				*outIsInfinite = false;
			}

			if (val.IsNumber())
			{
				outNum = val.GetDouble();
				return true;
			}

			if (val.IsString())
			{
				const std::string s = val.GetString();
				if (s == "Infinity")
				{
					outNum = std::numeric_limits<double>::infinity();
					if (outIsInfinite)
					{
						*outIsInfinite = true;
					}
					return true;
				}
				if (s == "-Infinity")
				{
					outNum = -std::numeric_limits<double>::infinity();
					if (outIsInfinite)
					{
						*outIsInfinite = true;
					}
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

		bool parseVec3(const rapidjson::Value& val, Vec3& outVec)
		{
			if (val.IsArray())
			{
				const auto arr = val.GetArray();
				if (arr.Size() != 3)
				{
					return false;
				}
				double x = 0.0, y = 0.0, z = 0.0;
				if (!parseNumberValue(arr[0], x) || !parseNumberValue(arr[1], y) || !parseNumberValue(arr[2], z))
				{
					return false;
				}
				outVec = Vec3{ x, y, z };
				return true;
			}

			if (val.IsObject())
			{
				const auto* xVal = findMember(val, "x");
				const auto* yVal = findMember(val, "y");
				const auto* zVal = findMember(val, "z");
				if (!xVal || !yVal || !zVal)
				{
					return false;
				}
				double x = 0.0, y = 0.0, z = 0.0;
				if (!parseNumberValue(*xVal, x) || !parseNumberValue(*yVal, y) || !parseNumberValue(*zVal, z))
				{
					return false;
				}
				outVec = Vec3{ x, y, z };
				return true;
			}

			return false;
		}

		bool parseCollider(const rapidjson::Value& val, ColliderConfig& outCollider)
		{
			if (!val.IsObject())
			{
				return false;
			}

			const auto* typeVal = findMember(val, "type");
			if (!typeVal || !typeVal->IsString())
			{
				return false;
			}

			const std::string typeStr = typeVal->GetString();
			if (typeStr == "BoxCollider")
			{
				const auto* wVal = findMember(val, "width");
				const auto* hVal = findMember(val, "height");
				const auto* dVal = findMember(val, "depth");
				double w = 1.0, h = 1.0, d = 1.0;
				if (!wVal || !hVal || !dVal ||
					!parseNumberValue(*wVal, w) || !parseNumberValue(*hVal, h) || !parseNumberValue(*dVal, d))
				{
					return false;
				}
				outCollider = ColliderConfig{};
				outCollider.type = ColliderType::Box;
				outCollider.width = w;
				outCollider.height = h;
				outCollider.depth = d;
				return true;
			}

			if (typeStr == "SphereCollider")
			{
				const auto* rVal = findMember(val, "radius");
				double r = 0.5;
				if (!rVal || !parseNumberValue(*rVal, r))
				{
					return false;
				}
				outCollider = ColliderConfig{};
				outCollider.type = ColliderType::Sphere;
				outCollider.radius = r;
				return true;
			}

			return false;
		}

		bool parseRigidBodyEntry(
			const rapidjson::Value& rbObj,
			const std::string& defaultId,
			const Vec3& defaultPosition,
			const Vec3& defaultRotation,
			const Vec3& sceneGravity,
			bool syncToVisual,
			RigidBodyConfig& outBody,
			std::string* outError)
		{
			if (!rbObj.IsObject())
			{
				setError(outError, "RigidBody entry must be a JSON object.");
				return false;
			}

			RigidBodyConfig body{};
			body.id = defaultId;
			body.position = defaultPosition;
			body.rotation = defaultRotation;
			body.syncToVisual = syncToVisual;

			if (const auto* idVal = findMember(rbObj, "id"); idVal && idVal->IsString())
			{
				body.id = idVal->GetString();
			}

			if (body.id.empty())
			{
				setError(outError, "RigidBody entry is missing an id/name.");
				return false;
			}

			if (const auto* staticVal = findMember(rbObj, "static"); staticVal && staticVal->IsBool())
			{
				body.isStatic = staticVal->GetBool();
			}

			if (const auto* massVal = findMember(rbObj, "mass"))
			{
				bool isInf = false;
				double mass = 1.0;
				if (!parseNumberValue(*massVal, mass, &isInf))
				{
					setError(outError, "Invalid mass on rigidbody '" + body.id + "'.");
					return false;
				}
				body.mass = mass;
				body.isInfiniteMass = isInf || !std::isfinite(mass);
			}
			else if (body.isStatic)
			{
				body.isInfiniteMass = true;
				body.mass = std::numeric_limits<double>::infinity();
			}

			if (const auto* bounceVal = findMember(rbObj, "bounciness"))
			{
				parseNumberValue(*bounceVal, body.bounciness);
			}

			if (const auto* dragVal = findMember(rbObj, "drag"))
			{
				parseNumberValue(*dragVal, body.drag);
			}

			if (const auto* posVal = findMember(rbObj, "position"))
			{
				parseVec3(*posVal, body.position);
			}

			if (const auto* rotVal = findMember(rbObj, "rotation"))
			{
				parseVec3(*rotVal, body.rotation);
			}

			if (const auto* velVal = findMember(rbObj, "velocity"))
			{
				parseVec3(*velVal, body.velocity);
			}

			if (const auto* angVelVal = findMember(rbObj, "angular_velocity"))
			{
				parseVec3(*angVelVal, body.angularVelocity);
			}

			if (const auto* angAccVal = findMember(rbObj, "angular_acceleration"))
			{
				parseVec3(*angAccVal, body.angularAcceleration);
			}

			bool hasExplicitAccel = false;
			if (const auto* accVal = findMember(rbObj, "acceleration"))
			{
				hasExplicitAccel = parseVec3(*accVal, body.acceleration);
			}

			body.useGravity = !body.isStatic;
			if (const auto* useGravVal = findMember(rbObj, "use_gravity"); useGravVal && useGravVal->IsBool())
			{
				body.useGravity = useGravVal->GetBool();
			}

			if (!body.isStatic && body.useGravity && !hasExplicitAccel)
			{
				body.acceleration = sceneGravity;
			}
			else if (!body.isStatic && body.useGravity && hasExplicitAccel)
			{
				body.acceleration.x += sceneGravity.x;
				body.acceleration.y += sceneGravity.y;
				body.acceleration.z += sceneGravity.z;
			}

			if (const auto* colVal = findMember(rbObj, "collider"))
			{
				if (!colVal->IsNull() && !parseCollider(*colVal, body.collider))
				{
					setError(outError, "Invalid collider on rigidbody '" + body.id + "'.");
					return false;
				}
			}

			outBody = std::move(body);
			return true;
		}

		bool parseDocument(const rapidjson::Document& doc, PhysicsSceneConfig& outConfig, std::string* outError)
		{
			if (!doc.IsObject())
			{
				setError(outError, "Scene JSON root must be an object.");
				return false;
			}

			PhysicsSceneConfig config{};

			if (const auto* physicsVal = findMember(doc, "physics"); physicsVal && physicsVal->IsObject())
			{
				if (const auto* idVal = findMember(*physicsVal, "scene_id"); idVal && idVal->IsString())
				{
					config.sceneId = idVal->GetString();
				}

				if (const auto* dimVal = findMember(*physicsVal, "dimension"); dimVal && dimVal->IsString())
				{
					config.dimension = dimVal->GetString();
				}

				if (const auto* dtVal = findMember(*physicsVal, "time_step"))
				{
					double dt = config.timeStep;
					if (parseNumberValue(*dtVal, dt) && std::isfinite(dt) && dt > 0.0)
					{
						config.timeStep = dt;
					}
				}

				if (const auto* cellVal = findMember(*physicsVal, "cell_size"); cellVal && !cellVal->IsNull())
				{
					double cell = 0.0;
					if (parseNumberValue(*cellVal, cell) && std::isfinite(cell) && cell > 0.0)
					{
						config.cellSize = cell;
					}
				}

				if (const auto* gravVal = findMember(*physicsVal, "gravity"))
				{
					parseVec3(*gravVal, config.gravity);
				}

				if (const auto* boundariesVal = findMember(*physicsVal, "boundaries"); boundariesVal && boundariesVal->IsArray())
				{
					for (rapidjson::SizeType i = 0; i < boundariesVal->Size(); ++i)
					{
						RigidBodyConfig boundary{};
						const std::string fallbackId = "Boundary_" + std::to_string(i + 1);
						if (!parseRigidBodyEntry(
							(*boundariesVal)[i],
							fallbackId,
							Vec3{},
							Vec3{},
							config.gravity,
							false,
							boundary,
							outError))
						{
							return false;
						}
						boundary.isStatic = true;
						boundary.isInfiniteMass = true;
						boundary.mass = std::numeric_limits<double>::infinity();
						boundary.useGravity = false;
						boundary.acceleration = Vec3{};
						config.bodies.push_back(std::move(boundary));
					}
				}
			}

			if (const auto* objectsVal = findMember(doc, "objects"); objectsVal && objectsVal->IsArray())
			{
				for (rapidjson::SizeType i = 0; i < objectsVal->Size(); ++i)
				{
					const auto& object = (*objectsVal)[i];
					if (!object.IsObject())
					{
						continue;
					}

					const auto* rbVal = findMember(object, "rigidbody");
					if (!rbVal)
					{
						rbVal = findMember(object, "rigid_body");
					}
					if (!rbVal || rbVal->IsNull())
					{
						continue;
					}

					std::string objName = "Object_" + std::to_string(i + 1);
					if (const auto* nameVal = findMember(object, "name"); nameVal && nameVal->IsString())
					{
						objName = nameVal->GetString();
					}

					Vec3 objPos{};
					if (const auto* posVal = findMember(object, "position"))
					{
						parseVec3(*posVal, objPos);
					}
					else if (const auto* originVal = findMember(object, "origin"))
					{
						parseVec3(*originVal, objPos);
					}

					Vec3 objRot{};
					if (const auto* rotVal = findMember(object, "rotation"))
					{
						parseVec3(*rotVal, objRot);
					}

					RigidBodyConfig body{};
					if (!parseRigidBodyEntry(
						*rbVal,
						objName,
						objPos,
						objRot,
						config.gravity,
						true,
						body,
						outError))
					{
						return false;
					}
					config.bodies.push_back(std::move(body));
				}
			}

			outConfig = std::move(config);
			return true;
		}
	}

	bool PhysicsSceneLoader::loadFromFile(
		const std::string& filePath,
		PhysicsSceneConfig& outConfig,
		std::string* outError)
	{
		std::ifstream ifs(filePath);
		if (!ifs.is_open())
		{
			setError(outError, "Failed to open scene file: " + filePath);
			return false;
		}

		rapidjson::IStreamWrapper isw(ifs);
		rapidjson::Document doc;
		doc.ParseStream(isw);
		if (doc.HasParseError())
		{
			setError(outError, "Failed to parse JSON scene file: " + filePath);
			return false;
		}

		return parseDocument(doc, outConfig, outError);
	}

	bool PhysicsSceneLoader::loadFromJsonString(
		const std::string& jsonText,
		PhysicsSceneConfig& outConfig,
		std::string* outError)
	{
		rapidjson::Document doc;
		doc.Parse(jsonText.c_str(), jsonText.size());
		if (doc.HasParseError())
		{
			setError(outError, "Failed to parse scene JSON string.");
			return false;
		}

		return parseDocument(doc, outConfig, outError);
	}
}
