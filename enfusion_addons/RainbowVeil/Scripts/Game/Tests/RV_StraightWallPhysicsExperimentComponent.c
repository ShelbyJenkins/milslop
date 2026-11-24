// Asserts native outcomes of the production moving wall, not how the solver
// resolves contact. Zone penalties and environmental effects are disabled;
// production wall death remains enabled wherever the outer wall is present.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Observe native pushing by the production moving wall")]
class RV_StraightWallPhysicsExperimentComponentClass : SCR_BaseGameModeComponentClass {}

class RV_StraightWallPhysicsExperimentComponent : SCR_BaseGameModeComponent
{
	protected ref array<IEntity> m_aSubjects = {};
	protected RV_PlayZoneComponent m_Provider;
	protected RV_BoundaryCurtainComponent m_Curtain;
	protected float m_fDuration = 40;
	protected float m_fClock;
	protected bool m_bStarted;
	protected bool m_bFinished;
	protected float m_fWallThickness;
	protected float m_fOuterBounds;
	protected string m_sSeat;
	protected bool m_bSeatRequested;
	protected bool m_bSeatVerified;
	protected bool m_bCrossingPlaced;
	protected RV_VeilMotionComponent m_Motion;
	protected float m_fFirstMovementTime = -1;
	protected float m_fTriggerTime;
	protected bool m_bPushObserved;
	protected int m_iWreckRebuildExpected;
	protected bool m_bForcedWreckCrossing;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		GetOwner().SetFlags(EntityFlags.ACTIVE);
		GetGame().GetCallqueue().CallLater(StartExperiment, 1000, false);
	}

	protected void StartExperiment()
	{
		System.GetCLIParam("rvPhysicsSeat", m_sSeat);
		m_Provider = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		m_Motion = RV_VeilMotionComponent.Cast(GetOwner().FindComponent(RV_VeilMotionComponent));
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(GetOwner().FindComponent(RV_RuntimeComponent));
		if (!m_Provider || !m_Motion || !runtime || !runtime.GetRuntimeEntity())
		{
			Fail("runtime");
			return;
		}
		m_Curtain = RV_BoundaryCurtainComponent.Cast(runtime.GetRuntimeEntity().FindComponent(RV_BoundaryCurtainComponent));
		if (!m_Curtain || !m_Provider.SelectZoneById("normal"))
		{
			Fail("zone");
			return;
		}
		m_fWallThickness = RV_OuterCurtainSettings.ResolveThickness(m_Provider.GetZoneShape());
		m_fOuterBounds = RV_BoundaryRuntime.ResolveConfiguration(GetOwner(), m_Provider).GetOuterBounds();
		AddPrefab("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", "68 1.1 105");
		AddPrefab("{54C3CC22DEBD57BE}Prefabs/Vehicles/Wheeled/S105/S105_beige.et", "132 1.1 105");
		AddPrefab("{54C3CC22DEBD57BE}Prefabs/Vehicles/Wheeled/S105/S105_beige.et", "168 1.1 105");
		AddPrefab("{54C3CC22DEBD57BE}Prefabs/Vehicles/Wheeled/S105/S105_beige.et", "132 1.1 165");
		if (m_aSubjects.Count() != 4)
		{
			Fail("subject_spawn");
			return;
		}
		PlayerController controller = GetGame().GetPlayerController();
		if (controller)
			controller.SetControlledEntity(m_aSubjects[0]);
		m_bStarted = true;
		if (!m_sSeat.IsEmpty())
			GetGame().GetCallqueue().CallLater(SeatControlledCharacter, 500, false);
		GetGame().GetCallqueue().CallLater(TriggerMovement, 1000, false);
	}

	protected void TriggerMovement()
	{
		m_fTriggerTime = m_fClock;
		if (m_Motion.IsRunning() || !m_Motion.TriggerStraightWallMovement())
		{
			Fail("trigger_or_armed_state");
			return;
		}
		if (!m_Motion.TriggerStraightWallMovement())
			Fail("duplicate_trigger_rejected");
	}

	protected void ObserveWallMovement()
	{
		if (m_fFirstMovementTime < 0 && m_Motion.GetStraightWallTravelDistance() > 0)
			m_fFirstMovementTime = m_fClock;
		// Isolate the wreck lifecycle from the contact solver: cross the live
		// wall through native teleport and let the production outer-wall death
		// rule create the wreck normally.
		vector start, end;
		float bottom, top;
		if (!m_bForcedWreckCrossing && m_fClock >= 12 && m_Curtain.GetStraightOuterFrame(start, end, bottom, top))
		{
			m_bForcedWreckCrossing = true;
			IEntity wreckProbe = m_aSubjects[2];
			PrintFormat("RV_WALL_PHYSICS event=wreck_crossing_forced from=%1 wallZ=%2", wreckProbe.GetOrigin(), start[2]);
			PlaceProbeSubject(wreckProbe, 168, start[2] - 5);
		}
		// Rebuild as soon as the wreck exists to observe native pair lifetime
		// through generation replacement.
		if (System.IsCLIParam("rvPhysicsWreckLifecycle") && m_iWreckRebuildExpected == 0)
		{
			DamageManagerComponent wreckDamage = DamageManagerComponent.Cast(m_aSubjects[2].FindComponent(DamageManagerComponent));
			if (wreckDamage && wreckDamage.IsDestroyed())
			{
				m_iWreckRebuildExpected = m_Curtain.GetGenerationBuildCount() + 1;
				m_Curtain.RequestRebuild();
				PrintFormat("RV_WALL_PHYSICS event=wreck_rebuild requestedAt=%1", m_fClock);
			}
		}
		if (!m_bPushObserved && m_Motion.IsStraightWallTravelComplete())
		{
			m_bPushObserved = true;
			DamageManagerComponent carDamage = DamageManagerComponent.Cast(m_aSubjects[1].FindComponent(DamageManagerComponent));
			ChimeraCharacter freeCharacter = ChimeraCharacter.Cast(m_aSubjects[0]);
			bool carAlive = carDamage && !carDamage.IsDestroyed();
			bool characterAlive = freeCharacter && freeCharacter.GetCharacterController().GetLifeState() != ECharacterLifeState.DEAD;
			if (!carAlive || !characterAlive)
				Fail(string.Format("free_subject_not_pushed_safely carAlive=%1 characterAlive=%2 carPosition=%3 characterPosition=%4",
					carAlive, characterAlive, m_aSubjects[1].GetOrigin(), m_aSubjects[0].GetOrigin()));
		}
	}

	protected void SeatControlledCharacter()
	{
		IEntity character = m_aSubjects[0];
		IEntity vehicle = m_aSubjects[1];
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		ECompartmentType type = ECompartmentType.CARGO;
		if (m_sSeat == "driver")
			type = ECompartmentType.PILOT;
		BaseCompartmentSlot slot = access.FindFreeCompartment(vehicle, type);
		if (!slot || !access.GetInVehicle(vehicle, slot, true, -1, ECloseDoorAfterActions.CLOSE_DOOR, false))
		{
			Fail("occupancy_enter_" + m_sSeat);
			return;
		}
		m_bSeatRequested = true;
	}

	protected void ObserveOccupant()
	{
		if (!m_bSeatRequested)
			return;
		IEntity character = m_aSubjects[0];
		IEntity vehicle = m_aSubjects[1];
		ChimeraCharacter occupant = ChimeraCharacter.Cast(character);
		if (m_bSeatVerified && occupant.GetCharacterController().GetLifeState() == ECharacterLifeState.DEAD)
			return;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		PlayerController controller = GetGame().GetPlayerController();
		bool controlled = controller && controller.GetControlledEntity() == character;
		bool occupied = access && access.IsInCompartment() && CompartmentAccessComponent.GetVehicleIn(character) == vehicle;
		if (!controlled || (!occupied && (m_bSeatVerified || m_fClock > 3)))
		{
			Fail("occupancy_verification");
			return;
		}
		m_bSeatVerified = occupied;
	}

	protected void AddPrefab(ResourceName name, vector position)
	{
		EntitySpawnParams parameters = new EntitySpawnParams();
		parameters.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(parameters.Transform);
		parameters.Transform[3] = position;
		IEntity entity = GetGame().SpawnEntityPrefab(Resource.Load(name), GetOwner().GetWorld(), parameters);
		if (entity)
			m_aSubjects.Insert(entity);
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bStarted || m_bFinished)
			return;
		m_fClock += timeSlice;
		ObserveWallMovement();
		RunCrossingProbe();
		ObserveOccupant();
		if (m_bFinished || m_fClock < m_fDuration)
			return;
		array<vector> edge = {};
		m_Provider.GetZoneShape().GetStraightBoundarySegments(edge);
		vector inward;
		m_Provider.GetZoneShape().GetBoundaryInwardNormal(edge[0], inward);
		vector outer = (edge[0] + edge[1]) * 0.5 - inward * m_fOuterBounds;
		IEntity wreck = m_aSubjects[2];
		DamageManagerComponent wreckDamage;
		vector wreckMinimum, wreckMaximum;
		if (wreck)
		{
			wreckDamage = DamageManagerComponent.Cast(wreck.FindComponent(DamageManagerComponent));
			wreck.GetWorldBounds(wreckMinimum, wreckMaximum);
		}
		bool wreckBehind = wreck && wreckDamage && wreckDamage.IsDestroyed()
			&& wreckMaximum[2] < outer[2] - m_fWallThickness * 0.5;
		// Observe settled support above the floor, not a prescribed upright pose.
		Physics wreckPhysics;
		if (wreck)
			wreckPhysics = wreck.GetPhysics();
		bool wreckSupported = wreckPhysics && wreck.GetOrigin()[1] > 0 && wreck.GetOrigin()[1] < 11
			&& Math.AbsFloat(wreckPhysics.GetVelocity()[1]) < 0.1;
		PrintFormat("RV_WALL_PHYSICS event=wreck_pass behind=%1 supported=%2 minimum=%3 maximum=%4 wallZ=%5",
			wreckBehind, wreckSupported, wreckMinimum, wreckMaximum, outer[2]);
		if (!wreckBehind || !wreckSupported)
		{
			Fail("wreck_not_clear_of_wall_or_ground");
			return;
		}
		if (System.IsCLIParam("rvPhysicsWreckLifecycle")
			&& (m_iWreckRebuildExpected == 0 || m_Curtain.GetGenerationBuildCount() < m_iWreckRebuildExpected))
		{
			Fail("wreck_rebuild_not_observed");
			return;
		}
		if (m_fFirstMovementTime < m_fTriggerTime + 4.95 || !m_Motion.IsStraightWallTravelComplete())
		{
			Fail(string.Format("movement_delay_or_completion firstMove=%1 trigger=%2 distance=%3",
				m_fFirstMovementTime, m_fTriggerTime, m_Motion.GetStraightWallTravelDistance()));
			return;
		}
		ReportCrossingProbe();
		if (m_bFinished)
			return;
		m_bFinished = true;
		if (System.IsCLIParam("rvPhysicsWreckLifecycle"))
		{
			// Native wreck deletion can precede wall deletion. Exercise that
			// order as well as the earlier collider-generation replacement.
			SCR_EntityHelper.DeleteEntityAndChildren(wreck);
			GetGame().GetCallqueue().CallLater(ObserveDeletedWreckCleanup, 1500, false);
		}
		else
			PrintFormat("RV_WALL_PHYSICS event=complete wall=%1", outer);
	}

	protected void ObserveDeletedWreckCleanup()
	{
		// A remaining shared observation prunes resources whose wreck was
		// deleted, using the still-live runtime owner to identify the world.
		m_Curtain.ExcludeStraightWallWreck(m_aSubjects[3]);
		if (!m_Provider.SetRuntimeAvailable(false))
		{
			Fail("wreck_cleanup_availability");
			return;
		}
		vector start, end;
		float bottom, top;
		if (m_Curtain.GetStraightOuterFrame(start, end, bottom, top))
		{
			Fail("wreck_cleanup_collision_retained");
			return;
		}
		Print("RV_WALL_PHYSICS event=wreck_cleanup deletedWreck=1 clearedWall=1");
		Print("RV_WALL_PHYSICS event=complete lifecycle=1");
	}

	// Teleport completely across the stationary slab, placing the control car
	// above the world-spanning wall. This exercises the outer-wall death rule
	// independently of whether the native contact solver happens to prevent
	// tunnelling.
	protected void RunCrossingProbe()
	{
		if (m_bCrossingPlaced || !m_Motion.IsStraightWallTravelComplete())
			return;
		m_bCrossingPlaced = true;
		PlaceProbeSubject(m_aSubjects[3], 8, 125, 2000);
		PlaceProbeSubject(m_aSubjects[1], 132, 125);
		if (m_sSeat.IsEmpty() && !System.IsConsoleApp())
			PlaceProbeSubject(m_aSubjects[0], 68, 125);
	}

	protected void PlaceProbeSubject(IEntity subject, float x, float z, float y = 1.1)
	{
		vector transform[4];
		subject.GetWorldTransform(transform);
		transform[3] = Vector(x, y, z);
		BaseGameEntity.Cast(subject).Teleport(transform);
		if (subject.GetPhysics())
			subject.GetPhysics().SetVelocity(vector.Zero);
	}

	protected void ReportCrossingProbe()
	{
		DamageManagerComponent car = DamageManagerComponent.Cast(m_aSubjects[1].FindComponent(DamageManagerComponent));
		DamageManagerComponent control = DamageManagerComponent.Cast(m_aSubjects[3].FindComponent(DamageManagerComponent));
		ChimeraCharacter character = ChimeraCharacter.Cast(m_aSubjects[0]);
		bool dead = character.GetCharacterController().GetLifeState() == ECharacterLifeState.DEAD;
		// Leaving the outer wall is lethal at any height, so the control car that
		// is routed over the top to the same side must die as well.
		if (!car.IsDestroyed() || !control.IsDestroyed() || (!System.IsConsoleApp() && !dead))
			Fail(string.Format("crossing_outcome car=%1 player=%2 control=%3", car.IsDestroyed(), dead, control.IsDestroyed()));
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		PrintFormat("RV_WALL_PHYSICS event=failed reason=%1", reason, level: LogLevel.ERROR);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(StartExperiment);
			GetGame().GetCallqueue().Remove(SeatControlledCharacter);
			GetGame().GetCallqueue().Remove(TriggerMovement);
			GetGame().GetCallqueue().Remove(ObserveDeletedWreckCleanup);
		}
		// The world owns the subjects until teardown; do not delete living
		// characters while native damage callbacks may still be queued.
		super.OnDelete(owner);
	}
}
