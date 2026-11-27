//! Reproduces held-water loading and native destruction in the authored manual world.
//! The real boat remains free throughout. Diagnostic inputs seed state; production code owns
//! forces, waking, damage, filling and replication. No force or production rate is overridden.
class CBMC_HeldWreckCheck : CBMC_Check
{
	static const float EPSILON = 0.015;
	//! Include the hull's slow rocking cycle; a five-second endpoint can hide a small list.
	static const float WINDOW_SECONDS = 20;
	protected static CBMC_HeldWreckCheck s_Active;
	protected CBM_FloodingComponent m_Flooding;
	protected SCR_DamageManagerComponent m_Damage;
	protected HitZone m_Hull;
	protected ref array<CBM_FloodCompartmentTestComponent> m_aTests = {};
	protected ref array<int> m_aPort = {};
	protected int m_iSingle = -1;
	protected int m_iEmpty = -1;
	protected bool m_bObserver;
	protected string m_sStage = "dry";
	protected float m_fStageStart;
	protected float m_fStageSeconds = 60;
	protected float m_fFillSeconds;
	protected float m_fNextSample;
	protected float m_fRollSum;
	protected float m_fDepthSum;
	protected int m_iSamples;
	protected float m_fRoll;
	protected float m_fDepth;
	protected float m_fDryRoll;
	protected float m_fDryDepth;
	protected float m_fSideRoll;
	protected float m_fInitialHealth;
	protected bool m_bHealthUnchanged = true;
	protected bool m_bDestroyedChecked;
	protected bool m_bProgressChecked;
	protected bool m_bSinkChecked;
	protected float m_fFullAt = -1;
	protected float m_fFullHeight;
	protected float m_fSinkVelocityIntegral;
	protected float m_fSinkVelocitySeconds;
	protected bool m_bSeabedFore;
	protected bool m_bSeabedAft;
	protected float m_fBeforeDestruction;
	protected bool m_bReleaseStayedDry = true;
	protected float m_fReleaseExpected;
	protected float m_fActiveSamples;
	protected int m_iActivitySamples;
	protected bool m_bClientDry;
	protected bool m_bClientSingle;
	protected bool m_bClientSide;
	protected bool m_bClientBalanced;
	protected bool m_bClientDestroyed;
	protected bool m_bClientProgress;
	protected float m_fClientDestroyedWater;
	protected SCR_CameraBase m_Camera;
	protected vector m_vViewDirection;
	protected vector m_vBoundsCentre;
	protected float m_fViewDistance;
	protected float m_fViewWater;
	protected float m_fViewAimHeight;
	protected bool m_bSingleShot;
	protected bool m_bSideShot;
	protected float m_fClientFullAt = -1;
	protected float m_fClientFullHeight;
	protected bool m_bClientSinkChecked;

	override bool RunsOnClients() { return true; }
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient()) return 2;
		return super.GetCalmSeconds();
	}
	override protected bool ReadCheckArguments()
	{
		m_bObserver = System.IsCLIParam("cbmcHeldWreckObserver");
		return true;
	}
	override protected void Begin()
	{
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		m_Damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
		if (m_Damage) m_Hull = m_Damage.GetDefaultHitZone();
		if (!m_Flooding || !m_Flooding.IsReady() || !m_Hull || m_Flooding.GetCompartmentCount() < 4)
		{
			Fail("requires_ready_flooding_hull_and_four_volumes");
			return;
		}
		m_fInitialHealth = m_Hull.GetHealth();
		float aft = 1000000;
		vector centre = m_Boat.GetPhysics().GetCenterOfMass();
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
		{
			vector point = m_Flooding.GetCompartmentPoint(slot);
			if (point[0] < centre[0])
			{
				m_aPort.Insert(slot);
				if (point[2] < aft)
				{
					aft = point[2];
					m_iSingle = slot;
				}
			}
			else if (m_iEmpty < 0) m_iEmpty = slot;
			m_fFillSeconds = Math.Max(m_fFillSeconds, m_Flooding.GetFloodSeconds(slot));
			Log(string.Format("event=stage check=held-wreck stage=configuration slot=%1 name=%2 capacity=%3 force_point=%4 fill_seconds=%5", slot, m_Flooding.GetCompartmentName(slot), m_Flooding.GetCompartmentCapacity(slot), point, m_Flooding.GetFloodSeconds(slot)));
			if (Replication.IsClient()) continue;
			CBM_FloodCompartmentComponent volume = m_Flooding.GetCompartmentVolume(slot);
			CBM_FloodCompartmentTestComponent test;
			if (volume) test = volume.GetTestControls();
			if (!test)
			{
				Fail("every_volume_needs_test_component");
				return;
			}
			Log(string.Format("event=stage check=held-wreck stage=authored slot=%1 enabled=%2 damage_percent=%3 water_percent=%4 held=%5 observed_damage=%6 observed_water=%7", slot, test.IsEnabled(), test.GetDamagePercent(), test.GetWaterPercent(), test.GetHoldWaterLevel(), m_Flooding.GetDamage(slot), m_Flooding.GetFlooding(slot)));
			m_aTests.Insert(test);
		}
		if (m_iSingle < 0 || m_iEmpty < 0 || m_aPort.Count() < 2)
		{
			Fail("requires_two_port_volumes_and_one_starboard_volume_with_nonzero_leverage");
			return;
		}
		if (Replication.IsClient())
		{
			m_bClientDry = IsState("dry", 0) && m_Hull.GetHealth() > 0;
			Case("replicated_dry_baseline_on_join", m_bClientDry, Describe());
			CreateObserverCamera();
			return;
		}
		m_Helm.ReleaseHelm();
		Configure("dry", 0);
		s_Active = this;
		Log("event=ready check=held-wreck dry_seeded=1 free_body=1");
	}

	override protected void Update(float t, float timeSlice)
	{
		if (!m_Boat || !m_Boat.GetPhysics())
		{
			Fail("boat_physics_lost");
			return;
		}
		if (!Replication.IsClient() && m_sStage != "destroyed")
			m_bHealthUnchanged = m_bHealthUnchanged && Near(m_Hull.GetHealth(), m_fInitialHealth);
		float elapsed = t - m_fStageStart;
		if (m_sStage == "release")
		{
			for (int drySlot = 0; drySlot < m_Flooding.GetCompartmentCount(); drySlot++)
				m_bReleaseStayedDry = m_bReleaseStayedDry && !m_Flooding.IsOvertopped(drySlot);
		}
		if (t >= m_fNextSample)
		{
			m_fNextSample = t + 0.5;
			Sample(elapsed >= m_fStageSeconds - WINDOW_SECONDS);
		}
		if (Replication.IsClient())
		{
			UpdateObserverCamera();
			UpdateClient(t);
			return;
		}
		if (m_sStage == "destroyed")
		{
			if (!m_bDestroyedChecked && elapsed >= 1)
			{
				m_bDestroyedChecked = true;
				Case("native_destruction_overrides_manual_damage", m_Hull.GetHealth() <= 0 && m_Damage.IsDestroyed() && AllDamage(1), Describe());
			}
			if (!m_bProgressChecked && elapsed >= 5)
			{
				m_bProgressChecked = true;
				Case("destruction_overrides_held_empty_water_progressively", m_Flooding.GetFlooding(m_iEmpty) > EPSILON && m_Flooding.GetFlooding(m_iEmpty) < 1 - EPSILON && m_Flooding.GetTotalFlooding() > m_fBeforeDestruction + EPSILON, Describe());
			}
			if (m_fFullAt < 0 && m_Flooding.GetTotalFlooding() >= 0.999)
			{
				m_fFullAt = t;
				m_fFullHeight = PhysicsHeight();
				Log(string.Format("event=stage check=held-wreck stage=full_flooding t=%1 com_height=%2", t, m_fFullHeight));
			}
			if (m_fFullAt >= 0 && !m_bSinkChecked)
			{
				float sinceFull = t - m_fFullAt;
				if (sinceFull >= 10 && sinceFull <= 15)
				{
					vector velocity = m_Boat.GetPhysics().GetVelocity();
					m_fSinkVelocityIntegral += velocity[1] * timeSlice;
					m_fSinkVelocitySeconds += timeSlice;
				}
				if (sinceFull >= 15)
				{
					m_bSinkChecked = true;
					float drop = m_fFullHeight - PhysicsHeight();
					float meanVelocity;
					if (m_fSinkVelocitySeconds > 0) meanVelocity = m_fSinkVelocityIntegral / m_fSinkVelocitySeconds;
					// A wreck either keeps descending or has reached the seabed along its length, not just at one end.
					bool descending = m_fSinkVelocitySeconds > 4 && meanVelocity < -0.1;
					Case("destroyed_hull_physically_sinks", m_Flooding.GetTotalFlooding() >= 0.999 && drop > 1 && (descending || (m_bSeabedFore && m_bSeabedAft)), string.Format("seconds_since_full=%1 drop_since_full=%2 final_five_seconds_mean_vertical_speed=%3 velocity_window_seconds=%4 seabed_fore=%5 seabed_aft=%6 %7", sinceFull, drop, meanVelocity, m_fSinkVelocitySeconds, m_bSeabedFore, m_bSeabedAft, Describe()));
				}
			}
		}
		if (elapsed < m_fStageSeconds || m_iSamples == 0) return;
		float roll = m_fRollSum / m_iSamples;
		float depth = m_fDepthSum / m_iSamples;
		switch (m_sStage)
		{
			case "dry":
				m_fDryRoll = roll;
				m_fDryDepth = depth;
				Case("free_dry_baseline", IsState("dry", 0) && m_Hull.GetHealth() > 0, Describe());
				Configure("single", 0);
				Stage("single", t, 30);
				break;
			case "single":
				Case("held_full_single_with_zero_damage", IsState("single", 0), Describe());
				Case("held_single_lists_port", roll - m_fDryRoll < -0.05, string.Format("mean_roll=%1 dry_roll=%2 change=%3 %4", roll, m_fDryRoll, roll - m_fDryRoll, Describe()));
				Configure("side", 0);
				Stage("side", t, 30);
				break;
			case "side":
				m_fSideRoll = roll;
				Case("held_port_side_lists_with_zero_damage", IsState("side", 0) && roll - m_fDryRoll < -0.1, string.Format("mean_roll=%1 dry_roll=%2 change=%3 %4", roll, m_fDryRoll, roll - m_fDryRoll, Describe()));
				Configure("balanced", 0);
				Stage("balanced", t, 30);
				break;
			case "balanced":
				Case("balanced_held_water_reduces_list", IsState("balanced", 0) && Math.AbsFloat(roll - m_fDryRoll) < Math.AbsFloat(m_fSideRoll - m_fDryRoll) * 0.9, string.Format("side_roll=%1 balanced_roll=%2 dry_roll=%3 %4", m_fSideRoll, roll, m_fDryRoll, Describe()));
				Case("held_water_reduces_flotation", depth - m_fDryDepth > 0.1, string.Format("mean_depth=%1 dry_depth=%2 drop=%3 %4", depth, m_fDryDepth, depth - m_fDryDepth, Describe()));
				Case("manual_states_preserve_native_health", m_bHealthUnchanged, string.Format("initial_health=%1 current_health=%2", m_fInitialHealth, m_Hull.GetHealth()));
				m_fReleaseExpected = 0;
				for (int releaseSlot = 0; releaseSlot < m_aTests.Count(); releaseSlot++)
				{
					m_aTests[releaseSlot].Configure(true, 11, 50, false);
					m_fReleaseExpected += Math.Max(0.11, 0.5 - 10 / m_Flooding.GetDrainSeconds(releaseSlot)) * m_Flooding.GetBuoyancyCapacity(releaseSlot);
				}
				Stage("release", t, 10);
				break;
			case "release":
				Case("unheld_seed_drains_toward_low_damage_when_dry", m_bReleaseStayedDry && AllDamage(0.11) && Near(m_Flooding.GetTotalFlooding(), m_fReleaseExpected) && m_Flooding.GetTotalFlooding() < 0.49, string.Format("stayed_dry=%1 expected_total=%2 %3", m_bReleaseStayedDry, m_fReleaseExpected, Describe()));
				Configure("side", 11);
				Stage("kill_seed", t, 2);
				break;
			case "kill_seed":
				Case("held_mixed_water_and_low_damage_before_kill", IsState("side", 0.11), Describe());
				m_fBeforeDestruction = m_Flooding.GetTotalFlooding();
				// Local hits are capped by compartment capacity; destroy every role as a sequence does.
				bool applied = m_Flooding.SetCompartmentHealth(0, 0);
				Case("whole_boat_health_destroys_hull", applied && m_Hull.GetHealth() <= 0 && m_Damage.IsDestroyed(), Describe());
				if (!applied || m_Hull.GetHealth() > 0 || !m_Damage.IsDestroyed())
				{
					Fail("whole_boat_destruction_failed");
					return;
				}
				Stage("destroyed", t, m_fFillSeconds + 35);
				break;
			case "destroyed":
				Case("destroyed_hull_fully_floods_despite_manual_holds", AllDamage(1) && m_Flooding.GetTotalFlooding() > 0.999, Describe());
				if (!m_bSinkChecked) Case("destroyed_hull_physically_sinks", false, "full_flooding_descent_window_not_reached=1 " + Describe());
				Finish();
				break;
		}
	}

	protected void Configure(string state, float damagePercent)
	{
		for (int slot = 0; slot < m_aTests.Count(); slot++)
			m_aTests[slot].Configure(true, damagePercent, ExpectedWater(state, slot) * 100, state != "dry");
	}
	protected float ExpectedWater(string state, int slot)
	{
		if (state == "balanced") return 0.5;
		if (state == "single" && slot == m_iSingle) return 1;
		if (state == "side" && m_aPort.Contains(slot)) return 1;
		return 0;
	}
	protected bool IsState(string state, float damage)
	{
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
			if (!Near(m_Flooding.GetDamage(slot), damage) || !Near(m_Flooding.GetFlooding(slot), ExpectedWater(state, slot))) return false;
		return true;
	}
	protected bool AllDamage(float damage)
	{
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
			if (!Near(m_Flooding.GetDamage(slot), damage)) return false;
		return true;
	}
	protected bool Near(float value, float expected) { return Math.AbsFloat(value - expected) <= EPSILON; }
	//! Records seabed contact on each side of the full wreck's centre of mass.
	static void RecordContact(IEntity owner, IEntity other, Contact contact)
	{
		if (!s_Active || s_Active.m_Boat != owner || s_Active.m_fFullAt < 0 || !GenericTerrainEntity.Cast(other) || Math.AbsFloat(contact.Normal[1]) <= 0.5) return;
		if (owner.CoordToLocal(contact.Position)[2] >= owner.GetPhysics().GetCenterOfMass()[2]) s_Active.m_bSeabedFore = true;
		else s_Active.m_bSeabedAft = true;
	}
	protected float PhysicsHeight()
	{
		vector transform[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(transform);
		return transform[3][1];
	}
	protected void Stage(string stage, float t, float seconds)
	{
		m_sStage = stage;
		m_fStageStart = t;
		m_fStageSeconds = seconds;
		m_fRollSum = 0;
		m_fDepthSum = 0;
		m_iSamples = 0;
		m_fActiveSamples = 0;
		m_iActivitySamples = 0;
		Log(string.Format("event=stage check=held-wreck stage=%1 seconds=%2 %3", stage, seconds, Describe()));
	}
	protected void Sample(bool inWindow)
	{
		Physics physics = m_Boat.GetPhysics();
		m_iActivitySamples++;
		if (physics.IsActive()) m_fActiveSamples++;
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		m_fRoll = Math.Atan2(-transform[0][1], transform[1][1]) * Math.RAD2DEG;
		vector center = m_Boat.CoordToParent(physics.GetCenterOfMass());
		float water;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, center[0], center[1], center[2], water)) return;
		m_fDepth = water - center[1];
		if (inWindow)
		{
			m_fRollSum += m_fRoll;
			m_fDepthSum += m_fDepth;
			m_iSamples++;
		}
		Log(string.Format("event=flood check=held-wreck stage=%1 active=%2 %3", m_sStage, physics.IsActive(), Describe()));
	}
	protected string Describe()
	{
		float activeFraction;
		if (m_iActivitySamples > 0) activeFraction = m_fActiveSamples / m_iActivitySamples;
		return string.Format("health=%1 destroyed=%2 total=%3 single_damage=%4 single_water=%5 empty_damage=%6 empty_water=%7 roll=%8 depth=%9", m_Hull.GetHealth(), m_Damage.IsDestroyed(), m_Flooding.GetTotalFlooding(), m_Flooding.GetDamage(m_iSingle), m_Flooding.GetFlooding(m_iSingle), m_Flooding.GetDamage(m_iEmpty), m_Flooding.GetFlooding(m_iEmpty), m_fRoll, m_fDepth) + string.Format(" velocity=%1 angular=%2 active_fraction=%3", m_Boat.GetPhysics().GetVelocity(), m_Boat.GetPhysics().GetAngularVelocity(), activeFraction);
	}
	protected void UpdateClient(float t)
	{
		if (IsState("dry", 0))
		{
			m_fDryRoll = m_fRoll;
			m_fDryDepth = m_fDepth;
		}
		if (!m_bClientSingle && IsState("single", 0) && m_fRoll - m_fDryRoll < -0.05)
		{
			m_bClientSingle = true;
			Case("replicated_held_single_lists", true, Describe());
		}
		if (m_bClientSingle && !m_bSingleShot && IsState("single", 0) && m_fRoll - m_fDryRoll < -0.1)
		{
			m_bSingleShot = true;
			System.MakeScreenshot("$profile:CBMHeldWreck/held_single");
		}
		if (!m_bClientSide && IsState("side", 0) && m_fRoll - m_fDryRoll < -0.1)
		{
			m_bClientSide = true;
			Case("replicated_held_side_lists", true, Describe());
		}
		if (m_bClientSide && !m_bSideShot && IsState("side", 0) && m_fRoll - m_fDryRoll < -0.2)
		{
			m_bSideShot = true;
			System.MakeScreenshot("$profile:CBMHeldWreck/held_side");
		}
		if (!m_bClientBalanced && IsState("balanced", 0))
		{
			m_bClientBalanced = true;
			Case("replicated_balanced_held_water", true, Describe());
		}
		if (!m_bClientDestroyed && m_Hull.GetHealth() <= 0 && AllDamage(1))
		{
			m_bClientDestroyed = true;
			m_fClientDestroyedWater = m_Flooding.GetFlooding(m_iEmpty);
			Case("replicated_destruction_overrides_manual_damage", true, Describe());
		}
		if (m_bClientDestroyed && !m_bClientProgress && m_Flooding.GetFlooding(m_iEmpty) > m_fClientDestroyedWater + EPSILON && m_Flooding.GetFlooding(m_iEmpty) < 1 - EPSILON)
		{
			m_bClientProgress = true;
			Case("replicated_wreck_progressive_fill", true, Describe());
		}
		if (m_bClientDestroyed && m_fClientFullAt < 0 && m_Flooding.GetTotalFlooding() >= 0.999)
		{
			m_fClientFullAt = t;
			m_fClientFullHeight = PhysicsHeight();
		}
		if (m_fClientFullAt >= 0 && !m_bClientSinkChecked && t - m_fClientFullAt >= 15)
		{
			m_bClientSinkChecked = true;
			float drop = m_fClientFullHeight - PhysicsHeight();
			Case("replicated_wreck_physically_sinks", m_Flooding.GetTotalFlooding() >= 0.999 && drop > 1, string.Format("seconds_since_full=%1 drop_since_full=%2 %3", t - m_fClientFullAt, drop, Describe()));
			System.MakeScreenshot("$profile:CBMHeldWreck/sinking_wreck");
		}
		if (m_bClientSinkChecked && t - m_fClientFullAt >= 17)
		{
			Case("replicated_complete_sequence", m_bClientDry && m_bClientSingle && m_bClientSide && m_bClientBalanced && m_bClientProgress, "dry_held_single_held_side_balanced_and_destroyed_seen=1");
			Finish();
		}
		else if (t > 60 + 3 * 30 + m_fFillSeconds + 60) Fail("observer_held_water_or_wreck_timeout");
	}

	protected void CreateObserverCamera()
	{
		FileIO.MakeDirectory("$profile:CBMHeldWreck");
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, m_World, params));
		if (!m_Camera) return;
		m_Camera.SetFarPlane(5000);
		m_Camera.SetFOVDegree(25);
		vector mins, maxs;
		m_Boat.GetBounds(mins, maxs);
		m_vBoundsCentre = (mins + maxs) * 0.5;
		vector boat[4];
		m_Boat.GetTransform(boat);
		vector right = Vector(boat[0][0], 0, boat[0][2]).Normalized();
		vector ahead = Vector(boat[2][0], 0, boat[2][2]).Normalized();
		m_vViewDirection = (ahead * 0.7 - right).Normalized();
		float length = maxs[2] - mins[2];
		float beam = maxs[0] - mins[0];
		vector centre = m_Boat.CoordToParent(m_vBoundsCentre);
		m_fViewWater = m_World.GetOceanHeight(centre[0], centre[2]);
		float aboveWater = Math.Max(1, centre[1] + (maxs[1] - mins[1]) * 0.5 - m_fViewWater);
		m_fViewAimHeight = aboveWater * 0.45;
		float tanUp = Math.Tan(12.5 * Math.DEG2RAD) * 0.85;
		float halfDepth = (length * 0.574 + beam * 0.819) * 0.5;
		float halfWidth = (length * 0.819 + beam * 0.574) * 0.5;
		m_fViewDistance = halfDepth + Math.Max(halfWidth / (tanUp * 16.0 / 9.0), aboveWater * 0.5 / tanUp);
	}
	protected void UpdateObserverCamera()
	{
		if (!m_Camera) return;
		vector aim = m_Boat.CoordToParent(m_vBoundsCentre);
		aim[1] = m_fViewWater + m_fViewAimHeight;
		vector position = aim + m_vViewDirection * m_fViewDistance;
		position[1] = m_fViewWater + 4;
		vector camera[4];
		Math3D.DirectionAndUpMatrix((aim - position).Normalized(), vector.Up, camera);
		camera[3] = position;
		m_Camera.SetWorldTransform(camera);
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera) cameras.SetCamera(m_Camera);
	}
	override protected void End()
	{
		if (s_Active == this) s_Active = null;
		if (m_Camera)
		{
			GetGame().GetCameraManager().SetCamera(null);
			SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
			m_Camera = null;
		}
		super.End();
	}
}
