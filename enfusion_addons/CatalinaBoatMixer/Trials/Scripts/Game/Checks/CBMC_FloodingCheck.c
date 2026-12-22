//! Damage the actual hull through native damage contexts, watch compartment filling and measure
//! the ship's response. No flooding state is assigned by this check. The same ship receives two
//! port increments, matching starboard damage, then native Hull destruction. An optional client
//! observes replicated state; it never damages the hull or applies forces.
class CBMC_FloodingCheck : CBMC_Check
{
	static const float SAMPLE_SECONDS = 0.1;
	static const float WINDOW_SECONDS = 5;
	static const float EPSILON = 0.015;
	static const string SHOT_DIRECTORY = "$profile:CBMFlooding";
	static const float SHOT_SETTLE_SECONDS = 5;
	protected static CBMC_FloodingCheck s_Active;

	protected CBM_FloodingComponent m_Flooding;
	protected SCR_DamageManagerComponent m_Damage;
	protected HitZone m_Hull;
	protected int m_iPort;
	protected int m_iStarboard = 1;
	protected int m_iAftPort = 2;
	protected float m_fHeavySeconds = 90;
	protected float m_fHeavyMaxRoll = 20;
	protected float m_fHeavyMaxPitch = 15;
	protected float m_fHeavyMaxAngular = 30;
	protected float m_fPeakRoll;
	protected float m_fPeakPitch;
	protected float m_fPeakAngular;
	protected float m_fAbsRollSum;
	protected int m_iStageSamples;
	protected float m_fSingleQuarterPeak;
	protected float m_fHoldSeconds = 45;
	protected float m_fLateJoinHoldSeconds = 90;
	protected float m_fSinkSeconds = 150;
	protected float m_fKeelY = -8.5;
	protected float m_fKeelReach = 100;
	protected float m_fWreckSpeed = 0.2;
	protected float m_fWreckWindowSpeed;
	protected int m_iWreckContacts;
	protected float m_fRepairSeconds = 60;
	protected float m_fRepairAngle = 0.5;
	protected float m_fRepairDepth = 0.5;
	protected float m_fMinList = 0.5;
	protected float m_fMinTrim = 0.2;
	protected float m_fMinSink = 2;
	protected float m_fMaxEarlySink = 2;
	protected float m_fExplosion = 200;
	protected float m_fFragmentation = 1000;
	protected float m_fObserverWait;
	protected string m_sStage = "baseline";
	protected float m_fStageStart;
	protected float m_fStageDuration;
	protected float m_fNextSample;
	protected float m_fRollSum;
	protected float m_fPitchSum;
	protected float m_fDepthSum;
	protected int m_iSamples;
	protected float m_fBaselineRoll;
	protected float m_fBaselinePitch;
	protected float m_fBaselineDepth;
	protected float m_fPortRoll;
	protected float m_fExplosionLoss;
	protected float m_fBeforeDestruction;
	protected float m_fLastDepth;
	protected float m_fDestructionDepth;
	protected float m_fEarlySink;
	protected bool m_bDestructionProgress;
	protected bool m_bRepairProgress;
	protected float m_fBeforeRepair;
	protected bool m_bClientSawPartial;
	protected bool m_bClientSawList;
	protected bool m_bClientSawDestroyed;
	protected bool m_bClientSawDraining;
	protected bool m_bClientSawRepaired;
	protected bool m_bClientOwnedWhileDamaged;
	protected bool m_bObserver;
	protected bool m_bControls;
	protected bool m_bLateJoin;
	protected bool m_bHeavy;
	protected bool m_bWaves;
	protected bool m_bCaptain;
	protected bool m_bEntryRequested;
	protected bool m_bCaptainOwned;
	protected ChimeraCharacter m_Captain;
	protected string m_sRun;
	protected SCR_CameraBase m_Camera;
	protected vector m_vViewDirection;
	protected vector m_vBoundsCentre;
	protected float m_fViewDistance;
	protected float m_fViewWater;
	protected float m_fViewAimHeight;
	protected int m_iShot;
	protected float m_fShotConditionSince = -1;
	protected float m_fFinalShotAt = -1;
	protected ref array<string> m_aShots = {"baseline", "port", "paired", "flooded"};
	protected ref array<CBM_FloodCompartmentTestComponent> m_aSavedControls = {};

	override bool RunsOnClients() { return true; }

	//! Holds compartments whose controls the world saved as enabled dry until Begin releases them,
	//! so the check starts on an undamaged, upright boat.
	override protected bool FindBoat()
	{
		if (!super.FindBoat())
			return false;

		array<Managed> controls = {};
		m_Boat.FindComponents(CBM_FloodCompartmentTestComponent, controls);
		foreach (Managed control : controls)
		{
			CBM_FloodCompartmentTestComponent test = CBM_FloodCompartmentTestComponent.Cast(control);
			if (!test.IsEnabled())
				continue;
			test.Configure(true, 0, 0, true);
			m_aSavedControls.Insert(test);
		}
		return true;
	}

	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient())
			return 2;
		if (m_bWaves)
			return 30;

		return super.GetCalmSeconds();
	}

	//! Heavy waves use the material's authored sea rather than the diagnostic calm. The base
	//! method still owns reading and restoring that authored value, including failure cleanup.
	override protected void CalmSea()
	{
		super.CalmSea();
		if (!m_bWaves || m_bFinished)
			return;
		if (!m_Ocean || !m_Ocean.SetParam("OceanWindSpeed", m_fAuthoredWindSpeed))
		{
			Fail("authored_waves_not_set");
			return;
		}
		Log(string.Format("event=sea check=flooding waves=1 wind=%1 build_seconds=30", m_fAuthoredWindSpeed));
	}

	override protected bool ReadCheckArguments()
	{
		string text;
		if (System.GetCLIParam("cbmcFloodingPort", text)) m_iPort = text.ToInt();
		if (System.GetCLIParam("cbmcFloodingStarboard", text)) m_iStarboard = text.ToInt();
		if (System.GetCLIParam("cbmcFloodingAftPort", text)) m_iAftPort = text.ToInt();
		if (System.GetCLIParam("cbmcFloodingHeavyHoldSeconds", text)) m_fHeavySeconds = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingHeavyMaxRollDegrees", text)) m_fHeavyMaxRoll = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingHeavyMaxPitchDegrees", text)) m_fHeavyMaxPitch = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingHeavyMaxAngularDegrees", text)) m_fHeavyMaxAngular = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingHoldSeconds", text)) m_fHoldSeconds = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingLateJoinHoldSeconds", text)) m_fLateJoinHoldSeconds = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingSinkSeconds", text)) m_fSinkSeconds = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingKeelY", text)) m_fKeelY = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingKeelReach", text)) m_fKeelReach = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingWreckSpeed", text)) m_fWreckSpeed = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingRepairSeconds", text)) m_fRepairSeconds = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingRepairAngleDegrees", text)) m_fRepairAngle = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingRepairDepthMetres", text)) m_fRepairDepth = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingMinListDegrees", text)) m_fMinList = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingMinTrimDegrees", text)) m_fMinTrim = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingMinSinkMetres", text)) m_fMinSink = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingMaxEarlySinkMetres", text)) m_fMaxEarlySink = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingExplosion", text)) m_fExplosion = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingFragmentation", text)) m_fFragmentation = text.ToFloat();
		if (System.GetCLIParam("cbmcFloodingObserverWait", text)) m_fObserverWait = text.ToFloat();
		m_bObserver = System.IsCLIParam("cbmcFloodingObserver");
		m_bControls = System.IsCLIParam("cbmcFloodingControls");
		m_bLateJoin = System.IsCLIParam("cbmcFloodingLateJoin");
		m_bHeavy = System.IsCLIParam("cbmcFloodingHeavy");
		m_bWaves = System.IsCLIParam("cbmcFloodingWaves");
		m_bCaptain = System.IsCLIParam("cbmcCaptain");
		if ((m_bHeavy && (m_bObserver || m_bCaptain || m_bLateJoin)) || (m_bWaves && !m_bHeavy) || m_fHeavySeconds < WINDOW_SECONDS || m_fHeavyMaxRoll <= 0 || m_fHeavyMaxPitch <= 0 || m_fHeavyMaxAngular <= 0)
		{
			Fail("heavy_requires_server_only_positive_limits");
			return false;
		}
		if (m_bObserver && !RequireArgument("cbmcRun", m_sRun))
			return false;
		if (m_fHoldSeconds < WINDOW_SECONDS || m_fSinkSeconds < WINDOW_SECONDS || m_fRepairSeconds < WINDOW_SECONDS || m_fRepairAngle <= 0 || m_fRepairDepth <= 0 || m_fMinList <= 0 || m_fMinTrim <= 0 || m_fMinSink <= 0 || m_fMaxEarlySink <= 0)
		{
			Fail("invalid_flooding_limits");
			return false;
		}
		return true;
	}

	override protected void Begin()
	{
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		m_Damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
		if (m_Damage) m_Hull = m_Damage.GetDefaultHitZone();
		if (!m_Flooding || !m_Flooding.IsReady() || !m_Hull)
		{
			Fail("missing_ready_flooding_or_hull");
			return;
		}
		int count = m_Flooding.GetCompartmentCount();
		if (m_iPort < 0 || m_iPort >= count || m_iStarboard < 0 || m_iStarboard >= count || m_iPort == m_iStarboard)
		{
			Fail("invalid_compartment_indices");
			return;
		}
		vector port = m_Flooding.GetCompartmentPoint(m_iPort);
		vector starboard = m_Flooding.GetCompartmentPoint(m_iStarboard);
		if (port[0] >= 0 || starboard[0] <= 0 || port[2] <= 0 || starboard[2] <= 0 || m_Flooding.GetFloodSeconds() <= 0)
		{
			Fail("check_requires_forward_port_and_starboard_compartments");
			return;
		}
		if (m_bHeavy)
		{
			if (m_iAftPort < 0 || m_iAftPort >= count || m_iAftPort == m_iPort || m_fHeavySeconds < m_Flooding.GetFloodSeconds() + WINDOW_SECONDS)
			{
				Fail("heavy_requires_aft_port_and_time_to_fill");
				return;
			}
			vector aftPort = m_Flooding.GetCompartmentPoint(m_iAftPort);
			if (aftPort[0] >= 0 || aftPort[2] >= 0)
			{
				Fail("heavy_compartment_is_not_aft_port");
				return;
			}
		}
		if (Replication.IsClient())
		{
			if (m_bLateJoin)
			{
				m_aShots[0] = "initial";
				Case("late_join_state", m_Flooding.GetDamage(m_iPort) > EPSILON && m_Flooding.GetFlooding(m_iPort) > EPSILON, string.Format("first_ready_port_damage=%1 first_ready_port_flood=%2 total=%3", m_Flooding.GetDamage(m_iPort), m_Flooding.GetFlooding(m_iPort), m_Flooding.GetTotalFlooding()));
			}
			if (m_bObserver) CreateObserverCamera();
			return;
		}

		m_Helm.ReleaseHelm();
		foreach (CBM_FloodCompartmentTestComponent test : m_aSavedControls)
			test.Configure(false, 0, 0, false);
		if (m_bControls)
			Case("manual_controls", CBMC_FloodingControls.Run(m_Boat), "actual_testing_prefab_user_actions_exercised=1");
		s_Active = this;
		m_fStageDuration = WINDOW_SECONDS + m_fObserverWait;
		Log(string.Format("event=ready check=flooding compartments=%1 flood_seconds=%2 observer_wait=%3", count, m_Flooding.GetFloodSeconds(), m_fObserverWait));
	}

	override protected void Update(float t, float timeSlice)
	{
		if (!m_Boat || !m_Boat.GetPhysics())
		{
			Fail("boat_physics_lost");
			return;
		}
		float since = t - m_fStageStart;
		if (t >= m_fNextSample)
		{
			m_fNextSample = t + SAMPLE_SECONDS;
			Sample(t, since >= m_fStageDuration - WINDOW_SECONDS);
		}
		if (Replication.IsClient())
		{
			if (m_bCaptain) UpdateCaptain(t);
			if (m_bObserver) UpdateObserverCamera(t);
			ObserveClient(t);
			return;
		}
		if (m_sStage == "destroyed" && since >= 1 && since <= 5)
			m_bDestructionProgress = m_bDestructionProgress || (m_Flooding.GetTotalFlooding() > m_fBeforeDestruction + EPSILON && m_Flooding.GetTotalFlooding() < 1 - EPSILON);
		if (m_sStage == "repair" && since >= 2 && since <= 5)
			m_bRepairProgress = m_bRepairProgress || (AllTargetsExcept(-1, -1, 0) && m_Flooding.GetTotalFlooding() > EPSILON && m_Flooding.GetTotalFlooding() < m_fBeforeRepair - EPSILON);
		if (since < m_fStageDuration || m_iSamples == 0)
			return;

		float roll = m_fRollSum / m_iSamples;
		float pitch = m_fPitchSum / m_iSamples;
		float depth = m_fDepthSum / m_iSamples;
		switch (m_sStage)
		{
			case "baseline":
				m_fBaselineRoll = roll;
				m_fBaselinePitch = pitch;
				m_fBaselineDepth = depth;
				Case("undamaged", AllTargetsExcept(-1, -1, 0) && m_Flooding.GetTotalFlooding() < EPSILON && m_Hull.GetHealth() > 0, Describe(roll, pitch, depth));
				if (m_bHeavy)
				{
					DamageTo(m_iPort, 1);
					Stage("heavy_quarter", t, m_fHeavySeconds);
					break;
				}
				if (m_bCaptain && !m_bLateJoin)
					Case("server_captain_seated", GetPilotSlot() && GetPilotSlot().GetOccupant(), "native_pilot_slot_checked_before_damage=1");
				float before = m_Hull.GetHealth();
				ApplyContext(EDamageType.FRAGMENTATION, m_fFragmentation, m_iPort);
				Case("fragmentation_filtered", Math.AbsFloat(before - m_Hull.GetHealth()) < EPSILON, string.Format("raw=%1 health_loss=%2", m_fFragmentation, before - m_Hull.GetHealth()));
				before = m_Hull.GetHealth();
				ApplyContext(EDamageType.EXPLOSIVE, m_fExplosion, m_iPort);
				m_fExplosionLoss = before - m_Hull.GetHealth();
				Stage("modifiers", t, 1);
				break;

			case "modifiers":
				float expected = m_fExplosionLoss / (m_Hull.GetMaxHealth() * m_Flooding.GetCompartmentCapacity(m_iPort));
				Case("effective_damage_routed", m_fExplosionLoss > 0 && m_fExplosionLoss < m_fExplosion && Math.AbsFloat(m_Flooding.GetDamage(m_iPort) - expected) < EPSILON && AllTargetsExcept(m_iPort, -1, 0), string.Format("raw=%1 health_loss=%2 target=%3 expected=%4", m_fExplosion, m_fExplosionLoss, m_Flooding.GetDamage(m_iPort), expected));
				DamageTo(m_iPort, 0.25);
				Stage("quarter", t, Math.Min(3, m_Flooding.GetFloodSeconds() * 0.125));
				break;

			case "quarter":
				Case("progressive_quarter", Math.AbsFloat(m_Flooding.GetDamage(m_iPort) - 0.25) < EPSILON && m_Flooding.GetFlooding(m_iPort) > 0 && m_Flooding.GetFlooding(m_iPort) < 0.25 - EPSILON && AllTargetsExcept(m_iPort, -1, 0), string.Format("target=%1 flooded=%2", m_Flooding.GetDamage(m_iPort), m_Flooding.GetFlooding(m_iPort)));
				DamageTo(m_iPort, 0.5);
				float portSeconds = m_fHoldSeconds;
				if (m_bLateJoin) portSeconds = Math.Max(portSeconds, m_fLateJoinHoldSeconds);
				Stage("port", t, portSeconds);
				break;

			case "port":
				m_fPortRoll = roll;
				Case("repeated_local_damage", Math.AbsFloat(m_Flooding.GetDamage(m_iPort) - 0.5) < EPSILON && Math.AbsFloat(m_Flooding.GetFlooding(m_iPort) - 0.5) < EPSILON && AllTargetsExcept(m_iPort, -1, 0), Describe(roll, pitch, depth));
				Case("port_lists_down", roll - m_fBaselineRoll < -m_fMinList, Describe(roll, pitch, depth));
				if (m_bCaptain && m_bLateJoin)
					Case("server_captain_seated_after_damage", GetPilotSlot() && GetPilotSlot().GetOccupant() && m_Flooding.GetFlooding(m_iPort) > EPSILON, "native_pilot_slot_checked_after_late_join=1");
				DamageTo(m_iStarboard, 0.5);
				Stage("bow_pair", t, m_fHoldSeconds);
				break;

			case "bow_pair":
				Case("paired_compartments", Math.AbsFloat(m_Flooding.GetFlooding(m_iPort) - 0.5) < EPSILON && Math.AbsFloat(m_Flooding.GetFlooding(m_iStarboard) - 0.5) < EPSILON && AllTargetsExcept(m_iPort, m_iStarboard, 0), Describe(roll, pitch, depth));
				Case("opposite_damage_corrects_list", Math.AbsFloat(roll - m_fBaselineRoll) < Math.AbsFloat(m_fPortRoll - m_fBaselineRoll) * 0.7, Describe(roll, pitch, depth));
				Case("bow_trims_down", pitch - m_fBaselinePitch < -m_fMinTrim, Describe(roll, pitch, depth));
				m_fBeforeRepair = m_Flooding.GetTotalFlooding();
				m_Damage.FullHeal();
				// FullHeal skips zones still classified UNDAMAGED despite missing health.
				m_Hull.SetHealthScaled(1);
				Stage("repair", t, m_fRepairSeconds);
				break;

			case "repair":
				Case("repair_drains_progressively", m_bRepairProgress && AllTargetsExcept(-1, -1, 0) && m_Flooding.GetTotalFlooding() < EPSILON && Math.AbsFloat(m_Hull.GetHealth() - m_Hull.GetMaxHealth()) < EPSILON, Describe(roll, pitch, depth));
				Case("repair_restores_attitude", Math.AbsFloat(roll - m_fBaselineRoll) < m_fRepairAngle && Math.AbsFloat(pitch - m_fBaselinePitch) < m_fRepairAngle && Math.AbsFloat(depth - m_fBaselineDepth) < m_fRepairDepth, Describe(roll, pitch, depth));
				m_fBeforeDestruction = m_Flooding.GetTotalFlooding();
				m_fDestructionDepth = m_fLastDepth;
				m_Hull.SetHealth(0);
				Stage("destroyed", t, m_fSinkSeconds);
				break;

			case "destroyed":
				Case("destruction_fills_progressively", m_bDestructionProgress && AllTargetsExcept(-1, -1, 1) && m_Flooding.GetTotalFlooding() > 1 - EPSILON && m_Hull.GetHealth() <= 0, Describe(roll, pitch, depth));
				Case("destruction_preserves_support", m_fEarlySink < m_fMaxEarlySink, string.Format("first_two_seconds_sink=%1 max_metres=%2", m_fEarlySink, m_fMaxEarlySink));
				Case("lost_support_sinks", depth - m_fBaselineDepth > m_fMinSink, Describe(roll, pitch, depth));
				Case("wreck_settled", m_iWreckContacts > 0 && m_fWreckWindowSpeed < m_fWreckSpeed, string.Format("external_contacts=%1 final_window_max_speed=%2 limit=%3 velocity=%4", m_iWreckContacts, m_fWreckWindowSpeed, m_fWreckSpeed, m_Boat.GetPhysics().GetVelocity()));
				Finish();
				break;

			case "heavy_quarter":
				float quarterHealth = m_Hull.GetMaxHealth() * (1 - m_Flooding.GetCompartmentCapacity(m_iPort));
				Case("single_quarter_full", m_Flooding.GetDamage(m_iPort) > 1 - EPSILON && m_Flooding.GetFlooding(m_iPort) > 1 - EPSILON && AllTargetsExcept(m_iPort, -1, 0) && Math.AbsFloat(m_Hull.GetHealth() - quarterHealth) < EPSILON, HeavyDescribe(roll, pitch, depth));
				Case("single_quarter_manageable", m_fPeakRoll < m_fHeavyMaxRoll && m_fPeakPitch < m_fHeavyMaxPitch && m_fPeakAngular < m_fHeavyMaxAngular && !m_Damage.IsDestroyed(), HeavyDescribe(roll, pitch, depth));
				Case("single_quarter_lists_port", roll - m_fBaselineRoll < -m_fMinList, HeavyDescribe(roll, pitch, depth));
				m_fSingleQuarterPeak = m_fPeakRoll;
				DamageTo(m_iAftPort, 1);
				Stage("heavy_side", t, m_fHeavySeconds);
				break;

			case "heavy_side":
				float sideHealth = m_Hull.GetMaxHealth() * (1 - m_Flooding.GetCompartmentCapacity(m_iPort) - m_Flooding.GetCompartmentCapacity(m_iAftPort));
				Case("port_side_full", m_Flooding.GetFlooding(m_iPort) > 1 - EPSILON && m_Flooding.GetFlooding(m_iAftPort) > 1 - EPSILON && AllTargetsExcept(m_iPort, m_iAftPort, 0) && Math.AbsFloat(m_Hull.GetHealth() - sideHealth) < EPSILON && !m_Damage.IsDestroyed(), HeavyDescribe(roll, pitch, depth));
				Case("port_side_greater_response", m_fPeakRoll > m_fSingleQuarterPeak + m_fMinList, HeavyDescribe(roll, pitch, depth));
				Case("port_side_no_violent_spin", m_fPeakAngular < m_fHeavyMaxAngular, HeavyDescribe(roll, pitch, depth));
				Finish();
				break;
		}
	}

	protected void Stage(string name, float t, float duration)
	{
		m_sStage = name;
		m_fStageStart = t;
		m_fStageDuration = duration;
		m_fRollSum = 0;
		m_fPitchSum = 0;
		m_fDepthSum = 0;
		m_iSamples = 0;
		m_fPeakRoll = 0;
		m_fPeakPitch = 0;
		m_fPeakAngular = 0;
		m_fAbsRollSum = 0;
		m_iStageSamples = 0;
		Log(string.Format("event=stage check=flooding stage=%1 t=%2 seconds=%3", name, t, duration));
	}

	protected void DamageTo(int index, float fraction)
	{
		float amount = Math.Max(0, fraction - m_Flooding.GetDamage(index)) * m_Hull.GetMaxHealth() * m_Flooding.GetCompartmentCapacity(index);
		m_Flooding.DamageCompartment(index, amount);
	}

	protected void ApplyContext(EDamageType type, float amount, int index)
	{
		vector hit[3];
		hit[0] = m_Boat.CoordToParent(m_Flooding.GetCompartmentPoint(index));
		hit[1] = vector.Up;
		hit[2] = vector.Up;
		SCR_DamageContext context = new SCR_DamageContext(type, amount, hit, m_Boat, m_Hull, Instigator.CreateInstigator(null), null, -1, -1);
		m_Damage.HandleDamage(context);
	}

	protected bool AllTargetsExcept(int first, int second, float expected)
	{
		for (int i = 0; i < m_Flooding.GetCompartmentCount(); i++)
		{
			if (i != first && i != second && Math.AbsFloat(m_Flooding.GetDamage(i) - expected) > EPSILON)
				return false;
		}
		return true;
	}

	protected void Sample(float t, bool inWindow)
	{
		Physics physics = m_Boat.GetPhysics();
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		float roll = Math.Atan2(-transform[0][1], transform[1][1]) * Math.RAD2DEG;
		float pitch = Math.Asin(Math.Clamp(transform[2][1], -1, 1)) * Math.RAD2DEG;
		if (m_bHeavy)
		{
			m_fPeakRoll = Math.Max(m_fPeakRoll, Math.AbsFloat(roll));
			m_fPeakPitch = Math.Max(m_fPeakPitch, Math.AbsFloat(pitch));
			m_fPeakAngular = Math.Max(m_fPeakAngular, physics.GetAngularVelocity().Length() * Math.RAD2DEG);
			m_fAbsRollSum += Math.AbsFloat(roll);
			m_iStageSamples++;
		}
		vector center = m_Boat.CoordToParent(physics.GetCenterOfMass());
		float water;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, center[0], center[1], center[2], water))
			return;
		float depth = water - center[1];
		m_fLastDepth = depth;
		if (!Replication.IsClient() && m_sStage == "destroyed" && t - m_fStageStart <= 2)
			m_fEarlySink = Math.Max(m_fEarlySink, depth - m_fDestructionDepth);
		if (inWindow)
		{
			m_fRollSum += roll;
			m_fPitchSum += pitch;
			m_fDepthSum += depth;
			m_iSamples++;
			if (m_sStage == "destroyed")
				m_fWreckWindowSpeed = Math.Max(m_fWreckWindowSpeed, physics.GetVelocity().Length());
		}
		string compartments;
		for (int i = 0; i < m_Flooding.GetCompartmentCount(); i++)
			compartments += string.Format(" %1=%2/%3", m_Flooding.GetCompartmentName(i), m_Flooding.GetDamage(i).ToString(-1, 3), m_Flooding.GetFlooding(i).ToString(-1, 3));
		string machine = "server";
		if (Replication.IsClient()) machine = "client";
		RplComponent rpl = RplComponent.Cast(m_Boat.FindComponent(RplComponent));
		BaseCompartmentSlot pilot = GetPilotSlot();
		compartments += string.Format(" owner_proxy=%1 pilot=%2", rpl && rpl.IsOwnerProxy(), pilot && pilot.GetOccupant());
		vector fore = m_Boat.CoordToParent(Vector(0, m_fKeelY, m_fKeelReach));
		vector aft = m_Boat.CoordToParent(Vector(0, m_fKeelY, -m_fKeelReach));
		vector keel = m_Boat.CoordToParent(Vector(0, m_fKeelY, 0));
		float bed = m_World.GetSurfaceY(center[0], center[2]);
		float bedFore = m_World.GetSurfaceY(fore[0], fore[2]);
		float bedAft = m_World.GetSurfaceY(aft[0], aft[2]);
		compartments += string.Format(" bed=%1 bed_fore=%2 bed_aft=%3 keel_clearance=%4 velocity=%5 angular=%6 wreck_contacts=%7", bed.ToString(-1, 2), bedFore.ToString(-1, 2), bedAft.ToString(-1, 2), (keel[1] - bed).ToString(-1, 2), physics.GetVelocity(), physics.GetAngularVelocity(), m_iWreckContacts);
		Log(string.Format("event=flood machine=%1 t=%2 stage=%3 health=%4 roll=%5 pitch=%6 depth=%7 total=%8%9", machine, t.ToString(-1, 1), m_sStage, m_Hull.GetHealth().ToString(-1, 1), roll.ToString(-1, 3), pitch.ToString(-1, 3), depth.ToString(-1, 3), m_Flooding.GetTotalFlooding().ToString(-1, 3), compartments));
		if (Replication.IsClient())
		{
			float total = m_Flooding.GetTotalFlooding();
			m_bClientSawPartial = m_bClientSawPartial || (total > EPSILON && total < 1 - EPSILON);
			m_bClientSawList = m_bClientSawList || (m_Flooding.GetDamage(m_iStarboard) < EPSILON && roll < -m_fMinList);
			m_bClientSawDestroyed = m_bClientSawDestroyed || (m_Hull.GetHealth() <= 0 && total > 1 - EPSILON && depth - m_fFloatDepth > m_fMinSink);
			if (m_bClientSawPartial && m_Hull.GetHealth() > 0 && AllTargetsExcept(-1, -1, 0))
			{
				m_bClientSawDraining = m_bClientSawDraining || total > EPSILON;
				m_bClientSawRepaired = m_bClientSawRepaired || (m_bClientSawDraining && total < EPSILON);
			}
			m_bClientOwnedWhileDamaged = m_bClientOwnedWhileDamaged || (m_bCaptainOwned && rpl && rpl.IsOwnerProxy() && total > EPSILON && m_Hull.GetHealth() > 0);
		}
	}

	protected void ObserveClient(float t)
	{
		if (m_bClientSawDestroyed)
		{
			// Give the final screenshot its end-of-frame capture and a second to reach disk.
			if (m_bObserver && (m_fFinalShotAt < 0 || t - m_fFinalShotAt < 1))
				return;
			Case("client_partial_flooding", m_bClientSawPartial, string.Format("replicated_partial_state_seen=%1", m_bClientSawPartial));
			Case("client_port_list", m_bClientSawList, string.Format("min_degrees=%1", m_fMinList));
			Case("client_sinking", true, "destroyed_full_flooding_and_depth_seen=1");
			Case("client_repair", m_bClientSawRepaired, string.Format("gradual_drain_seen=%1 dry_after_drain=%2", m_bClientSawDraining, m_bClientSawRepaired));
			if (m_bCaptain)
			{
				Case("client_captain_owned", m_bCaptainOwned, "native_seat_and_owner_proxy_checked=1");
				Case("client_owned_while_damaged", m_bClientOwnedWhileDamaged, "damaged_hull_observed_on_owner_proxy=1");
				BaseCompartmentSlot slot = GetPilotSlot();
				Case("client_captain_ejected", m_bCaptainOwned && slot && slot.GetOccupant() != m_Captain, "native_destruction_released_pilot_slot=1");
			}
			if (m_bObserver)
			{
				foreach (string shot : m_aShots)
					Case("view_" + shot, FileIO.FileExists(ShotPath(shot) + ".bmp"), "file=" + ShotPath(shot) + ".bmp");
			}
			Finish();
		}
		else if (t > m_fObserverWait + m_fLateJoinHoldSeconds + 2 * m_fHoldSeconds + m_fRepairSeconds + m_fSinkSeconds + 60)
			Fail("client_never_observed_fully_flooded_sinking_hull");
	}

	//! The player remains in the native captain's seat while the external camera watches the hull.
	protected void UpdateCaptain(float t)
	{
		if (m_bCaptainOwned || m_Hull.GetHealth() <= 0)
			return;
		m_Captain = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		BaseCompartmentSlot slot = GetPilotSlot();
		if (!m_Captain || !slot)
			return;
		if (!m_bEntryRequested)
		{
			m_bEntryRequested = true;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Captain.GetCompartmentAccessComponent());
			int door = slot.PickDoorIndexForPoint(m_Captain.GetOrigin());
			bool accepted = access && access.GetInVehicle(m_Boat, slot, true, door, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			Log(string.Format("event=entry check=flooding accepted=%1 door=%2 t=%3", accepted, door, t));
			return;
		}
		RplComponent rpl = RplComponent.Cast(m_Boat.FindComponent(RplComponent));
		if (slot.GetOccupant() == m_Captain && rpl && rpl.IsOwnerProxy())
		{
			m_bCaptainOwned = true;
			Log(string.Format("event=owned check=flooding machine=client t=%1 owner_proxy=%2", t, rpl.IsOwnerProxy()));
		}
	}

	//! Count actual external contacts during sinking, excluding the ship's own attached parts.
	static void RecordContact(IEntity owner, IEntity other)
	{
		if (!s_Active || s_Active.m_Boat != owner || s_Active.m_sStage != "destroyed")
			return;
		if (other && other.GetRootParent() == owner)
			return;
		s_Active.m_iWreckContacts++;
	}

	protected string ShotPath(string shot)
	{
		return SHOT_DIRECTORY + "/" + m_sRun + "/" + shot;
	}

	protected void CreateObserverCamera()
	{
		FileIO.MakeDirectory(SHOT_DIRECTORY);
		FileIO.MakeDirectory(SHOT_DIRECTORY + "/" + m_sRun);
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, m_World, params));
		if (!m_Camera)
		{
			Fail("observer_camera_not_spawned");
			return;
		}
		m_Camera.SetFarPlane(5000);
		m_Camera.SetFOVDegree(25);
		vector mins;
		vector maxs;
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
		float tanAcross = tanUp * 16.0 / 9.0;
		// Include the near half of the hull, so the closest bow corner also fits the view.
		float halfDepth = (length * 0.574 + beam * 0.819) * 0.5;
		float halfWidth = (length * 0.819 + beam * 0.574) * 0.5;
		m_fViewDistance = halfDepth + Math.Max(halfWidth / tanAcross, aboveWater * 0.5 / tanUp);
		Log(string.Format("event=station check=flooding name=observer distance=%1 aim_height=%2 water=%3 direction=%4", m_fViewDistance, m_fViewAimHeight, m_fViewWater, m_vViewDirection));
	}

	//! Fix the horizon, azimuth and vertical reference. Only horizontal tracking follows the boat,
	//! so a list is not hidden by camera roll and sinking moves the hull down through the frame.
	protected void UpdateObserverCamera(float t)
	{
		if (!m_Camera)
			return;
		vector aim = m_Boat.CoordToParent(m_vBoundsCentre);
		aim[1] = m_fViewWater + m_fViewAimHeight;
		vector position = aim + m_vViewDirection * m_fViewDistance;
		position[1] = m_fViewWater + 4;
		vector camera[4];
		Math3D.DirectionAndUpMatrix((aim - position).Normalized(), vector.Up, camera);
		camera[3] = position;
		m_Camera.SetWorldTransform(camera);
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera)
			cameras.SetCamera(m_Camera);

		if (m_iShot >= m_aShots.Count())
			return;
		float total = m_Flooding.GetTotalFlooding();
		bool ready;
		switch (m_iShot)
		{
			case 0: ready = m_bLateJoin || total < EPSILON; break;
			case 1: ready = m_Flooding.GetFlooding(m_iPort) >= 0.5 - EPSILON && m_Flooding.GetDamage(m_iStarboard) < EPSILON; break;
			case 2: ready = m_Flooding.GetFlooding(m_iPort) >= 0.5 - EPSILON && m_Flooding.GetFlooding(m_iStarboard) >= 0.5 - EPSILON && m_Hull.GetHealth() > 0; break;
			case 3: ready = m_bClientSawDestroyed; break;
		}
		if (!ready)
		{
			m_fShotConditionSince = -1;
			// Never wait indefinitely for a stage missed by a slow client. Its missing file fails.
			if ((m_iShot == 0 && !m_bLateJoin && total >= EPSILON) || (m_iShot == 1 && m_Flooding.GetDamage(m_iStarboard) >= EPSILON) || (m_iShot == 2 && m_Hull.GetHealth() <= 0))
				m_iShot++;
			return;
		}
		if (m_fShotConditionSince < 0)
			m_fShotConditionSince = t;
		if (t - m_fShotConditionSince < SHOT_SETTLE_SECONDS)
			return;
		string shot = m_aShots[m_iShot];
		System.MakeScreenshot(ShotPath(shot));
		Log(string.Format("event=station check=flooding name=%1 file=%2 t=%3", shot, ShotPath(shot) + ".bmp", t));
		m_iShot++;
		m_fShotConditionSince = -1;
		if (m_iShot == m_aShots.Count())
			m_fFinalShotAt = t;
	}

	override protected void End()
	{
		if (s_Active == this)
			s_Active = null;
		if (m_Camera)
		{
			GetGame().GetCameraManager().SetCamera(null);
			SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
			m_Camera = null;
		}
		super.End();
	}

	protected string Describe(float roll, float pitch, float depth)
	{
		return string.Format("roll=%1 pitch=%2 depth=%3 baseline_roll=%4 baseline_pitch=%5 baseline_depth=%6 total=%7 samples=%8", roll.ToString(-1, 3), pitch.ToString(-1, 3), depth.ToString(-1, 3), m_fBaselineRoll.ToString(-1, 3), m_fBaselinePitch.ToString(-1, 3), m_fBaselineDepth.ToString(-1, 3), m_Flooding.GetTotalFlooding().ToString(-1, 3), m_iSamples);
	}

	protected string HeavyDescribe(float roll, float pitch, float depth)
	{
		float meanAbsRoll;
		if (m_iStageSamples > 0) meanAbsRoll = m_fAbsRollSum / m_iStageSamples;
		return Describe(roll, pitch, depth) + string.Format(" health=%1 peak_roll=%2 peak_pitch=%3 peak_angular_deg_s=%4 mean_abs_roll=%5 previous_quarter_peak=%6 waves=%7", m_Hull.GetHealth(), m_fPeakRoll.ToString(-1, 3), m_fPeakPitch.ToString(-1, 3), m_fPeakAngular.ToString(-1, 3), meanAbsRoll.ToString(-1, 3), m_fSingleQuarterPeak.ToString(-1, 3), m_bWaves);
	}
}
