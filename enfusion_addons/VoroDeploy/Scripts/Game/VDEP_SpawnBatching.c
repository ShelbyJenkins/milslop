// Small, deterministic contracts shared by queue admission, zone formation,
// exact-pad formation, and world-free tests. The service owns mutable queue and
// transaction state; these helpers deliberately do not.

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_SpawnBatchPolicy
{
	[Attribute("1", UIWidgets.CheckBox, "Batch compatible named-team respawn requests. Teamless requests always bypass batching.", category: "VoroDeploy/Respawn Batching")]
	bool m_bEnabled;

	[Attribute("4", UIWidgets.EditBox, "Maximum number of compatible requests in one batch.", "1 32 1", category: "VoroDeploy/Respawn Batching")]
	int m_iMaximumBatchSize;

	[Attribute("1.5", UIWidgets.EditBox, "Requested minimum horizontal distance between batch members. Actor-cylinder safety may increase it.", "0.1 50 0.1", category: "VoroDeploy/Respawn Batching")]
	float m_fMinimumMemberDistance;

	[Attribute("8", UIWidgets.EditBox, "Maximum horizontal distance between any two members of one batch.", "0.1 100 0.1", category: "VoroDeploy/Respawn Batching")]
	float m_fMaximumMemberDistance;

	[Attribute("0", UIWidgets.EditBox, "Delay from submission until a request becomes batch-eligible, in milliseconds. A scenario may instead run its respawn delay before enqueueing.", "0 120000 100", category: "VoroDeploy/Respawn Batching")]
	int m_iRespawnDelayMs;

	[Attribute("3000", UIWidgets.EditBox, "Maximum time the first eligible request waits for compatible peers, in milliseconds.", "0 30000 100", category: "VoroDeploy/Respawn Batching")]
	int m_iMaximumEligibleQueueTimeMs;

	bool IsValid()
	{
		return m_iMaximumBatchSize >= 1
			&& m_fMinimumMemberDistance > 0
			&& m_fMaximumMemberDistance + 0.001
				>= m_fMinimumMemberDistance
			&& m_iRespawnDelayMs >= 0
			&& m_iMaximumEligibleQueueTimeMs >= 0;
	}

	VDEP_SpawnBatchPolicy CreateCopy()
	{
		VDEP_SpawnBatchPolicy copy = new VDEP_SpawnBatchPolicy();
		copy.m_bEnabled = m_bEnabled;
		copy.m_iMaximumBatchSize = m_iMaximumBatchSize;
		copy.m_fMinimumMemberDistance = m_fMinimumMemberDistance;
		copy.m_fMaximumMemberDistance = m_fMaximumMemberDistance;
		copy.m_iRespawnDelayMs = m_iRespawnDelayMs;
		copy.m_iMaximumEligibleQueueTimeMs =
			m_iMaximumEligibleQueueTimeMs;
		return copy;
	}

	static VDEP_SpawnBatchPolicy Default()
	{
		VDEP_SpawnBatchPolicy policy = new VDEP_SpawnBatchPolicy();
		policy.m_bEnabled = true;
		policy.m_iMaximumBatchSize = 4;
		policy.m_fMinimumMemberDistance = 1.5;
		policy.m_fMaximumMemberDistance = 8;
		policy.m_iRespawnDelayMs = 0;
		policy.m_iMaximumEligibleQueueTimeMs = 3000;
		return policy;
	}

	static VDEP_SpawnBatchPolicy Disabled()
	{
		VDEP_SpawnBatchPolicy policy = Default();
		policy.m_bEnabled = false;
		policy.m_iMaximumBatchSize = 1;
		return policy;
	}
}

class VDEP_SpawnBatchMath
{
	static bool AreZoneSettingsValid(int maximumSize, float neighborDistance)
	{
		// Keep pre-1.25 m authoring values loadable. The infantry sliders now
		// start at 1.25; runtime actor-profile floors still raise legacy values.
		return maximumSize >= 1 && maximumSize <= 32
			&& neighborDistance >= 0.5 && neighborDistance <= 3;
	}

	static float GetRingRadius(int memberCount, float neighborDistance)
	{
		if (memberCount <= 1)
			return 0;
		return neighborDistance / (2 * Math.Sin(Math.PI / memberCount));
	}

	static float GetMaximumPairDistance(int memberCount, float radius)
	{
		if (memberCount <= 1)
			return 0;
		if (memberCount % 2 != 0)
			return 2 * radius * Math.Cos(Math.PI / (memberCount * 2));
		return 2 * radius;
	}

	// Batch compatibility requires identical actor profiles. Share this floor
	// between ring placement and the search for a complete ring's centre.
	static float GetProfileMinimumSpacing(
		float requestedDistance,
		VDEP_SpawnActorProfile profile)
	{
		if (!profile)
			return requestedDistance;
		return Math.Max(requestedDistance,
			2 * profile.m_fRadius + profile.m_fSeparationTolerance);
	}

	static bool AreRequestsCompatible(
		VDEP_SpawnRequest first,
		VDEP_SpawnRequest second)
	{
		if (!first || !second || first == second
			|| !first.IsBatchCandidate() || !second.IsBatchCandidate())
		{
			return false;
		}
		if (first.m_sArenaKey != second.m_sArenaKey)
			return false;
		if (first.m_iSessionId != second.m_iSessionId)
			return false;
		if (first.m_bPlayerSpawnRequest != second.m_bPlayerSpawnRequest)
			return false;
		// A batch shares one destination. Human and AI-controlled requests may
		// be routed to different regions, so they never share a batch.
		if (first.m_bAIControlled != second.m_bAIControlled)
			return false;
		if (first.m_eAffiliation != second.m_eAffiliation)
			return false;
		if (first.m_sTeamKey != second.m_sTeamKey)
			return false;
		if (first.m_eTiming != second.m_eTiming)
			return false;
		if (first.m_eDestinationPolicy != second.m_eDestinationPolicy)
			return false;
		if (first.m_sRequiredPadKey != second.m_sRequiredPadKey)
			return false;
		if (first.m_PlacementProvider != second.m_PlacementProvider)
			return false;
		if (first.m_ePacing != second.m_ePacing)
			return false;
		if (first.m_sBatchCompatibilityKey
			!= second.m_sBatchCompatibilityKey)
		{
			return false;
		}
		// The legacy fairness key does not divide a named-team character queue. It
		// remains a compatibility boundary for generic batch work.
		if (!first.m_bPlayerSpawnRequest
			&& first.m_sFairnessKey != second.m_sFairnessKey)
		{
			return false;
		}
		return ProfilesMatch(first.m_ActorProfile, second.m_ActorProfile);
	}

	static bool ProfilesMatch(
		VDEP_SpawnActorProfile first,
		VDEP_SpawnActorProfile second)
	{
		if (!first || !second)
			return false;
		if (Math.AbsFloat(first.m_fRadius - second.m_fRadius) > 0.001)
			return false;
		if (Math.AbsFloat(first.m_fHeight - second.m_fHeight) > 0.001)
			return false;
		if (Math.AbsFloat(
			first.m_fBoundaryTolerance
				- second.m_fBoundaryTolerance) > 0.001)
		{
			return false;
		}
		if (Math.AbsFloat(
			first.m_fSeparationTolerance
				- second.m_fSeparationTolerance) > 0.001)
		{
			return false;
		}
		return first.m_bRequireNavmesh == second.m_bRequireNavmesh;
	}

	static float GetEffectiveMinimumSpacing(
		VDEP_SpawnBatchPolicy policy,
		array<ref VDEP_SpawnActorProfile> profiles)
	{
		if (!policy)
			return -1;
		float minimum = Math.Max(policy.m_fMinimumMemberDistance, 0);
		if (!profiles)
			return minimum;

		for (int firstIndex = 0; firstIndex < profiles.Count(); firstIndex++)
		{
			VDEP_SpawnActorProfile first = profiles[firstIndex];
			if (!first)
				continue;
			for (int secondIndex = firstIndex + 1; secondIndex < profiles.Count(); secondIndex++)
			{
				VDEP_SpawnActorProfile second = profiles[secondIndex];
				if (!second)
					continue;
				float actorFloor = first.m_fRadius + second.m_fRadius
					+ Math.Max(
						first.m_fSeparationTolerance,
						second.m_fSeparationTolerance
					);
				minimum = Math.Max(minimum, actorFloor);
			}
		}
		return minimum;
	}

	static float GetFixedDeadlineMs(
		float firstEligibleAtMs,
		VDEP_SpawnBatchPolicy policy,
		int maximumEligibleQueueTimeOverrideMs = -1)
	{
		if (!policy)
			return firstEligibleAtMs;
		return firstEligibleAtMs
			+ GetMaximumEligibleQueueTimeMs(
				policy,
				maximumEligibleQueueTimeOverrideMs
			);
	}

	static int GetMaximumEligibleQueueTimeMs(
		VDEP_SpawnBatchPolicy policy,
		int maximumEligibleQueueTimeOverrideMs = -1)
	{
		if (maximumEligibleQueueTimeOverrideMs >= 0)
			return maximumEligibleQueueTimeOverrideMs;
		if (!policy)
			return 0;
		return Math.Max(policy.m_iMaximumEligibleQueueTimeMs, 0);
	}

	static bool ShouldRelease(
		int eligibleCount,
		float nowMs,
		float firstEligibleAtMs,
		VDEP_SpawnBatchPolicy policy,
		int maximumEligibleQueueTimeOverrideMs = -1)
	{
		if (!policy || !policy.m_bEnabled
			|| policy.m_iMaximumBatchSize <= 1)
		{
			return true;
		}
		if (eligibleCount >= policy.m_iMaximumBatchSize)
			return true;
		return nowMs + 0.001
			>= GetFixedDeadlineMs(
				firstEligibleAtMs,
				policy,
				maximumEligibleQueueTimeOverrideMs
			);
	}

	// Places the members on the smallest regular ring that satisfies the
	// requested/effective minimum spacing. The pad or generated destination is
	// the shared ring centre. Different rotation attempts let the caller fit the
	// same compact formation into irregular authored geometry.
	static bool BuildRingFormation(
		vector anchor,
		vector facing,
		int memberCount,
		float minimumSpacing,
		float maximumSpacing,
		int rotationAttempt,
		out array<vector> positions,
		out float enclosingRadius)
	{
		return BuildRingFormationAtRotation(anchor, facing, memberCount,
			minimumSpacing, maximumSpacing, rotationAttempt * (Math.PI * 2 / 16),
			positions, enclosingRadius);
	}

	// Explicit phase for controlled rotation experiments. The ordinary entry
	// point above retains the existing 22.5-degree sequence.
	static bool BuildRingFormationAtRotation(
		vector anchor,
		vector facing,
		int memberCount,
		float minimumSpacing,
		float maximumSpacing,
		float rotation,
		out array<vector> positions,
		out float enclosingRadius)
	{
		positions = {};
		enclosingRadius = 0;
		if (memberCount <= 0 || minimumSpacing <= 0
			|| maximumSpacing + 0.001 < minimumSpacing)
		{
			return false;
		}
		if (memberCount == 1)
		{
			positions.Insert(anchor);
			return true;
		}

		float radius = GetRingRadius(memberCount, minimumSpacing);
		float maximumPair = GetMaximumPairDistance(memberCount, radius);
		if (maximumPair > maximumSpacing + 0.001)
			return false;

		vector forward = Vector(facing[0], 0, facing[2]);
		if (forward.Length() <= 0.01)
			forward = Vector(0, 0, 1);
		forward.Normalize();
		vector right = Vector(forward[2], 0, -forward[0]);
		float step = (Math.PI * 2) / memberCount;
		for (int memberIndex = 0; memberIndex < memberCount; memberIndex++)
		{
			float angle = rotation + memberIndex * step;
			vector position = anchor
				+ forward * (Math.Cos(angle) * radius)
				+ right * (Math.Sin(angle) * radius);
			position[1] = anchor[1];
			positions.Insert(position);
		}
		enclosingRadius = radius;
		return ValidatePairwiseSpacing(
			positions,
			minimumSpacing,
			maximumSpacing
		);
	}

	// Ground validation may adjust a member's position. Derive its horizontal
	// heading from that final position, including on the last pre-spawn recheck.
	static void ApplyInfantryFacing(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		vector centre,
		int memberCount)
	{
		if (!request || !request.m_bPlayerSpawnRequest || !result || memberCount < 2)
			return;
		vector inward = centre - result.m_vPosition;
		inward[1] = 0;
		if (inward.Length() <= 0.001)
			return;
		inward.Normalize();
		result.m_vFacingDirection = inward;
	}

	static bool ValidatePairwiseSpacing(
		array<vector> positions,
		float minimumSpacing,
		float maximumSpacing)
	{
		if (!positions || positions.IsEmpty())
			return false;
		for (int firstIndex = 0; firstIndex < positions.Count(); firstIndex++)
		{
			for (int secondIndex = firstIndex + 1; secondIndex < positions.Count(); secondIndex++)
			{
				float distance = vector.DistanceXZ(
					positions[firstIndex],
					positions[secondIndex]
				);
				if (distance + 0.001 < minimumSpacing
					|| distance > maximumSpacing + 0.001)
				{
					return false;
				}
			}
		}
		return true;
	}
}
