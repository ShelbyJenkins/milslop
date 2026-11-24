[BaseContainerProps()]
class BB_SupportBox
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Box centre in model space, in metres.")]
	vector m_vCenter;

	[Attribute("1 1 1", UIWidgets.EditBox, "Box size along its own x, y and z, in metres.")]
	vector m_vSize;

	[Attribute("0", UIWidgets.EditBox, "Tilt about model X in degrees; positive raises the box's +Z end.")]
	float m_fPitch;
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Adds hull support boxes to a dynamic body. Sustained submersion destroys its hull and hands the wreck to the garbage system; flooding can hand it over earlier.")]
class BB_SupportBoxesComponentClass : ScriptComponentClass
{
}

//! Static-layer triangle meshes carry feet and wheels but do not support a dynamic hull
//! against terrain or another dock. PropNoNavmesh boxes provide that support while avoiding
//! the navmesh seam filler.
class BB_SupportBoxesComponent : ScriptComponent
{
	[Attribute(desc: "Boxes added to the body. Keep each one just inside the mesh, so wheels and feet still meet the mesh's own surfaces. On a bridge, one centred past an end's ramp Top is off until that end's bolts let go or find nothing to fasten to.", category: "Colliders")]
	protected ref array<ref BB_SupportBox> m_aBoxes;

	[Attribute("{CE9253778DD8FBDE}Common/Materials/Game/metal.gamemat", UIWidgets.ResourcePickerThumbnail, "Game material of the boxes.", "gamemat", category: "Colliders")]
	protected ResourceName m_sMaterial;

	[Attribute("5", UIWidgets.EditBox, "Origin depth below the local water surface, in metres, required to count as sunk. Zero disables sinking detection.", params: "0 inf", category: "Sinking")]
	protected float m_fSunkDepth;

	[Attribute("5", UIWidgets.EditBox, "Seconds continuously below Sunk Depth before sinking counts; prevents brief waves from destroying the hull.", params: "0 inf", category: "Sinking")]
	protected float m_fSunkSeconds;

	[Attribute("600", UIWidgets.EditBox, "Seconds after sinking or destruction by flooding before garbage deletion is allowed; garbage rules still apply. Zero leaves the wreck in the world.", params: "0 inf", category: "Sinking")]
	protected float m_fWreckLifetime;

	[Attribute("1", UIWidgets.CheckBox, "Treat this body and its children as static for vehicle crash damage, counting only the vehicle's momentum change. Prevents normal motion of a heavy dock from producing extreme crash damage.", category: "Vehicles")]
	protected bool m_bStaticToVehicleCrashes;

	static const float WATER_PROBE_DEPTH = 10;

	protected float m_fDepthCheckTime;
	protected float m_fSunkTime;

	static bool IsStaticToVehicleCrashes(IEntity entity)
	{
		while (entity)
		{
			BB_SupportBoxesComponent boxes = BB_SupportBoxesComponent.Cast(entity.FindComponent(BB_SupportBoxesComponent));
			if (boxes)
				return boxes.m_bStaticToVehicleCrashes;
			entity = entity.GetParent();
		}
		return false;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	//! Server only: clients never decide that a body has sunk.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fDepthCheckTime += timeSlice;
		if (m_fDepthCheckTime < 1)
			return;

		float interval = m_fDepthCheckTime;
		m_fDepthCheckTime = 0;
		vector origin = owner.GetOrigin();
		float water;
		if (!SampleWaterHeight(owner.GetWorld(), origin, water) || origin[1] > water - m_fSunkDepth)
		{
			m_fSunkTime = 0;
			return;
		}

		m_fSunkTime += interval;
		if (m_fSunkTime < m_fSunkSeconds)
			return;

		ClearEventMask(owner, EntityEvent.FRAME);
		Print(string.Format("BB_SupportBoxesComponent: %1 sank to %2, %3 m under the water", owner.GetName(), origin, water - origin[1]), LogLevel.WARNING);

		DamageManagerComponent damageManager = DamageManagerComponent.Cast(owner.FindComponent(DamageManagerComponent));
		if (damageManager && !damageManager.IsDestroyed())
		{
			HitZone hull = damageManager.GetDefaultHitZone();
			if (hull)
				hull.HandleDamage(hull.GetMaxHealth(), EDamageType.TRUE, null);

			Print(string.Format("BB_SupportBoxesComponent: %1 destroyed=%2", owner.GetName(), damageManager.IsDestroyed()), LogLevel.NORMAL);
		}

		HandOverWreck(owner);
	}

	//! Called on the server by sinking detection or by flooding destruction.
	void HandOverWreck(IEntity owner)
	{
		if (m_fWreckLifetime <= 0)
			return;

		SCR_GarbageSystem garbage = SCR_GarbageSystem.GetByEntityWorld(owner);
		if (garbage && garbage.IsInserted(owner))
		{
			Print(string.Format("BB_SupportBoxesComponent: %1 is already tracked by the garbage system", owner.GetName()), LogLevel.NORMAL);
			return;
		}

		bool inserted;
		if (garbage)
			inserted = garbage.Insert(owner, m_fWreckLifetime);

		Print(string.Format("BB_SupportBoxesComponent: %1 handed to the garbage system: inserted=%2 lifetime=%3", owner.GetName(), inserted, m_fWreckLifetime), LogLevel.NORMAL);
	}

	//! Probe below the body for local water; fall back to the ocean when present.
	protected bool SampleWaterHeight(BaseWorld world, vector position, out float height)
	{
		vector probe = Vector(position[0], Math.Min(world.GetOceanBaseHeight(), position[1]) - WATER_PROBE_DEPTH, position[2]);
		vector surface;
		EWaterSurfaceType surfaceType;
		vector waterTransform[4];
		vector extents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, waterTransform, extents))
		{
			height = surface[1];
			return true;
		}

		if (world.IsOcean())
		{
			height = world.GetOceanHeight(position[0], position[2]);
			return true;
		}

		return false;
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;

		if (m_fSunkDepth > 0 && !Replication.IsClient())
		{
			SetEventMask(owner, EntityEvent.FRAME);
			owner.SetFlags(EntityFlags.ACTIVE);
		}

		if (!m_aBoxes)
			return;

		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			Print("BB_SupportBoxesComponent: " + owner.GetName() + " has no dynamic physics body, so no support boxes were added", LogLevel.WARNING);
			return;
		}

		// AddGeom places a geometry relative to the centre of mass, not the model origin.
		vector centerOfMass = physics.GetCenterOfMass();
		BB_BridgeRampComponent ramp = BB_BridgeRampComponent.Cast(owner.FindComponent(BB_BridgeRampComponent));
		foreach (int index, BB_SupportBox box : m_aBoxes)
		{
			vector frame[4];
			Math3D.AnglesToMatrix(Vector(0, box.m_fPitch, 0), frame);
			frame[3] = box.m_vCenter - centerOfMass;
			physics.AddGeom("BB_Support" + index, PhysicsGeom.CreateBox(box.m_vSize), frame, m_sMaterial, EPhysicsLayerPresets.PropNoNavmesh);
			if (ramp)
				ramp.AddEndSupport(physics, "BB_Support" + index, box.m_vCenter);
		}
	}
}
