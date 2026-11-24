[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "A native vehicle follows the shared lift profile, then receives one mass-scaled shove. Optional contact and crash damage.")]
class RV_StraightWallVehicleLiftExperimentComponentClass : RV_StraightWallExperimentComponentClass {}

class RV_StraightWallVehicleLiftExperimentComponent : RV_StraightWallExperimentComponent
{
	[Attribute("{54C3CC22DEBD57BE}Prefabs/Vehicles/Wheeled/S105/S105_beige.et", UIWidgets.ResourceNamePicker, "Native vehicle to measure. The selected project's dependencies must contain it.", "et", category: "Experiment")]
	protected ResourceName m_rVehicle;
	[Attribute("0", UIWidgets.CheckBox, "Use the ocean at the authored wall, without a runway. Place the wall in deep water.", category: "Experiment")]
	protected bool m_bWaterTest;
	[Attribute("0", UIWidgets.CheckBox, "Enable production contact, crash and behind-wall damage. Leave disabled for trajectory measurements.", category: "Experiment")]
	protected bool m_bDamageEnabled;
	[Attribute("0", UIWidgets.EditBox, "Initial speed towards the approaching wall, m/s, applied once after settling. Use a large value to exercise native crash damage.", "0 100 1", category: "Experiment")]
	protected float m_fApproachSpeed;
	protected IEntity m_Vehicle;
	protected float m_fRestY;
	protected float m_fRestBottomY;
	protected float m_fContactBottom;
	protected float m_fFlightTime;
	protected bool m_bLaunched;
	protected bool m_bLanded;
	protected bool m_bContactObserved;

	override protected bool CreateRunway()
	{
		if (!m_bWaterTest) return super.CreateRunway();
		BaseWorld world = GetOwner().GetWorld();
		m_InitialWallCentre[1] = world.GetOceanHeight(m_InitialWallCentre[0], m_InitialWallCentre[2]);
		return world.IsOcean() && world.GetSurfaceY(m_InitialWallCentre[0], m_InitialWallCentre[2]) < m_InitialWallCentre[1] - 5;
	}

	override protected void BeginCycle()
	{
		m_fFocusOffset = 0;
		m_fClock = 0;
		m_Provider.SetRuntimeAvailable(true);
		m_WallCentre = m_InitialWallCentre;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		Math3D.DirectionAndUpMatrix(m_Inward, vector.Up, spawn.Transform);
		spawn.Transform[3] = m_InitialWallCentre + m_Inward * (m_fGravityStartDistance + 10);
		spawn.Transform[3] = spawn.Transform[3] + vector.Up * 1;
		m_Vehicle = GetGame().SpawnEntityPrefab(Resource.Load(m_rVehicle), GetOwner().GetWorld(), spawn);
		if (!m_Vehicle || !m_Vehicle.GetPhysics()) { Reject("native vehicle spawn failed"); return; }
		DamageManagerComponent damage = DamageManagerComponent.Cast(m_Vehicle.FindComponent(DamageManagerComponent));
		if (damage) damage.EnableDamageHandling(m_bDamageEnabled);
		m_bReady = true;
		GetGame().GetCallqueue().CallLater(TriggerWall, 6000, false);
	}

	override protected void TriggerWall()
	{
		if (!m_bReady) return;
		m_fRestY = m_Vehicle.GetOrigin()[1];
		m_fContactBottom = RV_WallLift.ContactBottom(m_Vehicle);
		m_fRestBottomY = RV_WallLift.Bottom(m_Vehicle, m_fContactBottom)[1];
		m_bSettled = true;
		if (m_fApproachSpeed > 0) m_Vehicle.GetPhysics().SetVelocity(-m_Inward * m_fApproachSpeed);
		PrintFormat("RV_VEHICLE_LIFT event=settled prefab=%1 mass=%2 restY=%3 bottomY=%4 staticWall=%5", m_rVehicle, m_Vehicle.GetPhysics().GetMass(), m_fRestY, m_fRestBottomY, m_bStaticWall);
		// A static wall has nothing to trigger: the approach speed is the whole
		// closing speed, so the vehicle must already be moving by now.
		if (m_bStaticWall)
		{
			if (m_fApproachSpeed <= 0) Reject("a static wall needs Approach Speed above zero");
			return;
		}
		if (!m_Motion.TriggerStraightWallMovement()) Reject("motion trigger failed");
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!UpdateWallFrame(timeSlice) || !m_Vehicle) return;
		vector centre;
		float extent = RV_WallLift.Extent(m_Vehicle, m_Inward, centre);
		float gap = vector.Dot(centre - m_WallCentre, m_Inward) - extent;
		float contactDistance = m_FieldSettings.GetContactDistance(m_Provider.GetZoneShape());
		float height = m_Vehicle.GetOrigin()[1] - m_fRestY;
		Physics physics = m_Vehicle.GetPhysics();
		vector velocity = physics.GetVelocity();
		if (m_bSettled && !m_bLanded)
		{
			if (!m_bContactObserved && gap <= contactDistance + 0.3 && gap > -4)
			{
				m_bContactObserved = true;
				PrintFormat("RV_VEHICLE_LIFT event=impact production=1 gap=%1 height=%2 velocity=%3", gap, height, velocity);
				vector bottom = RV_WallLift.Bottom(m_Vehicle, m_fContactBottom);
				float clearance = bottom[1] - RV_WallLift.SurfaceHeight(m_Vehicle, bottom);
				BuoyancyComponent buoyancy = BuoyancyComponent.Cast(m_Vehicle.FindComponent(BuoyancyComponent));
				PrintFormat("RV_VEHICLE_LIFT event=impact_clearance clearance=%1 inWater=%2", clearance, buoyancy && buoyancy.IsInWater());
				DamageManagerComponent impactDamage = DamageManagerComponent.Cast(m_Vehicle.FindComponent(DamageManagerComponent));
				if (impactDamage && impactDamage.GetDefaultHitZone()) PrintFormat("RV_VEHICLE_LIFT event=impact_damage health=%1 destroyed=%2", impactDamage.GetDefaultHitZone().GetHealthScaled(), impactDamage.IsDestroyed());
			}
			if (!m_bLaunched && gap < contactDistance + 1 && gap > -4 && vector.Dot(velocity, m_Inward) > m_fWallSpeed + 0.1)
			{
				m_bLaunched = true;
				PrintFormat("RV_VEHICLE_LIFT event=launch gap=%1 velocity=%2", gap, velocity);
			}
			if (m_bLaunched)
			{
				m_fFlightTime += timeSlice;
				if (m_fFlightTime > 0.2 && RV_WallLift.Bottom(m_Vehicle, m_fContactBottom)[1] <= m_fRestBottomY + 0.1)
				{
					m_bLanded = true;
					PrintFormat("RV_VEHICLE_LIFT event=reference_return production=1 gap=%1 beyondLiftoff=%2 sinceShove=%3 velocity=%4", gap, gap - m_fLiftoffDistance, m_fFlightTime, velocity);
				}
			}
		}
		m_Camera.Focus = m_Vehicle.GetOrigin();
		m_Markers.Clear();
		DrawMarker(contactDistance, 0xFFFF4444, 4);
		DrawMarker(m_fLiftoffDistance, 0xFFFFFF33, 0);
		m_Label.SetText(string.Format("Native vehicle lift | wall %1 m/s | damage enabled %6\nGap %2 m | rise %3 m | launched %4 | returned to entry height %5", m_fWallSpeed, gap, height, m_bLaunched, m_bLanded, m_bDamageEnabled));
		if (m_fClock - m_fLastReport >= 1)
		{
			m_fLastReport = m_fClock;
			PrintFormat("RV_VEHICLE_LIFT event=sample gap=%1 height=%2 velocity=%3 angular=%4 landed=%5", gap, height, velocity, physics.GetAngularVelocity(), m_bLanded);
			DamageManagerComponent damage = DamageManagerComponent.Cast(m_Vehicle.FindComponent(DamageManagerComponent));
			if (damage && damage.GetDefaultHitZone()) PrintFormat("RV_VEHICLE_LIFT event=damage health=%1 destroyed=%2", damage.GetDefaultHitZone().GetHealthScaled(), damage.IsDestroyed());
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Vehicle) SCR_EntityHelper.DeleteEntityAndChildren(m_Vehicle);
		super.OnDelete(owner);
	}
}
