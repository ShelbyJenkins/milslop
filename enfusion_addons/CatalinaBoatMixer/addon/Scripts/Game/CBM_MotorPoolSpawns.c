// Ordinary MotorPool pads become ship-relative when authored beneath a CBM boat.
modded class MP_VehiclePadEntity
{
	override VDEP_SpawnSurface CaptureSpawnSurface()
	{
		Vehicle ship = VDEP_SpawnSurface.FindParentVehicle(GetParent());
		if (!IsExactPadSource() || !ship || !ship.FindComponent(CBM_HelmComponent))
			return super.CaptureSpawnSurface();
		CBM_MotorPoolSurface surface = new CBM_MotorPoolSurface();
		surface.m_Pad = this;
		surface.m_Vehicle = ship;
		GetWorldTransform(surface.m_Transform);
		return surface;
	}
}

class CBM_MotorPoolSurface : VDEP_SpawnSurface
{
	MP_VehiclePadEntity m_Pad;

	override bool IsAvailable()
	{
		if (!m_Pad || m_Pad.IsDeleted() || !m_Pad.IsEnabled()
			|| !m_Vehicle || m_Vehicle.IsDeleted()
			|| FindParentVehicle(m_Pad.GetParent()) != m_Vehicle)
			return false;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(m_Vehicle);
		return !damage || !damage.IsDestroyed();
	}

	override bool IsSameSurface(VDEP_SpawnSurface other)
	{
		CBM_MotorPoolSurface padSurface = CBM_MotorPoolSurface.Cast(other);
		return padSurface && IsAvailable() && padSurface.IsAvailable()
			&& padSurface.m_Pad == m_Pad && padSurface.m_Vehicle == m_Vehicle;
	}

	override bool TryGetCurrentPosition(vector localPosition, out vector position)
	{
		if (!IsAvailable()) return false;
		position = m_Pad.CoordToParent(localPosition);
		return true;
	}

	override void InheritVelocity(IEntity body)
	{
		if (!IsAvailable()) return;
		if (m_Pad.SpawnsOnWater())
		{
			super.InheritVelocity(body);
			return;
		}
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(m_Vehicle.FindComponent(CBM_DeckColliderComponent));
		CBM_DeckPlacement.Handoff(body, deck, body.GetOrigin());
	}
}

[BaseContainerProps(category: "VoroDeploy")]
modded class VDEP_GroundValidator
{
	override protected bool ValidateSurface(BaseWorld world, vector candidate,
		VDEP_SpawnActorProfile profile, IEntity subject, VDEP_SpawnSurface surface,
		out vector position, out VDEP_EGroundValidationFailure failure)
	{
		CBM_MotorPoolSurface padSurface = CBM_MotorPoolSurface.Cast(surface);
		if (!padSurface)
			return super.ValidateSurface(world, candidate, profile, subject, surface, position, failure);
		position = candidate;
		failure = VDEP_EGroundValidationFailure.SURFACE;
		if (!padSurface.IsAvailable()) return false;
		if (padSurface.m_Pad.SpawnsOnWater())
			return ValidateForActor(world, candidate, profile, subject, position, failure);
		if (m_bRequireNavmesh || (profile && (profile.m_bRequireNavmesh || profile.m_bAirborne || profile.m_bWaterborne)))
			return false;
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(padSurface.m_Vehicle.FindComponent(CBM_DeckColliderComponent));
		SCR_EEntitySpawnerSlotType slotType;
		vector mins, maxs, pose[4];
		if (!deck || !padSurface.m_Pad.GetSlot(slotType, mins, maxs)) return false;
		for (int axis = 0; axis < 4; axis++) pose[axis] = surface.m_Transform[axis];
		pose[3] = candidate;
		if (CBM_DeckPlacement.Resolve(world, pose, mins, maxs, false, deck.SnapDistance(), subject) != deck)
			return false;
		if (pose[1][1] < Math.Max(m_fMinTerrainNormalY, 0.01)
			|| ChimeraWorldUtils.TryGetWaterSurfaceSimple(world, pose[3]))
			return false;
		// A sweep can miss bodies already inside the slot. Check overlap during
		// selection so an occupied pad stays queued before materialization.
		TraceOBB clearance = new TraceOBB();
		clearance.Start = pose[3];
		clearance.Mins = mins + Vector(0, 0.12, 0);
		clearance.Maxs = maxs;
		for (int column = 0; column < 3; column++) clearance.Mat[column] = pose[column];
		clearance.Flags = TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN;
		clearance.TargetLayers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.VehicleSimple
			| EPhysicsLayerDefs.VehicleComplex | EPhysicsLayerDefs.CharCollide;
		clearance.Exclude = subject;
		if (world.TracePosition(clearance) < 0)
		{
			failure = VDEP_EGroundValidationFailure.BODY_CLEARANCE;
			return false;
		}
		position = pose[3];
		failure = VDEP_EGroundValidationFailure.NONE;
		return true;
	}
}

modded class MP_PadVehicleSpawnComponent
{
	override protected bool PlaceVehicleOnSurface(IEntity vehicle, VDEP_SpawnSurface surface, out vector transform[4])
	{
		CBM_MotorPoolSurface padSurface = CBM_MotorPoolSurface.Cast(surface);
		if (!padSurface) return super.PlaceVehicleOnSurface(vehicle, surface, transform);
		if (!padSurface.IsAvailable()) return false;
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(surface.m_Vehicle.FindComponent(CBM_DeckColliderComponent));
		if (!deck || !CBM_DeckPlacement.Snap(vehicle, deck.SnapDistance(), deck)) return false;
		vehicle.GetWorldTransform(transform);
		return true;
	}
}
