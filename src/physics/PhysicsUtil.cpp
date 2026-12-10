#include "physics/PhysicsUtil.h"

#include <algorithm>
#include <cmath>

namespace CinderPhysics
{
	namespace
	{
		constexpr double kPi = 3.14159265358979323846;
		constexpr double kTwoPi = 2.0 * kPi;

		bool doublesNearlyEqual(double a, double b, double eps)
		{
			if (a == b)
			{
				return true;
			}
			if (std::isnan(a) && std::isnan(b))
			{
				return true;
			}
			if (!std::isfinite(a) || !std::isfinite(b))
			{
				return false;
			}
			return std::fabs(a - b) <= eps;
		}

		bool optionalDoublesNearlyEqual(
			const std::optional<double>& a,
			const std::optional<double>& b,
			double eps)
		{
			if (a.has_value() != b.has_value())
			{
				return false;
			}
			if (!a.has_value())
			{
				return true;
			}
			return doublesNearlyEqual(*a, *b, eps);
		}

		bool vec3NearlyEqual(const Vec3& a, const Vec3& b, double eps)
		{
			return doublesNearlyEqual(a.x, b.x, eps) &&
				doublesNearlyEqual(a.y, b.y, eps) &&
				doublesNearlyEqual(a.z, b.z, eps);
		}

		double lerpDouble(double a, double b, double t)
		{
			if (a == b)
			{
				return a;
			}
			if (!std::isfinite(a) || !std::isfinite(b))
			{
				return b;
			}
			return a + (b - a) * t;
		}

		Vec3 lerpVec3(const Vec3& a, const Vec3& b, double t)
		{
			return Vec3{
				lerpDouble(a.x, b.x, t),
				lerpDouble(a.y, b.y, t),
				lerpDouble(a.z, b.z, t)
			};
		}

		Quat quatConjugate(const Quat& q)
		{
			return Quat{ -q.x, -q.y, -q.z, q.w };
		}

		Quat quatMultiply(const Quat& a, const Quat& b)
		{
			return Quat{
				a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
				a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
				a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
				a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
			};
		}

		Quat quatNormalize(const Quat& q)
		{
			const double lenSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
			if (lenSq <= 0.0)
			{
				return Quat{};
			}
			const double invLen = 1.0 / std::sqrt(lenSq);
			return Quat{ q.x * invLen, q.y * invLen, q.z * invLen, q.w * invLen };
		}

		bool quatNearlyEqual(const Quat& a, const Quat& b, double eps)
		{
			if (!a.isFinite() || !b.isFinite())
			{
				return doublesNearlyEqual(a.x, b.x, eps) &&
					doublesNearlyEqual(a.y, b.y, eps) &&
					doublesNearlyEqual(a.z, b.z, eps) &&
					doublesNearlyEqual(a.w, b.w, eps);
			}
			const Quat na = quatNormalize(a);
			Quat nb = quatNormalize(b);
			const double dot = na.x * nb.x + na.y * nb.y + na.z * nb.z + na.w * nb.w;
			if (dot < 0.0)
			{
				nb.x = -nb.x;
				nb.y = -nb.y;
				nb.z = -nb.z;
				nb.w = -nb.w;
			}
			return doublesNearlyEqual(na.x, nb.x, eps) &&
				doublesNearlyEqual(na.y, nb.y, eps) &&
				doublesNearlyEqual(na.z, nb.z, eps) &&
				doublesNearlyEqual(na.w, nb.w, eps);
		}

		// Matches DirectX::XMMatrixRotationRollPitchYaw(pitch=x, yaw=y, roll=z)
		Quat quaternionFromRollPitchYaw(const Vec3& rot)
		{
			const double hp = rot.x * 0.5;
			const double hy = rot.y * 0.5;
			const double hr = rot.z * 0.5;

			const Quat qy{ 0.0, std::sin(hy), 0.0, std::cos(hy) };
			const Quat qx{ std::sin(hp), 0.0, 0.0, std::cos(hp) };
			const Quat qz{ 0.0, 0.0, std::sin(hr), std::cos(hr) };

			return quatNormalize(quatMultiply(quatMultiply(qy, qx), qz));
		}

		Vec3 rollPitchYawFromQuaternion(const Quat& qIn)
		{
			const Quat q = quatNormalize(qIn);
			const double m21 = 2.0 * (q.y * q.z - q.w * q.x);
			const double sinPitch = std::clamp(-m21, -1.0, 1.0);
			const double pitch = std::asin(sinPitch);

			double yaw = 0.0;
			double roll = 0.0;
			if (std::fabs(sinPitch) < 0.999999)
			{
				const double m20 = 2.0 * (q.x * q.z + q.w * q.y);
				const double m22 = 1.0 - 2.0 * (q.x * q.x + q.y * q.y);
				yaw = std::atan2(m20, m22);

				const double m01 = 2.0 * (q.x * q.y + q.w * q.z);
				const double m11 = 1.0 - 2.0 * (q.x * q.x + q.z * q.z);
				roll = std::atan2(m01, m11);
			}
			else
			{
				const double m02 = 2.0 * (q.x * q.z - q.w * q.y);
				const double m00 = 1.0 - 2.0 * (q.y * q.y + q.z * q.z);
				yaw = std::atan2(-m02, m00);
				roll = 0.0;
			}

			return Vec3{ pitch, yaw, roll };
		}

		// Converts Euler angle rates (dpitch/dt, dyaw/dt, droll/dt) for DirectX RollPitchYaw
		// (R = R_z(roll) * R_x(pitch) * R_y(yaw)) into a 3D world-space angular velocity vector.
		Vec3 eulerRatesToWorldAngularVelocity(const Vec3& rot, const Vec3& eulerRates)
		{
			const double cp = std::cos(rot.x);
			const double sp = std::sin(rot.x);
			const double cy = std::cos(rot.y);
			const double sy = std::sin(rot.y);

			return Vec3{
				eulerRates.x * cy + eulerRates.z * (cp * sy),
				eulerRates.y - eulerRates.z * sp,
				-eulerRates.x * sy + eulerRates.z * (cp * cy)
			};
		}

		Quat slerpQuat(const Quat& qA, const Quat& qBIn, const Vec3& worldAngularVelocity, double t)
		{
			Quat qB = qBIn;
			double dot = qA.x * qB.x + qA.y * qB.y + qA.z * qB.z + qA.w * qB.w;

			// Always start in the shortest-arc hemisphere (angle in [0, pi], dot >= 0).
			if (dot < 0.0)
			{
				dot = -dot;
				qB.x = -qB.x;
				qB.y = -qB.y;
				qB.z = -qB.z;
				qB.w = -qB.w;
			}

			const double omegaLenSq =
				worldAngularVelocity.x * worldAngularVelocity.x +
				worldAngularVelocity.y * worldAngularVelocity.y +
				worldAngularVelocity.z * worldAngularVelocity.z;

			// Only allow angular velocity to flip to the >180-degree long arc when the two
			// orientations are already >120 degrees apart (dot < 0.5) AND spin speed is very high
			// (>= 15 rad/s). Never flip small per-tick angles into ~360-degree spins.
			if (dot < 0.5 && omegaLenSq >= 225.0)
			{
				const Quat qRel = quatMultiply(qB, quatConjugate(qA));
				const double align =
					qRel.x * worldAngularVelocity.x +
					qRel.y * worldAngularVelocity.y +
					qRel.z * worldAngularVelocity.z;
				if (align < -1e-8)
				{
					dot = -dot;
					qB.x = -qB.x;
					qB.y = -qB.y;
					qB.z = -qB.z;
					qB.w = -qB.w;
				}
			}

			if (dot > 0.9995)
			{
				return quatNormalize(Quat{
					qA.x + (qB.x - qA.x) * t,
					qA.y + (qB.y - qA.y) * t,
					qA.z + (qB.z - qA.z) * t,
					qA.w + (qB.w - qA.w) * t
				});
			}

			if (dot < -0.9995)
			{
				const double omegaLen = std::sqrt(omegaLenSq);
				const double ax = omegaLen > 1e-8 ? worldAngularVelocity.x / omegaLen : 0.0;
				const double ay = omegaLen > 1e-8 ? worldAngularVelocity.y / omegaLen : 1.0;
				const double az = omegaLen > 1e-8 ? worldAngularVelocity.z / omegaLen : 0.0;
				const double halfAngle = kPi * t;
				const double s = std::sin(halfAngle);
				const Quat qDelta{ ax * s, ay * s, az * s, std::cos(halfAngle) };
				return quatNormalize(quatMultiply(qDelta, qA));
			}

			const double theta0 = std::acos(std::clamp(dot, -1.0, 1.0));
			const double sinTheta0 = std::sin(theta0);
			const double theta = theta0 * t;
			const double sinTheta = std::sin(theta);

			const double s0 = std::cos(theta) - dot * sinTheta / sinTheta0;
			const double s1 = sinTheta / sinTheta0;

			return quatNormalize(Quat{
				s0 * qA.x + s1 * qB.x,
				s0 * qA.y + s1 * qB.y,
				s0 * qA.z + s1 * qB.z,
				s0 * qA.w + s1 * qB.w
			});
		}

		Vec3 slerpRotation(const Vec3& a, const Vec3& b, const Vec3& angularVelocity, double t)
		{
			if (!a.isFinite() || !b.isFinite())
			{
				return b;
			}
			const Quat qA = quaternionFromRollPitchYaw(a);
			const Quat qB = quaternionFromRollPitchYaw(b);
			const Vec3 worldOmega = angularVelocity.isFinite()
				? eulerRatesToWorldAngularVelocity(a, angularVelocity)
				: Vec3{};
			return rollPitchYawFromQuaternion(slerpQuat(qA, qB, worldOmega, t));
		}
	}

	SceneSnapshot PhysicsUtil::getSnapshotInterpolated(
		const SceneSnapshot& snapshotA,
		const SceneSnapshot& snapshotB,
		uint8_t frame,
		uint8_t frameCount)
	{
		if (frameCount == 0 || frame >= frameCount)
		{
			return snapshotB;
		}
		if (frame == 0)
		{
			return snapshotA;
		}

		const double t = static_cast<double>(frame) / static_cast<double>(frameCount);

		SceneSnapshot result{};
		result.sceneId = snapshotB.sceneId;
		result.sceneType = snapshotB.sceneType;
		result.cellSize = snapshotB.cellSize;
		result.effectiveCellSize = snapshotB.effectiveCellSize;
		result.sequence = snapshotB.sequence;
		result.bodies.reserve(snapshotB.bodies.size());

		for (const auto& [id, bodyB] : snapshotB.bodies)
		{
			const auto itA = snapshotA.bodies.find(id);
			if (itA == snapshotA.bodies.end())
			{
				result.bodies.emplace(id, bodyB);
				continue;
			}

			const RigidBodyState& bodyA = itA->second;
			RigidBodyState interpolated = bodyB;
			interpolated.position = lerpVec3(bodyA.position, bodyB.position, t);
			const Vec3 avgAngularVelocity{
				(bodyA.angularVelocity.x + bodyB.angularVelocity.x) * 0.5,
				(bodyA.angularVelocity.y + bodyB.angularVelocity.y) * 0.5,
				(bodyA.angularVelocity.z + bodyB.angularVelocity.z) * 0.5
			};
			if (bodyA.hasOrientation && bodyB.hasOrientation &&
				bodyA.orientation.isFinite() && bodyB.orientation.isFinite())
			{
				const Quat qA = quatNormalize(bodyA.orientation);
				const Quat qB = quatNormalize(bodyB.orientation);
				const Vec3 omega = avgAngularVelocity.isFinite() ? avgAngularVelocity : Vec3{};
				const Quat qInterp = slerpQuat(qA, qB, omega, t);
				interpolated.orientation = qInterp;
				interpolated.hasOrientation = true;
				interpolated.rotation = rollPitchYawFromQuaternion(qInterp);
			}
			else
			{
				interpolated.rotation = slerpRotation(bodyA.rotation, bodyB.rotation, avgAngularVelocity, t);
			}
			interpolated.velocity = lerpVec3(bodyA.velocity, bodyB.velocity, t);
			interpolated.acceleration = lerpVec3(bodyA.acceleration, bodyB.acceleration, t);
			interpolated.angularVelocity = lerpVec3(bodyA.angularVelocity, bodyB.angularVelocity, t);
			result.bodies.emplace(id, std::move(interpolated));
		}

		return result;
	}

	SceneSnapshot PhysicsUtil::getSnapshotInterpolated(
		const SnapshotBuffer& buffer,
		uint8_t frame)
	{
		if (!buffer.hasSnapshotB)
		{
			return buffer.snapshotA;
		}
		return getSnapshotInterpolated(
			buffer.snapshotA,
			buffer.snapshotB,
			frame,
			buffer.framesSinceLastChange);
	}

	bool PhysicsUtil::areSnapshotsEqual(
		const SceneSnapshot& snapshotA,
		const SceneSnapshot& snapshotB,
		double epsilon)
	{
		if (snapshotA.sceneId != snapshotB.sceneId ||
			snapshotA.sceneType != snapshotB.sceneType ||
			!optionalDoublesNearlyEqual(snapshotA.cellSize, snapshotB.cellSize, epsilon) ||
			!optionalDoublesNearlyEqual(snapshotA.effectiveCellSize, snapshotB.effectiveCellSize, epsilon) ||
			snapshotA.bodies.size() != snapshotB.bodies.size())
		{
			return false;
		}

		for (const auto& [id, bodyA] : snapshotA.bodies)
		{
			const auto itB = snapshotB.bodies.find(id);
			if (itB == snapshotB.bodies.end())
			{
				return false;
			}

			const RigidBodyState& bodyB = itB->second;
			const bool rotEqual = (bodyA.hasOrientation && bodyB.hasOrientation)
				? quatNearlyEqual(bodyA.orientation, bodyB.orientation, epsilon)
				: vec3NearlyEqual(bodyA.rotation, bodyB.rotation, epsilon);

			if (bodyA.isStatic != bodyB.isStatic ||
				bodyA.colliderType != bodyB.colliderType ||
				bodyA.hasOrientation != bodyB.hasOrientation ||
				!doublesNearlyEqual(bodyA.mass, bodyB.mass, epsilon) ||
				!doublesNearlyEqual(bodyA.bounciness, bodyB.bounciness, epsilon) ||
				!doublesNearlyEqual(bodyA.drag, bodyB.drag, epsilon) ||
				!vec3NearlyEqual(bodyA.position, bodyB.position, epsilon) ||
				!rotEqual ||
				!vec3NearlyEqual(bodyA.velocity, bodyB.velocity, epsilon) ||
				!vec3NearlyEqual(bodyA.acceleration, bodyB.acceleration, epsilon) ||
				!vec3NearlyEqual(bodyA.angularVelocity, bodyB.angularVelocity, epsilon))
			{
				return false;
			}
		}

		return true;
	}

	Vec3 PhysicsUtil::quaternionToRollPitchYaw(const Quat& orientation)
	{
		if (!orientation.isFinite())
		{
			return Vec3{};
		}
		return rollPitchYawFromQuaternion(orientation);
	}
}
