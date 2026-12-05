modded class CBM_VesselStep
{
	vector TotalImpulse()
	{
		vector total = Impulse;
		foreach (vector impulse : m_Impulses) total += impulse;
		return total;
	}
}

//! Trials-only access to the flood solver's state; it does not change its forces.
modded class CBM_FloodingComponent
{
	protected float m_fTrialFloodForce;
	protected float m_fTrialForceTime;
	protected bool m_bSinkingTrial;
	protected bool m_bTapContact;
	void EnableSinkingTrial() { m_bSinkingTrial = true; }
	bool IsSinkingTrialAsleep() { return m_Motion && m_Motion.IsAsleep(); }
	bool SawSinkingTrialTap() { return m_bTapContact; }
	void NoteSinkingTrialTap()
	{
		if (m_bSinkingTrial) m_bTapContact = true;
	}

	override void ContributeMotion(CBM_VesselStep step)
	{
		if (!m_bSinkingTrial)
		{
			super.ContributeMotion(step);
			return;
		}
		vector before = step.TotalImpulse();
		super.ContributeMotion(step);
		vector after = step.TotalImpulse();
		m_fTrialFloodForce = (before[1] - after[1]) / (9.81 * step.Mass * step.Seconds);
		m_fTrialForceTime = GetOwner().GetWorld().GetWorldTime();
	}

	string DescribeSinkingTrial()
	{
		return string.Format("released=%1 remaining=%2 supported=%3 support_age=%4 still=%5 settled=%6 asleep=%7 simulate=%8", m_bWreckBuoyancyReleased, m_fWreckBuoyancyRemaining, m_Motion.SinkingTrialGroundAge() < float.MAX, m_Motion.SinkingTrialGroundAge(), m_Motion.SinkingTrialStillSeconds(), m_bWreckSettled, m_Motion.IsAsleep(), CBM_ShipMotionComponent.IsSimulated(GetOwner().GetPhysics())) + string.Format(" flood_weight=%1 force_age=%2", m_fTrialFloodForce, GetOwner().GetWorld().GetWorldTime() - m_fTrialForceTime);
	}
}

//! Trials-only access to the hull's sleep state, and the tap that must not wake a sleeping wreck.
modded class CBM_ShipMotionComponent
{
	float SinkingTrialStillSeconds() { return m_fStillSeconds; }
	float SinkingTrialGroundAge()
	{
		if (m_fTouchTime < 0) return float.MAX;
		return GetOwner().GetWorld().GetWorldTime() - m_fTouchTime;
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (m_Flood && other && other.GetName() == "CBM_SinkTap") m_Flood.NoteSinkingTrialTap();
		super.EOnContact(owner, other, contact);
	}
}

modded class PM_BoatAnchorComponent
{
	protected bool m_bSinkingTrial;
	protected float m_fTrialGroundedKick;
	void EnableSinkingTrial() { m_bSinkingTrial = true; }
	float GetTrialGroundedKick() { return m_fTrialGroundedKick; }
	float GetTrialSlack() { return m_fGroundedSlack; }
	float GetTrialTension()
	{
		float tension;
		foreach (PM_MooringLineState state : m_aStates) tension += state.m_fTension;
		return tension;
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (!m_bSinkingTrial)
		{
			super.EOnFixedFrame(owner, timeSlice);
			return;
		}
		IEntity body = GetMooringBody();
		Physics physics;
		if (body) physics = body.GetPhysics();
		vector before;
		if (physics) before = physics.GetVelocity();
		super.EOnFixedFrame(owner, timeSlice);
		if (physics && IsGrounded()) m_fTrialGroundedKick = Math.Max(m_fTrialGroundedKick, vector.Distance(before, physics.GetVelocity()));
	}
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Sink a boat over real terrain and record flood, force, contact and wreck transitions.")]
class CBM_SinkingTrialComponentClass : ScriptComponentClass {}

class CBM_SinkingTrialComponent : ScriptComponent
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Boat to spawn at this controller's world transform.", params: "et")]
	protected ResourceName m_rBoatPrefab;
	[Attribute("0", UIWidgets.CheckBox, "Let the boat's authored sequence control damage and anchors instead of destroying it at Destroy After.")]
	protected bool m_bUseBoatSequence;
	[Attribute("deep", UIWidgets.EditBox, "Name in the diagnostic log.")]
	protected string m_sCase;
	[Attribute("45", UIWidgets.EditBox, "Seconds afloat before destroying the Hull.")]
	protected float m_fDestroyAfter;
	[Attribute("210", UIWidgets.EditBox, "Seconds to observe after destruction.")]
	protected float m_fObserveSeconds;
	[Attribute("0", UIWidgets.EditBox, "Seconds after destruction until the garbage system decides whether to remove the wreck, logged as event=removal. 0 keeps the native lifetime. Set it beyond Observe Seconds so the rest checks finish first.")]
	protected float m_fRemovalSeconds;
	[Attribute("0", UIWidgets.EditBox, "Camera slot: 0 to 3. The rendering client cycles through the four cases. -1 follows one case continuously.")]
	protected int m_iCameraSlot;
	[Attribute("0", UIWidgets.CheckBox, "Save a screenshot to the active game profile each camera cycle during the trial.")]
	protected bool m_bCaptureFrames;
	[Attribute("0", UIWidgets.CheckBox, "Put a jeep, truck and dynamic cargo container on the deck before sinking.")]
	protected bool m_bDeckLoad;
	[Attribute("0", UIWidgets.CheckBox, "Lower the production anchors before destroying the hull.")]
	protected bool m_bLowerAnchors;
	[Attribute("0", UIWidgets.CheckBox, "Tap the resting hull at 5 seconds without waking it, then strike it at 20 seconds and require wake and resettling.")]
	protected bool m_bTestImpact;
	[Attribute("0", UIWidgets.CheckBox, "Start on a removable seabed shelf, remove it after 30 seconds, then probe anchor holding after refloating. Allow at least 90 seconds before destruction.")]
	protected bool m_bTestGrounding;
	protected IEntity m_Boat;
	protected CBM_FloodingComponent m_Flood;
	protected float m_fTime;
	protected float m_fNextSample;
	protected bool m_bDestroyed;
	protected bool m_bFinished;
	protected SCR_CameraBase m_Camera;
	protected float m_fSearchTime;
	protected float m_fShotTime;
	protected bool m_bAnchorsStarted;
	protected float m_fRestStarted = -1;
	protected float m_fRestSeconds;
	protected float m_fRestSpeed;
	protected float m_fRestSpin;
	protected bool m_bImpactSent;
	protected bool m_bTapSent;
	protected bool m_bTapWoke;
	protected bool m_bSawImpactWake;
	protected IEntity m_Impactor;
	protected IEntity m_Seabed;
	protected ref array<PM_BoatAnchorComponent> m_aAnchors = {};
	protected bool m_bSawGrounded;
	protected bool m_bSawRefloat;
	protected bool m_bHoldingProbe;
	protected float m_fHoldingTension;
	protected float m_fGroundedKick;
	protected vector m_vRestPosition;
	protected vector m_vRestStablePosition;
	protected vector m_vPreviousRestPosition;
	protected float m_fRestDrift;
	protected float m_fRestPeakDrift;
	protected float m_fRestStep;
	protected bool m_bInitialStateSeen;
	protected bool m_bJoinedAsleep;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode()) return;
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		if (!Replication.IsClient()) GetGame().GetCallqueue().CallLater(SpawnBoat, 1000, false);
	}

	protected void SpawnBoat()
	{
		World world = GetOwner().GetWorld();
		vector site = GetOwner().GetOrigin();
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		GetOwner().GetWorldTransform(params.Transform);
		if (m_bTestGrounding)
		{
			params.Transform[3][1] = -6;
			m_Seabed = GetGame().SpawnEntity(GenericEntity, world, params);
			m_Seabed.SetFlags(EntityFlags.TRACEABLE, false);
			PhysicsGeomDef shapes[1];
			shapes[0] = new PhysicsGeomDef("TrialSeabed", PhysicsGeom.CreateBox("18 1 95"), "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat", EPhysicsLayerDefs.Static);
			Physics.CreateStaticEx(m_Seabed, shapes);
			params.Transform[3] = site;
			params.Transform[3][1] = 5;
		}
		m_Boat = GetGame().SpawnEntityPrefab(Resource.Load(m_rBoatPrefab), world, params);
		if (!m_Boat) return;
		m_Boat.SetName("CBM_Sink_" + m_sCase);
		m_Flood = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		m_Flood.EnableSinkingTrial();
		PM_BoatAnchorComponent.GetOnBoat(m_Boat, m_aAnchors);
		foreach (PM_BoatAnchorComponent anchor : m_aAnchors) anchor.EnableSinkingTrial();
		if (m_bDeckLoad)
		{
			params.Transform[3] = m_Boat.CoordToParent("4 16.85 0");
			GetGame().SpawnEntityPrefab(Resource.Load("{F649585ABB3706C4}Prefabs/Vehicles/Wheeled/M151A2/M151A2.et"), world, params);
			params.Transform[3] = m_Boat.CoordToParent("3 16.85 -35");
			GetGame().SpawnEntityPrefab(Resource.Load("{F1FBD0972FA5FE09}Prefabs/Vehicles/Wheeled/M923A1/M923A1_transport.et"), world, params);
			params.Transform[3] = m_Boat.CoordToParent("3 16.85 51");
			GetGame().SpawnEntityPrefab(Resource.Load("{ADE1A1DE5CA10005}Prefabs/Testing/CBMC_DeckCargoContainer.et"), world, params);
		}
		PrintFormat("CBM_SINK case=%1 event=site position=%2 depth=%3 fore=%4 aft=%5", m_sCase, site, world.GetOceanHeight(site[0], site[2]) - world.GetSurfaceY(site[0], site[2]), world.GetSurfaceY(site[0], site[2] + 115), world.GetSurfaceY(site[0], site[2] - 115));
	}

	protected bool FindBoat(IEntity entity)
	{
		CBM_FloodingComponent flood = CBM_FloodingComponent.Cast(entity.FindComponent(CBM_FloodingComponent));
		if (!flood) return true;
		m_Boat = entity;
		m_Flood = flood;
		m_Flood.EnableSinkingTrial();
		PM_BoatAnchorComponent.GetOnBoat(m_Boat, m_aAnchors);
		foreach (PM_BoatAnchorComponent anchor : m_aAnchors) anchor.EnableSinkingTrial();
		return false;
	}

	protected void StrikeWreck(bool tap = false)
	{
		if (tap) m_bTapSent = true;
		else m_bImpactSent = true;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Boat.GetWorldTransform(params.Transform);
		params.Transform[3] = m_Boat.CoordToParent("28 0 -20");
		m_Impactor = GetGame().SpawnEntity(GenericEntity, GetOwner().GetWorld(), params);
		if (tap) m_Impactor.SetName("CBM_SinkTap");
		m_Impactor.SetFlags(EntityFlags.TRACEABLE, false);
		PhysicsGeomDef shapes[1];
		shapes[0] = new PhysicsGeomDef("WreckImpact", PhysicsGeom.CreateBox("2 2 2"), "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat", EPhysicsLayerDefs.Dynamic);
		float mass = 1000000;
		if (tap) mass = 1000;
		Physics physics = Physics.CreateDynamicEx(m_Impactor, vector.Zero, mass, shapes);
		physics.SetInteractionLayer(EPhysicsLayerDefs.Dynamic);
		physics.SetResponseIndex(m_Boat.GetPhysics().GetResponseIndex());
		physics.SetVelocity(params.Transform[0] * -25);
		physics.SetActive(ActiveState.ACTIVE);
		GetGame().GetCallqueue().CallLater(RemoveImpactor, 4000, false);
		PrintFormat("CBM_SINK case=%1 event=impact t=%2 tap=%3", m_sCase, m_fTime, tap);
	}

	protected void RemoveImpactor()
	{
		if (m_Impactor) SCR_EntityHelper.DeleteEntityAndChildren(m_Impactor);
	}

	protected void ReportRemoval()
	{
		PrintFormat("CBM_SINK case=%1 event=removal removed=%2", m_sCase, !m_Boat);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished) return;
		m_fTime += timeSlice;
		int cameraSlot = Math.Floor(m_fTime / 8);
		bool viewing = m_iCameraSlot < 0 || cameraSlot % 4 == m_iCameraSlot;
		if (viewing && !System.IsConsoleApp())
		{
			if (!m_Camera)
			{
				m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, owner.GetWorld()));
				m_Camera.SetCameraIndex(0);
				m_Camera.SetFOVDegree(45);
				m_Camera.SetFarPlane(5000);
			}
			GetGame().GetCameraManager().SetCamera(m_Camera);
			vector aim = owner.GetOrigin() + Vector(0, 12, 0);
			if (m_Boat) aim = m_Boat.GetOrigin() + Vector(0, 12, 0);
			vector camera[4];
			Math3D.DirectionAndUpMatrix(Vector(230, -65, 160).Normalized(), vector.Up, camera);
			camera[3] = aim + Vector(-230, 65, -160);
			m_Camera.SetWorldTransform(camera);
			m_Camera.ApplyTransform(timeSlice);
			if (m_bCaptureFrames && m_fTime > m_fShotTime && Math.Mod(m_fTime, 8) > 2)
			{
				m_fShotTime = m_fTime + 24;
				System.MakeScreenshot("$profile:CBM_Sink_" + m_sCase + "_" + Math.Floor(m_fTime).ToString());
			}
		}
		if (!m_Boat && Replication.IsClient() && m_fTime >= m_fSearchTime)
		{
			m_fSearchTime = m_fTime + 1;
			float searchRadius = 200;
			if (m_bUseBoatSequence) searchRadius = 2000;
			owner.GetWorld().QueryEntitiesBySphere(owner.GetOrigin(), searchRadius, FindBoat);
		}
		if (!m_Boat || !m_Flood || !m_Flood.IsReady())
		{
			if (m_fTime >= m_fDestroyAfter + m_fObserveSeconds)
			{
				m_bFinished = true;
				PrintFormat("CBM_SINK case=%1 event=complete result=FAIL reason=boat_unavailable", m_sCase);
			}
			return;
		}
		if (!Replication.IsClient() && m_bLowerAnchors && !m_bAnchorsStarted && m_fTime >= 5)
		{
			m_bAnchorsStarted = true;
			foreach (PM_BoatAnchorComponent anchor : m_aAnchors)
				PrintFormat("CBM_SINK case=%1 event=anchor lowered=%2", m_sCase, anchor.LowerAnchor());
		}
		if (!m_bInitialStateSeen)
		{
			m_bInitialStateSeen = true;
			m_bJoinedAsleep = Replication.IsClient() && m_Flood.IsSinkingTrialAsleep();
		}
		if (!Replication.IsClient() && m_bTestGrounding)
		{
			if (m_Flood.IsGrounded() && !m_bDestroyed) m_bSawGrounded = true;
			if (m_Seabed && m_fTime >= 30)
			{
				SCR_EntityHelper.DeleteEntityAndChildren(m_Seabed);
				m_Seabed = null;
				m_Boat.GetPhysics().SetActive(ActiveState.ACTIVE);
				PrintFormat("CBM_SINK case=%1 event=remove_seabed grounded=%2", m_sCase, m_bSawGrounded);
			}
			if (m_bSawGrounded && m_fTime >= 40 && !m_Flood.IsGrounded() && !m_bDestroyed) m_bSawRefloat = true;
			if (m_bSawRefloat && !m_bHoldingProbe && m_fTime >= 55)
			{
				m_bHoldingProbe = true;
				Physics body = m_Boat.GetPhysics();
				body.ApplyImpulse(Vector(body.GetMass() * 0.5, 0, 0));
				PrintFormat("CBM_SINK case=%1 event=holding_probe", m_sCase);
			}
		}
		if (m_bUseBoatSequence) m_bDestroyed = m_Flood.IsWrecked();
		if (!Replication.IsClient() && !m_bUseBoatSequence && !m_bDestroyed && m_fTime >= m_fDestroyAfter)
		{
			m_bDestroyed = true;
			SCR_DamageManagerComponent.GetDamageManager(m_Boat).GetDefaultHitZone().SetHealth(0);
			PrintFormat("CBM_SINK case=%1 event=destroy t=%2", m_sCase, m_fTime);
			if (m_fRemovalSeconds > 0)
			{
				SCR_GarbageSystem garbage = SCR_GarbageSystem.GetByEntityWorld(m_Boat);
				garbage.Withdraw(m_Boat);
				garbage.Insert(m_Boat, m_fRemovalSeconds);
				// The garbage system checks expired entities every few seconds.
				GetGame().GetCallqueue().CallLater(ReportRemoval, (int)((m_fRemovalSeconds + 10) * 1000), false);
			}
		}
		if (m_Flood.IsSinkingTrialAsleep())
		{
			if (m_fRestStarted < 0)
			{
				m_fRestStarted = m_fTime;
				m_vRestPosition = m_Boat.GetOrigin();
				m_vRestStablePosition = m_vRestPosition;
				m_vPreviousRestPosition = m_vRestPosition;
			}
			m_fRestSeconds = m_fTime - m_fRestStarted;
			vector position = m_Boat.GetOrigin();
			m_fRestPeakDrift = Math.Max(m_fRestPeakDrift, vector.Distance(m_vRestPosition, position));
			m_fRestStep = Math.Max(m_fRestStep, vector.Distance(m_vPreviousRestPosition, position));
			m_vPreviousRestPosition = position;
			// Replicated sleep can arrive before native pose interpolation finishes. Keep every
			// jump/peak, but measure the stationary window after its single one-second handoff.
			if (Replication.IsClient())
			{
				if (m_fRestSeconds < 1) m_vRestStablePosition = position;
				m_fRestSeconds = Math.Max(0, m_fRestSeconds - 1);
			}
			m_fRestDrift = Math.Max(m_fRestDrift, vector.Distance(m_vRestStablePosition, position));
		}
		else
		{
			if (m_bImpactSent) m_bSawImpactWake = true;
			else if (m_bTapSent) m_bTapWoke = true;
			m_fRestStarted = -1;
			m_fRestSeconds = 0;
		}
		if (m_fTime < m_fNextSample) return;
		m_fNextSample = m_fTime + 0.5;
		Physics physics = m_Boat.GetPhysics();
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(m_Boat.FindComponent(CBM_HelmComponent));
		CBM_ReserveBuoyancyComponent reserve = CBM_ReserveBuoyancyComponent.Cast(m_Boat.FindComponent(CBM_ReserveBuoyancyComponent));
		vector pose[4];
		physics.GetDirectWorldTransform(pose);
		PrintFormat("CBM_SINK case=%1 t=%2 pos=%3 velocity=%4 angular=%5 flood=%6 active=%7 state=%8 %9", m_sCase, m_fTime, m_Boat.GetOrigin(), physics.GetVelocity(), physics.GetAngularVelocity(), m_Flood.GetTotalFlooding(), physics.IsActive(), physics.GetSimulationState(), m_Flood.DescribeSinkingTrial());
		PrintFormat("CBM_SINK_FORCES case=%1 t=%2 push=%3 reserve=%4 roll=%5 pitch=%6", m_sCase, m_fTime, helm.GetPushShare(), reserve.GetLiftShare(), Math.Atan2(-pose[0][1], pose[1][1]) * Math.RAD2DEG, Math.Asin(Math.Clamp(pose[2][1], -1, 1)) * Math.RAD2DEG);
		int broken;
		float tension;
		float paidSlack;
		foreach (PM_BoatAnchorComponent anchor : m_aAnchors)
		{
			if (anchor.HasBrokenLine()) broken++;
			tension += anchor.GetTrialTension();
			paidSlack = Math.Max(paidSlack, anchor.GetTrialSlack());
			m_fGroundedKick = Math.Max(m_fGroundedKick, anchor.GetTrialGroundedKick());
		}
		if (m_bHoldingProbe && !m_bDestroyed) m_fHoldingTension = Math.Max(m_fHoldingTension, tension);
		PrintFormat("CBM_SINK_ANCHORS case=%1 t=%2 count=%3 broken=%4 grounded=%5 tension=%6 paid_slack=%7 grounded_kick=%8", m_sCase, m_fTime, m_aAnchors.Count(), broken, m_Flood.IsGrounded(), tension, paidSlack, m_fGroundedKick);
		if (m_Flood.IsSinkingTrialAsleep())
		{
			// Collision-only bodies can retain native velocity without moving; rest drift is measured from poses.
			if (!Replication.IsClient() && physics.GetSimulationState() == SimulationState.SIMULATION)
			{
				m_fRestSpeed = Math.Max(m_fRestSpeed, physics.GetVelocity().Length());
				m_fRestSpin = Math.Max(m_fRestSpin, physics.GetAngularVelocity().Length());
			}
			if (!Replication.IsClient() && m_bTestImpact)
			{
				if (!m_bTapSent && m_fRestSeconds >= 5) StrikeWreck(true);
				if (!m_bImpactSent && m_fRestSeconds >= 20) StrikeWreck();
			}
		}
		if (m_fTime < m_fDestroyAfter + m_fObserveSeconds && !(m_bJoinedAsleep && m_fRestSeconds >= 20)) return;
		m_bFinished = true;
		string result = "FAIL";
		bool passed = m_Flood.IsWreckSettled() && m_Flood.GetTotalFlooding() >= 0.999 && m_fRestSeconds >= 20 && m_fRestDrift <= 0.05 && m_fRestSpeed < 0.001 && m_fRestSpin < 0.001;
		if (Replication.IsClient() && m_fRestStep > 0.1) passed = false;
		if (m_bLowerAnchors && (m_aAnchors.Count() != 4 || broken != 4)) passed = false;
		if (!Replication.IsClient() && m_bTestImpact && (!m_bSawImpactWake || !m_Flood.SawSinkingTrialTap() || m_bTapWoke)) passed = false;
		if (!Replication.IsClient() && m_bTestGrounding && (!m_bSawGrounded || !m_bSawRefloat || m_fGroundedKick > 0.001 || m_fHoldingTension <= 0)) passed = false;
		if (passed) result = "PASS";
		PrintFormat("CBM_SINK case=%1 event=complete result=%2 settled=%3 speed=%4 rest_seconds=%5 max_sleep_speed=%6 impact_woke=%7 drift=%8", m_sCase, result, m_Flood.IsWreckSettled(), physics.GetVelocity().Length(), m_fRestSeconds, m_fRestSpeed, m_bSawImpactWake, m_fRestDrift);
		PrintFormat("CBM_SINK case=%1 event=grounding_result grounded=%2 refloated=%3 grounded_kick=%4 holding_tension=%5", m_sCase, m_bSawGrounded, m_bSawRefloat, m_fGroundedKick, m_fHoldingTension);
		PrintFormat("CBM_SINK_REST case=%1 peak_drift=%2 max_frame_step=%3 late_join=%4", m_sCase, m_fRestPeakDrift, m_fRestStep, m_bJoinedAsleep);
		if (m_bTestImpact && !Replication.IsClient()) PrintFormat("CBM_SINK_IMPACT case=%1 tap_contact=%2 tap_woke=%3 impact_woke=%4", m_sCase, m_Flood.SawSinkingTrialTap(), m_bTapWoke, m_bSawImpactWake);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(SpawnBoat);
			GetGame().GetCallqueue().Remove(RemoveImpactor);
			GetGame().GetCallqueue().Remove(ReportRemoval);
			if (m_Camera && GetGame().GetCameraManager().CurrentCamera() == m_Camera) GetGame().GetCameraManager().SetCamera(null);
		}
		if (m_Camera) SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
		RemoveImpactor();
		if (m_Seabed) SCR_EntityHelper.DeleteEntityAndChildren(m_Seabed);
		super.OnDelete(owner);
	}
}
