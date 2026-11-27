//! Real native engine, water queries, damage and replication. The boat is pinned for isolation;
//! production flooding owns water flow, engine inhibition and compartment damage routing.
class CBMC_EngineFloodCheck : CBMC_Check
{
	static const float EPSILON = 0.015;
	protected CBM_FloodingComponent m_Flooding;
	protected CarControllerComponent m_Controller;
	protected SCR_VehicleDamageManagerComponent m_DamageManager;
	protected VehicleWheeledSimulation m_Simulation;
	protected SCR_EngineHitZone m_NativeEngine;
	protected CBM_EngineAirIntakeComponent m_AirIntake;
	protected HitZone m_Hull;
	protected ref array<CBM_FloodCompartmentTestComponent> m_aTests = {};
	protected int m_iEngine = -1;
	protected int m_iOuter = -1;
	protected int m_iOverlap = -1;
	protected ref array<float> m_aDamageSnapshot = {};
	protected vector m_vOverlapPoint;
	protected float m_fOverlapHP;
	protected float m_fNativeBefore;
	protected vector m_vEngineOriginal;
	protected bool m_bEngineMoved;
	protected vector m_aOriginal[4];
	protected vector m_aPose[4];
	protected bool m_bHaveOriginal;
	protected bool m_bObserver;
	protected string m_sStage = "dry";
	protected float m_fStageStart;
	protected float m_fStageSeconds = 3;
	protected float m_fBefore;
	protected float m_fDryWater;
	protected float m_fMiddleWater;
	protected float m_fOuterHP;
	protected float m_fEngineHP;
	//! Saturating both regions of a two-region boat also destroys its entire native Hull.
	protected bool m_bTwoRegionHull;
	protected bool m_bStarted;
	protected bool m_bClientMiddle;
	protected bool m_bClientReleased;
	protected bool m_bClientRestart;
	protected bool m_bClientIngress;
	protected bool m_bClientRepair;
	protected float m_fClientRepairWater = -1;
	protected bool m_bClientWaterSequence;
	protected bool m_bClientMechanicalFailure;
	protected bool m_bClientMechanicalRepair;
	protected bool m_bClientAirFailure;
	protected bool m_bClientDrowningOverlap;
	protected float m_fEngineRepairHullBefore;

	override bool RunsOnClients() { return true; }
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient()) return 2;
		return super.GetCalmSeconds();
	}
	override protected bool ReadCheckArguments()
	{
		m_bObserver = System.IsCLIParam("cbmcEngineFloodObserver");
		return true;
	}
	override protected void Begin()
	{
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		m_Controller = CarControllerComponent.Cast(m_Boat.FindComponent(CarControllerComponent));
		m_DamageManager = SCR_VehicleDamageManagerComponent.Cast(m_Boat.FindComponent(SCR_VehicleDamageManagerComponent));
		m_AirIntake = CBM_EngineAirIntakeComponent.Cast(m_Boat.FindComponent(CBM_EngineAirIntakeComponent));
		if (m_Controller) m_Simulation = m_Controller.GetSimulation();
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
		if (damage) m_Hull = damage.GetDefaultHitZone();
		if (!m_Flooding || !m_Flooding.IsReady() || !m_Controller || !m_Hull)
		{
			Fail("requires_ready_flooding_and_native_engine");
			return;
		}
		float buoyancy;
		float healthShare;
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
		{
			if (m_Flooding.IsEngineCompartment(slot)) m_iEngine = slot;
			else if (m_iOuter < 0) m_iOuter = slot;
			buoyancy += m_Flooding.GetBuoyancyCapacity(slot);
			healthShare += m_Flooding.GetCompartmentCapacity(slot);
			if (Replication.IsClient()) continue;
			CBM_FloodCompartmentComponent volume = m_Flooding.GetCompartmentVolume(slot);
			CBM_FloodCompartmentTestComponent test;
			if (volume) test = volume.GetTestControls();
			if (!test)
			{
				Fail("every_volume_needs_test_component");
				return;
			}
			m_aTests.Insert(test);
		}
		if (m_iEngine < 0 || m_iOuter < 0)
		{
			Fail("requires_engine_and_outer_compartments");
			return;
		}
		float shutdown = m_Flooding.GetEngineShutdownFraction(m_iEngine);
		float restart = m_Flooding.GetEngineRestartFraction(m_iEngine);
		if (restart <= 0 || shutdown <= restart || shutdown >= 1 || m_Flooding.GetOvertopSeconds(m_iEngine) <= 0)
		{
			Fail("requires_overtopping_and_distinct_engine_thresholds_between_zero_and_one");
			return;
		}
		m_fMiddleWater = (shutdown + restart) * 0.5;
		m_fDryWater = restart * 0.5;
		m_fOuterHP = m_Hull.GetMaxHealth() * m_Flooding.GetCompartmentCapacity(m_iOuter);
		m_fEngineHP = m_Hull.GetMaxHealth() * m_Flooding.GetCompartmentCapacity(m_iEngine);
		m_bTwoRegionHull = m_Flooding.GetCompartmentCount() == 2;
		m_NativeEngine = m_Flooding.GetNativeEngineHitZone(m_iEngine);
		if (!m_NativeEngine || !m_DamageManager || !m_Simulation || !m_AirIntake || !m_AirIntake.IsReady() || m_AirIntake.GetIntakeCount() < 1)
		{
			Fail("requires_linked_native_engine_and_ready_air_intake");
			return;
		}
		CBM_CompartmentEngineHitZone boundEngine = CBM_CompartmentEngineHitZone.Cast(m_NativeEngine);
		Case("native_engine_zone_bound_to_compartment", boundEngine && boundEngine.GetCompartmentSlot() == m_iEngine && m_NativeEngine.GetDamageState() != EDamageState.DESTROYED, Describe());
		Case("native_engine_collider_bound", boundEngine && boundEngine.HasColliderNodes(), Describe());
		Case("engine_role_has_zero_buoyancy_and_reserved_health", m_Flooding.GetBuoyancyCapacity(m_iEngine) == 0 && m_fEngineHP > 0 && Near(buoyancy, 1) && Near(healthShare, 1), string.Format("slot=%1 buoyancy_sum=%2 health_share_sum=%3 engine_hp=%4 shutdown=%5 restart=%6", m_iEngine, buoyancy, healthShare, m_fEngineHP, shutdown, restart));
		if (Replication.IsClient())
		{
			Case("replicated_engine_flooded_on_join_without_hull_flooding", m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && Near(m_Flooding.GetFlooding(m_iEngine), 1) && m_Flooding.GetTotalFlooding() < 0.001 && !m_Controller.IsEngineOn(), Describe());
			return;
		}
		m_Boat.GetWorldTransform(m_aOriginal);
		m_bHaveOriginal = true;
		if (!SetPose(false)) return;
		ConfigureAll(0, 0, true);
		m_bStarted = m_Helm.StartEngine();
	}

	override protected void Update(float t, float timeSlice)
	{
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}
		PinPose();
		float elapsed = t - m_fStageStart;
		if (elapsed < m_fStageSeconds) return;
		switch (m_sStage)
		{
			case "dry":
				Case("dry_native_engine_starts", m_bStarted && m_Controller.IsEngineOn() && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned(), Describe());
				m_aTests[m_iEngine].Configure(true, 0, 100, true);
				Stage("flooded", t, 3);
				break;
			case "flooded":
				Case("engine_only_water_stops_engine_without_buoyancy_loss", m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && Near(m_Flooding.GetFlooding(m_iEngine), 1) && m_Flooding.GetTotalFlooding() < 0.001 && !m_Controller.IsEngineOn(), Describe());
				Case("native_drowning_preserves_healthy_engine_mechanics", Near(m_NativeEngine.GetHealthScaled(), 1) && m_DamageManager.GetEngineFunctional() && m_Controller.GetEngineDrowned(), Describe());
				Case("scripted_restart_rejected_while_flooded", !m_Helm.StartEngine(), Describe());
				Log("event=ready check=engine-flood held_engine_flooded=1");
				float joinSeconds = 3;
				if (m_bObserver) joinSeconds = 60;
				Stage("join", t, joinSeconds);
				break;
			case "join":
				m_aTests[m_iEngine].Configure(true, 0, m_fMiddleWater * 100, true);
				Stage("middle", t, 5);
				break;
			case "middle":
				Case("engine_stays_inhibited_between_thresholds", Near(m_Flooding.GetFlooding(m_iEngine), m_fMiddleWater) && m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && !m_Helm.StartEngine() && !m_Controller.IsEngineOn(), Describe());
				m_aTests[m_iEngine].Configure(true, 0, m_fDryWater * 100, true);
				Stage("drained", t, 5);
				break;
			case "drained":
				Case("draining_releases_inhibit_without_auto_restart", !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn(), Describe());
				m_bStarted = m_Helm.StartEngine();
				Stage("restart", t, 5);
				break;
			case "restart":
				Case("manual_restart_after_draining", m_bStarted && m_Controller.IsEngineOn() && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned(), Describe());
				if (!SetPose(true)) return;
				m_aTests[m_iEngine].Configure(true, 25, 60, false);
				Stage("overtopped", t, 12);
				break;
			case "overtopped":
				Case("engine_overtopping_fills_above_damage_without_buoyancy_loss", m_Flooding.IsOvertopped(m_iEngine) && Near(m_Flooding.GetDamage(m_iEngine), 0.25) && m_Flooding.GetFlooding(m_iEngine) > 0.605 && m_Flooding.GetTotalFlooding() < 0.001, Describe());
				m_aTests[m_iEngine].Configure(true, 10, 60, false);
				Stage("partial", t, 6);
				break;
			case "partial":
				Case("partial_repair_cannot_drain_overtopped_engine", Near(m_Flooding.GetDamage(m_iEngine), 0.1) && m_Flooding.IsOvertopped(m_iEngine) && m_Flooding.GetFlooding(m_iEngine) >= m_fBefore - 0.002, string.Format("before=%1 %2", m_fBefore, Describe()));
				m_aTests[m_iEngine].Configure(true, 0, 60, false);
				Stage("repaired", t, 7);
				break;
			case "repaired":
				Case("full_repair_drains_overtopped_engine", m_Flooding.GetDamage(m_iEngine) == 0 && m_Flooding.IsOvertopped(m_iEngine) && m_Flooding.GetFlooding(m_iEngine) < m_fBefore - 0.01 && m_Flooding.GetTotalFlooding() < 0.001, string.Format("before=%1 %2", m_fBefore, Describe()));
				if (!SetPose(false)) return;
				ConfigureAll(0, 0, true);
				Stage("damage_reset", t, 3);
				break;
			case "damage_reset":
				foreach (CBM_FloodCompartmentTestComponent test : m_aTests) test.Configure(false, 0, 0, false);
				m_vOverlapPoint = m_Flooding.GetCompartmentVolume(m_iEngine).GetOrigin();
				// Engine-room overflow goes first to the Hull box holding the engine centre whose
				// own centre is closest.
				float overlapCentre = float.MAX;
				for (int outer = 0; outer < m_Flooding.GetCompartmentCount(); outer++)
				{
					CBM_FloodCompartmentComponent outerVolume = m_Flooding.GetCompartmentVolume(outer);
					if (m_Flooding.IsEngineCompartment(outer) || !outerVolume.ContainsWorldPoint(m_vOverlapPoint)) continue;
					float outerCentre = vector.DistanceSq(outerVolume.GetOrigin(), m_vOverlapPoint);
					if (outerCentre >= overlapCentre) continue;
					m_iOverlap = outer;
					overlapCentre = outerCentre;
				}
				if (m_iOverlap < 0)
				{
					Fail("damage_check_requires_engine_centre_inside_a_hull_region");
					return;
				}
				m_fOverlapHP = m_Hull.GetMaxHealth() * m_Flooding.GetCompartmentCapacity(m_iOverlap);
				m_Flooding.DamageAtPosition(m_vOverlapPoint, m_fEngineHP * 0.5);
				Stage("overlap_first", t, 2);
				break;
			case "overlap_first":
				Case("overlapping_hit_damages_only_the_box_with_the_nearest_centre", Near(m_Flooding.GetDamage(m_iEngine), 0.5) && m_Flooding.GetDamage(m_iOverlap) == 0, string.Format("hull_slot=%1 %2", m_iOverlap, Describe()));
				Case("compartment_damage_updates_native_engine_power", Near(m_NativeEngine.GetHealthScaled(), 0.5) && m_NativeEngine.GetEfficiency() < 0.99 && NativePowerMatchesEfficiency(), Describe());
				m_Flooding.DamageAtPosition(m_vOverlapPoint, m_fEngineHP * 0.5 + m_fOverlapHP * 0.5);
				Stage("breach", t, 2);
				break;
			case "breach":
				Case("leftover_damage_passes_to_the_next_nearest_box", Near(m_Flooding.GetDamage(m_iEngine), 1) && Near(m_Flooding.GetDamage(m_iOverlap), 0.5), Describe());
				Case("destroyed_native_engine_stops_before_water_shutdown", m_NativeEngine.GetDamageState() == EDamageState.DESTROYED && !m_DamageManager.GetEngineFunctional() && !m_Controller.IsStarterFunctional() && !m_Controller.IsEngineOn() && !m_Helm.StartEngine() && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned(), Describe());
				m_Flooding.DamageAtPosition(m_vOverlapPoint, m_fOverlapHP * 0.25);
				Stage("saturated", t, 2);
				break;
			case "saturated":
				Case("hits_on_an_exhausted_box_pass_to_the_next_nearest", Near(m_Flooding.GetDamage(m_iEngine), 1) && Near(m_Flooding.GetDamage(m_iOverlap), 0.75) && m_Flooding.FindCompartment(m_vOverlapPoint) == m_iEngine, Describe());
				if (m_bTwoRegionHull)
				{
					// The remote stage would saturate both regions and destroy this boat's Hull.
					m_Hull.SetHealthScaled(1);
					Stage("two_region_reset", t, 2);
					break;
				}
				SnapshotDamage();
				vector outside = m_Boat.CoordToParent("500 100 0");
				for (int volumeSlot = 0; volumeSlot < m_Flooding.GetCompartmentCount(); volumeSlot++)
				{
					if (!m_Flooding.GetCompartmentVolume(volumeSlot).ContainsWorldPoint(outside)) continue;
					Fail("unmatched_damage_test_point_intersects_compartment");
					return;
				}
				m_Flooding.DamageAtPosition(outside, m_fEngineHP * 0.1);
				Stage("unmatched", t, 2);
				break;
			case "two_region_reset":
				Case("two_region_overlap_repaired_before_native_failure", m_Flooding.GetDamage(m_iOuter) == 0 && m_Flooding.GetDamage(m_iEngine) == 0 && Near(m_Hull.GetHealthScaled(), 1) && Near(m_NativeEngine.GetHealthScaled(), 1), Describe());
				m_NativeEngine.SetHealthScaled(0);
				Stage("two_region_engine_destroyed", t, 2);
				break;
			case "two_region_engine_destroyed":
				Case("two_region_native_engine_failure_preserves_hull", m_NativeEngine.GetDamageState() == EDamageState.DESTROYED && !m_DamageManager.GetEngineFunctional() && !m_Controller.IsStarterFunctional() && !m_Controller.IsEngineOn() && m_Hull.GetHealth() > 0 && m_Flooding.GetDamage(m_iOuter) == 0 && Near(m_Flooding.GetDamage(m_iEngine), 1), Describe());
				m_NativeEngine.SetHealthScaled(1);
				Stage("two_region_engine_repaired", t, 2);
				break;
			case "two_region_engine_repaired":
				Case("two_region_native_engine_repair_restores_hull", m_Flooding.GetDamage(m_iEngine) == 0 && Near(m_Hull.GetHealthScaled(), 1) && Near(m_NativeEngine.GetHealthScaled(), 1) && m_DamageManager.GetEngineFunctional(), Describe());
				m_aTests[m_iEngine].Configure(true, 0, 100, true);
				Stage("wet_mechanical_seed", t, 2);
				break;
			case "unmatched":
				if (CBM_CompartmentHullHitZone.Cast(m_Hull))
					Case("bounded_hull_unmatched_hit_damages_the_nearest_box", !SameDamage() && m_Hull.GetHealth() < m_fNativeBefore, Describe());
				else
					Case("unmatched_spatial_hit_does_not_use_global_fallback", SameDamage() && m_Hull.GetHealth() < m_fNativeBefore, Describe());
				m_Hull.SetHealthScaled(1);
				Stage("repair_reroute_seed", t, 2);
				break;
			case "repair_reroute_seed":
				m_Flooding.DamageAtPosition(m_vOverlapPoint, m_fEngineHP * 0.25);
				Stage("repair_reroute", t, 2);
				break;
			case "repair_reroute":
				Case("repair_restores_the_first_box_at_same_hit_position", Near(m_Flooding.GetDamage(m_iEngine), 0.25) && m_Flooding.GetDamage(m_iOverlap) == 0 && m_Flooding.FindCompartment(m_vOverlapPoint) == m_iEngine, Describe());
				m_Hull.SetHealthScaled(1);
				Stage("remote_reset", t, 2);
				break;
			case "remote_reset":
				vector remotePoint = m_Flooding.GetCompartmentVolume(m_iOuter).GetOrigin();
				if (m_Flooding.GetCompartmentVolume(m_iEngine).ContainsWorldPoint(remotePoint))
				{
					Fail("remote_damage_check_requires_outer_centre_outside_engine_region");
					return;
				}
				m_Flooding.DamageAtPosition(remotePoint, m_fOuterHP * 1.5);
				Stage("remote", t, 2);
				break;
			case "remote":
				float remoteShare;
				for (int remoteSlot = 0; remoteSlot < m_Flooding.GetCompartmentCount(); remoteSlot++)
					remoteShare += m_Flooding.GetDamage(remoteSlot) * m_Flooding.GetCompartmentCapacity(remoteSlot);
				Case("remote_outer_overflow_passes_on_in_full", Near(m_Flooding.GetDamage(m_iOuter), 1) && Near(remoteShare, m_Flooding.GetCompartmentCapacity(m_iOuter) * 1.5), Describe());
				m_Hull.SetHealthScaled(1);
				Stage("exposed_reset", t, 2);
				break;
			case "exposed_reset":
				CBM_FloodCompartmentComponent engine = m_Flooding.GetCompartmentVolume(m_iEngine);
				m_vEngineOriginal = engine.GetOffset();
				vector moved[4];
				engine.GetWorldTransform(moved);
				moved[3] = m_Boat.CoordToParent("500 0 0");
				engine.SetOffset("500 0 0");
				m_bEngineMoved = true;
				if (m_Flooding.FindCompartment(moved[3]) != m_iEngine)
				{
					Fail("exposed_damage_check_requires_isolated_engine_position");
					return;
				}
				m_Flooding.DamageAtPosition(moved[3], m_fEngineHP * 0.25);
				Stage("exposed", t, 2);
				break;
			case "exposed":
				Case("exposed_engine_region_takes_direct_native_damage", Near(m_Flooding.GetDamage(m_iEngine), 0.25) && m_Flooding.GetDamage(m_iOuter) == 0 && m_Flooding.GetDamage(m_iOverlap) == 0, Describe());
				RestoreEngineRegion();
				m_Hull.SetHealthScaled(1);
				Stage("unlocated_reset", t, 2);
				break;
			case "unlocated_reset":
				m_Hull.SetHealth(m_Hull.GetMaxHealth() * 0.9);
				Stage("unlocated", t, 2);
				break;
			case "unlocated":
				bool shared = true;
				for (int sharedSlot = 0; sharedSlot < m_Flooding.GetCompartmentCount(); sharedSlot++) shared = shared && Near(m_Flooding.GetDamage(sharedSlot), 0.1);
				Case("positionless_native_loss_includes_engine_capacity", shared, Describe());
				m_fEngineRepairHullBefore = m_Hull.GetHealth();
				m_NativeEngine.SetHealthScaled(1);
				Stage("engine_repair", t, 3);
				break;
			case "engine_repair":
				bool onlyEngine = m_Flooding.GetDamage(m_iEngine) < 0.001;
				for (int repairSlot = 0; repairSlot < m_Flooding.GetCompartmentCount(); repairSlot++)
					if (repairSlot != m_iEngine) onlyEngine = onlyEngine && Near(m_Flooding.GetDamage(repairSlot), 0.1);
				Case("native_engine_repair_restores_only_its_allocated_hull_health", onlyEngine && Near(m_Hull.GetHealth(), m_fEngineRepairHullBefore + m_fEngineHP * 0.1) && Near(m_NativeEngine.GetHealthScaled(), 1) && NativePowerMatchesEfficiency(), Describe());
				m_aTests[m_iEngine].Configure(true, 0, 100, true);
				Stage("wet_mechanical_seed", t, 2);
				break;
			case "wet_mechanical_seed":
				m_aTests[m_iEngine].Configure(false, 0, 0, false);
				m_fEngineRepairHullBefore = m_Hull.GetHealth();
				m_NativeEngine.SetHealthScaled(0.25);
				Stage("native_engine_damage", t, 3);
				break;
			case "native_engine_damage":
				Case("native_engine_health_loss_updates_compartment_and_hull_once", Near(m_Flooding.GetDamage(m_iEngine), 0.75) && Near(m_Hull.GetHealth(), m_fEngineRepairHullBefore - m_fEngineHP * 0.75) && NativePowerMatchesEfficiency(), Describe());
				m_NativeEngine.SetHealthScaled(1);
				Stage("wet_native_repair", t, 3);
				break;
			case "wet_native_repair":
				Case("native_engine_repair_preserves_water_driven_drowning", m_Flooding.GetDamage(m_iEngine) < 0.001 && Near(m_NativeEngine.GetHealthScaled(), 1) && m_DamageManager.GetEngineFunctional() && m_Flooding.IsEngineFlooded() && !m_Controller.IsEngineOn() && m_Controller.GetEngineDrowned(), Describe());
				m_Hull.SetHealthScaled(1);
				ConfigureAll(0, 0, true);
				if (!SetIntakePose(false)) return;
				Stage("intake_start", t, 4);
				break;
			case "intake_start":
				m_bStarted = m_Helm.StartEngine();
				Stage("intake_running", t, 4);
				break;
			case "intake_running":
				Case("dry_intake_allows_healthy_engine_to_run", m_bStarted && m_Controller.IsEngineOn() && !m_AirIntake.IsAirStarved() && !m_Controller.GetEngineDrowned(), Describe());
				if (!SetIntakePose(true)) return;
				Stage("intake_submerged", t, 5);
				break;
			case "intake_submerged":
				Case("submerged_intake_drowns_engine_without_mechanical_damage", m_AirIntake.IsAirStarved() && !m_Flooding.IsEngineFlooded() && !m_Controller.IsEngineOn() && !m_Helm.StartEngine() && m_Controller.GetEngineDrowned() && Near(m_NativeEngine.GetHealthScaled(), 1) && m_Flooding.GetTotalFlooding() < 0.001, Describe());
				m_aTests[m_iEngine].Configure(true, 0, 100, true);
				Stage("both_drowning_sources", t, 5);
				break;
			case "both_drowning_sources":
				Case("engine_room_and_intake_share_native_drowned_state", m_AirIntake.IsAirStarved() && m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn() && Near(m_NativeEngine.GetHealthScaled(), 1), Describe());
				if (!SetIntakePose(false)) return;
				Stage("intake_clear", t, 5);
				break;
			case "intake_clear":
				Case("exposed_intake_keeps_drowned_state_while_room_flooded", !m_AirIntake.IsAirStarved() && m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn() && !m_Helm.StartEngine() && Near(m_NativeEngine.GetHealthScaled(), 1), Describe());
				m_aTests[m_iEngine].Configure(true, 0, 0, true);
				Stage("drowning_sources_clear", t, 5);
				break;
			case "drowning_sources_clear":
				Case("clearing_all_drowning_sources_requires_manual_restart", !m_AirIntake.IsAirStarved() && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn() && Near(m_NativeEngine.GetHealthScaled(), 1), Describe());
				m_bStarted = m_Helm.StartEngine();
				Stage("intake_restart", t, 5);
				break;
			case "intake_restart":
				Case("manual_restart_after_intake_exposure", m_bStarted && m_Controller.IsEngineOn() && !m_AirIntake.IsAirStarved() && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned(), Describe());
				Finish();
				break;
		}
	}

	protected void ConfigureAll(float damage, float water, bool held)
	{
		foreach (CBM_FloodCompartmentTestComponent test : m_aTests) test.Configure(true, damage, water, held);
	}
	protected void SnapshotDamage()
	{
		m_aDamageSnapshot.Clear();
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++) m_aDamageSnapshot.Insert(m_Flooding.GetDamage(slot));
		m_fNativeBefore = m_Hull.GetHealth();
	}
	protected bool SameDamage()
	{
		for (int slot = 0; slot < m_aDamageSnapshot.Count(); slot++)
			if (!Near(m_Flooding.GetDamage(slot), m_aDamageSnapshot[slot])) return false;
		return true;
	}
	protected void RestoreEngineRegion()
	{
		if (!m_bEngineMoved) return;
		m_Flooding.GetCompartmentVolume(m_iEngine).SetOffset(m_vEngineOriginal);
		m_bEngineMoved = false;
	}
	protected bool SetPose(bool wet)
	{
		Math3D.AnglesToMatrix(Vector(m_Boat.GetAngles()[1], 0, 0), m_aPose);
		vector origin = m_aOriginal[3];
		float sea;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, origin[0], origin[1], origin[2], sea))
		{
			Fail("pose_requires_native_water_surface");
			return false;
		}
		float minY = 1000000;
		float maxY = -1000000;
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
		{
			for (int sample = 0; sample < 5; sample++)
			{
				vector point = m_Flooding.GetOvertoppingPoint(slot, sample);
				vector rotated = m_aPose[0] * point[0] + m_aPose[1] * point[1] + m_aPose[2] * point[2];
				minY = Math.Min(minY, rotated[1]);
				maxY = Math.Max(maxY, rotated[1]);
			}
		}
		origin[1] = sea - minY + 2;
		if (wet) origin[1] = sea - maxY - 2;
		m_aPose[3] = origin;
		PinPose();
		return true;
	}
	protected bool SetIntakePose(bool wet)
	{
		if (!SetPose(false)) return false;
		vector origin = m_aPose[3];
		float sea;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, origin[0], origin[1], origin[2], sea)) return false;
		float minY = 1000000;
		float maxY = -1000000;
		for (int intake = 0; intake < m_AirIntake.GetIntakeCount(); intake++)
		{
			vector point = m_AirIntake.GetIntakePoint(intake);
			vector rotated = m_aPose[0] * point[0] + m_aPose[1] * point[1] + m_aPose[2] * point[2];
			minY = Math.Min(minY, rotated[1]);
			maxY = Math.Max(maxY, rotated[1]);
		}
		origin[1] = sea - minY + 3;
		if (wet) origin[1] = sea - maxY - 3;
		m_aPose[3] = origin;
		PinPose();
		return true;
	}
	protected bool NativePowerMatchesEfficiency()
	{
		float efficiency = m_NativeEngine.GetEfficiency();
		return Near(m_Simulation.EngineGetPeakPowerState(), m_Simulation.EngineGetPeakPower() * efficiency) && Near(m_Simulation.EngineGetPeakTorqueState(), m_Simulation.EngineGetPeakTorque() * efficiency);
	}
	protected void PinPose()
	{
		Physics physics = m_Boat.GetPhysics();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		m_Boat.SetTransform(m_aPose);
		physics.SetActive(ActiveState.ACTIVE);
	}
	protected void UpdateClient(float t)
	{
		float water = m_Flooding.GetFlooding(m_iEngine);
		float damage = m_Flooding.GetDamage(m_iEngine);
		if (!m_bClientMiddle && Near(water, m_fMiddleWater) && m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn())
		{
			m_bClientMiddle = true;
			Case("replicated_restart_hysteresis", true, Describe());
		}
		if (m_bClientMiddle && !m_bClientReleased && Near(water, m_fDryWater) && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn())
		{
			m_bClientReleased = true;
			Case("replicated_recovery_does_not_auto_start", true, Describe());
		}
		if (m_bClientReleased && !m_bClientRestart && Near(water, m_fDryWater) && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned() && m_Controller.IsEngineOn())
		{
			m_bClientRestart = true;
			Case("replicated_manual_restart", true, Describe());
		}
		if (!m_bClientIngress && Near(damage, 0.25) && water > 0.605 && m_Flooding.IsOvertopped(m_iEngine))
		{
			m_bClientIngress = true;
			Case("replicated_engine_overtopping_without_hull_water", m_Flooding.GetTotalFlooding() < 0.001, Describe());
		}
		if (m_bClientIngress && damage == 0 && m_Flooding.IsOvertopped(m_iEngine) && water > 0.1)
		{
			if (m_fClientRepairWater < 0) m_fClientRepairWater = water;
			if (!m_bClientRepair && water < m_fClientRepairWater - 0.01)
			{
				m_bClientRepair = true;
				Case("replicated_engine_repair_drains_underwater", true, Describe());
			}
		}
		if (!m_bClientWaterSequence && m_bClientIngress && water < 0.001)
		{
			m_bClientWaterSequence = true;
			Case("replicated_complete_engine_sequence", m_bClientMiddle && m_bClientReleased && m_bClientRestart && m_bClientRepair, string.Format("middle=%1 released=%2 restarted=%3 repaired=%4", m_bClientMiddle, m_bClientReleased, m_bClientRestart, m_bClientRepair));
		}
		if (!m_bClientMechanicalFailure && m_NativeEngine.GetDamageState() == EDamageState.DESTROYED && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn() && !m_Controller.IsStarterFunctional())
		{
			m_bClientMechanicalFailure = true;
			Case("replicated_mechanical_failure_before_flood_lock", true, Describe());
		}
		if (m_bClientMechanicalFailure && !m_bClientMechanicalRepair && m_NativeEngine.GetDamageState() != EDamageState.DESTROYED && Near(m_NativeEngine.GetEfficiency(), 1))
		{
			m_bClientMechanicalRepair = true;
			Case("replicated_native_engine_repair", true, Describe());
		}
		if (!m_bClientAirFailure && m_AirIntake.IsAirStarved() && !m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn())
		{
			m_bClientAirFailure = true;
			Case("replicated_air_intake_drowning", true, Describe());
		}
		if (m_bClientAirFailure && !m_bClientDrowningOverlap && !m_AirIntake.IsAirStarved() && m_Flooding.IsEngineFlooded() && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn())
		{
			m_bClientDrowningOverlap = true;
			Case("replicated_room_preserves_drowning_after_intake_clears", true, Describe());
		}
		if (m_bClientAirFailure && !m_AirIntake.IsAirStarved() && !m_Flooding.IsEngineFlooded() && !m_Controller.GetEngineDrowned() && m_Controller.IsEngineOn())
		{
			Case("replicated_mechanical_and_air_recovery_sequence", m_bClientWaterSequence && m_bClientMechanicalFailure && m_bClientMechanicalRepair && m_bClientDrowningOverlap, Describe());
			Finish();
		}
		else if (t > 300) Fail("observer_engine_flood_timeout");
	}
	protected bool Near(float value, float expected) { return Math.AbsFloat(value - expected) <= EPSILON; }
	protected string Describe()
	{
		return string.Format("engine_damage=%1 engine_water=%2 engine_blocked=%3 native_engine_on=%4 wet=%5 hull_water=%6 outer_damage=%7 health=%8", m_Flooding.GetDamage(m_iEngine), m_Flooding.GetFlooding(m_iEngine), m_Flooding.IsEngineFlooded(), m_Controller.IsEngineOn(), m_Flooding.IsOvertopped(m_iEngine), m_Flooding.GetTotalFlooding(), m_Flooding.GetDamage(m_iOuter), m_Hull.GetHealth()) + string.Format(" native_engine_state=%1 native_efficiency=%2 power=%3 torque=%4 air_starved=%5 drowned=%6", m_NativeEngine.GetDamageState(), m_NativeEngine.GetEfficiency(), m_Simulation.EngineGetPeakPowerState(), m_Simulation.EngineGetPeakTorqueState(), m_AirIntake.IsAirStarved(), m_Controller.GetEngineDrowned());
	}
	protected void Stage(string stage, float t, float seconds)
	{
		m_sStage = stage;
		m_fStageStart = t;
		m_fStageSeconds = seconds;
		m_fBefore = m_Flooding.GetFlooding(m_iEngine);
		Log(string.Format("event=stage check=engine-flood stage=%1 seconds=%2 %3", stage, seconds, Describe()));
	}
	override protected void End()
	{
		if (!Replication.IsClient() && m_bHaveOriginal && m_Boat && m_Boat.GetPhysics())
		{
			RestoreEngineRegion();
			m_Boat.GetPhysics().SetVelocity(vector.Zero);
			m_Boat.GetPhysics().SetAngularVelocity(vector.Zero);
			m_Boat.SetTransform(m_aOriginal);
		}
		super.End();
	}
}
