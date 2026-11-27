//! Measurement experiment in the existing demo deck world, selected by -cbmCheck spring-scale.
//! Reference and ballast use native springs; the unchanged Huey can use a spring or rigid plate.
//! Dynamic-only plates exclude VehicleCast landing-gear traces and accept rigid-body contacts.
class CBMC_SpringScaleCheck : CBMC_Check
{
	protected static CBMC_SpringScaleCheck s_Active;
	static const float STIFFNESS = 1000000;
	// Native spring damping is inverse: 1 means no damping.
	static const float SPRING_DAMPING = 0.000001;
	static const float PLATE_MASS = 1000;
	static const float BALLAST_MASS = 2401;
	static const string MATERIAL = "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat";
	protected ref array<CBMC_SpringScalePlate> m_Plates = {};
	protected ref array<PhysicsJoint> m_Joints = {};
	protected ref array<vector> m_Anchors = {};
	protected ref array<string> m_Labels = {"reference", "ballast", "helicopter"};
	protected ref FileHandle m_Data;
	protected ref FileHandle m_Contacts;
	protected ref FileHandle m_VehicleData;
	protected ref FileHandle m_SharedData;
	protected ref FileHandle m_VelocityMatchData;
	protected ref FileHandle m_VelocityMatchTimingData;
	protected ref FileHandle m_HoldingData;
	protected string m_sVelocityMatchHook = "entity";
	protected string m_sVelocityMatchTarget = "ship";
	protected bool m_bDeckHolding;
	static const float HOLDING_FILTER_SECONDS = 0.1;
	protected bool m_bWorldVelocityMatchSubscribed;
	protected int m_iVelocityMatchSequence;
	protected int m_iPostSequence;
	protected bool m_bVelocityMatchTrial;
	protected float m_fVelocityMatch;
	protected int m_iSlipPulses;
	protected ref array<ref CBMC_SharedDeckVehicle> m_SharedVehicles = {};
	protected ref CBM_DeckVehicleArea m_DeckArea;
	// Fixture ownership is separate from discovery. It is used only for cleanup
	// and the one-shot entry/exit check after the flight measurements.
	protected ref array<IEntity> m_FleetFixtures = {};
	protected IEntity m_MembershipCar;
	protected vector m_vAreaStart;
	protected vector m_CarReturn[4];
	protected int m_iMembershipStage;
	protected float m_fMembershipStageStart;
	protected ref CBM_DeckLoadReading m_ExitedReading;
	protected CBMC_SpringScalePlate m_OtherSupport;
	protected int m_iOtherSupportContacts;
	protected int m_iOtherSupportRejected;
	protected float m_fOtherSupportLoad;
	protected int m_iOtherSupportSamples;
	protected bool m_bSharedVehicles;
	protected ref array<HitZone> m_HitZones = {};
	protected ref array<float> m_LandingHealth = {};
	protected DamageManagerComponent m_Damage;
	protected VehicleHelicopterSimulation m_HeliSimulation;
	protected ChimeraCharacter m_Pilot;
	protected IEntity m_PreviousPlayer;
	protected string m_sScenario = "weight";
	protected string m_sSupport = "spring";
	protected string m_sPhase = "baseline";
	protected float m_fPhaseStart;
	protected float m_fCollective = -1;
	protected float m_fCyclicForward;
	protected float m_fCyclicAside;
	protected float m_fAntiTorque;
	protected float m_fHoverCollective = 0.1;
	protected float m_fNextFlightLog;
	protected float m_fLastContact = -100;
	protected float m_fSpawnTime;
	protected float m_fFirstContactTime = -1;
	protected float m_fFirstContactSpeed;
	protected float m_fAirLoadSum;
	protected int m_iAirLoadSamples;
	protected float m_fIdleLoadSum;
	protected int m_iIdleLoadSamples;
	protected float m_fLandedLoadSum;
	protected int m_iLandedLoadSamples;
	protected int m_iContacts;
	protected int m_iControlCalls;
	protected int m_iInvertedSamples;
	protected bool m_bPilotSeated;
	protected bool m_bEngineRequested;
	protected bool m_bFlightPrepared;
	protected IEntity m_Ballast;
	protected IEntity m_Helicopter;
	protected VehicleBaseSimulation m_Simulation;
	protected float m_fBaseline[3];
	protected float m_fKnownSum;
	protected float m_fHeliSum;
	protected float m_fHeliMass;
	protected int m_iBaselineSamples;
	protected int m_iKnownSamples;
	protected int m_iHeliSamples;
	protected int m_iHeliGrounded;
	protected int m_iSteps;
	protected bool m_bBallastAdded;
	protected bool m_bHeliAdded;
	protected bool m_bUnloaded;
	protected bool m_bSupportChecked;

	override protected float GetCalmSeconds() { return 0; }
	override protected void CalmSea() {}
	override protected bool ReadCheckArguments()
	{
		System.GetCLIParam("cbmcSpringScenario", m_sScenario);
		System.GetCLIParam("cbmcSpringSupport", m_sSupport);
		m_bSharedVehicles = System.IsCLIParam("cbmcSpringFleet");
		string velocity_match;
		m_bVelocityMatchTrial = System.GetCLIParam("cbmcDeckVelocityMatch", velocity_match);
		if (m_bVelocityMatchTrial)
		{
			m_fVelocityMatch = velocity_match.ToFloat();
			if (!m_bSharedVehicles || m_fVelocityMatch < 0 || m_fVelocityMatch > 10) { Fail("velocity_match_requires_fleet_and_nonnegative_coefficient"); return false; }
			System.GetCLIParam("cbmcDeckVelocityMatchHook", m_sVelocityMatchHook);
			if (m_sVelocityMatchHook != "entity" && m_sVelocityMatchHook != "world") { Fail("unknown_velocity_match_hook"); return false; }
			System.GetCLIParam("cbmcDeckVelocityMatchTarget", m_sVelocityMatchTarget);
			if (m_sVelocityMatchTarget != "ship" && m_sVelocityMatchTarget != "surface") { Fail("unknown_velocity_match_target"); return false; }
			m_bDeckHolding = System.IsCLIParam("cbmcDeckHolding");
		}
		if (m_bSharedVehicles && (m_sSupport != "rigid" || (m_sScenario != "flight" && m_sScenario != "cargo")))
		{
			Fail("shared_bodies_require_rigid_flight_or_cargo");
			return false;
		}
		if (m_sSupport != "spring" && m_sSupport != "rigid")
		{
			Fail("unknown_plate_support");
			return false;
		}
		if (m_sScenario == "flight" && !System.IsCLIParam("cbmcProbeLocalPilot"))
		{
			Fail("flight_requires_local_pilot");
			return false;
		}
		return true;
	}

	override protected void Begin()
	{
		s_Active = this;
		if (m_bSharedVehicles) ClearDemoFleet();
		if (m_bVelocityMatchTrial)
		{
			m_VelocityMatchData = FileIO.OpenFile("$profile:deck-velocity-match.csv", FileMode.WRITE);
			if (!m_VelocityMatchData) { Fail("velocity_match_file"); return; }
			m_VelocityMatchData.WriteLine("step,t,dt,phase,vehicle,mu,sample_step,sample_age_ms,eligible,sampled_load_N,usable_load_N,mass,normal_x,normal_y,normal_z,com_x,com_y,com_z,com_velocity_error,com_offset_error,carrier_vx,carrier_vy,carrier_vz,carrier_wx,carrier_wy,carrier_wz,before_vx,before_vy,before_vz,kick_x,kick_y,kick_z,correction_x,correction_y,correction_z,after_vx,after_vy,after_vz,before_ax,before_ay,before_az,after_ax,after_ay,after_az,before_fx,before_fy,before_fz,after_fx,after_fy,after_fz,post_vx,post_vy,post_vz,post_ax,post_ay,post_az,post_fx,post_fy,post_fz,post_load_N,post_weight_N,post_normal_x,post_normal_y,post_normal_z,post_contact,post_contact_age_ms,post_separation_m,sampled_script_force_N,post_script_force_N,post_adjusted_load_N");
			m_VelocityMatchTimingData = FileIO.OpenFile("$profile:deck-velocity-match-timing.csv", FileMode.WRITE);
			if (!m_VelocityMatchTimingData) { Fail("velocity_match_timing_file"); return; }
			m_VelocityMatchTimingData.WriteLine("step,t,dt,vehicle,hook,world_sequence,entity_sequence,post_sequence,world_step,entity_step,world_vx,world_vy,world_vz,entity_vx,entity_vy,entity_vz,com_local_x,com_local_y,com_local_z,origin_local_x,origin_local_y,origin_local_z,forward_local_x,forward_local_y,forward_local_z,up_local_x,up_local_y,up_local_z,com_ship_x,com_ship_y,com_ship_z,deck_ship_x,deck_ship_y,deck_ship_z,carrier_vx,carrier_vy,carrier_vz,surface_vx,surface_vy,surface_vz,world_ax,world_ay,world_az,world_fx,world_fy,world_fz,entity_ax,entity_ay,entity_az,entity_fx,entity_fy,entity_fz,body_wx,body_wy,body_wz,target,surface_right_x,surface_right_y,surface_right_z,surface_forward_x,surface_forward_y,surface_forward_z");
			GetGame().OnWorldSimulatePhysicsInvoker().Insert(OnWorldVelocityMatchStep);
			m_bWorldVelocityMatchSubscribed = true;
			if (m_bDeckHolding)
			{
				m_HoldingData = FileIO.OpenFile("$profile:deck-velocity-match-holding.csv", FileMode.WRITE);
				if (!m_HoldingData) { Fail("holding_file"); return; }
				m_HoldingData.WriteLine("step,t,vehicle,target,dt,eligible,load_N,mass,mu,estimate_x,estimate_y,estimate_z,holding_x,holding_y,holding_z,brake_x,brake_y,brake_z,force_before_x,force_before_y,force_before_z,force_after_x,force_after_y,force_after_z,after_vx,after_vy,after_vz,target_before_x,target_before_y,target_before_z,target_after_x,target_after_y,target_after_z,post_vx,post_vy,post_vz,normal_x,normal_y,normal_z,post_normal_x,post_normal_y,post_normal_z,post_contact,next_estimate_x,next_estimate_y,next_estimate_z");
			}
			Log(string.Format("event=velocity_match_setup coefficient=%1 sampling=POSTSIMULATE correction=%2 target=%3 holding=%4 scenario=%5", m_fVelocityMatch, m_sVelocityMatchHook, m_sVelocityMatchTarget, m_bDeckHolding, m_sScenario));
		}
		m_Data = FileIO.OpenFile("$profile:spring-scale.csv", FileMode.WRITE);
		if (!m_Data) { Fail("measurement_file"); return; }
		m_Contacts = FileIO.OpenFile("$profile:spring-contacts.csv", FileMode.WRITE);
		if (!m_Contacts) { Fail("contact_file"); return; }
		m_VehicleData = FileIO.OpenFile("$profile:spring-vehicle-forces.csv", FileMode.WRITE);
		if (!m_VehicleData) { Fail("vehicle_force_file"); return; }
		if (m_bSharedVehicles)
		{
			m_SharedData = FileIO.OpenFile("$profile:spring-fleet-forces.csv", FileMode.WRITE);
			if (!m_SharedData) { Fail("shared_vehicle_force_file"); return; }
			m_SharedData.WriteLine("step,t,dt,phase,vehicle,mass,normal_x,normal_y,normal_z,gravity_normal,sim_ax,sim_ay,sim_az,body_fx,body_fy,body_fz,load_N,weight_N,local_x,local_y,local_z,velocity_x,velocity_y,velocity_z,grounded,contacts,active,min_hit_zone,destroyed,area_count,registered,valid,membership_passes,area_searches,deck_contact,deck_contact_age_ms,deck_load_N,deck_weight_fraction,deck_contact_separation_m");
		}
		m_VehicleData.WriteLine("step,t,dt,phase,mass,gravity_x,gravity_y,gravity_z,sim_ax,sim_ay,sim_az,sim_local_ax,sim_local_ay,sim_local_az,g_x,g_y,g_z,g_magnitude,sim_vx,sim_vy,sim_vz,body_fx,body_fy,body_fz,sim_right_x,sim_right_y,sim_right_z,sim_up_x,sim_up_y,sim_up_z,sim_forward_x,sim_forward_y,sim_forward_z,body_right_x,body_right_y,body_right_z,body_up_x,body_up_y,body_up_z,body_forward_x,body_forward_y,body_forward_z");
		m_Contacts.WriteLine("step,t,phase,impulse,normal_x,normal_y,normal_z,relative_speed_before,relative_speed_after,shape1,shape2,up_dot");
		m_Data.WriteLine("step,t,dt,plate,compression,relative_normal_velocity,force_normal,gravity_normal,plate_mass,load_mass,load_local_x,load_local_y,load_local_z,grounded,phase,anchor_vx,anchor_vy,anchor_vz,plate_vx,plate_vy,plate_vz,normal_x,normal_y,normal_z,load_vx,load_vy,load_vz,health,min_hit_zone,damaged_hit_zones,destroyed,up_dot,rotor_rpm,rotor_state,engine_on,collective,contacts");
		for (int i = 0; i < 3; i++)
		{
			// Outboard temporary rig, clear of the fleet and the ship's separate fitting colliders.
			vector anchor = Vector(-45, 32, -50 + 40 * i);
			vector size = "16 0.25 20";
			if (i == 2 && m_bSharedVehicles)
			{
				// One surface for all three vehicles, separated from the calibration rigs.
				anchor = "-45 32 60";
				size = "32 0.25 90";
			}
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			m_Boat.GetTransform(params.Transform);
			params.Transform[3] = m_Boat.CoordToParent(anchor);
			CBMC_SpringScalePlate plate = CBMC_SpringScalePlate.Cast(GetGame().SpawnEntity(CBMC_SpringScalePlate, m_World, params));
			if (!plate) { Fail("plate_spawn"); return; }
			m_Plates.Insert(plate);
			m_Anchors.Insert(anchor);
			plate.SetName("CBMC_Scale_" + m_Labels[i]);
			Physics body = MakeBox(plate, size, PLATE_MASS);
			if (!body) { Fail("plate_physics"); return; }
			vector shipFrame[4], plateFrame[4];
			Math3D.MatrixIdentity4(plateFrame);
			Math3D.MatrixIdentity4(shipFrame);
			shipFrame[3] = anchor - m_Boat.GetPhysics().GetCenterOfMass();
			if (i == 2 && m_sSupport == "rigid")
			{
				// Fix the surface to the ship. The helicopter only touches its collider.
				Physics6DOFJoint rigid = PhysicsJoint.Create6DOF(plate, m_Boat, plateFrame, shipFrame, true, -1);
				if (!rigid) { Fail("rigid_surface_create"); return; }
				m_Joints.Insert(rigid);
				rigid.SetLinearLimits(vector.Zero, vector.Zero);
				rigid.SetAngularLimits(vector.Zero, vector.Zero);
			}
			else
			{
				Physics6DOFSpringJoint joint = PhysicsJoint.Create6DOFSpring(plate, m_Boat, plateFrame, shipFrame, true, -1);
				if (!joint) { Fail("spring_create"); return; }
				m_Joints.Insert(joint);
				joint.SetLinearLimits("0 -1 0", "0 1 0");
				joint.SetAngularLimits(vector.Zero, vector.Zero);
				joint.SetSpring(1, STIFFNESS, SPRING_DAMPING);
			}
			plate.Observe(this, i);
		}
		if (m_bSharedVehicles)
		{
			m_DeckArea = new CBM_DeckVehicleArea();
			m_DeckArea.Bind(m_Plates[2], m_Boat, "0 3 0", "16 5 35");
			m_vAreaStart = m_Plates[2].GetOrigin();
		}
		Log(string.Format("event=spring_setup plates=3 plate_mass=%1 stiffness=%2 ballast_mass=%3 expected_added_compression=%4 damping=%5", PLATE_MASS, STIFFNESS, BALLAST_MASS, BALLAST_MASS * Physics.STANDARD_GRAVITY / STIFFNESS, SPRING_DAMPING));
		Physics plateBody = m_Plates[2].GetPhysics();
		int dynamicLayer = EPhysicsLayerDefs.Dynamic;
		Log(string.Format("event=spring_filter variant=dynamic_only plate_layer=%1 plate_geom_layer=%2 boat_layer=%3 vehicle_cast_interaction=%4", plateBody.GetInteractionLayer(), plateBody.GetGeomInteractionLayer(0), m_Boat.GetPhysics().GetInteractionLayer(), plateBody.HasInteractionEnabled(EPhysicsLayerDefs.VehicleCast)));
		bool filtered = plateBody.GetInteractionLayer() == dynamicLayer && plateBody.GetGeomInteractionLayer(0) == dynamicLayer && !plateBody.HasInteractionEnabled(EPhysicsLayerDefs.VehicleCast);
		Case("dynamic_plate_filter", filtered, string.Format("expected_layer=%1", dynamicLayer));
		if (!filtered) { Finish(); return; }
		Log("event=spring_scenario scenario=" + m_sScenario + " helicopter_support=" + m_sSupport);
	}

	protected void ClearDemoFleet()
	{
		// These authored demo fixtures can fall/explode before the measurement
		// fleet spawns. Remove only them for this isolated fleet measurement.
		array<string> names = {"CBM_Deck_Huey_01", "CBM_Deck_Huey_02", "CBM_Deck_Huey_03", "CBM_Deck_Huey_04", "CBM_Deck_Huey_05", "CBM_Deck_Huey_06", "CBM_Deck_Huey_07", "CBM_Deck_Mi8_01", "CBM_Deck_Mi8_02", "CBM_Deck_Mi8_03"};
		int removed;
		foreach (string name : names)
		{
			IEntity fixture = m_World.FindEntityByName(name);
			if (!fixture) continue;
			SCR_EntityHelper.DeleteEntityAndChildren(fixture);
			removed++;
		}
		Log(string.Format("event=demo_fleet_cleared removed=%1", removed));
	}

	protected Physics MakeBox(IEntity entity, vector size, float mass)
	{
		entity.SetFlags(EntityFlags.TRACEABLE, false);
		// The engine fills these enum values with layer masks, not bit indices.
		int layer = EPhysicsLayerDefs.Dynamic;
		PhysicsGeomDef definitions[1];
		definitions[0] = new PhysicsGeomDef("ScaleBox", PhysicsGeom.CreateBox(size), MATERIAL, layer);
		Physics body = Physics.CreateDynamicEx(entity, vector.Zero, mass, definitions);
		if (body)
		{
			body.SetInteractionLayer(layer);
			body.SetResponseIndex(m_Boat.GetPhysics().GetResponseIndex());
			body.SetActive(ActiveState.ALWAYS_ACTIVE);
			body.SetDamping(0.6, 0.6);
			body.SetVelocity(m_Boat.GetPhysics().GetVelocityAt(entity.GetOrigin()));
		}
		return body;
	}

	override protected void Update(float t, float timeSlice)
	{
		if (m_iMembershipStage > 0) { UpdateMembershipCheck(t); return; }
		if (!m_bBallastAdded && t >= 5)
		{
			EntitySpawnParams params = LoadTransform(1, 0.675);
			m_Ballast = GetGame().SpawnEntity(GenericEntity, m_World, params);
			if (!m_Ballast || !MakeBox(m_Ballast, "1 1 1", BALLAST_MASS)) { Fail("ballast_spawn"); return; }
			m_bBallastAdded = true;
			m_sPhase = "calibration";
			Log("event=spring_stage stage=known_ballast");
		}
		if (!m_bHeliAdded && t >= 13)
		{
			if (m_iBaselineSamples == 0 || m_iKnownSamples == 0) { Fail("calibration_samples_missing"); return; }
			float known = STIFFNESS * (m_fKnownSum / m_iKnownSamples - (m_fBaseline[1] - m_fBaseline[0]) / m_iBaselineSamples);
			float expected = BALLAST_MASS * Physics.STANDARD_GRAVITY;
			bool calibrated = Math.AbsFloat(known - expected) < expected * 0.2;
			Case("known_weight", calibrated, string.Format("measured_N=%1 expected_N=%2", known, expected));
			if (!calibrated) { Finish(); return; }
			Resource resource = Resource.Load("{70BAEEFC2D3FEE64}Prefabs/Vehicles/Helicopters/UH1H/UH1H.et");
			EntitySpawnParams params = LoadTransform(2, 0.9);
			m_Helicopter = GetGame().SpawnEntityPrefab(resource, m_World, params);
			if (!m_Helicopter || !m_Helicopter.GetPhysics()) { Fail("helicopter_spawn"); return; }
			m_Simulation = VehicleBaseSimulation.Cast(m_Helicopter.FindComponent(VehicleBaseSimulation));
			if (!m_Simulation) { Fail("helicopter_simulation"); return; }
			m_Helicopter.GetPhysics().SetVelocity(m_Boat.GetPhysics().GetVelocityAt(m_Helicopter.GetOrigin()));
			m_fHeliMass = m_Helicopter.GetPhysics().GetMass();
			m_Damage = DamageManagerComponent.Cast(m_Helicopter.FindComponent(DamageManagerComponent));
			if (m_Damage) m_Damage.GetAllHitZonesInHierarchy(m_HitZones);
			m_HeliSimulation = VehicleHelicopterSimulation.Cast(m_Simulation);
			m_bHeliAdded = true;
			m_fSpawnTime = t;
			m_sPhase = "settling";
			Log(string.Format("event=spring_stage stage=helicopter mass=%1", m_Helicopter.GetPhysics().GetMass()));
			LogDamage("spawn");
			if (m_bSharedVehicles)
			{
				m_Helicopter.SetName("Huey");
				if (!SpawnSharedVehicle("Mi8", "{7BD282AF716ED639}Prefabs/Vehicles/Helicopters/Mi8MT/Mi8MT_armed.et", "0 0.2 30")) return;
				if (!SpawnSharedVehicle("M151", "{F649585ABB3706C4}Prefabs/Vehicles/Wheeled/M151A2/M151A2.et", "0 0.2 -30")) return;
				Log("event=shared_deck_ready vehicles=3 surface_count=1");
			}
		}
		if (!m_bSupportChecked && m_Helicopter && t >= 19)
		{
			TraceParam trace = new TraceParam();
			vector up = m_Boat.GetTransformAxis(1);
			trace.Start = m_Helicopter.GetOrigin() + up;
			trace.End = m_Helicopter.GetOrigin() - up * 5;
			trace.Flags = TraceFlags.ENTS;
			trace.TargetLayers = EPhysicsLayerDefs.Dynamic;
			m_World.TraceMove(trace, ExcludeHelicopter);
			Case("helicopter_above_plate", trace.TraceEnt == m_Plates[2], string.Format("hit=%1 grounded=%2", trace.TraceEnt, m_Simulation.HasAnyGroundContact()));
			m_bSupportChecked = true;
			LogDamage("settled");
			if (m_sSupport == "rigid")
			{
				Case("landing_gear_bypassed", m_iHeliSamples > 100 && m_iHeliGrounded == 0, string.Format("samples=%1 grounded=%2", m_iHeliSamples, m_iHeliGrounded));
				Case("body_contacts_received", m_iContacts > 0, string.Format("contacts=%1", m_iContacts));
				float measured = 0;
				if (m_iHeliSamples > 0) measured = m_fHeliSum / m_iHeliSamples;
				float expected = m_fHeliMass * Physics.STANDARD_GRAVITY;
				Case("rigid_engine_off_weight", m_iHeliSamples > 100 && Math.AbsFloat(measured - expected) < expected * 0.2, string.Format("residual_N=%1 expected_N=%2", measured, expected));
			}
		}
		if (m_sScenario == "flight" && m_Helicopter)
		{
			UpdateFlight(t, timeSlice);
			return;
		}
		if (!m_bUnloaded && t >= 26)
		{
			LogDamage("before_removal");
			RemoveLoads();
			m_bUnloaded = true;
			m_sPhase = "unloaded";
			Log("event=spring_stage stage=unloaded");
		}
		if (t >= 32)
		{
			Case("helicopter_samples", m_iHeliSamples > 100, string.Format("samples=%1 grounded=%2", m_iHeliSamples, m_iHeliGrounded));
			Case("landing_gear_bypassed", m_iHeliSamples > 100 && m_iHeliGrounded == 0, string.Format("samples=%1 grounded=%2", m_iHeliSamples, m_iHeliGrounded));
			Case("body_contacts_received", m_iContacts > 0, string.Format("contacts=%1", m_iContacts));
			if (m_sScenario == "impact" || m_sScenario == "inverted") Case("free_fall_before_impact", m_fFirstContactTime - m_fSpawnTime > 0.25 && m_fFirstContactSpeed < -2, string.Format("fall_seconds=%1 contact_speed=%2", m_fFirstContactTime - m_fSpawnTime, m_fFirstContactSpeed));
			if (m_sScenario == "inverted") Case("supported_upside_down", m_iInvertedSamples > 100, string.Format("inverted_samples=%1 total=%2", m_iInvertedSamples, m_iHeliSamples));
			if (m_iHeliSamples > 0)
			{
				float measured = m_fHeliSum / m_iHeliSamples;
				float expected = m_fHeliMass * Physics.STANDARD_GRAVITY;
				Case("helicopter_weight_transferred", Math.AbsFloat(measured - expected) < expected * 0.2, string.Format("measured_N=%1 expected_N=%2", measured, expected));
			}
			Finish();
		}
	}

	protected EntitySpawnParams LoadTransform(int index, float height)
	{
		if (index == 2 && m_sScenario == "impact") height = 4;
		if (index == 2 && m_sScenario == "inverted") height = 9;
		if (index == 2 && m_sScenario == "flight") height = 0.2;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Plates[index].GetPhysics().GetDirectWorldTransform(params.Transform);
		params.Transform[3] = params.Transform[3] + params.Transform[1] * height;
		if (index == 2 && m_sScenario == "inverted")
		{
			params.Transform[0] = -params.Transform[0];
			params.Transform[1] = -params.Transform[1];
		}
		return params;
	}

	protected void LogDamage(string stage)
	{
		if (!m_Damage) return;
		Log(string.Format("event=spring_damage stage=%1 health=%2 destroyed=%3 contacts=%4", stage, m_Damage.GetHealthScaled(), m_Damage.IsDestroyed(), m_iContacts));
		foreach (HitZone zone : m_HitZones)
		{
			if (zone && zone.GetHealthScaled() < 0.999) Log(string.Format("event=spring_hit_zone stage=%1 name=%2 health=%3", stage, zone.GetName(), zone.GetHealthScaled()));
		}
	}

	protected void FlightPhase(string phase, float t)
	{
		m_sPhase = phase;
		m_fPhaseStart = t;
		Log(string.Format("event=spring_flight stage=%1 t=%2 contacts=%3", phase, t, m_iContacts));
		LogDamage(phase);
		if (phase == "landing")
		{
			m_LandingHealth.Clear();
			foreach (HitZone zone : m_HitZones) m_LandingHealth.Insert(zone.GetHealthScaled());
		}
	}

	protected void UpdateFlight(float t, float dt)
	{
		Vehicle vehicle = Vehicle.Cast(m_Helicopter);
		if (!m_Pilot)
		{
			// Keep the initial character outside the rotor before the immediate seat transfer.
			m_Pilot = ChimeraCharacter.Cast(SpawnCharacter(m_Anchors[2] + Vector(0, 1, 12)));
			PlayerController player = GetGame().GetPlayerController();
			if (!m_Pilot || !player) { Fail("flight_pilot_missing"); return; }
			m_PreviousPlayer = player.GetControlledEntity();
			if (!player.SetControlledEntity(m_Pilot)) { Fail("flight_pilot_possession"); return; }
		}
		if (!m_bPilotSeated)
		{
			BaseCompartmentSlot slot = vehicle.GetVehicleController().GetPilotCompartmentSlot();
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Pilot.GetCompartmentAccessComponent());
			if (slot && slot.GetOccupant() == m_Pilot) m_bPilotSeated = true;
			else if (slot && access) access.GetInVehicle(vehicle, slot, true, slot.PickDoorIndexForPoint(m_Pilot.GetOrigin()), ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			if (t > 19 && !m_bPilotSeated) { Fail("flight_pilot_not_seated"); return; }
		}
		if (!m_bFlightPrepared && t >= 20)
		{
			m_bFlightPrepared = true;
			m_fHeliMass = vehicle.GetPhysics().GetMass();
			m_bEngineRequested = vehicle.GetVehicleController().StartEngine();
			FlightPhase("spinup", t);
			Log(string.Format("event=spring_engine accepted=%1 seated=%2 mass=%3", m_bEngineRequested, m_bPilotSeated, m_fHeliMass));
		}
		vector plate[4], heli[4];
		m_Plates[2].GetPhysics().GetDirectWorldTransform(plate);
		vehicle.GetTransform(heli);
		vector local = vehicle.GetOrigin().InvMultiply4(plate);
		vector relativeVelocity = vehicle.GetPhysics().GetVelocity() - m_Plates[2].GetPhysics().GetVelocityAt(vehicle.GetOrigin());
		float verticalSpeed = vector.Dot(relativeVelocity, plate[1]);
		if (Math.AbsFloat(local[0]) > 7 || Math.AbsFloat(local[2]) > 9 || local[1] < -3 || local[1] > 25 || t > 160 || (m_Damage && m_Damage.IsDestroyed()))
		{
			Case("flight_stays_over_plate", false, string.Format("t=%1 phase=%2 local=%3", t, m_sPhase, local));
			LogDamage("flight_stopped");
			Finish();
			return;
		}
		if (m_sPhase == "spinup" && t > 55 && m_HeliSimulation.RotorGetRPM(0) > m_HeliSimulation.RotorGetRPMTarget(0) * 0.95)
		{
			Case("flight_engine_ready", m_HeliSimulation.EngineIsOn() && m_iControlCalls > 0, string.Format("rpm=%1 calls=%2", m_HeliSimulation.RotorGetRPM(0), m_iControlCalls));
			FlightPhase("takeoff", t);
		}
		if (m_sPhase == "takeoff" && local[1] >= 1 && t - m_fLastContact > 1)
		{
			Case("powered_takeoff", true, string.Format("height=%1 vertical_speed=%2", local[1], verticalSpeed));
			FlightPhase("hover", t);
		}
		if (m_sPhase == "hover" && t - m_fPhaseStart > 4)
		{
			float airborneLoad = 0;
			if (m_iAirLoadSamples > 0) airborneLoad = m_fAirLoadSum / m_iAirLoadSamples;
			Case("airborne_plate_unloaded", m_iAirLoadSamples > 100 && Math.AbsFloat(airborneLoad) < m_fHeliMass * Physics.STANDARD_GRAVITY * 0.15, string.Format("load_N=%1 samples=%2", airborneLoad, m_iAirLoadSamples));
			FlightPhase("landing", t);
		}
		if (m_sPhase == "landing" && t - m_fPhaseStart > 1 && local[1] < 0.5 && t - m_fLastContact < 0.1)
		{
			Case("powered_landing_contact", true, string.Format("height=%1 vertical_speed=%2", local[1], verticalSpeed));
			FlightPhase("landed", t);
		}
		if (m_sPhase == "landed" && t - m_fPhaseStart > 9)
		{
			float load = 0;
			if (m_iLandedLoadSamples > 0) load = m_fLandedLoadSum / m_iLandedLoadSamples;
			// Minimum collective still produces lift. Compare the same rotor-running state
			// before and after flight, rather than expecting the engine-off weight.
			float expected = 0;
			if (m_iIdleLoadSamples > 0) expected = m_fIdleLoadSum / m_iIdleLoadSamples;
			Case("landed_support_restored", m_iLandedLoadSamples > 100 && m_iIdleLoadSamples > 100 && expected > 1000 && Math.AbsFloat(load - expected) < expected * 0.2, string.Format("load_N=%1 preflight_idle_N=%2 samples=%3", load, expected, m_iLandedLoadSamples));
			bool undamaged = m_Damage && !m_Damage.IsDestroyed();
			foreach (int index, HitZone zone : m_HitZones) { if (zone && zone.GetHealthScaled() < m_LandingHealth[index] - 0.00001) undamaged = false; }
			Case("landing_added_no_damage", undamaged, "compared_with_all_hit_zones_before_landing");
			FlightPhase("takeoff_again", t);
		}
		if (m_sPhase == "takeoff_again" && local[1] >= 1 && t - m_fLastContact > 1)
		{
			Case("takeoff_after_landing", true, string.Format("height=%1 vertical_speed=%2", local[1], verticalSpeed));
			LogDamage("flight_complete");
			if (m_bSharedVehicles)
			{
				if (m_bVelocityMatchTrial) CheckVelocityMatch();
				CheckSharedVehicles();
				BeginMembershipCheck(t);
				return;
			}
			Finish();
			return;
		}
		m_fCollective = -1;
		m_fCyclicForward = 0;
		m_fCyclicAside = 0;
		m_fAntiTorque = 0;
		if (m_sPhase == "takeoff" || m_sPhase == "hover" || m_sPhase == "landing" || m_sPhase == "takeoff_again")
		{
			float targetHeight = 1.5;
			if (m_sPhase == "landing") targetHeight = 0.1;
			float targetSpeed = Math.Clamp((targetHeight - local[1]) * 0.8, -0.6, 1.2);
			float error = targetSpeed - verticalSpeed;
			m_fHoverCollective = Math.Clamp(m_fHoverCollective + error * dt * 0.1, -0.8, 0.8);
			m_fCollective = Math.Clamp(m_fHoverCollective + error * 0.35, -1, 1);
			vector desiredAcceleration = (plate[3] - heli[3]) * 0.25 - relativeVelocity * 0.7;
			desiredAcceleration[1] = 0;
			vector right = Vector(heli[0][0], 0, heli[0][2]);
			vector forward = Vector(heli[2][0], 0, heli[2][2]);
			right.Normalize();
			forward.Normalize();
			vector angularVelocity = vehicle.GetPhysics().GetAngularVelocity();
			float desiredPitch = Math.Clamp(vector.Dot(desiredAcceleration, forward) / Physics.STANDARD_GRAVITY, -0.15, 0.15);
			float desiredRoll = Math.Clamp(vector.Dot(desiredAcceleration, right) / Physics.STANDARD_GRAVITY, -0.15, 0.15);
			m_fCyclicForward = Math.Clamp((desiredPitch - vector.Dot(heli[1], forward)) * 2 - vector.Dot(angularVelocity, right) * 0.6, -0.35, 0.35);
			m_fCyclicAside = Math.Clamp((desiredRoll - vector.Dot(heli[1], right)) * 2 + vector.Dot(angularVelocity, forward) * 0.6, -0.35, 0.35);
			m_fAntiTorque = Math.Clamp(-vector.Dot(forward, plate[0]) * 0.8 - angularVelocity[1] * 0.4, -0.5, 0.5);
		}
		if (t >= m_fNextFlightLog)
		{
			m_fNextFlightLog = t + 1;
			Log(string.Format("event=spring_controls t=%1 phase=%2 local=%3 collective=%4 cyclic_forward=%5 cyclic_aside=%6 anti_torque=%7 rpm=%8 calls=%9", t, m_sPhase, local, m_fCollective, m_fCyclicForward, m_fCyclicAside, m_fAntiTorque, m_HeliSimulation.RotorGetRPM(0), m_iControlCalls));
		}
	}

	//! Only this test's possessed pilot receives these ordinary flight inputs.
	static void ApplyHelicopterControls(HelicopterControllerComponent controller)
	{
		if (!s_Active || s_Active.m_bFinished || s_Active.m_sScenario != "flight" || !s_Active.m_Pilot || controller.GetOwner() != s_Active.m_Helicopter) return;
		controller.SetCollectiveMode(CollectiveMode.Direct);
		InputManager inputs = GetGame().GetInputManager();
		inputs.SetActionValue("HelicopterCollectiveIncrease", Math.Max(s_Active.m_fCollective, 0));
		inputs.SetActionValue("HelicopterCollectiveDecrease", Math.Max(-s_Active.m_fCollective, 0));
		inputs.SetActionValue("HelicopterCyclicForward", Math.Max(s_Active.m_fCyclicForward, 0));
		inputs.SetActionValue("HelicopterCyclicBack", Math.Max(-s_Active.m_fCyclicForward, 0));
		inputs.SetActionValue("HelicopterCyclicRight", Math.Max(s_Active.m_fCyclicAside, 0));
		inputs.SetActionValue("HelicopterCyclicLeft", Math.Max(-s_Active.m_fCyclicAside, 0));
		inputs.SetActionValue("HelicopterAntiTorqueRight", Math.Max(s_Active.m_fAntiTorque, 0));
		inputs.SetActionValue("HelicopterAntiTorqueLeft", Math.Max(-s_Active.m_fAntiTorque, 0));
		s_Active.m_iControlCalls++;
	}

	void ContactSample(IEntity surface, IEntity other, Contact contact)
	{
		if (m_bFinished) return;
		bool accepted;
		if (m_DeckArea) accepted = m_DeckArea.ObserveContact(surface, other, contact);
		if (surface != m_Plates[2])
		{
			if (surface == m_OtherSupport && CBM_DeckVehicleRegistry.ResolveVehicle(other) == m_MembershipCar)
			{
				m_iOtherSupportContacts++;
				if (!accepted) m_iOtherSupportRejected++;
			}
			return;
		}
		if (m_bSharedVehicles && !m_bFinished && other)
		{
			foreach (CBMC_SharedDeckVehicle observed : m_SharedVehicles)
			{
				if (other == observed.Entity || other.GetRootParent() == observed.Entity) observed.Contacts++;
			}
		}
		if (m_bFinished || !m_Contacts || !m_Helicopter || !other) return;
		if (other != m_Helicopter && other.GetRootParent() != m_Helicopter) return;
		m_iContacts++;
		m_fLastContact = m_World.GetWorldTime() / 1000 - m_fBegin;
		if (m_fFirstContactTime < 0)
		{
			m_fFirstContactTime = m_fLastContact;
			m_fFirstContactSpeed = contact.GetRelativeNormalVelocityBefore();
		}
		float upDot = vector.Dot(m_Helicopter.GetTransformAxis(1), m_Plates[2].GetTransformAxis(1));
		string row = string.Format("%1,%2,%3,%4,", m_iSteps, m_fLastContact.ToString(-1, 6), m_sPhase, contact.Impulse.ToString(-1, 6));
		row += string.Format("%1,%2,%3,%4,%5,", contact.Normal[0], contact.Normal[1], contact.Normal[2], contact.GetRelativeNormalVelocityBefore(), contact.GetRelativeNormalVelocityAfter());
		row += string.Format("%1,%2,%3", contact.ShapeIndex1, contact.ShapeIndex2, upDot);
		m_Contacts.WriteLine(row);
	}

	protected bool ExcludeHelicopter(notnull IEntity entity)
	{
		return entity != m_Helicopter && entity.GetRootParent() != m_Helicopter;
	}

	protected string VehicleCsvVector(vector value)
	{
		return value[0].ToString(-1, 6) + "," + value[1].ToString(-1, 6) + "," + value[2].ToString(-1, 6);
	}

	protected CBMC_SharedDeckVehicle GetSharedObservation(CBM_DeckLoadReading reading)
	{
		IEntity entity = reading.Entity;
		foreach (CBMC_SharedDeckVehicle existing : m_SharedVehicles)
		{
			if (existing.Entity == entity) return existing;
		}
		CBMC_SharedDeckVehicle observed = new CBMC_SharedDeckVehicle();
		observed.Entity = entity;
		observed.Simulation = reading.Simulation;
		observed.Label = entity.GetName();
		observed.Damage = DamageManagerComponent.Cast(entity.FindComponent(DamageManagerComponent));
		if (observed.Damage) observed.Damage.GetAllHitZonesInHierarchy(observed.HitZones);
		m_SharedVehicles.Insert(observed);
		Log(string.Format("event=deck_area_discovered label=%1 mass=%2 registered=%3", observed.Label, entity.GetPhysics().GetMass(), m_DeckArea.IsRegistered(entity)));
		return observed;
	}

	protected bool SpawnSharedVehicle(string label, ResourceName prefab, vector offset)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Plates[2].GetPhysics().GetDirectWorldTransform(params.Transform);
		params.Transform[3] = offset.Multiply4(params.Transform);
		IEntity entity = GetGame().SpawnEntityPrefab(Resource.Load(prefab), m_World, params);
		if (!entity || !entity.GetPhysics() || !entity.FindComponent(VehicleBaseSimulation))
		{
			if (entity) SCR_EntityHelper.DeleteEntityAndChildren(entity);
			Fail("shared_vehicle_spawn_" + label);
			return false;
		}
		entity.SetName(label);
		m_FleetFixtures.Insert(entity);
		if (label == "M151") m_MembershipCar = entity;
		entity.GetPhysics().SetVelocity(m_Boat.GetPhysics().GetVelocityAt(entity.GetOrigin()));
		return true;
	}

	//! The same body-level calculation is used for every vehicle type.
	protected float BodyContactLoad(Physics body, VehicleBaseSimulation simulation, vector normal)
	{
		return CBM_DeckLoadReading.BodyContactLoad(body, simulation, normal);
	}

	protected void SampleSharedVehicles(float t, float dt, vector normal)
	{
		if (!m_SharedData || !m_DeckArea) return;
		m_DeckArea.Sample();
		vector surface[4];
		m_Plates[2].GetPhysics().GetDirectWorldTransform(surface);
		int window = -1;
		if (t >= 16 && t < 19) window = 0;
		if (m_sPhase == "spinup" && t >= 50) window = 1;
		if (m_sPhase == "hover" && t - m_fPhaseStart > 1) window = 2;
		if (m_sPhase == "landed" && t - m_fPhaseStart > 4) window = 3;
		for (int index = 0; index < m_DeckArea.Count(); index++)
		{
			CBM_DeckLoadReading reading = m_DeckArea.Get(index);
			CBMC_SharedDeckVehicle observed = GetSharedObservation(reading);
			Physics body = observed.Entity.GetPhysics();
			normal = reading.Normal;
			float load = reading.LoadN;
			float gravityNormal = vector.Dot(Physics.VGravity, normal);
			float weight = reading.WeightN;
			bool grounded = reading.NativeGroundContact;
			float minimum = 1;
			foreach (HitZone zone : observed.HitZones) { if (zone) minimum = Math.Min(minimum, zone.GetHealthScaled()); }
			observed.MinimumHealth = Math.Min(observed.MinimumHealth, minimum);
			if (grounded) observed.GroundedSamples++;
			if (!reading.Valid) observed.InvalidSamples++;
			if (window >= 0)
			{
				observed.LoadSum[window] = observed.LoadSum[window] + load;
				observed.WeightSum[window] = observed.WeightSum[window] + weight;
				observed.Samples[window] = observed.Samples[window] + 1;
				if (reading.HasDeckContact) observed.DeckContactSamples[window] = observed.DeckContactSamples[window] + 1;
				observed.DeckLoadSum[window] = observed.DeckLoadSum[window] + reading.DeckLoadN;
			}
			if (m_sPhase == "area_other_support" && observed.Entity == m_MembershipCar && t - m_fPhaseStart > 0.5)
			{
				m_fOtherSupportLoad += reading.WeightFraction;
				m_iOtherSupportSamples++;
			}
			bool destroyed = observed.Damage && observed.Damage.IsDestroyed();
			vector local = observed.Entity.GetOrigin().InvMultiply4(surface);
			string row = string.Format("%1,%2,%3,%4,%5,%6,", m_iSteps, t.ToString(-1, 6), dt.ToString(-1, 6), m_sPhase, observed.Label, body.GetMass());
			row += VehicleCsvVector(normal) + "," + gravityNormal.ToString(-1, 6) + ",";
			row += VehicleCsvVector(reading.Acceleration) + "," + VehicleCsvVector(reading.AppliedForce) + ",";
			row += load.ToString(-1, 6) + "," + weight.ToString(-1, 6) + ",";
			row += VehicleCsvVector(local) + "," + VehicleCsvVector(body.GetVelocity()) + ",";
			row += string.Format("%1,%2,%3,%4,%5", grounded, observed.Contacts, body.IsActive(), minimum, destroyed);
			row += string.Format(",%1,%2,%3,%4,%5", m_DeckArea.Count(), m_DeckArea.IsRegistered(observed.Entity), reading.Valid, m_DeckArea.GetMembershipPasses(), m_DeckArea.GetAreaSearches());
			row += string.Format(",%1,%2,%3,%4", reading.HasDeckContact, reading.DeckContactAgeMs, reading.DeckLoadN.ToString(-1, 6), reading.DeckWeightFraction.ToString(-1, 6));
			row += "," + reading.DeckContactSeparation.ToString(-1, 6);
			m_SharedData.WriteLine(row);
			if (m_bVelocityMatchTrial) RecordVelocityMatchStep(observed, reading, dt);
		}
	}

	//! Trial only. Consume the previous completed step, then change velocity
	//! before the next step. Sampling in POSTSIMULATE never writes velocity.
	void OnWorldVelocityMatchStep(float dt) { VelocityMatchPhysicsHook(dt, true); }

	void VelocityMatchPhysicsHook(float dt, bool worldHook)
	{
		if (m_bFinished || !m_bVelocityMatchTrial || !m_DeckArea || dt <= 0) return;
		m_iVelocityMatchSequence++;
		for (int index = 0; index < m_DeckArea.Count(); index++)
		{
			CBM_DeckLoadReading reading = m_DeckArea.Get(index);
			if (!reading.Entity || !reading.Entity.GetPhysics()) continue;
			CBMC_SharedDeckVehicle observed = GetSharedObservation(reading);
			Physics body = reading.Entity.GetPhysics();
			if (worldHook)
			{
				observed.WorldSequence = m_iVelocityMatchSequence;
				observed.WorldStep = m_iSteps + 1;
				observed.WorldVelocity = body.GetVelocity();
				observed.WorldAcceleration = reading.ReadAcceleration();
				observed.WorldForce = body.GetTotalForce();
			}
			else
			{
				observed.EntitySequence = m_iVelocityMatchSequence;
				observed.EntityStep = m_iSteps + 1;
				observed.EntityVelocity = body.GetVelocity();
				observed.EntityAcceleration = reading.ReadAcceleration();
				observed.EntityForce = body.GetTotalForce();
			}
		}
		bool selectedWorld = m_sVelocityMatchHook == "world";
		if (selectedWorld == worldHook) ApplyDeckVelocityMatch(dt);
		// Snapshot ordinary rigid-body velocity after all selected corrections.
		if (!worldHook) m_DeckArea.PreparePhysicsStep(dt);
	}

	void ApplyDeckVelocityMatch(float dt)
	{
		if (m_bFinished || !m_bVelocityMatchTrial || !m_DeckArea || dt <= 0) return;
		// An occupant can leave between the pre/post callbacks. Do not carry
		// its unfinished CSV row into a later reentry.
		foreach (CBMC_SharedDeckVehicle previous : m_SharedVehicles)
		{
			previous.VelocityMatchRow = string.Empty;
			previous.HoldingRow = string.Empty;
		}
		float nowMs = m_World.GetWorldTime();
		float t = nowMs / 1000 - m_fBegin;
		vector surface[4];
		m_Plates[2].GetPhysics().GetDirectWorldTransform(surface);
		vector normal = surface[1];
		normal.Normalize();
		Physics carrierBody = m_Boat.GetPhysics();
		if (m_sVelocityMatchTarget == "surface") carrierBody = m_Plates[2].GetPhysics();
		bool pulse = m_sScenario != "cargo" && ((m_iSlipPulses == 0 && t >= 23) || (m_iSlipPulses == 1 && t >= 51));
		if (pulse)
		{
			m_iSlipPulses++;
			Log(string.Format("event=velocity_match_slip_pulse index=%1 t=%2 speed=2", m_iSlipPulses, t));
		}
		// Use ordinary helm input for a brief turn; the world's speed controller
		// continues to supply propulsion. No boat transform or velocity writes.
		if (m_sScenario != "cargo" && t >= 30 && t < 40) m_Helm.SetRudder(0.25);
		for (int index = 0; index < m_DeckArea.Count(); index++)
		{
			CBM_DeckLoadReading reading = m_DeckArea.Get(index);
			IEntity entity = reading.Entity;
			if (!entity || !entity.GetPhysics()) continue;
			CBMC_SharedDeckVehicle observed = GetSharedObservation(reading);
			Physics body = entity.GetPhysics();
			RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
			bool local = !Replication.IsClient();
			if (replication) local = !replication.IsProxy() || replication.IsOwnerProxy();
			float age = nowMs - reading.SampleTimeMs;
			bool eligible = local && reading.Valid && reading.HasDeckContact && m_DeckArea.Contains(entity) && age >= 0 && age <= dt * 2000 + 1;
			if (!reading.LastDeckSurface || reading.LastDeckSurface.IsDeleted() || (reading.Simulation && reading.Simulation.HasAnyGroundContact())) eligible = false;
			else if (vector.Distance(reading.LastDeckSurface.CoordToParent(reading.DeckContactLocal), entity.CoordToParent(reading.VehicleContactLocal)) > CBM_DeckLoadReading.CONTACT_SEPARATION) eligible = false;
			float mass = body.GetMass();
			float load;
			if (eligible && mass > 0) load = Math.Max(0, reading.DeckLoadN - observed.SampledScriptForceN);
			vector transform[4];
			body.GetDirectWorldTransform(transform);
			// The direct physics frame is centred on the body COM. Record both
			// offset conversion and point-velocity identities to verify this.
			vector center = transform[3];
			vector carrier = carrierBody.GetVelocityAt(center);
			vector before = body.GetVelocity();
			vector kick;
			if (pulse && local) kick = surface[0] * 2;
			vector velocity = before + kick;
			vector relative = velocity - carrier;
			vector slip = relative - normal * vector.Dot(relative, normal);
			float speed = slip.Length();
			vector correction;
			if (load > 0 && speed > 0.0001 && m_fVelocityMatch > 0)
				correction = -slip * (Math.Min(speed, m_fVelocityMatch * load * dt / mass) / speed);
			vector acceleration = reading.ReadAcceleration();
			vector force = body.GetTotalForce();
			if (kick.LengthSq() > 0 || correction.LengthSq() > 0) body.SetVelocity(velocity + correction);
			// The velocity brake keeps its original no-reversal rule. The optional
			// holding reaction acts as a force during physics, using only the
			// allowance left after braking. It is released with the contact gate.
			vector holding;
			if (!eligible || load <= 0 || observed.HoldingSampleStep != m_iSteps)
				observed.HoldingEstimate = vector.Zero;
			vector estimate = observed.HoldingEstimate;
			if (m_bDeckHolding && load > 0 && m_fVelocityMatch > 0)
			{
				holding = -(estimate - normal * vector.Dot(estimate, normal)) * mass;
				float requested = holding.Length();
				float remaining = Math.Max(0, m_fVelocityMatch * load - mass * correction.Length() / dt);
				if (requested > remaining && requested > 0) holding *= remaining / requested;
				if (holding.LengthSq() > 0) body.ApplyForce(holding);
			}
			vector after = body.GetVelocity();
			observed.AppliedHolding = holding;
			observed.HoldingAfterVelocity = after;
			observed.HoldingTargetBefore = carrier;
			observed.HoldingNormalBefore = normal;
			observed.HoldingEligible = eligible && load > 0;
			if (m_bDeckHolding)
			{
				observed.HoldingRow = string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9,", m_iSteps + 1, t.ToString(-1, 6), observed.Label, m_sVelocityMatchTarget, dt.ToString(-1, 6), eligible, load, mass, m_fVelocityMatch);
				observed.HoldingRow += VehicleCsvVector(estimate) + "," + VehicleCsvVector(holding) + "," + VehicleCsvVector(correction) + ",";
				observed.HoldingRow += VehicleCsvVector(force) + "," + VehicleCsvVector(body.GetTotalForce()) + ",";
				observed.HoldingRow += VehicleCsvVector(after) + "," + VehicleCsvVector(carrier) + ",";
				float used = correction.Length() * mass / dt + holding.Length();
				if (used > m_fVelocityMatch * load + 0.05) observed.HoldingBudgetViolations++;
				if (mass > 0) observed.MaxHoldingNormalAcceleration = Math.Max(observed.MaxHoldingNormalAcceleration, Math.AbsFloat(vector.Dot(holding, normal)) / mass);
				if (holding.LengthSq() > 0) observed.HoldingSamples++;
			}
			observed.CurrentVelocityWrite = after - before;
			observed.CurrentWriteDt = dt;
			observed.VelocityMatchStep = m_iSteps + 1;
			observed.VelocityMatchSamples++;
			if (correction.LengthSq() > 0) observed.CorrectionSamples++;
			float normalChange = Math.AbsFloat(vector.Dot(after - velocity, normal));
			observed.MaxNormalChange = Math.Max(observed.MaxNormalChange, normalChange);
			vector afterRelative = after - carrier;
			vector afterSlip = afterRelative - normal * vector.Dot(afterRelative, normal);
			if (afterSlip.Length() > speed + 0.00001 || vector.Dot(afterSlip, slip) < -0.00001) observed.SlipViolations++;
			if ((!eligible || load == 0) && (correction.LengthSq() > 0 || holding.LengthSq() > 0)) observed.UnsupportedCorrections++;
			if (m_sPhase == "hover" && entity == m_Helicopter)
			{
				observed.HoverSamples++;
				if (correction.LengthSq() > 0 || holding.LengthSq() > 0) observed.HoverCorrections++;
			}
			float comError = vector.Distance(body.GetVelocityAt(center), after);
			observed.MaxCOMVelocityError = Math.Max(observed.MaxCOMVelocityError, comError);
			string row = string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9,", m_iSteps + 1, t.ToString(-1, 6), dt.ToString(-1, 6), m_sPhase, observed.Label, m_fVelocityMatch, m_iSteps, age, eligible);
			row += reading.DeckLoadN.ToString(-1, 6) + "," + load.ToString(-1, 6) + "," + mass.ToString() + ",";
			row += VehicleCsvVector(normal) + "," + VehicleCsvVector(center) + "," + comError.ToString(-1, 6) + ",";
			row += vector.Distance(center, entity.CoordToParent(body.GetCenterOfMass())).ToString(-1, 6) + ",";
			row += VehicleCsvVector(carrier) + "," + VehicleCsvVector(carrierBody.GetAngularVelocity()) + ",";
			row += VehicleCsvVector(before) + "," + VehicleCsvVector(kick) + "," + VehicleCsvVector(correction) + "," + VehicleCsvVector(after) + ",";
			row += VehicleCsvVector(acceleration) + "," + VehicleCsvVector(reading.ReadAcceleration()) + ",";
			row += VehicleCsvVector(force) + "," + VehicleCsvVector(body.GetTotalForce());
			observed.VelocityMatchRow = row;
			observed.UsedScriptForceN = observed.SampledScriptForceN;
		}
	}

	protected void RecordVelocityMatchStep(CBMC_SharedDeckVehicle observed, CBM_DeckLoadReading reading, float dt)
	{
		if (!m_VelocityMatchData || observed.VelocityMatchRow.IsEmpty()) return;
		if (observed.VelocityMatchStep != m_iSteps) observed.TimingMismatches++;
		// In this engine trial GetAcceleration includes scripted velocity
		// changes from the preceding step. Remove that known contribution
		// only from the controller input; retain all raw signed measurements.
		observed.SampledScriptForceN = 0;
		if (reading.Simulation && observed.PreviousWriteStep == m_iSteps - 1 && observed.PreviousWriteDt > 0)
			observed.SampledScriptForceN = vector.Dot(reading.Mass * observed.PreviousVelocityWrite / observed.PreviousWriteDt + observed.PreviousHolding, reading.Normal);
		// ApplyForce appears immediately in GetTotalForce, while acceleration
		// includes the preceding step's force. Remove their known difference
		// from the controller input and keep the signed raw readings intact.
		if (reading.Simulation) observed.SampledScriptForceN -= vector.Dot(observed.AppliedHolding, reading.Normal);
		observed.PreviousVelocityWrite = observed.CurrentVelocityWrite;
		observed.PreviousHolding = observed.AppliedHolding;
		observed.PreviousWriteDt = observed.CurrentWriteDt;
		observed.PreviousWriteStep = m_iSteps;
		Physics body = reading.Entity.GetPhysics();
		string row = observed.VelocityMatchRow + "," + VehicleCsvVector(body.GetVelocity()) + ",";
		row += VehicleCsvVector(reading.Acceleration) + "," + VehicleCsvVector(reading.AppliedForce) + ",";
		row += reading.LoadN.ToString(-1, 6) + "," + reading.WeightN.ToString(-1, 6) + "," + VehicleCsvVector(reading.Normal) + ",";
		row += string.Format("%1,%2,%3", reading.HasDeckContact, reading.DeckContactAgeMs, reading.DeckContactSeparation);
		row += string.Format(",%1,%2,%3", observed.UsedScriptForceN.ToString(-1, 6), observed.SampledScriptForceN.ToString(-1, 6), (reading.LoadN - observed.SampledScriptForceN).ToString(-1, 6));
		m_VelocityMatchData.WriteLine(row);
		observed.VelocityMatchRow = string.Empty;
		RecordVelocityMatchTiming(observed, dt);
		if (m_bDeckHolding) RecordHoldingStep(observed, reading, dt);
	}

	protected void RecordHoldingStep(CBMC_SharedDeckVehicle observed, CBM_DeckLoadReading reading, float dt)
	{
		Physics body = observed.Entity.GetPhysics();
		Physics carrierBody = m_Boat.GetPhysics();
		if (m_sVelocityMatchTarget == "surface") carrierBody = m_Plates[2].GetPhysics();
		vector transform[4];
		body.GetDirectWorldTransform(transform);
		vector carrier = carrierBody.GetVelocityAt(transform[3]);
		vector velocity = body.GetVelocity();
		vector normal = reading.Normal;
		// Estimate the relative acceleration accumulated after our velocity
		// write, excluding the holding force we supplied ourselves. This does
		// not consume the native acceleration getter or alter the load sample.
		if (observed.HoldingEligible && reading.Valid && reading.HasDeckContact && reading.Mass > 0)
		{
			vector disturbance = ((velocity - observed.HoldingAfterVelocity) - (carrier - observed.HoldingTargetBefore)) / dt - observed.AppliedHolding / reading.Mass;
			disturbance -= normal * vector.Dot(disturbance, normal);
			float alpha = dt / (HOLDING_FILTER_SECONDS + dt);
			observed.HoldingEstimate += (disturbance - observed.HoldingEstimate) * alpha;
		}
		else observed.HoldingEstimate = vector.Zero;
		observed.HoldingSampleStep = m_iSteps;
		string row = observed.HoldingRow + VehicleCsvVector(carrier) + "," + VehicleCsvVector(velocity) + ",";
		row += VehicleCsvVector(observed.HoldingNormalBefore) + "," + VehicleCsvVector(normal) + ",";
		row += string.Format("%1,", reading.HasDeckContact) + VehicleCsvVector(observed.HoldingEstimate);
		m_HoldingData.WriteLine(row);
		observed.HoldingRow = string.Empty;
	}

	protected vector DirectionInFrame(vector direction, vector frame[4])
	{
		return Vector(vector.Dot(direction, frame[0]), vector.Dot(direction, frame[1]), vector.Dot(direction, frame[2]));
	}

	protected void RecordVelocityMatchTiming(CBMC_SharedDeckVehicle observed, float dt)
	{
		if (!m_VelocityMatchTimingData) return;
		Physics body = observed.Entity.GetPhysics();
		Physics surfaceBody = m_Plates[2].GetPhysics();
		Physics shipBody = m_Boat.GetPhysics();
		vector vehicle[4], surface[4], ship[4];
		body.GetDirectWorldTransform(vehicle);
		surfaceBody.GetDirectWorldTransform(surface);
		shipBody.GetDirectWorldTransform(ship);
		vector origin = (-body.GetCenterOfMass()).Multiply4(vehicle);
		string row = string.Format("%1,%2,%3,%4,%5,%6,%7,%8,", m_iSteps, (m_World.GetWorldTime() / 1000 - m_fBegin).ToString(-1, 6), dt.ToString(-1, 6), observed.Label, m_sVelocityMatchHook, observed.WorldSequence, observed.EntitySequence, m_iPostSequence);
		row += string.Format("%1,%2,", observed.WorldStep, observed.EntityStep);
		row += VehicleCsvVector(observed.WorldVelocity) + "," + VehicleCsvVector(observed.EntityVelocity) + ",";
		row += VehicleCsvVector(vehicle[3].InvMultiply4(surface)) + "," + VehicleCsvVector(origin.InvMultiply4(surface)) + ",";
		row += VehicleCsvVector(DirectionInFrame(vehicle[2], surface)) + "," + VehicleCsvVector(DirectionInFrame(vehicle[1], surface)) + ",";
		row += VehicleCsvVector(vehicle[3].InvMultiply4(ship)) + "," + VehicleCsvVector(surface[3].InvMultiply4(ship)) + ",";
		row += VehicleCsvVector(shipBody.GetVelocityAt(vehicle[3])) + "," + VehicleCsvVector(surfaceBody.GetVelocityAt(vehicle[3])) + ",";
		row += VehicleCsvVector(observed.WorldAcceleration) + "," + VehicleCsvVector(observed.WorldForce) + ",";
		row += VehicleCsvVector(observed.EntityAcceleration) + "," + VehicleCsvVector(observed.EntityForce) + ",";
		row += VehicleCsvVector(body.GetAngularVelocity());
		row += "," + m_sVelocityMatchTarget + "," + VehicleCsvVector(surface[0]) + "," + VehicleCsvVector(surface[2]);
		m_VelocityMatchTimingData.WriteLine(row);
	}

	protected void CheckVelocityMatch()
	{
		if (m_sScenario == "cargo") Case("cargo_no_scripted_slip", m_iSlipPulses == 0, "no_velocity_pulses");
		else Case("velocity_match_disturbances", m_iSlipPulses == 2, string.Format("pulses=%1", m_iSlipPulses));
		foreach (CBMC_SharedDeckVehicle observed : m_SharedVehicles)
		{
			string label = "velocity_match_" + observed.Label;
			Case(label + "_timing", observed.VelocityMatchSamples > 100 && observed.TimingMismatches == 0, string.Format("samples=%1 mismatches=%2", observed.VelocityMatchSamples, observed.TimingMismatches));
			Case(label + "_preserves_normal_velocity", observed.MaxNormalChange < 0.00001, string.Format("maximum_change=%1", observed.MaxNormalChange));
			Case(label + "_no_reversal", observed.SlipViolations == 0, string.Format("violations=%1", observed.SlipViolations));
			Case(label + "_support_gate", observed.UnsupportedCorrections == 0, string.Format("unsupported=%1", observed.UnsupportedCorrections));
			Case(label + "_world_com", observed.MaxCOMVelocityError < 0.0001, string.Format("maximum_point_velocity_error=%1", observed.MaxCOMVelocityError));
			bool applied = observed.CorrectionSamples > 100;
			if (m_fVelocityMatch == 0) applied = observed.CorrectionSamples == 0;
			Case(label + "_corrections", applied, string.Format("coefficient=%1 corrected_steps=%2", m_fVelocityMatch, observed.CorrectionSamples));
			if (m_bDeckHolding)
			{
				Case(label + "_holding_budget", observed.HoldingBudgetViolations == 0, string.Format("violations=%1", observed.HoldingBudgetViolations));
				Case(label + "_holding_tangent", observed.MaxHoldingNormalAcceleration < 0.0001, string.Format("maximum_normal_acceleration=%1", observed.MaxHoldingNormalAcceleration));
				Case(label + "_holding_active", observed.HoldingSamples > 100, string.Format("samples=%1", observed.HoldingSamples));
			}
			if (observed.Entity == m_Helicopter) Case("velocity_match_hover_released", observed.HoverSamples > 100 && observed.HoverCorrections == 0, string.Format("samples=%1 corrections=%2", observed.HoverSamples, observed.HoverCorrections));
		}
	}

	protected void CheckSharedVehicles()
	{
		Case("deck_area_registry_seed", m_DeckArea.HasRegistry() && m_DeckArea.IsRegistered(m_Boat), "preexisting_ship_in_registry");
		Case("deck_area_automatic_roster", m_DeckArea.Count() == 3 && !m_DeckArea.Find(m_Boat) && !m_DeckArea.Find(m_Pilot), string.Format("occupants=%1", m_DeckArea.Count()));
		Case("deck_area_follows_ship", vector.Distance(m_vAreaStart, m_Plates[2].GetOrigin()) > 5, string.Format("distance_m=%1", vector.Distance(m_vAreaStart, m_Plates[2].GetOrigin())));
		Case("deck_area_search_throttled", m_DeckArea.GetAreaSearches() > 0 && m_DeckArea.GetAreaSearches() * 20 < m_iSteps, string.Format("physics_steps=%1 membership_passes=%2 area_searches=%3", m_iSteps, m_DeckArea.GetMembershipPasses(), m_DeckArea.GetAreaSearches()));
		Case("shared_vehicle_count", m_SharedVehicles.Count() == 3, string.Format("vehicles=%1 surface_count=1", m_SharedVehicles.Count()));
		foreach (CBMC_SharedDeckVehicle observed : m_SharedVehicles)
		{
			string label = "shared_" + observed.Label;
			Case(label + "_auto_discovered", m_DeckArea.IsRegistered(observed.Entity) && m_DeckArea.Find(observed.Entity) && observed.InvalidSamples == 0, string.Format("invalid_samples=%1", observed.InvalidSamples));
			float fraction = 0;
			if (observed.WeightSum[0] > 0) fraction = observed.LoadSum[0] / observed.WeightSum[0];
			Case(label + "_weight", observed.Samples[0] > 100 && Math.AbsFloat(fraction - 1) < 0.2, string.Format("fraction=%1 samples=%2", fraction, observed.Samples[0]));
			Case(label + "_body_support", observed.Contacts > 0 && observed.GroundedSamples == 0, string.Format("same_surface_contacts=%1 native_grounded=%2", observed.Contacts, observed.GroundedSamples));
			Case(label + "_undamaged", observed.HitZones.Count() > 0 && observed.MinimumHealth >= 0.999, string.Format("minimum_hit_zone=%1", observed.MinimumHealth));
			float deckFraction = 0;
			if (observed.WeightSum[0] > 0) deckFraction = observed.DeckLoadSum[0] / observed.WeightSum[0];
			Case(label + "_deck_contact_weight", observed.DeckContactSamples[0] > observed.Samples[0] * 0.95 && Math.AbsFloat(deckFraction - 1) < 0.2, string.Format("fraction=%1 confirmed_samples=%2 samples=%3", deckFraction, observed.DeckContactSamples[0], observed.Samples[0]));
			if (observed.Entity == m_Helicopter)
			{
				Case("deck_contact_clears_in_hover", observed.Samples[2] > 100 && observed.DeckContactSamples[2] == 0 && observed.DeckLoadSum[2] == 0, string.Format("confirmed_samples=%1 samples=%2", observed.DeckContactSamples[2], observed.Samples[2]));
				Case("deck_contact_returns_on_landing", observed.DeckContactSamples[3] > observed.Samples[3] * 0.95 && observed.DeckLoadSum[3] > 0, string.Format("confirmed_samples=%1 samples=%2", observed.DeckContactSamples[3], observed.Samples[3]));
				continue;
			}
			for (int window = 2; window < 4; window++)
			{
				float parkedFraction = 0;
				if (observed.WeightSum[window] > 0) parkedFraction = observed.LoadSum[window] / observed.WeightSum[window];
				Case(label + "_independent_window_" + window, observed.Samples[window] > 100 && Math.AbsFloat(parkedFraction - 1) < 0.2, string.Format("fraction=%1 samples=%2", parkedFraction, observed.Samples[window]));
			}
		}
	}

	//! One-shot fixture moves, after the force/flight checks are complete.
	protected void BeginMembershipCheck(float t)
	{
		if (!m_MembershipCar) { Fail("deck_area_car_missing"); Finish(); return; }
		// A second consumer shares the registry; stopping it must not unbind the first.
		CBM_DeckVehicleArea secondArea = new CBM_DeckVehicleArea();
		secondArea.Bind(m_Plates[2], m_Boat, "0 3 0", "16 5 35");
		secondArea.Sample();
		Case("deck_area_second_consumer", secondArea.HasRegistry() && secondArea.Count() == 3, string.Format("occupants=%1", secondArea.Count()));
		secondArea.Stop();
		Case("deck_area_shared_registry_lifetime", m_DeckArea.HasRegistry() && m_DeckArea.Count() == 3, "first_consumer_remains_bound");
		m_ExitedReading = m_DeckArea.Find(m_MembershipCar);
		vector surface[4], car[4];
		m_Plates[2].GetTransform(surface);
		m_MembershipCar.GetTransform(car);
		Math3D.MatrixInvMultiply4(surface, car, m_CarReturn);
		car[3] = m_Plates[2].CoordToParent("0 0.2 -41");
		m_MembershipCar.SetTransform(car);
		m_MembershipCar.GetPhysics().SetVelocity(m_Plates[2].GetPhysics().GetVelocityAt(car[3]));
		m_iMembershipStage = 1;
		m_fMembershipStageStart = t;
		FlightPhase("area_exit", t);
	}

	protected void UpdateMembershipCheck(float t)
	{
		float waitSeconds = 0.6;
		if (m_iMembershipStage == 4) waitSeconds = 1.5;
		if (m_iMembershipStage == 5) waitSeconds = 1.5;
		if (t - m_fMembershipStageStart < waitSeconds) return;
		m_fMembershipStageStart = t;
		if (m_iMembershipStage == 1)
		{
			Case("deck_area_exit", m_DeckArea.Count() == 2 && !m_DeckArea.Find(m_MembershipCar), string.Format("occupants=%1", m_DeckArea.Count()));
			Case("deck_area_stale_reading_invalidated", m_ExitedReading && !m_ExitedReading.InArea && !m_ExitedReading.Valid, "retained_reading_after_exit");
			vector surface[4], car[4];
			m_Plates[2].GetTransform(surface);
			Math3D.MatrixMultiply4(surface, m_CarReturn, car);
			m_MembershipCar.SetTransform(car);
			m_MembershipCar.GetPhysics().SetVelocity(m_Plates[2].GetPhysics().GetVelocityAt(car[3]));
			m_iMembershipStage = 2;
			FlightPhase("area_reentry", t);
			return;
		}
		if (m_iMembershipStage == 2)
		{
			Case("deck_area_reentry", m_DeckArea.Count() == 3 && m_DeckArea.Find(m_MembershipCar), string.Format("occupants=%1", m_DeckArea.Count()));
			m_ExitedReading = m_DeckArea.Find(m_MembershipCar);
			SCR_EntityHelper.DeleteEntityAndChildren(m_MembershipCar);
			m_MembershipCar = null;
			m_iMembershipStage = 3;
			FlightPhase("area_delete", t);
			return;
		}
		if (m_iMembershipStage == 3)
		{
			Case("deck_area_deletion", m_DeckArea.Count() == 2 && m_ExitedReading && !m_ExitedReading.InArea && !m_ExitedReading.Valid, string.Format("occupants=%1", m_DeckArea.Count()));
			// Deliberately disable only this fixture's editor registration to verify
			// that the area also discovers vehicles missing from the native roster.
			if (!SpawnSharedVehicle("M151_unregistered", "{ADE1A1DE5CA10004}Prefabs/Testing/CBMC_UnregisteredM151.et", "0 0.2 -30")) { Finish(); return; }
			m_MembershipCar = m_FleetFixtures[m_FleetFixtures.Count() - 1];
			m_iMembershipStage = 4;
			FlightPhase("area_fallback", t);
			return;
		}
		CBM_DeckLoadReading reading = m_DeckArea.Find(m_MembershipCar);
		if (m_iMembershipStage == 4)
		{
			Case("deck_area_unregistered_vehicle", !m_DeckArea.IsRegistered(m_MembershipCar) && reading && reading.Valid && m_DeckArea.Count() == 3, string.Format("registered=%1 measured=%2 occupants=%3", m_DeckArea.IsRegistered(m_MembershipCar), reading != null, m_DeckArea.Count()));
			if (!AddOtherSupport()) { Finish(); return; }
			m_iMembershipStage = 5;
			FlightPhase("area_other_support", t);
			return;
		}
		if (m_iMembershipStage == 5)
		{
			float fraction = 0;
			if (m_iOtherSupportSamples > 0) fraction = m_fOtherSupportLoad / m_iOtherSupportSamples;
			Case("other_surface_carries_vehicle", m_iOtherSupportSamples > 20 && Math.AbsFloat(fraction - 1) < 0.2 && m_iOtherSupportContacts > 0, string.Format("fraction=%1 samples=%2 contacts=%3", fraction, m_iOtherSupportSamples, m_iOtherSupportContacts));
			Case("other_surface_not_deck_support", reading && reading.Valid && reading.InArea && !reading.HasDeckContact && reading.DeckLoadN == 0 && m_iOtherSupportRejected == m_iOtherSupportContacts, string.Format("deck_contact=%1 rejected_contacts=%2 occupants=%3", reading && reading.HasDeckContact, m_iOtherSupportRejected, m_DeckArea.Count()));
			vector surface[4], car[4];
			m_Plates[2].GetTransform(surface);
			Math3D.MatrixMultiply4(surface, m_CarReturn, car);
			m_MembershipCar.SetTransform(car);
			m_MembershipCar.GetPhysics().SetVelocity(m_Plates[2].GetPhysics().GetVelocityAt(car[3]));
			m_iMembershipStage = 6;
			FlightPhase("area_contact_return", t);
			return;
		}
		Case("deck_support_after_other_surface", reading && reading.Valid && reading.HasDeckContact && reading.LastDeckSurface == m_Plates[2] && reading.DeckLoadN > 0, "returned_car_supported_by_deck");
		Finish();
	}

	//! Separate supporting body inside the same area, after flight measurements.
	protected bool AddOtherSupport()
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Plates[2].GetTransform(params.Transform);
		params.Transform[3] = m_Plates[2].CoordToParent("10 1 -30");
		m_OtherSupport = CBMC_SpringScalePlate.Cast(GetGame().SpawnEntity(CBMC_SpringScalePlate, m_World, params));
		if (!m_OtherSupport || !MakeBox(m_OtherSupport, "5 0.25 6", PLATE_MASS)) { Fail("other_support_spawn"); return false; }
		m_OtherSupport.SetName("CBMC_OtherSupport");
		vector localFrame[4], deckFrame[4];
		Math3D.MatrixIdentity4(localFrame);
		Math3D.MatrixIdentity4(deckFrame);
		deckFrame[3] = "10 1 -30";
		Physics6DOFJoint joint = PhysicsJoint.Create6DOF(m_OtherSupport, m_Plates[2], localFrame, deckFrame, true, -1);
		if (!joint) { Fail("other_support_joint"); return false; }
		joint.SetLinearLimits(vector.Zero, vector.Zero);
		joint.SetAngularLimits(vector.Zero, vector.Zero);
		m_Joints.Insert(joint);
		m_OtherSupport.Observe(this, 3);
		params.Transform[3] = m_Plates[2].CoordToParent("10 1.2 -30");
		m_MembershipCar.SetTransform(params.Transform);
		m_MembershipCar.GetPhysics().SetVelocity(m_OtherSupport.GetPhysics().GetVelocityAt(params.Transform[3]));
		return true;
	}

	//! Newtons. The rigid variant never uses displacement or spring stiffness to measure load.
	protected float HelicopterLoad(float compressionDifference, vector normal)
	{
		if (m_sSupport == "rigid")
		{
			if (!m_Helicopter || !m_Simulation) return 0;
			Physics body = m_Helicopter.GetPhysics();
			return BodyContactLoad(body, m_Simulation, normal);
		}
		if (m_iBaselineSamples == 0) return 0;
		return STIFFNESS * (compressionDifference - (m_fBaseline[2] - m_fBaseline[0]) / m_iBaselineSamples);
	}

	//! Passive readings paired by step with the spring load; retain both frames to check G-force coordinates.
	protected void WriteVehicleForces(float t, float dt)
	{
		if (!m_VehicleData || !m_Helicopter || !m_Simulation) return;
		Physics body = m_Helicopter.GetPhysics();
		vector simulationFrame[4], bodyFrame[4];
		m_Simulation.GetWorldTransform(simulationFrame);
		body.GetDirectWorldTransform(bodyFrame);
		float gMagnitude = m_Simulation.GetGForceMagnitude();
		string row = string.Format("%1,%2,%3,%4,%5,", m_iSteps, t.ToString(-1, 6), dt.ToString(-1, 6), m_sPhase, body.GetMass());
		row += VehicleCsvVector(Physics.VGravity) + "," + VehicleCsvVector(m_Simulation.GetAcceleration()) + ",";
		row += VehicleCsvVector(m_Simulation.GetAccelerationLocal()) + "," + VehicleCsvVector(m_Simulation.GetGForce()) + ",";
		row += gMagnitude.ToString(-1, 6) + "," + VehicleCsvVector(m_Simulation.GetVelocity()) + ",";
		row += VehicleCsvVector(body.GetTotalForce());
		for (int axis = 0; axis < 3; axis++) row += "," + VehicleCsvVector(simulationFrame[axis]);
		for (int bodyAxis = 0; bodyAxis < 3; bodyAxis++) row += "," + VehicleCsvVector(bodyFrame[bodyAxis]);
		m_VehicleData.WriteLine(row);
	}

	void Sample(float dt)
	{
		if (m_bFinished || !m_Data || m_Plates.Count() != 3) return;
		m_iVelocityMatchSequence++;
		m_iPostSequence = m_iVelocityMatchSequence;
		float t = m_World.GetWorldTime() / 1000 - m_fBegin;
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		vector up = ship[1];
		float compression[3];
		m_iSteps++;
		for (int i = 0; i < 3; i++)
		{
			Physics body = m_Plates[i].GetPhysics();
			vector plate[4];
			body.GetDirectWorldTransform(plate);
			vector anchor = (m_Anchors[i] - m_Boat.GetPhysics().GetCenterOfMass()).Multiply4(ship);
			compression[i] = vector.Dot(anchor - plate[3], up);
			float relativeVelocity = vector.Dot(body.GetVelocity() - m_Boat.GetPhysics().GetVelocityAt(plate[3]), up);
			IEntity load;
			if (i == 1) load = m_Ballast;
			if (i == 2) load = m_Helicopter;
			float loadMass;
			vector loadLocal;
			vector loadVelocity;
			bool grounded;
			if (load)
			{
				loadMass = load.GetPhysics().GetMass();
				loadLocal = load.GetOrigin().InvMultiply4(plate);
				loadVelocity = load.GetPhysics().GetVelocity();
				if (i == 2) grounded = m_Simulation.HasAnyGroundContact();
			}
			string row = string.Format("%1,%2,%3,%4,", m_iSteps, t.ToString(-1, 6), dt.ToString(-1, 6), m_Labels[i]);
			row += string.Format("%1,%2,%3,%4,%5,%6,", compression[i].ToString(-1, 6), relativeVelocity.ToString(-1, 6), vector.Dot(body.GetTotalForce(), up).ToString(-1, 6), vector.Dot(Physics.VGravity, up).ToString(-1, 6), body.GetMass(), loadMass);
			row += string.Format("%1,%2,%3,%4", loadLocal[0].ToString(-1, 6), loadLocal[1].ToString(-1, 6), loadLocal[2].ToString(-1, 6), grounded);
			vector anchorVelocity = m_Boat.GetPhysics().GetVelocityAt(anchor);
			vector plateVelocity = body.GetVelocity();
			row += string.Format(",%1,%2,%3,%4,%5,%6,%7", m_sPhase, anchorVelocity[0], anchorVelocity[1], anchorVelocity[2], plateVelocity[0], plateVelocity[1], plateVelocity[2]);
			row += string.Format(",%1,%2,%3,%4,%5,%6", up[0], up[1], up[2], loadVelocity[0], loadVelocity[1], loadVelocity[2]);
			float health = -1, minimum = -1, upDot, rpm;
			int damaged, rotorState = -1;
			bool destroyed, engineOn;
			if (i == 2 && m_Helicopter)
			{
				upDot = vector.Dot(m_Helicopter.GetTransformAxis(1), up);
				if (m_Damage)
				{
					health = m_Damage.GetHealthScaled();
					destroyed = m_Damage.IsDestroyed();
					minimum = 1;
					foreach (HitZone zone : m_HitZones)
					{
						if (!zone) continue;
						minimum = Math.Min(minimum, zone.GetHealthScaled());
						if (zone.GetHealthScaled() < 0.999) damaged++;
					}
				}
				if (m_HeliSimulation)
				{
					rpm = m_HeliSimulation.RotorGetRPM(0);
					rotorState = m_HeliSimulation.RotorGetState(0);
					engineOn = m_HeliSimulation.EngineIsOn();
				}
				if (t >= 16 && t < 19 && upDot < -0.6) m_iInvertedSamples++;
			}
			row += string.Format(",%1,%2,%3,%4,%5,%6,%7,%8,%9", health, minimum, damaged, destroyed, upDot, rpm, rotorState, engineOn, m_fCollective);
			row += "," + m_iContacts;
			m_Data.WriteLine(row);
			if (t >= 3 && t < 5) m_fBaseline[i] = m_fBaseline[i] + compression[i];
		}
		WriteVehicleForces(t, dt);
		SampleSharedVehicles(t, dt, up);
		float helicopterLoad = HelicopterLoad(compression[2] - compression[0], up);
		if (t >= 3 && t < 5) m_iBaselineSamples++;
		if (t >= 9 && t < 12) { m_fKnownSum += compression[1] - compression[0]; m_iKnownSamples++; }
		if (t >= 16 && t < 19)
		{
			m_fHeliSum += helicopterLoad;
			m_iHeliSamples++;
			if (m_Simulation && m_Simulation.HasAnyGroundContact()) m_iHeliGrounded++;
		}
		if (m_sPhase == "hover" && t - m_fPhaseStart > 1)
		{
			m_fAirLoadSum += helicopterLoad;
			m_iAirLoadSamples++;
		}
		if (m_sPhase == "spinup" && t >= 50)
		{
			m_fIdleLoadSum += helicopterLoad;
			m_iIdleLoadSamples++;
		}
		if (m_sPhase == "landed" && t - m_fPhaseStart > 4)
		{
			m_fLandedLoadSum += helicopterLoad;
			m_iLandedLoadSamples++;
		}
	}

	protected void RemoveLoads()
	{
		foreach (IEntity fixture : m_FleetFixtures)
		{
			if (fixture) SCR_EntityHelper.DeleteEntityAndChildren(fixture);
		}
		m_FleetFixtures.Clear();
		m_SharedVehicles.Clear();
		if (m_Helicopter) SCR_EntityHelper.DeleteEntityAndChildren(m_Helicopter);
		m_Helicopter = null;
		m_Simulation = null;
		m_Damage = null;
		m_HeliSimulation = null;
		m_HitZones.Clear();
		if (m_Ballast) delete m_Ballast;
		m_Ballast = null;
	}

	override protected void End()
	{
		m_bFinished = true;
		s_Active = null;
		if (m_bWorldVelocityMatchSubscribed && GetGame()) GetGame().OnWorldSimulatePhysicsInvoker().Remove(OnWorldVelocityMatchStep);
		m_bWorldVelocityMatchSubscribed = false;
		if (m_DeckArea) m_DeckArea.Stop();
		m_DeckArea = null;
		if (m_Data) { m_Data.Close(); m_Data = null; }
		if (m_Contacts) { m_Contacts.Close(); m_Contacts = null; }
		if (m_VehicleData) { m_VehicleData.Close(); m_VehicleData = null; }
		if (m_SharedData) { m_SharedData.Close(); m_SharedData = null; }
		if (m_VelocityMatchData) { m_VelocityMatchData.Close(); m_VelocityMatchData = null; }
		if (m_VelocityMatchTimingData) { m_VelocityMatchTimingData.Close(); m_VelocityMatchTimingData = null; }
		if (m_HoldingData) { m_HoldingData.Close(); m_HoldingData = null; }
		if (m_Pilot)
		{
			if (m_PreviousPlayer && GetGame().GetPlayerController()) GetGame().GetPlayerController().SetControlledEntity(m_PreviousPlayer);
			SCR_EntityHelper.DeleteEntityAndChildren(m_Pilot);
			m_Pilot = null;
		}
		RemoveLoads();
		foreach (PhysicsJoint joint : m_Joints) { if (joint) joint.Destroy(); }
		m_Joints.Clear();
		if (m_OtherSupport) delete m_OtherSupport;
		m_OtherSupport = null;
		foreach (CBMC_SpringScalePlate plate : m_Plates) { if (plate) delete plate; }
		m_Plates.Clear();
	}
}

class CBMC_SharedDeckVehicle
{
	IEntity Entity;
	VehicleBaseSimulation Simulation;
	DamageManagerComponent Damage;
	string Label;
	ref array<HitZone> HitZones = {};
	float LoadSum[4];
	float WeightSum[4];
	int Samples[4];
	int DeckContactSamples[4];
	float DeckLoadSum[4];
	int Contacts;
	int GroundedSamples;
	int InvalidSamples;
	float MinimumHealth = 1;
	string VelocityMatchRow;
	vector CurrentVelocityWrite;
	vector PreviousVelocityWrite;
	float CurrentWriteDt;
	float PreviousWriteDt;
	int PreviousWriteStep = -1;
	float SampledScriptForceN;
	float UsedScriptForceN;
	int VelocityMatchStep;
	int VelocityMatchSamples;
	int CorrectionSamples;
	int TimingMismatches;
	int SlipViolations;
	int UnsupportedCorrections;
	int HoverSamples;
	int HoverCorrections;
	float MaxNormalChange;
	float MaxCOMVelocityError;
	int WorldSequence;
	int EntitySequence;
	int WorldStep;
	int EntityStep;
	vector WorldVelocity;
	vector WorldAcceleration;
	vector WorldForce;
	vector EntityVelocity;
	vector EntityAcceleration;
	vector EntityForce;
	vector HoldingEstimate;
	vector AppliedHolding;
	vector PreviousHolding;
	vector HoldingAfterVelocity;
	vector HoldingTargetBefore;
	vector HoldingNormalBefore;
	bool HoldingEligible;
	int HoldingSampleStep = -1;
	int HoldingSamples;
	int HoldingBudgetViolations;
	float MaxHoldingNormalAcceleration;
	string HoldingRow;
}

class CBMC_SpringScalePlateClass : GenericEntityClass {}

class CBMC_SpringScalePlate : GenericEntity
{
	protected CBMC_SpringScaleCheck m_Check;
	protected int m_iIndex;
	void Observe(CBMC_SpringScaleCheck check, int index)
	{
		m_Check = check;
		m_iIndex = index;
		if (index == 0) SetEventMask(EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
		if (index >= 2) SetEventMask(EntityEvent.CONTACT);
	}
	override protected void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (m_Check) m_Check.VelocityMatchPhysicsHook(timeSlice, false);
	}
	override protected void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		if (m_Check) m_Check.Sample(timeSlice);
	}
	override protected void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (m_Check && m_iIndex >= 2) m_Check.ContactSample(owner, other, contact);
	}
}

//! Inert unless the spring-scale check owns the helicopter.
modded class SCR_HelicopterControllerComponent
{
	override protected event void OnPrepareControls()
	{
		super.OnPrepareControls();
		CBMC_SpringScaleCheck.ApplyHelicopterControls(this);
	}
}
