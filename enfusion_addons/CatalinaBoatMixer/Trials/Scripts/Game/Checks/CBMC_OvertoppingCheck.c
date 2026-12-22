//! Moves the real boat against native ocean queries. Pose and opt-in test inputs are controlled;
//! production code owns sampling and ingress. The final repaired stage releases the boat.
class CBMC_OvertoppingCheck : CBMC_Check
{
	static const float EPSILON = 0.015;
	protected CBM_FloodingComponent m_Flooding;
	protected HitZone m_Hull;
	protected ref array<CBM_FloodCompartmentTestComponent> m_aTests = {};
	protected int m_iLast;
	protected vector m_aPose[4];
	protected vector m_aOriginal[4];
	protected float m_fHeading;
	protected bool m_bPinned;
	protected bool m_bHaveOriginal;
	protected bool m_bObserver;
	protected RplComponent m_ObserverReplication;
	protected float m_fObserverStreamRetry;
	protected string m_sStage = "intact";
	protected float m_fStageStart;
	protected float m_fStageSeconds = 5;
	protected float m_fBefore;
	protected float m_fInitialHealth;
	protected bool m_bHealthUnchanged = true;
	protected bool m_bGraceChecked;
	protected bool m_bMeasuring;
	protected float m_fFirstStart;
	protected float m_fLastStart;
	protected float m_fFirstIntegral;
	protected float m_fLastIntegral;
	protected float m_fRiseStart;
	protected float m_fCentreDepth;
	protected float m_fCornerDepth;
	protected bool m_bClientIngress;
	protected bool m_bClientRepair;
	protected bool m_bClientDry;
	protected float m_fClientRepairWater = -1;

	override bool RunsOnClients() { return true; }
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient()) return 2;
		return super.GetCalmSeconds();
	}
	override protected bool ReadCheckArguments()
	{
		m_bObserver = System.IsCLIParam("cbmcOvertoppingObserver");
		return true;
	}
	override protected void Begin()
	{
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
		if (damage) m_Hull = damage.GetDefaultHitZone();
		if (!m_Flooding || !m_Flooding.IsReady() || !m_Hull || m_Flooding.GetCompartmentCount() < 2)
		{
			Fail("requires_ready_flooding_hull_and_two_volumes");
			return;
		}
		m_iLast = m_Flooding.GetCompartmentCount() - 1;
		m_fInitialHealth = m_Hull.GetHealth();
		Log(string.Format("event=stage check=overtopping stage=configuration first_seconds=%1 last_seconds=%2 first_centre=%3 last_centre=%4", m_Flooding.GetOvertopSeconds(0), m_Flooding.GetOvertopSeconds(m_iLast), m_Flooding.GetOvertoppingPoint(0, 0), m_Flooding.GetOvertoppingPoint(m_iLast, 0)));
		if (Replication.IsClient())
		{
			Case("existing_wet_state_on_join", Near(m_Flooding.GetDamage(0), 0.6) && Near(m_Flooding.GetFlooding(0), 0.2) && m_Flooding.IsOvertopped(0) && m_Flooding.GetOvertopExposure(0) > 0.9, Describe());
			return;
		}
		if (m_Flooding.GetOvertopSeconds(0) < 10 || m_Flooding.GetOvertopSeconds(m_iLast) < 10)
		{
			Fail("rate_check_requires_enabled_overtopping_at_least_10_seconds");
			return;
		}
		for (int slot = 0; slot <= m_iLast; slot++)
		{
			CBM_FloodCompartmentComponent volume = m_Flooding.GetCompartmentVolume(slot);
			CBM_FloodCompartmentTestComponent test;
			if (volume) test = volume.GetTestControls();
			if (!test)
			{
				Fail("every_volume_needs_test_component");
				return;
			}
			m_aTests.Insert(test);
			// Enabling seeds the water, so switch off a control the world saved as enabled first.
			test.Configure(false, 0, 0, false);
			test.Configure(true, 0, 0, false);
		}
		m_Boat.GetWorldTransform(m_aOriginal);
		m_bHaveOriginal = true;
		if (m_bObserver)
			m_ObserverReplication = RplComponent.Cast(m_Boat.FindComponent(RplComponent));
		m_fHeading = m_Boat.GetAngles()[1];
		m_Helm.ReleaseHelm();
		SetPose("deep");
	}

	override protected void Update(float t, float timeSlice)
	{
		if (m_sStage != "native_hit" && m_sStage != "native_heal")
			m_bHealthUnchanged = m_bHealthUnchanged && Near(m_Hull.GetHealth(), m_fInitialHealth);
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}
		if (m_ObserverReplication && t >= m_fObserverStreamRetry)
		{
			SetObserverStreaming(false);
			m_fObserverStreamRetry = t + 1;
		}
		if (m_bPinned) PinPose();
		float elapsed = t - m_fStageStart;
		if (m_sStage == "scaling" && elapsed >= 1)
		{
			if (!m_bMeasuring)
			{
				m_bMeasuring = true;
				m_fFirstStart = m_Flooding.GetFlooding(0);
				m_fLastStart = m_Flooding.GetFlooding(m_iLast);
			}
			else
			{
				m_fFirstIntegral += timeSlice * m_Flooding.GetOvertopExposure(0) / m_Flooding.GetOvertopSeconds(0);
				m_fLastIntegral += timeSlice * m_Flooding.GetOvertopExposure(m_iLast) / m_Flooding.GetOvertopSeconds(m_iLast);
			}
		}
		if (m_sStage == "emerge" && !m_bGraceChecked && elapsed >= 0.6)
		{
			m_bGraceChecked = true;
			Case("dry_grace_blocks_drain", m_Flooding.IsOvertopped(0) && Near(m_Flooding.GetFlooding(0), m_fBefore), string.Format("elapsed=%1 before=%2 %3", elapsed, m_fBefore, Describe()));
		}
		if (elapsed < m_fStageSeconds) return;
		switch (m_sStage)
		{
			case "intact":
				Case("intact_underwater_stays_dry", m_Flooding.GetTotalFlooding() < 0.001 && m_Flooding.IsOvertopped(0) && m_Flooding.GetOvertopExposure(0) > 0.9, Describe());
				m_aTests[0].Configure(true, 60, 20, true);
				m_aTests[m_iLast].Configure(true, 60, 20, true);
				Stage("seed", t, 1);
				break;
			case "seed":
				Case("held_underwater_seed", Near(m_Flooding.GetFlooding(0), 0.2) && m_Flooding.IsOvertopped(0), Describe());
				Log("event=ready check=overtopping held_wet_state_applied=1");
				float holdSeconds = 3;
				if (m_bObserver) holdSeconds = 60;
				Stage("hold", t, holdSeconds);
				break;
			case "hold":
				Case("hold_water_exact_while_wet", Near(m_Flooding.GetFlooding(0), 0.2) && Near(m_Flooding.GetFlooding(m_iLast), 0.2) && m_Flooding.IsOvertopped(0), Describe());
				m_aTests[0].Configure(true, 60, 20, false);
				Stage("baseline", t, 4);
				break;
			case "baseline":
				float baseline = 0.2 + elapsed / m_Flooding.GetFloodSeconds(0);
				float extra = 0.6 * elapsed / m_Flooding.GetOvertopSeconds(0);
				Case("ingress_adds_to_normal_filling", m_Flooding.GetFlooding(0) > baseline + extra * 0.5, string.Format("normal_only=%1 expected_extra=%2 %3", baseline, extra, Describe()));
				m_aTests[0].Configure(true, 60, 70, false);
				m_aTests[m_iLast].Configure(true, 30, 70, false);
				Stage("scaling", t, Math.Min(12, Math.Min(m_Flooding.GetOvertopSeconds(0), m_Flooding.GetOvertopSeconds(m_iLast)) * 0.2));
				break;
			case "scaling":
				float firstGain = m_Flooding.GetFlooding(0) - m_fFirstStart;
				float lastGain = m_Flooding.GetFlooding(m_iLast) - m_fLastStart;
				bool scaled = m_fFirstIntegral > 0 && m_fLastIntegral > 0 && firstGain > 0 && lastGain > 0;
				if (scaled) scaled = Math.AbsFloat(firstGain / m_fFirstIntegral - 0.6) < 0.08 && Math.AbsFloat(lastGain / m_fLastIntegral - 0.3) < 0.06;
				Case("damage_scaled_ingress_above_target", scaled, string.Format("first_gain=%1 expected=%2 last_gain=%3 expected=%4 %5", firstGain, 0.6 * m_fFirstIntegral, lastGain, 0.3 * m_fLastIntegral, Describe()));
				m_aTests[0].Configure(true, 20, 70, false);
				Stage("partial_repair", t, 6);
				break;
			case "partial_repair":
				Case("partial_repair_cannot_drain_wet", m_Flooding.IsOvertopped(0) && Near(m_Flooding.GetDamage(0), 0.2) && m_Flooding.GetFlooding(0) >= m_fBefore - 0.002, string.Format("before=%1 %2", m_fBefore, Describe()));
				m_aTests[0].Configure(true, 0, 70, false);
				Stage("full_repair", t, 8);
				break;
			case "full_repair":
				float repairedExpected = Math.Max(0, m_fBefore - elapsed / m_Flooding.GetDrainSeconds(0));
				Case("full_repair_drains_underwater", m_Flooding.IsOvertopped(0) && m_Flooding.GetDamage(0) < 0.001 && Near(m_Flooding.GetFlooding(0), repairedExpected) && m_Flooding.GetFlooding(0) < m_fBefore - 0.005, string.Format("before=%1 expected=%2 %3", m_fBefore, repairedExpected, Describe()));
				m_aTests[0].Configure(true, 20, 70, false);
				if (!SetPose("dry")) return;
				Stage("emerge", t, 6);
				break;
			case "emerge":
				Case("dry_emergence_allows_drain", !m_Flooding.IsOvertopped(0) && m_Flooding.GetFlooding(0) < m_fBefore - 0.005, string.Format("before=%1 %2", m_fBefore, Describe()));
				if (!SetPose("corner")) return;
				m_aTests[0].Configure(true, 60, 80, false);
				Stage("corner", t, 6);
				break;
			case "corner":
				ReadPlaneDepths();
				Case("rotated_low_corner_admits_water", m_fCentreDepth < -0.02 && m_fCornerDepth > 0.02 && m_Flooding.IsOvertopped(0) && m_Flooding.GetOvertopExposure(0) > 0.01 && m_Flooding.GetOvertopExposure(0) < 0.85 && m_Flooding.GetFlooding(0) > 0.801, string.Format("centre_depth=%1 deepest_corner=%2 %3", m_fCentreDepth, m_fCornerDepth, Describe()));
				if (!SetPose("deep")) return;
				m_aTests[0].Configure(true, 60, 99, false);
				Stage("cap", t, Math.Max(3, Math.Min(12, m_Flooding.GetOvertopSeconds(0) * 0.05 / 0.6)));
				break;
			case "cap":
				Case("overtopping_caps_at_full", m_Flooding.GetFlooding(0) <= 1 && m_Flooding.GetFlooding(0) > 0.999, Describe());
				Case("manual_states_preserve_native_health", m_bHealthUnchanged, string.Format("initial_health=%1 final_health=%2", m_fInitialHealth, m_Hull.GetHealth()));
				foreach (CBM_FloodCompartmentTestComponent test : m_aTests) test.Configure(false, 0, 0, false);
				bool hit = m_Flooding.DamageCompartment(0, 25);
				Case("native_damage_received", hit && m_Hull.GetHealth() < m_fInitialHealth, Describe());
				Stage("native_hit", t, 1);
				break;
			case "native_hit":
				m_Hull.SetHealthScaled(1);
				Stage("native_heal", t, 5);
				break;
			case "native_heal":
				bool allRepaired = true;
				for (int checkSlot = 0; checkSlot <= m_iLast; checkSlot++) allRepaired = allRepaired && m_Flooding.GetDamage(checkSlot) == 0;
				Case("native_full_heal_drains_wet", allRepaired && m_Flooding.IsOvertopped(0) && m_Flooding.GetFlooding(0) < m_fBefore - 0.005 && Near(m_Hull.GetHealth(), m_fInitialHealth), string.Format("all_damage_exact_zero=%1 before=%2 %3", allRepaired, m_fBefore, Describe()));
				foreach (CBM_FloodCompartmentTestComponent clear : m_aTests) clear.Configure(true, 0, 0, false);
				Stage("clear", t, 1);
				break;
			case "clear":
				m_bPinned = false;
				vector riseOrigin = m_Boat.GetOrigin();
				m_fRiseStart = riseOrigin[1];
				Stage("recovery", t, 10);
				break;
			case "recovery":
				vector recoveredOrigin = m_Boat.GetOrigin();
				float rise = recoveredOrigin[1] - m_fRiseStart;
				Case("repaired_hull_recovers_buoyancy", m_Flooding.GetTotalFlooding() < 0.001 && rise > 0.1, string.Format("rise_metres=%1 velocity=%2 %3", rise, m_Boat.GetPhysics().GetVelocity(), Describe()));
				Finish();
				break;
		}
	}

	protected void SetObserverStreaming(bool enable)
	{
		if (!m_ObserverReplication || !m_ObserverReplication.GetNode()) return;
		PlayerManager manager = GetGame().GetPlayerManager();
		array<int> players = {};
		manager.GetPlayers(players);
		foreach (int playerId : players)
		{
			PlayerController controller = manager.GetPlayerController(playerId);
			if (!controller) continue;
			RplIdentity identity = controller.GetRplIdentity();
			if (!identity.IsValid() || identity == RplIdentity.Local() || !Replication.GetConnectionStats(identity)) continue;
			// As in the base-game editor, false pins delivery without a nearby spawned character.
			m_ObserverReplication.EnableStreamingConNode(identity, enable);
		}
	}

	//! Deep/dry poses put every sample plane on one side of real water. The corner pose rolls
	//! the hull 45 degrees and leaves the first top-plane centre above the surface.
	protected bool SetPose(string pose)
	{
		float roll;
		if (pose == "corner") roll = 45;
		Math3D.AnglesToMatrix(Vector(m_fHeading, 0, roll), m_aPose);
		m_aPose[3] = m_aOriginal[3];
		vector origin = m_aPose[3];
		float water;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, origin[0], origin[1], origin[2], water))
		{
			Fail("pose_requires_native_water_surface");
			return false;
		}
		float minY = 1000000;
		float maxY = -1000000;
		int last = m_iLast;
		if (pose == "corner") last = 0;
		for (int slot = 0; slot <= last; slot++)
		{
			for (int sample = 0; sample < 5; sample++)
			{
				vector point = RotatedPoint(m_Flooding.GetOvertoppingPoint(slot, sample));
				minY = Math.Min(minY, point[1]);
				maxY = Math.Max(maxY, point[1]);
			}
		}
		origin[1] = water - maxY - 2;
		if (pose == "dry") origin[1] = water - minY + 2;
		if (pose == "corner")
		{
			vector centre = RotatedPoint(m_Flooding.GetOvertoppingPoint(0, 0));
			origin[1] = water - centre[1] + Math.Max(0.05, Math.Min(1, (maxY - minY) * 0.25));
		}
		m_aPose[3] = origin;
		m_bPinned = true;
		PinPose();
		Log(string.Format("event=stage check=overtopping stage=pose pose=%1 origin=%2 roll=%3 water=%4", pose, origin, roll, water));
		return true;
	}
	protected vector RotatedPoint(vector local)
	{
		return m_aPose[0] * local[0] + m_aPose[1] * local[1] + m_aPose[2] * local[2];
	}
	protected void PinPose()
	{
		Physics physics = m_Boat.GetPhysics();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		m_Boat.SetTransform(m_aPose);
		physics.SetActive(ActiveState.ACTIVE);
	}
	protected void ReadPlaneDepths()
	{
		m_fCornerDepth = -1000000;
		for (int sample = 0; sample < 5; sample++)
		{
			vector point = m_Boat.CoordToParent(m_Flooding.GetOvertoppingPoint(0, sample));
			float water;
			if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, point[0], point[1], point[2], water)) continue;
			if (sample == 0) m_fCentreDepth = water - point[1];
			else m_fCornerDepth = Math.Max(m_fCornerDepth, water - point[1]);
		}
	}
	protected void UpdateClient(float t)
	{
		if (!m_bClientIngress && Near(m_Flooding.GetDamage(0), 0.6) && Near(m_Flooding.GetDamage(m_iLast), 0.3) && m_Flooding.GetFlooding(0) > 0.705 && m_Flooding.IsOvertopped(0))
		{
			m_bClientIngress = true;
			Case("replicated_ingress_above_damage", true, Describe());
		}
		if (m_Flooding.GetDamage(0) < 0.001 && m_Flooding.IsOvertopped(0) && m_Flooding.GetFlooding(0) > 0.1)
		{
			if (m_fClientRepairWater < 0) m_fClientRepairWater = m_Flooding.GetFlooding(0);
			if (!m_bClientRepair && m_Flooding.GetFlooding(0) < m_fClientRepairWater - 0.01)
			{
				m_bClientRepair = true;
				Case("replicated_repair_drains_wet", true, Describe());
			}
		}
		if (!m_bClientDry && Near(m_Flooding.GetDamage(0), 0.2) && !m_Flooding.IsOvertopped(0) && m_Flooding.GetFlooding(0) > 0.2)
		{
			m_bClientDry = true;
			Case("replicated_dry_clearance", true, Describe());
		}
		if (m_bClientIngress && m_Flooding.GetDamage(0) < 0.001 && m_Flooding.GetDamage(m_iLast) < 0.001 && m_Flooding.GetTotalFlooding() < 0.001)
		{
			Case("replicated_sequence", m_bClientRepair && m_bClientDry, string.Format("wet_repair=%1 dry_clearance=%2", m_bClientRepair, m_bClientDry));
			Finish();
		}
		else if (t > 180) Fail("observer_overtopping_state_timeout");
	}
	protected bool Near(float actual, float expected) { return Math.AbsFloat(actual - expected) <= EPSILON; }
	protected string Describe()
	{
		return string.Format("damage=%1 water=%2 wet=%3 exposure=%4 last_damage=%5 last_water=%6 health=%7", m_Flooding.GetDamage(0), m_Flooding.GetFlooding(0), m_Flooding.IsOvertopped(0), m_Flooding.GetOvertopExposure(0), m_Flooding.GetDamage(m_iLast), m_Flooding.GetFlooding(m_iLast), m_Hull.GetHealth());
	}
	protected void Stage(string stage, float t, float seconds)
	{
		m_sStage = stage;
		m_fStageStart = t;
		m_fStageSeconds = seconds;
		m_fBefore = m_Flooding.GetFlooding(0);
		Log(string.Format("event=stage check=overtopping stage=%1 seconds=%2 %3", stage, seconds, Describe()));
	}
	override protected void End()
	{
		SetObserverStreaming(true);
		if (!Replication.IsClient() && m_bHaveOriginal && m_Boat && m_Boat.GetPhysics())
		{
			m_Boat.GetPhysics().SetVelocity(vector.Zero);
			m_Boat.GetPhysics().SetAngularVelocity(vector.Zero);
			m_Boat.SetTransform(m_aOriginal);
		}
		m_bPinned = false;
		super.End();
	}
}
