// Native, noncombat vehicle automation. Call on authority with a dedicated AI group.
// Consumers own the driver, group and waypoints, including shared route lifetimes.
class MP_VehicleAI
{
	static const float DEFAULT_CRUISE_SPEED_KMH = 100;
	static const float NATIVE_PATH_LEAD_SECONDS = 2;

	// Groups whose drivers stay seated when a vehicle move fails.
	protected static ref array<SCR_AIGroup> s_aSeatedGroups = {};

	static bool PrepareDriver(IEntity vehicle, IEntity driver, SCR_AIGroup group, out string reason, bool retryFailedMoves = true)
	{
		reason = "";
		if (Replication.IsClient() || !vehicle || !driver || !group || MP_VehicleCrew.IsPlayer(driver))
		{
			reason = "vehicle automation requires an authority-owned AI driver, vehicle and group";
			return false;
		}
		AIControlComponent control = AIControlComponent.Cast(driver.FindComponent(AIControlComponent));
		SCR_AIGroupUtilityComponent utility = SCR_AIGroupUtilityComponent.Cast(group.FindComponent(SCR_AIGroupUtilityComponent));
		SCR_AIVehicleUsageComponent usage = SCR_AIVehicleUsageComponent.Cast(vehicle.FindComponent(SCR_AIVehicleUsageComponent));
		if (!control || !control.GetControlAIAgent() || !utility || !usage)
		{
			reason = "vehicle automation requires AI control, group utility and vehicle usage";
			return false;
		}
		SCR_AIConfigComponent config = SCR_AIConfigComponent.Cast(control.GetControlAIAgent().FindComponent(SCR_AIConfigComponent));
		if (!config)
		{
			reason = "vehicle automation requires an AI config";
			return false;
		}
		group.SetDeleteWhenEmpty(false);
		AICarMovementComponent movement = AICarMovementComponent.Cast(vehicle.FindComponent(AICarMovementComponent));
		if (movement) movement.SetCruiseSpeed(DEFAULT_CRUISE_SPEED_KMH);
		// The character's incoming-vehicle side-step stalls a pack of drivers.
		config.m_mDangerReactions.Remove(EAIDangerEventType.Danger_Vehicle);
		control.GetControlAIAgent().SetPermanentLOD(0);
		utility.m_VehicleMgr.TryAddVehicle(usage);
		// Keep an unarmed vehicle's crew seated between forced-move waypoints.
		utility.SetCombatMode(EAIGroupCombatMode.HOLD_FIRE);
		s_aSeatedGroups.RemoveItem(null);
		if (!retryFailedMoves) s_aSeatedGroups.RemoveItem(group);
		else if (!s_aSeatedGroups.Contains(group)) s_aSeatedGroups.Insert(group);
		return true;
	}

	static bool KeepsCrewSeated(SCR_AIGroup group)
	{
		return group && s_aSeatedGroups.Contains(group);
	}

	static SCR_AIWaypoint CreateWaypoint(BaseWorld world, vector position, float completionRadius = 15)
	{
		if (Replication.IsClient() || !world) return null;
		Resource resource = Resource.Load("{750A8D1695BD6998}Prefabs/AI/Waypoints/AIWaypoint_Move.et");
		if (!resource || !resource.IsValid()) return null;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		spawn.Transform[3] = position;
		SCR_AIWaypoint waypoint = SCR_AIWaypoint.Cast(GetGame().SpawnEntityPrefab(resource, world, spawn));
		if (waypoint)
		{
			waypoint.SetCompletionRadius(completionRadius);
			waypoint.SetPriorityLevel(SCR_AIActionBase.PRIORITY_LEVEL_PLAYER);
		}
		return waypoint;
	}

	// Replacing a running Move order clears the car's native path while the next order starts.
	static bool RetargetWaypoint(SCR_AIGroup group, AIWaypoint waypoint, vector target)
	{
		if (Replication.IsClient() || !group || !waypoint || group.GetCurrentWaypoint() != waypoint) return false;
		if (waypoint.GetOrigin() != target) waypoint.SetOrigin(target);
		return true;
	}

	static void DeleteWaypoint(SCR_AIGroup group, inout AIWaypoint waypoint)
	{
		if (!waypoint || Replication.IsClient()) return;
		if (group) group.RemoveWaypoint(waypoint);
		SCR_EntityHelper.DeleteEntityAndChildren(waypoint);
		waypoint = null;
	}

	static void PauseDriver(IEntity driver, SCR_AIGroup group)
	{
		if (Replication.IsClient()) return;
		AIControlComponent control;
		if (driver && !MP_VehicleCrew.IsPlayer(driver)) control = AIControlComponent.Cast(driver.FindComponent(AIControlComponent));
		if (control) control.DeactivateAI();
		if (group) group.DeactivateAI();
	}

	// Append a route suffix before activating. Clear old orders before replacing a route.
	static void FollowWaypoints(IEntity driver, SCR_AIGroup group, array<AIWaypoint> waypoints, int firstWaypoint = 0)
	{
		if (Replication.IsClient() || !driver || !group || !waypoints || MP_VehicleCrew.IsPlayer(driver)) return;
		AIControlComponent control = AIControlComponent.Cast(driver.FindComponent(AIControlComponent));
		if (!control || !control.GetControlAIAgent()) return;
		for (int index = Math.Max(firstWaypoint, 0); index < waypoints.Count(); index++)
			group.AddWaypointToGroup(waypoints[index]);
		group.ActivateAI();
		control.ActivateAI();
	}

	// Detach orders without deleting shared waypoint entities. Pause before the driver leaves.
	static void ClearWaypoints(SCR_AIGroup group)
	{
		if (Replication.IsClient() || !group) return;
		group.DeactivateAI();
		array<AIWaypoint> remaining = {};
		group.GetWaypoints(remaining);
		foreach (AIWaypoint waypoint : remaining)
			group.RemoveWaypoint(waypoint);
	}

	// The driver gets out, and its group stops counting the vehicle as its own so that native moves
	// do not board it again.
	static void LeaveVehicle(IEntity vehicle, IEntity driver, SCR_AIGroup group)
	{
		CompartmentAccessComponent access;
		if (driver) access = CompartmentAccessComponent.Cast(driver.FindComponent(CompartmentAccessComponent));
		if (!access || !access.GetOutVehicle(EGetOutType.ANIMATED, -1, ECloseDoorAfterActions.INVALID, false))
			PrintFormat("MotorPool AI: %1 could not get out of %2", driver, vehicle, level: LogLevel.ERROR);
		SCR_AIVehicleUsageComponent usage;
		if (vehicle) usage = SCR_AIVehicleUsageComponent.Cast(vehicle.FindComponent(SCR_AIVehicleUsageComponent));
		if (usage && group && group.GetGroupUtilityComponent()) group.GetGroupUtilityComponent().m_VehicleMgr.RemoveVehicle(usage);
	}

	static void ResumeVehicle(IEntity vehicle)
	{
		if (Replication.IsClient() || !vehicle) return;
		CarControllerComponent car = CarControllerComponent.Cast(vehicle.FindComponent(CarControllerComponent));
		if (!car) return;
		car.SetPersistentHandBrake(false);
		car.ForceStartEngine();
	}
}

// The group can reuse a move waypoint by giving it a new destination.
modded class SCR_AIWaypoint
{
	IEntity m_MPSeatedVehicle;
	protected int m_iMPSeatedRetries;
	protected float m_fMPRetryProgress;
	protected static const int MP_SEATED_RETRIES = 2;

	void MP_UpdateSeatedRetries(float progress, bool newDestination = false)
	{
		if (!newDestination)
		{
			if (progress <= m_fMPRetryProgress) return;
			if (m_iMPSeatedRetries < MP_SEATED_RETRIES && progress < m_fMPRetryProgress + 2) return;
		}
		m_fMPRetryProgress = progress;
		m_iMPSeatedRetries = MP_SEATED_RETRIES;
	}

	bool MP_TakeSeatedRetry()
	{
		if (m_iMPSeatedRetries == 0) return false;
		m_iMPSeatedRetries--;
		return true;
	}
}

// Delay a seated retry by one second. Near the shore a navigating vehicle can take over the move itself.
modded class SCR_AIProcessFailedMovementResult
{
	protected float m_fMPRetryAt = -1;
	protected MP_VehicleNavigationDriver m_MPDirectDriver;
	// The tree runs a new node for each attempt, so the log limit is shared.
	protected static float s_fMPRetryLogAt;
	protected static int s_iMPRetries;

	override void OnEnter(AIAgent owner)
	{
		super.OnEnter(owner);
		m_fMPRetryAt = -1;
		m_MPDirectDriver = null;
	}

	override ENodeResult EOnTaskSimulate(AIAgent owner, float dt)
	{
		if (m_fMPRetryAt >= 0)
		{
			if (GetGame().GetWorld().GetWorldTime() < m_fMPRetryAt) return ENodeResult.RUNNING;
			return ENodeResult.FAIL;
		}
		// The base game reads the leader's position, and a group whose members all died has none.
		if (!m_Group || !m_Group.GetLeaderEntity() || !m_GroupUtilityComponent) return ENodeResult.FAIL;
		if (m_MPDirectDriver)
		{
			if (m_MPDirectDriver.IsDrivingDirect(m_Group)) return ENodeResult.RUNNING;
			return ENodeResult.FAIL;
		}
		int moveResult;
		if (m_bReturnRunning || !GetVariableIn(PORT_MOVE_RESULT, moveResult) || moveResult == EMoveError.WAITING_ON_NAVLINK)
			return super.EOnTaskSimulate(owner, dt);
		bool isWaypointRelated;
		GetVariableIn(PORT_IS_WAYPOINT_RELATED, isWaypointRelated);
		vector moveLocation;
		bool hasLocation = GetVariableIn(PORT_MOVE_LOCATION, moveLocation);
		bool routeFailed = moveResult == EMoveError.STUCK || moveResult == EMoveError.UNREACHABLE;
		SCR_AIWaypoint waypoint;
		if (isWaypointRelated) waypoint = SCR_AIWaypoint.Cast(m_Group.GetCurrentWaypoint());
		IEntity waypointVehicle;
		if (waypoint && waypoint.m_MPSeatedVehicle)
		{
			SCR_AIActivityBase activity = SCR_AIActivityBase.Cast(m_GroupUtilityComponent.GetCurrentAction());
			if (activity && activity.m_RelatedWaypoint == waypoint) waypointVehicle = waypoint.m_MPSeatedVehicle;
			// The previous move can fail after its waypoint was replaced or moved.
			if (routeFailed && (!waypointVehicle
				|| (hasLocation && vector.DistanceXZ(moveLocation, waypoint.GetOrigin()) > waypoint.GetCompletionRadius())))
				return ENodeResult.FAIL;
		}
		int failedHandlerId;
		SCR_AIGroupVehicle groupVehicle;
		if (GetVariableIn(PORT_HANDLER_ID, failedHandlerId) && failedHandlerId != AIGroupMovementComponent.DEFAULT_HANDLER_ID
			&& (failedHandlerId > 0 || !waypointVehicle))
			groupVehicle = m_GroupUtilityComponent.m_VehicleMgr.FindVehicleBySubgroupId(failedHandlerId);
		// An unreachable destination can fail before the planner assigns the vehicle a move handler.
		if (!groupVehicle && waypointVehicle) groupVehicle = m_GroupUtilityComponent.m_VehicleMgr.FindVehicle(waypointVehicle);
		IEntity vehicle;
		if (groupVehicle) vehicle = groupVehicle.GetEntity();
		if (!vehicle) return super.EOnTaskSimulate(owner, dt);
		MP_VehicleNavigationComponent navigation = MP_VehicleNavigationComponent.FindNavigation(vehicle);
		// Retry from the handoff before a failed preview can order this driver out.
		if (navigation && navigation.GetDriver().IsDrivingDirect(m_Group))
		{
			m_MPDirectDriver = navigation.GetDriver();
			return ENodeResult.RUNNING;
		}
		bool dismount;
		if (waypointVehicle == vehicle)
		{
			IEntity driver = groupVehicle.GetDriver();
			if (!routeFailed || driver != m_Group.GetLeaderEntity()
				|| !groupVehicle.CanMove() || !groupVehicle.DriverIsConscious() || MP_VehicleCrew.IsPlayer(driver))
				return super.EOnTaskSimulate(owner, dt);
			dismount = !waypoint.MP_TakeSeatedRetry();
		}
		else if (!MP_VehicleAI.KeepsCrewSeated(m_Group)) return super.EOnTaskSimulate(owner, dt);
		if (!dismount && (routeFailed || moveResult == EMoveError.UNKNOWN) && navigation && navigation.TakeOverFailedMove())
			return ENodeResult.FAIL;
		if (moveResult == EMoveError.UNKNOWN || moveResult == EMoveError.STOPPED || moveResult == EMoveError.ENTITY_CANT_MOVE)
			return super.EOnTaskSimulate(owner, dt);
		m_GroupUtilityComponent.OnMoveFailed(moveResult, vehicle, isWaypointRelated, moveLocation);
		if (moveResult == EMoveError.STUCK) TryTurnOnHazardLightsOnStuck(groupVehicle);
		if (dismount)
		{
			m_GroupUtilityComponent.AddAction(new SCR_AIGetOutActivity(m_GroupUtilityComponent, null, vehicle,
				priority: SCR_AIActionBase.PRIORITY_BEHAVIOR_GET_OUT_VEHICLE_HIGH_PRIORITY, priorityLevel: SCR_AIActionBase.PRIORITY_LEVEL_PLAYER));
			return ENodeResult.FAIL;
		}
		float now = GetGame().GetWorld().GetWorldTime();
		s_iMPRetries++;
		if (now >= s_fMPRetryLogAt)
		{
			PrintFormat("MOTORPOOL_AI event=move_retry vehicle=%1 result=%2 retries=%3 position=%4", vehicle,
				SCR_Enum.GetEnumName(EMoveError, moveResult), s_iMPRetries, vehicle.GetOrigin(), level: LogLevel.DEBUG);
			s_iMPRetries = 0;
			s_fMPRetryLogAt = now + 10000;
		}
		m_fMPRetryAt = now + 1000;
		return ENodeResult.RUNNING;
	}
}

// Scripted rebuilds, destruction's included, rebuild only the navmeshes; the road network keeps the state the world
// loaded with. In 1.9, a road network rebuild that lands between an AI car's route request and its first use of that
// route can crash the server.
modded class SCR_AIWorld
{
	override void RequestNavmeshRebuildAreas(notnull array<ref Tuple2<vector, vector>> areas, notnull array<bool> redoRoads)
	{
		array<bool> navmeshOnly = {};
		navmeshOnly.Resize(areas.Count());
		super.RequestNavmeshRebuildAreas(areas, navmeshOnly);
	}
}
