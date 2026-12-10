//! Resolved once from an authored compartment component and the boat's inherited settings.
class CBM_FloodCompartment
{
	CBM_FloodCompartmentComponent m_Region;
	CBM_FloodCompartmentTestComponent m_Test;
	string m_sName;
	vector m_vForcePoint;
	float m_fCapacity;
	float m_fFloodSeconds;
	float m_fDrainSeconds;
	bool m_bEngineRoom;
	bool m_bEngineUnderwater;
	float m_fOvertopExposure;
	float m_fDrySeconds;
	bool m_bWet;
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Damage floods authored hull compartments over time. Uneven flooding produces list and trim.")]
class CBM_FloodingComponentClass : ScriptComponentClass {}

//! Retained floodwater is represented by downward impulses, leaving the native boat tune and
//! rigid-body mass intact. This removes buoyant reserve, not individual native lift points.
//! Only the server changes damage/flood state. The vessel coordinator collects the load
//! wherever the native hull is simulated; kinematic observers keep network movement.
class CBM_FloodingComponent : ScriptComponent
{
	static const int OVERTOP_POINTS = 5;
	static const float WATER_SAMPLE_SECONDS = 0.2;
	static const float EXPOSURE_SMOOTH_SECONDS = 1;
	static const float WATER_PROBE_DEPTH = 20;

	[Attribute("", UIWidgets.Object, "Defaults for every compartment component. Inherit CBM_FloodingDefaults.conf, then override fields here for this boat. Individual volumes can override capacity, rates and tipping strength.", category: "Flooding defaults")]
	protected ref CBM_FloodingSettings m_Settings;
	[Attribute("0", UIWidgets.CheckBox, "Log damage routing and hull-health deltas for live diagnosis.")]
	protected bool m_bDebug;
	//! Only authority needs the authored regions for damage routing and test controls.
	private ref array<ref CBM_FloodCompartment> m_aCompartments = {};
	protected ref array<CBM_CompartmentEngineHitZone> m_aNativeEngines = {};
	protected ref array<float> m_aMirroredEngineHealth = {};

	//! Runtime proxies spawn from the prefab, so world-instance tuning must travel with state.
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<string> m_aNames = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<vector> m_aForcePoints = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aCapacities = {};
	//! Damage shares include machinery; flotation shares contain hull compartments only.
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aBuoyancyCapacities = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<int> m_aEngineRoles = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aEngineShutdown = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aEngineRestart = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected bool m_bEngineFlooded;
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aFloodSeconds = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aDrainSeconds = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aOvertopSeconds = {};
	//! Five model-space points per compartment: centre, then four corners of its entry plane.
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<vector> m_aOvertopPoints = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected float m_fReserveUsed;
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected float m_fSinkMargin;
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected float m_fDefaultFloodSeconds;
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected float m_fDefaultDrainSeconds;
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected bool m_bConfigurationReady;

	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aDamage = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aFlood = {};
	//! Geometry state is server sampled, including for intact and diagnostic-held compartments.
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<int> m_aOvertopped = {};
	[RplProp(onRplName: "OnFloodStateChanged")]
	protected ref array<float> m_aOvertopExposure = {};

	protected SCR_DamageManagerComponent m_DamageManager;
	protected HitZone m_Hull;
	protected VehicleBuoyancyComponent m_Buoyancy;
	protected VehicleControllerComponent m_Controller;
	protected RplComponent m_Rpl;
	protected CBM_ShipMotionComponent m_Motion;
	protected float m_fCapacitySum;
	protected float m_fBuoyancyCapacitySum;
	protected float m_fLastHullHealth;
	protected float m_fReplicationTime;
	protected float m_fWaterSampleTime;
	//! Leaves the engine's flat-patch readings out of overtopping.
	protected ref CBM_OceanReadingGuard m_OvertopGuard = new CBM_OceanReadingGuard();
	protected float m_fOvertopDepth;
	protected float m_fOvertopDryDelay;
	protected bool m_bReady;
	protected bool m_bComponentsReady;
	protected bool m_bStateDirty;
	[RplProp(onRplName: "OnWreckSettled")]
	protected bool m_bWreckSettled;
	protected bool m_bWreckBuoyancyReleased;
	protected float m_fWreckBuoyancySeconds;
	protected float m_fWreckBuoyancyRemaining;
	protected float m_fGroundedSeconds;
	[RplProp()]
	protected bool m_bGrounded;

	bool IsWreckSettled() { return m_bWreckSettled; }
	bool IsWrecked() { return m_DamageManager && m_DamageManager.IsDestroyed(); }
	bool IsGrounded() { return m_bGrounded; }

	protected void UpdateAnchorGrounding(IEntity owner, float timeSlice)
	{
		if (m_Motion && m_Motion.IsOnGround()) m_fGroundedSeconds += timeSlice;
		else m_fGroundedSeconds = 0;
		bool grounded = !IsWrecked() && m_fGroundedSeconds >= 0.5;
		// Brief gaps between contacts must not repeatedly re-engage the anchors.
		if (!IsWrecked() && m_bGrounded && m_Motion && m_Motion.IsOnGround(1000)) grounded = true;
		if (grounded == m_bGrounded) return;
		m_bGrounded = grounded;
		array<PM_BoatAnchorComponent> anchors = {};
		PM_BoatAnchorComponent.GetOnBoat(owner, anchors);
		foreach (PM_BoatAnchorComponent anchor : anchors) anchor.SetGrounded(grounded);
		Replication.BumpMe();
	}

	//! A wreck is settled once the hull's motion has put it to sleep: its flooding is over and its deck lets go.
	protected void UpdateWreck(IEntity owner)
	{
		if (!IsWrecked() || !m_Motion || m_bWreckSettled || !m_Motion.IsAsleep()) return;
		m_bWreckSettled = true;
		OnWreckSettled();
		Replication.BumpMe();
	}

	protected void OnWreckSettled()
	{
		if (!m_bWreckSettled || !m_bReady) return;
		m_Buoyancy.SetHealth(0);
		// Every machine gives a settled wreck the class that supports breakable props, whether or not it simulates the hull.
		SCR_VehicleDamageManagerComponent damage = SCR_VehicleDamageManagerComponent.Cast(m_DamageManager);
		if (damage) damage.TickResponseIndexCheck();
	}

	protected float WreckFloodLoadScale(float timeSlice)
	{
		if (!IsWrecked() || GetTotalFlooding() < 0.999) return 1;
		if (!m_bWreckBuoyancyReleased)
		{
			BaseContainer source = m_Buoyancy.GetComponentSource(GetOwner());
			float buoyancy, loss;
			if (!source || !source.Get("Buoyancy", buoyancy) || !source.Get("BuoyancyLossDestroyed", loss) || loss <= 0) return 1;
			m_bWreckBuoyancyReleased = true;
			m_fWreckBuoyancySeconds = Math.Max(0.01, (1 + buoyancy) / loss);
			m_fWreckBuoyancyRemaining = m_fWreckBuoyancySeconds;
			m_Buoyancy.SetHealth(0);
		}
		// Match the native loss to -1 buoyancy; an instant load removal briefly lifts the hull.
		float scale = m_fWreckBuoyancyRemaining / m_fWreckBuoyancySeconds;
		m_fWreckBuoyancyRemaining = Math.Max(0, m_fWreckBuoyancyRemaining - timeSlice);
		return scale;
	}

	bool IsReady() { return m_bReady; }
	int GetCompartmentCount()
	{
		return m_aNames.Count();
	}
	protected bool ValidIndex(int index) { return index >= 0 && index < GetCompartmentCount(); }
	string GetCompartmentName(int index)
	{
		if (!ValidIndex(index))
			return string.Empty;
		return m_aNames[index];
	}
	vector GetCompartmentPoint(int index)
	{
		if (index < 0 || index >= m_aForcePoints.Count())
			return vector.Zero;
		return m_aForcePoints[index];
	}
	float GetCompartmentCapacity(int index)
	{
		if (index < 0 || index >= m_aCapacities.Count())
			return 0;
		return m_aCapacities[index];
	}
	float GetDamage(int index)
	{
		if (index < 0 || index >= m_aDamage.Count())
			return 0;
		return m_aDamage[index];
	}
	float GetBuoyancyCapacity(int index)
	{
		if (index < 0 || index >= m_aBuoyancyCapacities.Count()) return 0;
		return m_aBuoyancyCapacities[index];
	}
	bool IsEngineCompartment(int index)
	{
		return index >= 0 && index < m_aEngineRoles.Count() && m_aEngineRoles[index] != 0;
	}
	bool IsEngineFlooded() { return m_bReady && m_bEngineFlooded; }
	SCR_EngineHitZone GetNativeEngineHitZone(int index)
	{
		if (index < 0 || index >= m_aNativeEngines.Count()) return null;
		return m_aNativeEngines[index];
	}
	float GetEngineShutdownFraction(int index)
	{
		if (index < 0 || index >= m_aEngineShutdown.Count()) return 1;
		return m_aEngineShutdown[index];
	}
	float GetEngineRestartFraction(int index)
	{
		if (index < 0 || index >= m_aEngineRestart.Count()) return 0;
		return m_aEngineRestart[index];
	}
	float GetFlooding(int index)
	{
		if (index < 0 || index >= m_aFlood.Count())
			return 0;
		return m_aFlood[index];
	}
	//! Set retained water once without changing damage. Normal fill/drain resumes afterwards.
	bool SetCompartmentFlooding(int index, float fraction)
	{
		if (!m_bReady || !CanChangeState() || !ValidIndex(index) || IsWrecked()) return false;
		m_aFlood[index] = Math.Clamp(fraction, 0, 1);
		m_bStateDirty = true;
		UpdateEngineFlooding();
		WakeBody();
		return true;
	}
	float GetFloodSeconds(int index = -1)
	{
		if (index >= 0 && index < m_aFloodSeconds.Count())
			return m_aFloodSeconds[index];
		return m_fDefaultFloodSeconds;
	}
	float GetDrainSeconds(int index = -1)
	{
		if (index >= 0 && index < m_aDrainSeconds.Count())
			return m_aDrainSeconds[index];
		return m_fDefaultDrainSeconds;
	}
	//! True during water contact and the short dry grace period that prevents wave-driven draining.
	bool IsOvertopped(int index)
	{
		return index >= 0 && index < m_aOvertopped.Count() && m_aOvertopped[index] != 0;
	}
	float GetOvertopExposure(int index)
	{
		if (index < 0 || index >= m_aOvertopExposure.Count()) return 0;
		return m_aOvertopExposure[index];
	}
	//! Zero means overtopping is disabled for this compartment.
	float GetOvertopSeconds(int index)
	{
		if (index < 0 || index >= m_aOvertopSeconds.Count()) return 0;
		return m_aOvertopSeconds[index];
	}
	vector GetOvertoppingPoint(int index, int pointIndex)
	{
		int point = index * OVERTOP_POINTS + pointIndex;
		if (!ValidIndex(index) || pointIndex < 0 || pointIndex >= OVERTOP_POINTS || point >= m_aOvertopPoints.Count()) return vector.Zero;
		return m_aOvertopPoints[point];
	}
	CBM_FloodCompartmentComponent GetCompartmentVolume(int index)
	{
		if (!ValidIndex(index))
			return null;
		if (index < m_aCompartments.Count())
			return m_aCompartments[index].m_Region;
		// Clients can lack components added only to the world instance. Their physics uses the
		// replicated configuration above; local geometry is only an optional authoring handle.
		array<Managed> regions = {};
		GetOwner().FindComponents(CBM_FloodCompartmentComponent, regions);
		foreach (Managed component : regions)
		{
			CBM_FloodCompartmentComponent region = CBM_FloodCompartmentComponent.Cast(component);
			if (region.GetSlot() == index)
				return region;
		}
		return null;
	}
	float GetTotalFlooding()
	{
		float total;
		for (int i = 0; i < GetCompartmentCount(); i++)
			total += GetFlooding(i) * GetBuoyancyCapacity(i);
		return total;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FIXEDFRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		// Wait for all components on authority. A JIP proxy may already have its resolved config
		// and state; common component setup must never replace either with local prefab values.
		GetGame().GetCallqueue().CallLater(InitializeCompartments, 0, false);
	}

	protected void InitializeCompartments()
	{
		IEntity owner = GetOwner();
		if (!owner)
			return;
		m_Rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Motion = CBM_ShipMotionComponent.Cast(owner.FindComponent(CBM_ShipMotionComponent));
		m_DamageManager = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		m_Buoyancy = VehicleBuoyancyComponent.Cast(owner.FindComponent(VehicleBuoyancyComponent));
		m_Controller = VehicleControllerComponent.Cast(owner.FindComponent(VehicleControllerComponent));
		if (m_DamageManager)
			m_Hull = m_DamageManager.GetDefaultHitZone();
		if (!m_Hull || !m_Buoyancy || !owner.GetPhysics())
		{
			Print("CBM flooding disabled: requires hull, buoyancy and physics on " + owner.GetName(), LogLevel.ERROR);
			return;
		}
		m_bComponentsReady = true;
		if (!CanChangeState())
		{
			TryFinishInitialization();
			return;
		}
		if (!m_Settings)
			m_Settings = CBM_FloodingSettings.CreateDefaults();
		if (!ReadCompartments())
		{
			Print("CBM flooding disabled on " + owner.GetPrefabData().GetPrefabName(), LogLevel.ERROR);
			return;
		}

		m_fReserveUsed = m_Settings.m_fReserve;
		if (m_fReserveUsed <= 0)
		{
			BaseContainer source = m_Buoyancy.GetComponentSource(owner);
			if (source)
				source.Get("Buoyancy", m_fReserveUsed);
		}
		if (m_fReserveUsed <= 0)
		{
			Print("CBM flooding disabled: author a positive buoyant reserve on " + owner.GetName(), LogLevel.ERROR);
			return;
		}

		m_fSinkMargin = Math.Max(0, m_Settings.m_fSinkMargin);
		m_fDefaultFloodSeconds = Math.Max(0.1, m_Settings.m_fFloodSeconds);
		m_fDefaultDrainSeconds = Math.Max(0.1, m_Settings.m_fDrainSeconds);
		m_fOvertopDepth = Math.Max(0.01, m_Settings.m_fOvertopDepth);
		m_fOvertopDryDelay = Math.Max(0, m_Settings.m_fOvertopDryDelay);
		foreach (CBM_FloodCompartment compartment : m_aCompartments)
		{
			m_aNames.Insert(compartment.m_sName);
			m_aForcePoints.Insert(compartment.m_vForcePoint);
			m_aCapacities.Insert(compartment.m_fCapacity / m_fCapacitySum);
			float buoyancyShare = 0;
			int engineRole = 0;
			if (compartment.m_bEngineRoom) engineRole = 1;
			else if (m_fBuoyancyCapacitySum > 0) buoyancyShare = compartment.m_fCapacity / m_fBuoyancyCapacitySum;
			m_aBuoyancyCapacities.Insert(buoyancyShare);
			m_aEngineRoles.Insert(engineRole);
			m_aFloodSeconds.Insert(compartment.m_fFloodSeconds);
			m_aDrainSeconds.Insert(compartment.m_fDrainSeconds);
			CBM_FloodCompartmentComponent region = compartment.m_Region;
			float shutdown = region.GetEngineShutdownPercentOverride();
			if (shutdown < 0) shutdown = m_Settings.m_fEngineShutdownPercent;
			shutdown = Math.Clamp(shutdown * 0.01, 0.001, 1);
			float restart = region.GetEngineRestartPercentOverride();
			if (restart < 0) restart = m_Settings.m_fEngineRestartPercent;
			restart = Math.Clamp(restart * 0.01, 0, Math.Max(0, shutdown - 0.001));
			m_aEngineShutdown.Insert(shutdown);
			m_aEngineRestart.Insert(restart);
			bool overtopping = m_Settings.m_bOvertopping;
			if (region.GetOvertoppingOverride() >= 0)
				overtopping = region.GetOvertoppingOverride() > 0;
			float overtopSeconds = 0;
			if (overtopping)
			{
				overtopSeconds = region.GetOvertopSecondsOverride();
				if (overtopSeconds <= 0) overtopSeconds = m_Settings.m_fOvertopSeconds;
				overtopSeconds = Math.Max(0.1, overtopSeconds);
			}
			m_aOvertopSeconds.Insert(overtopSeconds);
			vector half = region.GetHalfExtents();
			float height = region.GetOvertopHeight();
			array<vector> points = {Vector(0, height, 0), Vector(-half[0], height, -half[2]), Vector(half[0], height, -half[2]), Vector(-half[0], height, half[2]), Vector(half[0], height, half[2])};
			foreach (vector point : points)
				m_aOvertopPoints.Insert(owner.CoordToLocal(region.CoordToParent(point)));
		}
		m_aDamage.Resize(GetCompartmentCount());
		m_aFlood.Resize(GetCompartmentCount());
		m_aOvertopped.Resize(GetCompartmentCount());
		m_aOvertopExposure.Resize(GetCompartmentCount());
		// Sample before the first flood tick, including boats spawned already below the surface.
		m_fWaterSampleTime = WATER_SAMPLE_SECONDS;
		m_bConfigurationReady = true;
		TryFinishInitialization();
		m_fLastHullHealth = m_Hull.GetMaxHealth();
		m_DamageManager.GetOnDamage().Insert(OnBoatDamage);
		ReconcileNativeEngineHealth();
		Replication.BumpMe();
	}

	//! Called after common setup and after replication. Neither arrival order nor a partial
	//! config/state delivery may start owner prediction with missing or prefab-derived tuning.
	protected void TryFinishInitialization()
	{
		if (m_bReady || !m_bComponentsReady || !m_bConfigurationReady)
			return;
		int count = GetCompartmentCount();
		if (count == 0 || m_aForcePoints.Count() != count || m_aCapacities.Count() != count || m_aFloodSeconds.Count() != count || m_aDrainSeconds.Count() != count || m_aDamage.Count() != count || m_aFlood.Count() != count || m_fReserveUsed <= 0 || m_fDefaultFloodSeconds <= 0 || m_fDefaultDrainSeconds <= 0)
			return;
		if (m_aOvertopSeconds.Count() != count || m_aOvertopPoints.Count() != count * OVERTOP_POINTS || m_aOvertopped.Count() != count || m_aOvertopExposure.Count() != count)
			return;
		if (m_aBuoyancyCapacities.Count() != count || m_aEngineRoles.Count() != count || m_aEngineShutdown.Count() != count || m_aEngineRestart.Count() != count)
			return;
		for (int i = 0; i < count; i++)
		{
			if (m_aCapacities[i] <= 0 || m_aFloodSeconds[i] <= 0 || m_aDrainSeconds[i] <= 0)
				return;
		}
		if (!BindNativeEngines())
			return;
		m_bReady = true;
		RestoreNativeBuoyancy();
		OnWreckSettled();
		WakeBody();
		UpdateEngineDrowning();
	}

	//! Each Engine compartment requires one native zone with model FireGeo colliders.
	//! Compartment boxes route hull impacts; colliders receive direct machinery hits. Replication
	//! also reaches predicting owners.
	protected bool BindNativeEngines()
	{
		m_aNativeEngines.Clear();
		m_aMirroredEngineHealth.Clear();
		m_aNativeEngines.Resize(GetCompartmentCount());
		m_aMirroredEngineHealth.Resize(GetCompartmentCount());
		bool valid = true;
		array<HitZone> zones = {};
		m_DamageManager.GetAllHitZones(zones);
		foreach (HitZone zone : zones)
		{
			CBM_CompartmentEngineHitZone engine = CBM_CompartmentEngineHitZone.Cast(zone);
			if (!engine) continue;
			int slot = engine.GetCompartmentSlot();
			if (!ValidIndex(slot) || !IsEngineCompartment(slot) || m_aNativeEngines[slot])
			{
				Print(string.Format("CBM engine hitzone %1 requires a unique Engine compartment slot; configured slot=%2", engine.GetName(), slot), LogLevel.ERROR);
				valid = false;
				continue;
			}
			if (!engine.HasColliderNodes())
			{
				Print(string.Format("CBM engine hitzone %1 requires a model FireGeo collider for direct hits", engine.GetName()), LogLevel.ERROR);
				valid = false;
			}
			m_aNativeEngines[slot] = engine;
			m_aMirroredEngineHealth[slot] = 1;
		}
		for (int slot = 0; slot < GetCompartmentCount(); slot++)
		{
			if (IsEngineCompartment(slot) && !m_aNativeEngines[slot])
			{
				Print(string.Format("CBM Engine compartment slot %1 on %2 requires a CBM_CompartmentEngineHitZone and model FireGeo collider", slot, GetOwner().GetName()), LogLevel.ERROR);
				valid = false;
			}
		}
		if (!valid)
			return false;
		foreach (CBM_CompartmentEngineHitZone boundEngine : m_aNativeEngines)
		{
			if (boundEngine) boundEngine.UpdateEngineState();
		}
		return true;
	}

	//! Preserve direct native engine writes before hull reconciliation can mirror over them.
	//! Apply only the change not already represented by the hull's damage or repair, then update
	//! the hull baseline so a targeted engine change cannot be distributed a second time.
	protected void ReconcileNativeEngineHealth(bool hasPosition = false, vector worldPoint = vector.Zero)
	{
		if (!m_bReady || !CanChangeState()) return;
		array<float> nativeHealth = {};
		array<float> nativeChanges = {};
		nativeHealth.Resize(m_aNativeEngines.Count());
		nativeChanges.Resize(m_aNativeEngines.Count());
		for (int snapshotIndex = 0; snapshotIndex < m_aNativeEngines.Count(); snapshotIndex++)
		{
			CBM_CompartmentEngineHitZone snapshotEngine = m_aNativeEngines[snapshotIndex];
			if (!snapshotEngine) continue;
			nativeHealth[snapshotIndex] = Math.Clamp(snapshotEngine.GetHealthScaled(), 0, 1);
			nativeChanges[snapshotIndex] = nativeHealth[snapshotIndex] - m_aMirroredEngineHealth[snapshotIndex];
		}
		bool fullHullRepair = m_Hull.GetHealth() >= m_Hull.GetMaxHealth() && m_Hull.GetHealth() > m_fLastHullHealth;
		ObserveHullHealth(hasPosition, worldPoint);
		if (fullHullRepair || m_Hull.GetHealth() <= 0 || m_DamageManager.IsDestroyed())
		{
			// A wreck cannot be revived through an engine-only repair. Exact full hull repair
			// likewise wins over any stale native engine damage sampled in the same update.
			for (int resetIndex = 0; resetIndex < m_aNativeEngines.Count(); resetIndex++)
				if (m_aNativeEngines[resetIndex]) SetDamage(resetIndex, GetDamage(resetIndex));
			return;
		}
		for (int index = 0; index < m_aNativeEngines.Count(); index++)
		{
			CBM_CompartmentEngineHitZone engine = m_aNativeEngines[index];
			if (!engine) continue;
			float change = nativeChanges[index];
			if (Math.AbsFloat(change) < 0.00001) continue;
			float current = 1 - GetDamage(index);
			float hullChange = current - (nativeHealth[index] - change);
			// Simultaneous hull and engine repairs may describe the same recovery. A change
			// in the opposite direction is independent: a new hull hit must survive a repair.
			if (change > 0) change = Math.Max(0, change - Math.Max(0, hullChange));
			else change = Math.Min(0, change - Math.Min(0, hullChange));
			float health = Math.Clamp(current + change, 0, 1);
			float delta = health - current;
			SetDamage(index, 1 - health);
			float hullHealth = Math.Clamp(m_Hull.GetHealth() + delta * GetCompartmentCapacity(index) * m_Hull.GetMaxHealth(), 0, m_Hull.GetMaxHealth());
			m_Hull.SetHealth(hullHealth);
			m_fLastHullHealth = m_Hull.GetHealth();
			if (m_Hull.GetHealth() <= 0 || m_DamageManager.IsDestroyed())
			{
				ObserveHullHealth(false, vector.Zero);
				return;
			}
		}
	}

	//! Only this boat's components participate; carried boats own their own regions.
	protected bool ReadCompartments()
	{
		array<Managed> volumes = {};
		GetOwner().FindComponents(CBM_FloodCompartmentComponent, volumes);
		if (volumes.IsEmpty())
		{
			Print("CBM flooding: no compartment components on the boat", LogLevel.ERROR);
			return false;
		}
		m_aCompartments.Resize(volumes.Count());
		m_fCapacitySum = 0;
		m_fBuoyancyCapacitySum = 0;
		vector center = GetOwner().GetPhysics().GetCenterOfMass();
		foreach (Managed volume : volumes)
		{
			CBM_FloodCompartmentComponent region = CBM_FloodCompartmentComponent.Cast(volume);
			int slot = region.GetSlot();
			if (slot < 0 || slot >= volumes.Count() || m_aCompartments[slot])
			{
				Print(string.Format("CBM flooding: invalid or repeated slot=%1 volume=%2 count=%3", slot, region.GetDisplayName(), volumes.Count()), LogLevel.ERROR);
				return false;
			}
			vector extents = region.GetHalfExtents();
			for (int axis = 0; axis < 3; axis++)
			{
				if (extents[axis] <= 0 || region.GetScale() <= 0)
				{
					Print(string.Format("CBM flooding: compartment %1 needs positive half extents and scale, has %2 and %3", region.GetDisplayName(), extents, region.GetScale()), LogLevel.ERROR);
					return false;
				}
			}
			CBM_FloodCompartment compartment = new CBM_FloodCompartment();
			compartment.m_Region = region;
			compartment.m_Test = region.GetTestControls();
			compartment.m_bEngineRoom = region.IsEngineCompartment();
			compartment.m_sName = region.GetDisplayName();
			compartment.m_fCapacity = region.GetCapacityOverride();
			if (compartment.m_fCapacity <= 0)
				compartment.m_fCapacity = m_Settings.m_fCapacity;
			if (compartment.m_fCapacity <= 0)
			{
				Print("CBM flooding: compartment " + compartment.m_sName + " needs a positive capacity", LogLevel.ERROR);
				return false;
			}
			compartment.m_fFloodSeconds = region.GetFloodSecondsOverride();
			if (compartment.m_fFloodSeconds <= 0)
				compartment.m_fFloodSeconds = m_Settings.m_fFloodSeconds;
			compartment.m_fFloodSeconds = Math.Max(0.1, compartment.m_fFloodSeconds);
			compartment.m_fDrainSeconds = region.GetDrainSecondsOverride();
			if (compartment.m_fDrainSeconds <= 0)
				compartment.m_fDrainSeconds = m_Settings.m_fDrainSeconds;
			compartment.m_fDrainSeconds = Math.Max(0.1, compartment.m_fDrainSeconds);
			float listStrength = region.GetListStrengthOverride();
			if (listStrength < 0)
				listStrength = m_Settings.m_fListStrength;
			float trimStrength = region.GetTrimStrengthOverride();
			if (trimStrength < 0)
				trimStrength = m_Settings.m_fTrimStrength;
			vector regionTransform[4];
			region.GetWorldTransform(regionTransform);
			vector offset = GetOwner().CoordToLocal(regionTransform[3]) - center;
			// A tall damage volume must not put retained water above the hull's center of mass.
			// Strength controls only torque. The same total downforce still removes flotation.
			compartment.m_vForcePoint = center + Vector(offset[0] * Math.Max(0, listStrength), 0, offset[2] * Math.Max(0, trimStrength));
			m_aCompartments[slot] = compartment;
			m_fCapacitySum += compartment.m_fCapacity;
			if (!compartment.m_bEngineRoom) m_fBuoyancyCapacitySum += compartment.m_fCapacity;
		}
		// Engine compartments take no buoyancy: without a Hull compartment the boat could never sink.
		if (m_fBuoyancyCapacitySum <= 0)
		{
			Print("CBM flooding: needs at least one Hull compartment", LogLevel.ERROR);
			return false;
		}
		return true;
	}

	//! Called after the native damage manager has updated buoyancy, and once on initialization.
	//! Engine failure, crew ejection, destruction effects and wreck collision remain native.
	void RestoreNativeBuoyancy()
	{
		if (m_bReady && m_Buoyancy && !m_bWreckSettled && !m_bWreckBuoyancyReleased)
			m_Buoyancy.SetHealth(1);
	}

	protected bool CanChangeState()
	{
		return !Replication.IsClient() && (!m_Rpl || !m_Rpl.IsProxy());
	}
	//! The compartment a localized hull hit at this point damages first, or -1. Hull and Engine
	//! boxes are alike. A bounded Hull uses the nearest box when none contains the impact; a stock
	//! Hull leaves that loss unassigned.
	int FindCompartment(vector worldPoint)
	{
		return FindNextCompartment(worldPoint, null, CBM_CompartmentHullHitZone.Cast(m_Hull) != null);
	}

	//! Nearest compartment not yet charged: boxes containing the point first, then, if outside is
	//! set, the others by distance. Where boxes tie, the one whose centre is closest wins.
	protected int FindNextCompartment(vector worldPoint, array<int> charged, bool outside)
	{
		int selected = -1;
		float distance = float.MAX;
		float centre = float.MAX;
		for (int i = 0; i < m_aCompartments.Count(); i++)
		{
			CBM_FloodCompartment compartment = m_aCompartments[i];
			if (!compartment || !compartment.m_Region || (charged && charged.Contains(i)))
				continue;
			float candidate = 0;
			if (!compartment.m_Region.ContainsWorldPoint(worldPoint))
			{
				if (!outside)
					continue;
				candidate = compartment.m_Region.DistanceSqToWorldPoint(worldPoint);
			}
			float candidateCentre = vector.DistanceSq(compartment.m_Region.GetOrigin(), worldPoint);
			if (candidate < distance || (candidate == distance && candidateCentre < centre))
			{
				selected = i;
				distance = candidate;
				centre = candidateCentre;
			}
		}
		return selected;
	}

	//! Returns unconsumed damage as a fraction of native maximum hull health.
	protected float ConsumeCompartmentDamage(int index, float lostShare)
	{
		float capacity = GetCompartmentCapacity(index);
		if (capacity <= 0 || lostShare <= 0) return lostShare;
		float remaining = (1 - GetDamage(index)) * capacity;
		float consumed = Math.Min(lostShare, remaining);
		float next = GetDamage(index) + consumed / capacity;
		if (remaining - consumed <= 0.0000001) next = 1;
		SetDamage(index, next);
		return Math.Max(0, lostShare - consumed);
	}

	//! HP beyond the struck compartment's remaining share passes to the next nearest compartment
	//! until spent, so a large hit, or further hits on an exhausted one, breach its neighbours.
	protected void DistributeLocalizedDamage(vector worldPoint, float lostShare)
	{
		array<int> charged = {};
		int index = FindCompartment(worldPoint);
		while (index >= 0 && lostShare > 0)
		{
			charged.Insert(index);
			lostShare = ConsumeCompartmentDamage(index, lostShare);
			// A remainder within the exhaustion tolerance is rounding, not a breach.
			if (lostShare <= 0.0000001)
				return;
			index = FindNextCompartment(worldPoint, charged, true);
		}
	}

	protected void OnBoatDamage(notnull BaseDamageContext context)
	{
		if (!m_bReady || !CanChangeState())
			return;
		int compartment = -1;
		// Native collision and damage-over-time can have an empty position. Do not turn that
		// sentinel into an arbitrary compartment, including when the vessel is near world zero.
		bool hasPosition = context.hitPosition != vector.Zero && context.damageType != EDamageType.COLLISION;
		if (hasPosition)
			compartment = FindCompartment(context.hitPosition);
		if (m_bDebug)
			Print(string.Format("CBM flooding hit: type=%1 raw=%2 previous=%3 current=%4 compartment=%5 localized=%6", context.damageType, context.damageValue, m_fLastHullHealth, m_Hull.GetHealth(), compartment, hasPosition), LogLevel.DEBUG);
		ReconcileNativeEngineHealth(hasPosition, context.hitPosition);
	}

	//! Reconcile repairs or direct health writes before another native hit changes the hull.
	//! Otherwise a repair and hit in the same fixed frame can cancel in the sampled health delta
	//! and leave the previous compartment damaged while the newly struck compartment stays dry.
	void ReconcileHullHealth()
	{
		if (!m_bReady || !CanChangeState()) return;
		ReconcileNativeEngineHealth();
	}

	//! Set compartment health without redistributing hull changes into untargeted machinery.
	//! Negative values leave that role alone. Water changes normally; wrecks cannot be revived.
	bool SetCompartmentHealth(float hullHealth, float engineHealth, bool damageOnly = false)
	{
		if (!m_bReady || !CanChangeState() || m_DamageManager.IsDestroyed()) return false;
		ReconcileHullHealth();
		float remainingHealth;
		bool changed;
		for (int index = 0; index < GetCompartmentCount(); index++)
		{
			float health = hullHealth;
			if (IsEngineCompartment(index)) health = engineHealth;
			float damage = GetDamage(index);
			if (health >= 0)
			{
				float target = 1 - Math.Clamp(health, 0, 1);
				if (damageOnly) target = Math.Max(damage, target);
				if (target != damage) changed = true;
				damage = target;
				SetDamage(index, damage);
			}
			remainingHealth += (1 - damage) * GetCompartmentCapacity(index);
		}
		if (changed)
		{
			m_Hull.SetHealth(m_Hull.GetMaxHealth() * Math.Clamp(remainingHealth, 0, 1));
			m_fLastHullHealth = m_Hull.GetHealth();
		}
		return true;
	}

	//! The shared hull repair pool excludes machinery, which has its own native repair action.
	//! Uses replicated health and shares so clients can also decide whether to show the action.
	float GetHullRepairableHealth()
	{
		if (!m_bReady || !m_Hull || m_Hull.GetHealth() <= 0 || m_DamageManager.IsDestroyed()) return 0;
		float engineDamage;
		for (int index = 0; index < GetCompartmentCount(); index++)
			if (IsEngineCompartment(index)) engineDamage += GetDamage(index) * GetCompartmentCapacity(index);
		return Math.Max(0, m_Hull.GetMaxHealth() - m_Hull.GetHealth() - engineDamage * m_Hull.GetMaxHealth());
	}

	//! Any hull repair point can restore this pool. Its location does not select a compartment.
	//! Reconcile before healing, then consume the gain here so ordinary native hull healing
	//! cannot distribute it to the linked engines a second time. Retained water is untouched.
	void RepairHullCompartments(float healthPoints)
	{
		if (!m_bReady || !CanChangeState() || healthPoints <= 0) return;
		ReconcileHullHealth();
		float healable = GetHullRepairableHealth();
		float heal = Math.Min(healthPoints, healable);
		if (heal <= 0) return;
		float retained = Math.Max(0, 1 - heal / healable);
		for (int index = 0; index < GetCompartmentCount(); index++)
			if (!IsEngineCompartment(index)) SetDamage(index, GetDamage(index) * retained);
		m_Hull.SetHealth(Math.Min(m_Hull.GetMaxHealth(), m_Hull.GetHealth() + heal));
		m_fLastHullHealth = m_Hull.GetHealth();
	}

	//! Damage context supplies location, never damage quantity: its raw value can precede armor
	//! modifiers. Polling the same health baseline also catches DOT and direct SetHealth calls.
	protected void ObserveHullHealth(bool hasPosition, vector worldPoint)
	{
		float health = m_Hull.GetHealth();
		float delta = m_fLastHullHealth - health;
		m_fLastHullHealth = health;
		float maxHealth = m_Hull.GetMaxHealth();
		if (maxHealth <= 0)
			return;

		if (health <= 0 || m_DamageManager.IsDestroyed())
		{
			for (int deadIndex = 0; deadIndex < GetCompartmentCount(); deadIndex++)
				SetDamage(deadIndex, 1);
		}
		else if (delta > 0)
		{
			if (hasPosition)
				DistributeLocalizedDamage(worldPoint, delta / maxHealth);
			else
				DistributeUnlocatedDamage(delta / maxHealth);
		}
		else if (delta < 0)
		{
			float damagedShare;
			for (int damageIndex = 0; damageIndex < GetCompartmentCount(); damageIndex++)
				damagedShare += GetDamage(damageIndex) * GetCompartmentCapacity(damageIndex);
			if (damagedShare > 0)
			{
				float retained = Math.Max(0, 1 + delta / (maxHealth * damagedShare));
				// Full native repair must seal exactly; accumulated float roundoff must not
				// leave a microscopic breach that keeps underwater drainage locked forever.
				if (health >= maxHealth) retained = 0;
				for (int repairIndex = 0; repairIndex < GetCompartmentCount(); repairIndex++)
					SetDamage(repairIndex, GetDamage(repairIndex) * retained);
			}
		}
	}

	//! Without an impact point there is no spatial selection. All roles share this loss in
	//! proportion to their remaining native-health capacity; saturated regions consume none.
	protected void DistributeUnlocatedDamage(float lostShare)
	{
		float remainingShare;
		for (int i = 0; i < GetCompartmentCount(); i++)
			remainingShare += (1 - GetDamage(i)) * GetCompartmentCapacity(i);
		if (remainingShare <= 0) return;
		float fraction = Math.Min(1, lostShare / remainingShare);
		for (int index = 0; index < GetCompartmentCount(); index++)
			ConsumeCompartmentDamage(index, (1 - GetDamage(index)) * GetCompartmentCapacity(index) * fraction);
	}

	protected void SetDamage(int index, float value)
	{
		value = Math.Clamp(value, 0, 1);
		if (m_aDamage[index] != value)
		{
			m_aDamage[index] = value;
			m_bStateDirty = true;
		}
		if (index < m_aNativeEngines.Count() && m_aNativeEngines[index])
		{
			CBM_CompartmentEngineHitZone engine = m_aNativeEngines[index];
			if (engine.GetHealthScaled() != 1 - value)
				engine.SetHealthScaled(1 - value);
			m_aMirroredEngineHealth[index] = engine.GetHealthScaled();
		}
	}

	//! Server-side scenario/test helper: native TRUE damage at the center of a damage region.
	//! Health, destruction and damage invokers all pass through the real damage manager.
	bool DamageCompartment(int index, float healthPoints)
	{
		if (!m_bReady || !CanChangeState() || !ValidIndex(index))
			return false;
		CBM_FloodCompartment compartment = m_aCompartments[index];
		vector regionTransform[4];
		compartment.m_Region.GetWorldTransform(regionTransform);
		return DamageAtPosition(regionTransform[3], healthPoints);
	}

	//! Server-side native TRUE damage at an explicit impact point. Region selection is exactly
	//! the same as gameplay damage; a helper does not bypass overlaps or saturated compartments.
	//! World zero is rejected because native damage uses it as the missing-position sentinel.
	bool DamageAtPosition(vector worldPoint, float healthPoints)
	{
		if (!m_bReady || !CanChangeState() || worldPoint == vector.Zero || healthPoints <= 0 || m_Hull.GetHealth() <= 0)
			return false;
		vector hit[3];
		hit[0] = worldPoint;
		hit[1] = "0 -1 0";
		hit[2] = "0 1 0";
		// Native handling caps an individual damage context at 65,535 HP. Large ships
		// need several ordinary contexts for a full-compartment authoring/test action.
		float remaining = healthPoints;
		while (remaining > 0 && m_Hull.GetHealth() > 0)
		{
			float amount = Math.Min(remaining, 60000);
			float before = m_Hull.GetHealth();
			SCR_DamageContext context = new SCR_DamageContext(EDamageType.TRUE, amount, hit, GetOwner(), m_Hull, Instigator.CreateInstigator(null), null, -1, -1);
			m_DamageManager.HandleDamage(context);
			remaining -= amount;
			if (m_Hull.GetHealth() >= before) break;
		}
		return true;
	}

	//! The native query expects a submerged probe. Start below both the entry point and sea level;
	//! the ocean fallback also includes waves. This runs only on the server, never owner prediction.
	bool SampleWaterHeight(vector point, out float height)
	{
		BaseWorld world = GetOwner().GetWorld();
		vector probe = Vector(point[0], Math.Min(world.GetOceanBaseHeight(), point[1]) - WATER_PROBE_DEPTH, point[2]);
		vector surface;
		EWaterSurfaceType surfaceType;
		vector waterTransform[4];
		vector extents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, waterTransform, extents))
		{
			height = surface[1];
			return true;
		}
		if (!world.IsOcean()) return false;
		height = world.GetOceanHeight(point[0], point[2]);
		return true;
	}

	protected void UpdateOvertopping(float timeSlice)
	{
		m_fWaterSampleTime += timeSlice;
		if (m_fWaterSampleTime < WATER_SAMPLE_SECONDS) return;
		float elapsed = m_fWaterSampleTime;
		m_fWaterSampleTime = 0;
		BaseWorld world = GetOwner().GetWorld();
		for (int i = 0; i < GetCompartmentCount(); i++)
		{
			if (GetOvertopSeconds(i) <= 0) continue;
			CBM_FloodCompartment compartment = m_aCompartments[i];
			float exposure = 0;
			bool wet = false;
			bool read = false;
			for (int pointIndex = 0; pointIndex < OVERTOP_POINTS; pointIndex++)
			{
				vector point = GetOwner().CoordToParent(GetOvertoppingPoint(i, pointIndex));
				float water;
				if (!SampleWaterHeight(point, water))
				{
					read = true;
					continue;
				}
				if (m_OvertopGuard.Suspect(world, water)) continue;
				read = true;
				float depth = water - point[1];
				if (depth <= 0) continue;
				wet = true;
				exposure += Math.Clamp(depth / m_fOvertopDepth, 0, 1) / OVERTOP_POINTS;
			}
			// Every reading a fault: keep the compartment as it was until the sea reads true again.
			if (!read) continue;
			compartment.m_bWet = wet;
			if (wet)
			{
				compartment.m_fDrySeconds = 0;
				compartment.m_fOvertopExposure += (exposure - compartment.m_fOvertopExposure) * Math.Min(1, elapsed / EXPOSURE_SMOOTH_SECONDS);
			}
			else
			{
				compartment.m_fDrySeconds = Math.Min(m_fOvertopDryDelay, compartment.m_fDrySeconds + elapsed);
				// Emerging stops ingress at once; dry grace only holds drainage closed.
				compartment.m_fOvertopExposure = 0;
			}
			int overtopped = 0;
			if (wet || (IsOvertopped(i) && compartment.m_fDrySeconds < m_fOvertopDryDelay)) overtopped = 1;
			// Keep network churn bounded while an exposure settles toward its asymptote.
			float reportedExposure = Math.Round(compartment.m_fOvertopExposure * 1000) / 1000.0;
			if (m_aOvertopped[i] != overtopped || m_aOvertopExposure[i] != reportedExposure)
			{
				m_aOvertopped[i] = overtopped;
				m_aOvertopExposure[i] = reportedExposure;
				m_bStateDirty = true;
			}
		}
	}

	//! Separate water levels keep the native drowning source stable near the threshold.
	//! Native drowning recovery only permits a deliberate restart.
	protected void UpdateEngineFlooding()
	{
		bool flooded;
		for (int i = 0; i < m_aCompartments.Count(); i++)
		{
			CBM_FloodCompartment compartment = m_aCompartments[i];
			if (!compartment.m_bEngineRoom) continue;
			if (GetFlooding(i) >= GetEngineShutdownFraction(i)) compartment.m_bEngineUnderwater = true;
			else if (GetFlooding(i) <= GetEngineRestartFraction(i)) compartment.m_bEngineUnderwater = false;
			flooded = flooded || compartment.m_bEngineUnderwater;
		}
		if (flooded != m_bEngineFlooded)
		{
			m_bEngineFlooded = flooded;
			m_bStateDirty = true;
		}
		UpdateEngineDrowning();
	}

	void UpdateEngineDrowning()
	{
		if (m_bReady && m_Controller)
			m_Controller.CBM_UpdateEngineDrowning();
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (!m_bReady || !CanChangeState() || timeSlice <= 0)
			return;
		UpdateAnchorGrounding(owner, timeSlice);
		UpdateWreck(owner);
		if (m_bWreckSettled) return;
		ReconcileHullHealth();
		UpdateOvertopping(timeSlice);
		// Native destruction owns the wreck's target and releases diagnostic water holds.
		// Otherwise an enabled test can undo ObserveHullHealth's full-damage state each tick
		// and keep a destroyed hull permanently afloat with held-empty compartments.
		bool destroyed = m_Hull.GetHealth() <= 0 || m_DamageManager.IsDestroyed();
		bool changed;
		for (int i = 0; i < GetCompartmentCount(); i++)
		{
			float current = GetFlooding(i);
			// Opt-in diagnostic controls live on the authored region. Only this authority
			// consumes them; ordinary flood replication supplies the result to every client.
			CBM_FloodCompartmentTestComponent test = m_aCompartments[i].m_Test;
			float testDamage, testWater;
			bool writeWater, holdWater;
			if (!destroyed && test && test.ReadState(testDamage, testWater, writeWater, holdWater))
			{
				SetDamage(i, testDamage);
				if (writeWater || holdWater)
				{
					if (current != testWater)
						changed = true;
					current = testWater;
					m_aFlood[i] = current;
				}
				if (holdWater)
					continue;
			}
			float target = GetDamage(i);
			float next = current;
			if (target > current)
				next = Math.Min(target, current + timeSlice / GetFloodSeconds(i));
			else if (target < current && (target == 0 || !IsOvertopped(i)))
				next = Math.Max(target, current - timeSlice / GetDrainSeconds(i));
			// Any remaining damage blocks drainage while overtopped. Full repair seals the
			// compartment even underwater; clearing the entry plane restores normal drainage.
			CBM_FloodCompartment compartment = m_aCompartments[i];
			if (target > 0 && compartment.m_bWet && GetOvertopSeconds(i) > 0)
				next = Math.Min(1, next + timeSlice * target * compartment.m_fOvertopExposure / GetOvertopSeconds(i));
			if (next == current)
				continue;
			m_aFlood[i] = next;
			changed = true;
		}
		// Include diagnostic-held water: its per-compartment continue must not skip shutdown.
		UpdateEngineFlooding();
		if (changed)
		{
			m_bStateDirty = true;
			WakeBody();
		}
		m_fReplicationTime += timeSlice;
		if (m_bStateDirty && m_fReplicationTime >= 0.1)
		{
			m_fReplicationTime = 0;
			m_bStateDirty = false;
			Replication.BumpMe();
		}
	}

	protected void OnFloodStateChanged()
	{
		TryFinishInitialization();
		if (m_bReady)
		{
			WakeBody();
			UpdateEngineDrowning();
		}
	}
	protected void WakeBody()
	{
		if (m_bWreckSettled || !m_Motion) return;
		if (CanChangeState()) m_Motion.WakeForFlooding();
		else m_Motion.Wake();
	}

	void ContributeMotion(CBM_VesselStep step)
	{
		if (!m_bReady || m_bWreckSettled) return;
		UpdateEngineDrowning();
		float timeSlice = step.Seconds * WreckFloodLoadScale(step.Seconds);
		if (timeSlice <= 0) return;
		float total = GetTotalFlooding();
		if (total <= 0)
			return;
		vector gravityImpulse = step.Gravity * (step.Mass * timeSlice);
		for (int i = 0; i < GetCompartmentCount(); i++)
		{
			float loss = GetFlooding(i) * GetBuoyancyCapacity(i) * m_fReserveUsed;
			if (loss <= 0)
				continue;
			vector offset = GetCompartmentPoint(i) - step.Center;
			vector point = step.Pose[3] + step.Pose[0] * offset[0] + step.Pose[1] * offset[1] + step.Pose[2] * offset[2];
			step.AddImpulseAt(point, gravityImpulse * loss);
		}
		// At full flooding, reserve cancellation alone leaves a deeply submerged hull neutral.
		// A small smoothly introduced central margin sinks it without adding a sudden list.
		float margin = m_fSinkMargin * Math.Clamp((total - 0.75) * 4, 0, 1);
		if (margin > 0)
			step.AddImpulse(gravityImpulse * margin);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(InitializeCompartments);
		}
		if (m_DamageManager)
			m_DamageManager.GetOnDamage().Remove(OnBoatDamage);
		super.OnDelete(owner);
	}
}
