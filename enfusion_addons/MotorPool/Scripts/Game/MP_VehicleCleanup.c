class MP_VehicleCleanupEntry : MP_VehicleActivity
{
	bool m_bWaterPad;
	float m_fNearestHumanDistanceSq;
}

// Native expiry remains in charge below the cap. This queue covers only
// MotorPool spawns and survives pad departure and arena changes.
class MP_VehicleCleanup
{
	protected ref array<ref MP_VehicleCleanupEntry> m_aVehicles = {};

	void Track(Vehicle vehicle, bool waterPad)
	{
		MP_VehicleCleanupEntry entry = new MP_VehicleCleanupEntry();
		entry.Initialize(vehicle);
		entry.m_bWaterPad = waterPad;
		m_aVehicles.Insert(entry);
	}

	void Clear()
	{
		m_aVehicles.Clear();
	}

	// Consuming modes may protect objectives without adding a dependency here.
	bool CanDelete(IEntity vehicle)
	{
		return true;
	}

	void Check(MP_PadVehicleSpawnComponent spawner, int maximum, float minimumSeconds, float movementMeters)
	{
		array<MP_VehicleCleanupEntry> queued = {};
		array<IEntity> occupants = {};
		for (int index = m_aVehicles.Count() - 1; index >= 0; index--)
		{
			MP_VehicleCleanupEntry entry = m_aVehicles[index];
			if (!entry.m_Vehicle || entry.m_Vehicle.IsDeleted())
			{
				m_aVehicles.Remove(index);
				continue;
			}
			occupants.Clear();
			spawner.CollectLivingOccupants(entry.m_Vehicle, occupants);
			entry.Observe(occupants, movementMeters, entry.m_bWaterPad);
			if (spawner.IsRespawnVehicle(entry.m_Vehicle))
				continue;
			if (!entry.HasLivingOccupants())
				queued.Insert(entry);
		}
		maximum = Math.Max(maximum, 0);
		int count = queued.Count();
		if (count <= maximum)
			return;

		array<int> players = {};
		array<vector> humanPositions = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		foreach (int playerId : players)
		{
			IEntity character = manager.GetPlayerControlledEntity(playerId);
			if (character && !character.IsDeleted())
				humanPositions.Insert(character.GetOrigin());
		}
		array<MP_VehicleCleanupEntry> eligible = {};
		foreach (MP_VehicleCleanupEntry entry : queued)
		{
			if (!entry.IsAbandoned(minimumSeconds) || !CanDelete(entry.m_Vehicle))
				continue;
			eligible.Insert(entry);
			entry.m_fNearestHumanDistanceSq = -1;
			foreach (vector position : humanPositions)
			{
				float distanceSq = vector.DistanceSq(entry.m_Vehicle.GetOrigin(), position);
				if (entry.m_fNearestHumanDistanceSq < 0 || distanceSq < entry.m_fNearestHumanDistanceSq)
					entry.m_fNearestHumanDistanceSq = distanceSq;
			}
		}

		while (count > maximum)
		{
			MP_VehicleCleanupEntry best = null;
			foreach (MP_VehicleCleanupEntry candidate : eligible)
			{
				if (!candidate.m_Vehicle || candidate.m_Vehicle.IsDeleted())
					continue;
				if (!best || candidate.m_fNearestHumanDistanceSq > best.m_fNearestHumanDistanceSq
					|| (candidate.m_fNearestHumanDistanceSq == best.m_fNearestHumanDistanceSq && candidate.m_fLastActiveMs < best.m_fLastActiveMs))
					best = candidate;
			}
			if (!best)
				break;
			eligible.RemoveItem(best);
			// Recheck after earlier deletions, which may invoke mode callbacks.
			occupants.Clear();
			spawner.CollectLivingOccupants(best.m_Vehicle, occupants);
			best.Observe(occupants, movementMeters, best.m_bWaterPad);
			if (best.HasLivingOccupants())
			{
				queued.RemoveItem(best);
				count--;
				continue;
			}
			if (!best.IsAbandoned(minimumSeconds) || !CanDelete(best.m_Vehicle))
				continue;
			float distance = -1;
			if (best.m_fNearestHumanDistanceSq >= 0)
				distance = Math.Sqrt(best.m_fNearestHumanDistanceSq);
			PrintFormat("MOTORPOOL_CLEANUP event=removal_requested vehicle=%1 queued=%2 ageSeconds=%3 nearestHumanDistance=%4",
				best.m_Vehicle, count, (GetGame().GetWorld().GetWorldTime() - best.m_fLastActiveMs) * 0.001, distance, level: LogLevel.DEBUG);
			SCR_EntityHelper.DeleteEntityAndChildren(best.m_Vehicle);
			queued.RemoveItem(best);
			m_aVehicles.RemoveItem(best);
			// Deleting a carrier can also remove other vehicles in this queue.
			count = 0;
			foreach (MP_VehicleCleanupEntry remaining : queued)
			{
				if (remaining && remaining.m_Vehicle && !remaining.m_Vehicle.IsDeleted())
					count++;
			}
		}
	}
}

// Only MotorPool spawns receive a lifetime; it stays on the vehicle after pad departure.
modded class Vehicle
{
	protected float m_fMPGarbageLifetime;

	void MP_SetGarbageLifetime(float seconds) { m_fMPGarbageLifetime = seconds; }
	float MP_GetGarbageLifetime() { return m_fMPGarbageLifetime; }
}

modded class SCR_GarbageSystem
{
	override protected float OnInsertRequested(IEntity entity, float lifetime)
	{
		Vehicle vehicle = Vehicle.Cast(entity);
		if (vehicle && lifetime > 0 && vehicle.MP_GetGarbageLifetime() > 0)
			lifetime = vehicle.MP_GetGarbageLifetime();
		// Preserve native eligibility, proximity resets and supply-aware lifetime adjustment.
		return super.OnInsertRequested(entity, lifetime);
	}
}
