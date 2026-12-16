// A MotorPool pad IS a VoroDeploy pad. VoroDeploy owns the identity that both
// systems have to agree on - the enable flag, the stable pad key, the exact
// transform and its local +Z facing, and the team access policy - so those are
// inherited rather than declared a second time. MotorPool adds the vehicle the
// pad serves and the slot prefab whose clearance box must be clear before the
// vehicle is created. Choose bounds large enough for the selected vehicle.
//
// The practical effect is that authoring one of these registers the pad with
// VoroDeploy automatically: VDEP_SpawnPadEntity.Cast succeeds on it, so both
// VoroDeploy's arena compiler and MotorPool's spawner find the same entity.
[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "VoroDeploy spawn pad that serves one vehicle in a base-game vehicle slot. Local +Z is the vehicle nose direction.", color: "255 140 0 255", style: "box")]
class MP_VehiclePadEntityClass : VDEP_SpawnPadEntityClass
{
}

enum MP_EVehicleSpawnMode
{
	GROUND,
	PARKED_AIRPLANE,
	AIRBORNE_AIRPLANE
}

class MP_VehiclePadEntity : VDEP_SpawnPadEntity
{
	static const float PAD_GROUNDING_TOLERANCE_M = 0.5;

	[Attribute("{450515CA8B7B05BC}Prefabs/Systems/Compositions/EntitySpawnerSlot/EntitySpawnerSlot_Vehicle_Medium.et", UIWidgets.ResourceNamePicker, "Vehicle slot prefab whose box this pad checks for clearance. Choose bounds large enough for the vehicle, including wings or rotors.", "et", category: "MotorPool/Pad")]
	protected ResourceName m_rSlotPrefab;

	[Attribute("", UIWidgets.ResourceNamePicker, "Vehicle this pad serves.", "et", category: "MotorPool/Pad")]
	protected ResourceName m_rVehiclePrefab;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional vehicle choices. Each request picks one at random; every choice must fit this pad's slot and surface. Empty uses Vehicle Prefab. A respawning pad uses its Respawning Vehicle component's choices instead.", "et", category: "MotorPool/Pad")]
	protected ref array<ResourceName> m_aVehiclePrefabs;

	[Attribute("0", UIWidgets.CheckBox, "Switch seated players to third person after spawning. Players can change their view afterwards.", category: "MotorPool/Pad")]
	protected bool m_bSpawnInThirdPerson;

	[Attribute("0", UIWidgets.EditBox, "Native cleanup lifetime in seconds for vehicles spawned by this pad, including after departure. Zero inherits the world policy. Only eligible empty vehicles are collected; occupancy, proximity and supply safeguards still apply.", "0 604800 1", category: "MotorPool/Cleanup")]
	protected float m_fVehicleLifetimeSeconds;

	// Startup and surface are chosen by pad class, so a pad shows only its own settings.
	MP_EVehicleSpawnMode GetSpawnMode() { return MP_EVehicleSpawnMode.GROUND; }
	bool SpawnsOnWater() { return false; }
	bool UsesWaterAt(vector position) { return SpawnsOnWater(); }
	bool CanSpawnOnWater() { return SpawnsOnWater(); }
	float GetWaterDepth() { return 0; }
	float GetVehicleLifetimeSeconds() { return m_fVehicleLifetimeSeconds; }
	bool SpawnInThirdPerson() { return m_bSpawnInThirdPerson; }

	override bool TryBuildBindings(notnull array<ref VDEP_SpawnPadBinding> bindings, out string failureReason)
	{
		if (m_fVehicleLifetimeSeconds < 0 || m_fVehicleLifetimeSeconds > 604800)
		{
			failureReason = "vehicle_cleanup_lifetime_must_be_between_zero_and_seven_days";
			return false;
		}
		array<vector> offsets = {};
		GetSlotOffsets(offsets);
		foreach (int slot, vector offset : offsets)
		{
			VDEP_SpawnPadBinding binding;
			if (!TryBuildBinding(binding, failureReason))
				return false;
			if (offsets.Count() > 1)
				binding.m_sPadKey += ":" + (slot + 1).ToString();
			binding.m_vSourceOffset = offset;
			binding.m_vPosition = CoordToParent(offset);
			bindings.Insert(binding);
		}
		return true;
	}

	protected void GetSlotOffsets(notnull array<vector> offsets)
	{
		offsets.Insert(vector.Zero);
	}

	void BuildGroundTransform(vector position, vector facing, bool water, out vector transform[4])
	{
		vector up = vector.Up;
		if (!water)
		{
			// Probe only near the pad. Between raised ramp tracks retain the authored tilt.
			TraceParam trace = new TraceParam();
			trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
			trace.TargetLayers = EPhysicsLayerDefs.Terrain | EPhysicsLayerDefs.Static;
			trace.Start = position + vector.Up * PAD_GROUNDING_TOLERANCE_M;
			trace.End = position - vector.Up * PAD_GROUNDING_TOLERANCE_M;
			up = VectorToParent(vector.Up);
			if (GetWorld().TraceMove(trace, null) < 1 && trace.TraceNorm[1] > 0.001)
				up = trace.TraceNorm;
			if (up[1] <= 0.001)
				up = vector.Up;
		}

		// Solve for pitch without changing the horizontal heading on a cross-slope.
		facing[1] = 0;
		if (facing.LengthSq() <= 0.000001)
			facing = vector.Forward;
		facing[1] = -vector.Dot(facing, up) / up[1];
		Math3D.DirectionAndUpMatrix(facing, up, transform);
		transform[3] = position;
	}

	bool SupportsWater(Resource vehicleResource, ResourceName vehiclePrefab = ResourceName.Empty)
	{
		// Large ships need a different occupancy and cleanup policy.
		BaseContainer ancestor = SCR_BaseContainerTools.FindEntitySource(vehicleResource);
		while (ancestor)
		{
			if (ancestor.GetResourceName().Contains("{ADE1A1DE00000020}"))
				return false;
			ancestor = ancestor.GetAncestor();
		}

		if (vehiclePrefab.IsEmpty())
			vehiclePrefab = m_rVehiclePrefab;
		SCR_EditableEntityUIInfo info = SCR_EditableEntityUIInfo.ExtractEditableUIInfoFromPrefab(vehiclePrefab);
		if (info && info.HasEntityLabel(EEditableEntityLabel.TRAIT_AMPHIBIOUS))
			return true;

		// Mod boats often omit editor labels but disable native water ingress.
		IEntityComponentSource buoyancy = SCR_BaseContainerTools.FindComponentSource(vehicleResource, VehicleBuoyancyComponent);
		float lift;
		float loss;
		return buoyancy && buoyancy.Get("Buoyancy", lift) && lift > 0
			&& buoyancy.Get("BuoyancyLoss", loss) && loss == 0;
	}

	ResourceName GetVehiclePrefab()
	{
		return m_rVehiclePrefab;
	}

	void GetVehiclePrefabs(notnull array<ResourceName> prefabs)
	{
		prefabs.Clear();
		if (m_aVehiclePrefabs && !m_aVehiclePrefabs.IsEmpty()) prefabs.Copy(m_aVehiclePrefabs);
		else prefabs.Insert(m_rVehiclePrefab);
	}

	// The size and box are read from the slot prefab itself, so a pad is exactly
	// as large as the base game's slot of that size.
	bool GetSlot(out SCR_EEntitySpawnerSlotType slotType, out vector mins, out vector maxs)
	{
		if (m_rSlotPrefab.IsEmpty())
			return false;

		Resource slotResource = Resource.Load(m_rSlotPrefab);
		IEntityComponentSource slot = SCR_BaseContainerTools.FindComponentSource(
			slotResource,
			SCR_EntitySpawnerSlotComponent
		);
		if (!slot)
			return false;

		if (!slot.Get("m_eSlotType", slotType) || !slot.Get("m_vMinBounds", mins) || !slot.Get("m_vMaxBounds", maxs))
			return false;
		if (slotType != SCR_EEntitySpawnerSlotType.VEHICLE_SMALL
			&& slotType != SCR_EEntitySpawnerSlotType.VEHICLE_MEDIUM
			&& slotType != SCR_EEntitySpawnerSlotType.VEHICLE_LARGE)
			return false;
		return mins[0] < maxs[0] && mins[1] < maxs[1] && mins[2] < maxs[2];
	}

#ifdef WORKBENCH
	// A pad carries no mesh, so it never counts as a visible entity and a
	// visibility-gated update never fires, leaving the arrow and box undrawn.
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		if (!IsWorkbenchPreviewVisible())
			return;

		SCR_EEntitySpawnerSlotType slotType;
		vector mins;
		vector maxs;
		if (GetSlot(slotType, mins, maxs))
		{
			vector transform[4];
			GetWorldTransform(transform);
			vector localCentre = (mins + maxs) * 0.5;
			array<vector> offsets = {};
			GetSlotOffsets(offsets);
			foreach (vector offset : offsets)
			{
				transform[3] = CoordToParent(offset);
				if (GetSpawnMode() != MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE && !CaptureSpawnSurface())
					BuildGroundTransform(transform[3], transform[2], UsesWaterAt(transform[3]), transform);
				DrawWorkbenchClearanceBox(localCentre.Multiply4(transform), transform, (maxs - mins) * 0.5, Color.ORANGE);
				Shape.CreateArrow(transform[3], transform[3] + transform[2] * 4, 0.35, Color.GREEN, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
			}
		}
	}

	protected void DrawWorkbenchClearanceBox(
		vector centre,
		vector transform[4],
		vector halfExtents,
		int color)
	{
		vector right = transform[0] * halfExtents[0];
		vector up = transform[1] * halfExtents[1];
		vector forward = transform[2] * halfExtents[2];
		vector bottomBackLeft = centre - right - up - forward;
		vector bottomBackRight = centre + right - up - forward;
		vector bottomFrontRight = centre + right - up + forward;
		vector bottomFrontLeft = centre - right - up + forward;
		vector topBackLeft = centre - right + up - forward;
		vector topBackRight = centre + right + up - forward;
		vector topFrontRight = centre + right + up + forward;
		vector topFrontLeft = centre - right + up + forward;

		vector linePoints[24];
		linePoints[0] = bottomBackLeft;
		linePoints[1] = bottomBackRight;
		linePoints[2] = bottomBackRight;
		linePoints[3] = bottomFrontRight;
		linePoints[4] = bottomFrontRight;
		linePoints[5] = bottomFrontLeft;
		linePoints[6] = bottomFrontLeft;
		linePoints[7] = bottomBackLeft;
		linePoints[8] = topBackLeft;
		linePoints[9] = topBackRight;
		linePoints[10] = topBackRight;
		linePoints[11] = topFrontRight;
		linePoints[12] = topFrontRight;
		linePoints[13] = topFrontLeft;
		linePoints[14] = topFrontLeft;
		linePoints[15] = topBackLeft;
		linePoints[16] = bottomBackLeft;
		linePoints[17] = topBackLeft;
		linePoints[18] = bottomBackRight;
		linePoints[19] = topBackRight;
		linePoints[20] = bottomFrontRight;
		linePoints[21] = topFrontRight;
		linePoints[22] = bottomFrontLeft;
		linePoints[23] = topFrontLeft;
		Shape clearanceBox = Shape.CreateLines(
			color,
			ShapeFlags.ONCE | ShapeFlags.NOZBUFFER,
			linePoints,
			24
		);
	}
#endif
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Pad over still water that places a boat or amphibious vehicle at the surface. Local +Z is the vehicle nose direction.", color: "255 140 0 255", style: "box")]
class MP_WaterPadEntityClass : MP_VehiclePadEntityClass
{
}

class MP_WaterPadEntity : MP_VehiclePadEntity
{
	[Attribute("2", UIWidgets.EditBox, "Minimum clear depth below the water surface across the slot. Increase for deeper hulls.", "0.1 20 0.1", category: "MotorPool/Water")]
	protected float m_fWaterDepth;

	[Attribute("", UIWidgets.EditBox, "Slot holding a Physics Moorings point on the ship or object this pad is placed under, such as CBM_WetDock_PortInner_04. Each boat spawned here starts tied to it by its nearest free mooring point. Empty spawns boats untied.", category: "MotorPool/Water")]
	protected string m_sTieOffSlot;

	override bool SpawnsOnWater() { return true; }
	override float GetWaterDepth() { return m_fWaterDepth; }
	string GetTieOffSlot() { return m_sTieOffSlot; }

	//! False when the named tie-off cannot be made.
	bool TieOff(IEntity vehicle)
	{
		if (m_sTieOffSlot.IsEmpty())
			return true;
		for (IEntity parent = GetParent(); parent; parent = parent.GetParent())
		{
			array<Managed> managers = {};
			parent.FindComponents(SlotManagerComponent, managers);
			foreach (Managed manager : managers)
			{
				EntitySlotInfo slot = SlotManagerComponent.Cast(manager).GetSlotByName(m_sTieOffSlot);
				if (!slot || !slot.GetAttachedEntity())
					continue;
				PM_MooringAnchorComponent point = PM_MooringAnchorComponent.Cast(slot.GetAttachedEntity().FindComponent(PM_MooringAnchorComponent));
				return point && point.StartTiedWith(vehicle);
			}
		}
		return false;
	}
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Pad that spawns an airplane with its engine running and parking brake set, held by a breakable restraint. Requires a MotorPool flight adapter on the vehicle. Local +Z is the vehicle nose direction.", color: "255 140 0 255", style: "box")]
class MP_ParkedAirplanePadEntityClass : MP_VehiclePadEntityClass
{
}

class MP_ParkedAirplanePadEntity : MP_VehiclePadEntity
{
	[Attribute("0.5", UIWidgets.EditBox, "Parking restraint force as a fraction of aircraft weight. Must exceed idle thrust; larger collisions or thrust break it. The native parking brake remains applied until released by the pilot.", "0.01 5 0.01", category: "MotorPool/Airplane")]
	protected float m_fParkingHold;

	override MP_EVehicleSpawnMode GetSpawnMode() { return MP_EVehicleSpawnMode.PARKED_AIRPLANE; }
	float GetParkingHold() { return m_fParkingHold; }
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Pad that spawns airplanes flying at this pad's full position and angle. Requires a MotorPool flight adapter on the vehicle. Local +Z is the flight direction.", color: "255 140 0 255", style: "box")]
class MP_AirborneAirplanePadEntityClass : MP_VehiclePadEntityClass
{
}

class MP_AirborneAirplanePadEntity : MP_VehiclePadEntity
{
	[Attribute("0.75", UIWidgets.Slider, "Initial airborne throttle. The flight adapter sets the corresponding engine RPM before release.", "0 1 0.01", category: "MotorPool/Airplane")]
	protected float m_fAirThrottle;

	[Attribute("50", UIWidgets.EditBox, "Initial forward velocity in metres per second, along the pad's local +Z. Choose a speed that provides lift for the selected airplane.", "1 300 1", category: "MotorPool/Airplane")]
	protected float m_fAirSpeed;

	[Attribute("1", UIWidgets.EditBox, "Airborne slots generated by this pad. One keeps the Pad Key; multiple slots use Pad Key:1, Pad Key:2, etc. Each slot has independent occupancy and requests.", "1 128 1", category: "MotorPool/Airplane/Formation")]
	protected int m_iAirSpawnCount;

	[Attribute("60 20 0", UIWidgets.Coords, "Spacing in metres. A line uses local right, up and forward per slot. A grid uses right between columns and up between rows, with no forward stagger. All slots share this pad's heading, speed and throttle.", category: "MotorPool/Airplane/Formation")]
	protected vector m_vAirSpawnSpacing;

	[Attribute("0", UIWidgets.EditBox, "Available width in metres for a vertical starting grid. Zero keeps a centred line. Positive width fits as many columns as the horizontal spacing and vehicle slot allow, then adds rows upward from this pad. Each row is centred.", "0 10000 1", category: "MotorPool/Airplane/Formation")]
	protected float m_fAirSpawnWidth;

	override MP_EVehicleSpawnMode GetSpawnMode() { return MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE; }
	float GetAirThrottle() { return m_fAirThrottle; }
	float GetAirSpeed() { return m_fAirSpeed; }

	override bool TryBuildBindings(notnull array<ref VDEP_SpawnPadBinding> bindings, out string failureReason)
	{
		if (m_iAirSpawnCount < 1 || m_iAirSpawnCount > 128 || (m_iAirSpawnCount > 1 && m_vAirSpawnSpacing.Length() < 1))
		{
			failureReason = "air_formation_requires_1_to_128_slots_and_nonzero_spacing";
			return false;
		}
		if (m_fAirSpawnWidth != 0)
		{
			SCR_EEntitySpawnerSlotType slotType;
			vector mins, maxs;
			if (!GetSlot(slotType, mins, maxs) || m_fAirSpawnWidth < maxs[0] - mins[0]
				|| m_vAirSpawnSpacing[0] < maxs[0] - mins[0]
				|| (m_iAirSpawnCount > GetAirGridColumns() && m_vAirSpawnSpacing[1] < maxs[1] - mins[1]))
			{
				failureReason = "air_grid_width_and_spacing_must_fit_vehicle_slots";
				return false;
			}
		}
		return super.TryBuildBindings(bindings, failureReason);
	}

	override protected void GetSlotOffsets(notnull array<vector> offsets)
	{
		int count = Math.Clamp(m_iAirSpawnCount, 1, 128);
		int columns = GetAirGridColumns();
		for (int slot = 0; slot < count; slot++)
		{
			if (columns == 0)
			{
				offsets.Insert(m_vAirSpawnSpacing * (slot - (count - 1) * 0.5));
				continue;
			}
			int row = slot / columns;
			int column = slot - row * columns;
			int rowColumns = Math.Min(columns, count - row * columns);
			offsets.Insert(Vector((column - (rowColumns - 1) * 0.5) * m_vAirSpawnSpacing[0], row * m_vAirSpawnSpacing[1], 0));
		}
	}

	protected int GetAirGridColumns()
	{
		if (m_fAirSpawnWidth <= 0 || m_vAirSpawnSpacing[0] <= 0)
			return 0;
		SCR_EEntitySpawnerSlotType slotType;
		vector mins, maxs;
		if (!GetSlot(slotType, mins, maxs)) return 0;
		return Math.Clamp(Math.Floor((m_fAirSpawnWidth - (maxs[0] - mins[0])) / m_vAirSpawnSpacing[0]) + 1, 1, Math.Clamp(m_iAirSpawnCount, 1, 128));
	}
}
