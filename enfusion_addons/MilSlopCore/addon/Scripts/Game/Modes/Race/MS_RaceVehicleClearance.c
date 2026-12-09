class MS_RaceVehicleProfile
{
	vector m_vMins, m_vMaxs;
	bool m_bMeasured, m_bHasController, m_bWheeledDrive;
	int m_iWheels;
	IEntityComponentSource m_Navigation;

	void IncludeModel(IEntity entity)
	{
		if (entity.GetVObject())
		{
			vector mins, maxs;
			entity.GetWorldBounds(mins, maxs);
			if (mins != maxs)
			{
				for (int axis = 0; axis < 3; axis++)
				{
					if (!m_bMeasured || mins[axis] < m_vMins[axis]) m_vMins[axis] = mins[axis];
					if (!m_bMeasured || maxs[axis] > m_vMaxs[axis]) m_vMaxs[axis] = maxs[axis];
				}
				m_bMeasured = true;
			}
		}
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling()) IncludeModel(child);
	}

	bool Fits(MP_PadCrewRecord record, out string reason)
	{
		if (!m_bMeasured)
		{
			reason = "could not measure the vehicle's model bounds";
			return false;
		}
		if (!m_bHasController)
		{
			reason = "needs a vehicle controller to seat the driver and start the engine";
			return false;
		}
		vector slotMin = record.m_vSlotMins, slotMax = record.m_vSlotMaxs;
		if (m_vMins[0] < slotMin[0] || m_vMaxs[0] > slotMax[0] || m_vMins[2] < slotMin[2] || m_vMaxs[2] > slotMax[2]
			|| m_vMaxs[1] - m_vMins[1] > slotMax[1] - slotMin[1] || (!record.m_bWaterPad && m_vMaxs[1] > slotMax[1]))
		{
			reason = string.Format("vehicle bounds %1 to %2 exceed slot %3 to %4", m_vMins, m_vMaxs, slotMin, slotMax);
			return false;
		}
		return true;
	}
}

// Measure model bounds in vehicle space. The native preview assembles meshes
// and attachments without initializing vehicle scripts or replication.
class MS_RaceVehicleClearance
{
	protected ref SharedItemRef m_Preview;
	protected ref map<ResourceName, ref MS_RaceVehicleProfile> m_Profiles = new map<ResourceName, ref MS_RaceVehicleProfile>();

	MS_RaceVehicleProfile Inspect(Resource vehicle, out bool alreadyChecked)
	{
		ResourceName prefab = vehicle.GetResource().GetResourceName();
		MS_RaceVehicleProfile profile;
		alreadyChecked = m_Profiles.Find(prefab, profile);
		if (alreadyChecked) return profile;
		profile = new MS_RaceVehicleProfile();
		profile.m_Navigation = MP_VehicleNavigationComponent.FindNavigationSource(vehicle);
		BaseContainer controller = FindController(vehicle);
		profile.m_bHasController = controller != null;
		IEntityComponentSource wheels = SCR_BaseContainerTools.FindComponentSource(vehicle, VehicleWheeledSimulation);
		profile.m_bWheeledDrive = wheels && controller && controller.GetClassName().ToType().IsInherited(CarControllerComponent);
		if (profile.m_bWheeledDrive) profile.m_iWheels = WheelCount(wheels);
		Measure(vehicle, profile);
		m_Profiles.Set(prefab, profile);
		return profile;
	}

	protected static BaseContainer FindController(Resource vehicle)
	{
		IEntityComponentSource controller = SCR_BaseContainerTools.FindComponentSource(vehicle, BaseVehicleControllerComponent);
		if (controller) return controller;
		IEntityComponentSource node = SCR_BaseContainerTools.FindComponentSource(vehicle, BaseVehicleNodeComponent);
		if (!node) return null;
		for (int index = 0; index < node.GetNumChildren(); index++)
		{
			BaseContainer child = node.GetChild(index);
			if (child.GetClassName().ToType().IsInherited(BaseVehicleControllerComponent)) return child;
		}
		BaseContainerList components = node.GetObjectArray("components");
		for (int index = 0; components && index < components.Count(); index++)
		{
			BaseContainer child = components.Get(index);
			if (child.GetClassName().ToType().IsInherited(BaseVehicleControllerComponent)) return child;
		}
		return null;
	}

	protected static int WheelCount(IEntityComponentSource source)
	{
		BaseContainer simulation = source.GetObject("Simulation");
		if (!simulation) return 0;
		BaseContainerList axles = simulation.GetObjectArray("Axles");
		int wheels;
		for (int axle = 0; axles && axle < axles.Count(); axle++)
		{
			BaseContainerList positions = axles.Get(axle).GetObjectArray("WheelPositions");
			if (positions) wheels += positions.Count();
		}
		return wheels;
	}

	protected void Measure(Resource vehicle, MS_RaceVehicleProfile profile)
	{
		array<ref SCR_BasePreviewEntry> entries = {};
		SCR_PrefabPreviewEntity.GetPreviewEntries(vehicle.GetResource().ToEntitySource(), entries, flags: EPreviewEntityFlag.IGNORE_PREFAB);
		if (entries.IsEmpty()) return;
		foreach (SCR_BasePreviewEntry entry : entries)
		{
			// A prefab preview could run third-party scripts. Use its actual mesh.
			if (entry.m_Shape == EPreviewEntityShape.PREFAB)
			{
				if (!entry.m_EntitySource) return;
				IEntityComponentSource mesh = SCR_BaseContainerTools.FindComponentSource(entry.m_EntitySource, "MeshObject");
				if (!mesh || !mesh.Get("Object", entry.m_Mesh)) return;
				entry.m_Shape = EPreviewEntityShape.MESH;
			}
			if (entry.m_Shape == EPreviewEntityShape.MESH && !entry.m_Mesh.IsEmpty())
			{
				Resource resource = Resource.Load(entry.m_Mesh);
				if (!resource || !resource.IsValid()) return;
			}
		}
		entries[0].m_vAngles = vector.Zero;
		if (!m_Preview) m_Preview = BaseWorld.CreateWorld("Preview", "Race vehicle validation");
		if (!m_Preview) return;
		SCR_BasePreviewEntity model = SCR_BasePreviewEntity.SpawnPreview(entries, "SCR_BasePreviewEntity", m_Preview.GetRef(),
			new EntitySpawnParams(), "{58F07022C12D0CF5}Assets/Editor/PlacingPreview/Preview.emat");
		if (!model) return;
		profile.IncludeModel(model);
		SCR_EntityHelper.DeleteEntityAndChildren(model);
	}

	// A checkpoint without a source uses the preceding source's clearance slot.
	// Validation sees permanent obstacles. A joining driver waits for traffic.
	static bool LateJoinTransform(MP_VehiclePadEntity pad, vector position, vector forward, IEntity vehicle, out vector transform[4])
	{
		SCR_EEntitySpawnerSlotType slotType;
		vector mins, maxs;
		if (!pad || !pad.GetSlot(slotType, mins, maxs)) return false;
		BaseWorld world = pad.GetWorld();
		float waterY;
		bool water = MP_PadVehicleSpawnComponent.TryGetStillWaterY(world, position, waterY);
		if ((water && !pad.CanSpawnOnWater()) || (!water && pad.SpawnsOnWater())) return false;
		vector up = vector.Up;
		position[1] = waterY;
		if (!water)
		{
			up = SCR_TerrainHelper.GetTerrainNormal(position, world);
			if (up[1] < 0.85) return false;
		}
		Math3D.DirectionAndUpMatrix(forward - up * vector.Dot(forward, up), up, transform);
		transform[3] = position;
		float highestWater = waterY;
		for (int x = 0; x < 3; x++)
		{
			for (int z = 0; z < 3; z++)
			{
				vector point = Vector(Math.Lerp(mins[0], maxs[0], x * 0.5), 0, Math.Lerp(mins[2], maxs[2], z * 0.5)).Multiply4(transform);
				if (MP_PadVehicleSpawnComponent.TryGetStillWaterY(world, point, waterY) != water) return false;
				float ground = world.GetSurfaceY(point[0], point[2]);
				if (!water && Math.AbsFloat(ground - point[1]) > 0.5) return false;
				if (water && waterY - ground < pad.GetWaterDepth()) return false;
				if (water)
				{
					vector wave;
					if (vehicle && VDEP_GroundValidator.TryGetWaterPosition(world, point, wave)) waterY = Math.Max(waterY, wave[1]);
					highestWater = Math.Max(highestWater, waterY);
				}
			}
		}
		TraceOBB box = new TraceOBB();
		for (int axis = 0; axis < 3; axis++) box.Mat[axis] = transform[axis];
		box.Start = position;
		box.Mins = mins;
		box.Maxs = maxs;
		box.Mins[1] = 0.5;
		box.Maxs[1] = maxs[1] + 0.3;
		box.Flags = TraceFlags.ENTS;
		box.LayerMask = EPhysicsLayerPresets.Projectile;
		if (water)
		{
			box.Mins[1] = Math.Min(mins[1], -pad.GetWaterDepth());
			box.Maxs[1] = highestWater - position[1] + maxs[1] - mins[1] + 0.05;
			box.Flags |= TraceFlags.WORLD;
		}
		if (vehicle)
		{
			array<IEntity> exclude = {vehicle};
			SCR_EntityHelper.GetHierarchyEntityList(vehicle, exclude);
			box.ExcludeArray = exclude;
			if (world.TracePosition(box, VDEP_GroundValidator.WaterClearanceTraceCallback) < 0) return false;
		}
		else if (world.TracePosition(box, MP_PadVehicleSpawnComponent.IsPermanentSlotObstacle) < 0) return false;
		position[1] = position[1] + 0.3;
		if (water && vehicle)
		{
			vehicle.GetBounds(mins, maxs);
			position[1] = highestWater - mins[1] + 0.05;
		}
		transform[3] = position;
		return true;
	}
}
