#pragma once

#include "physics/PhysicsTypes.h"

namespace CinderPhysics
{
	class PhysicsUtil
	{
	public:
		static SceneSnapshot getSnapshotInterpolated(
			const SceneSnapshot& snapshotA,
			const SceneSnapshot& snapshotB,
			uint8_t frame,
			uint8_t frameCount);

		static SceneSnapshot getSnapshotInterpolated(
			const SnapshotBuffer& buffer,
			uint8_t frame);

		static bool areSnapshotsEqual(
			const SceneSnapshot& snapshotA,
			const SceneSnapshot& snapshotB,
			double epsilon = 1e-6);

		static Vec3 quaternionToRollPitchYaw(const Quat& orientation);
	};
}
