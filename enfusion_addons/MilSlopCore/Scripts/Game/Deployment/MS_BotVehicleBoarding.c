class MS_BotBoardingOrder
{
	IEntity m_Actor;
	SCR_AIGroup m_Group;
	AIWaypoint m_Move;
	ref SCR_AIGetInActivity m_Activity;
	// Native activity parameters hold a weak reference to these role settings.
	ref SCR_AIBoardingParameters m_Allowance;
	float m_fRetryAt;
	bool m_bBoarded;
	bool m_bReachedConvene;

	void Stop()
	{
		if (!m_Activity) return;
		EAIActionState state = m_Activity.GetActionState();
		if (state != EAIActionState.COMPLETED && state != EAIActionState.FAILED && !m_Activity.GetRemoveAction())
		{
			CompartmentAccessComponent access;
			if (m_Actor) access = CompartmentAccessComponent.Cast(m_Actor.FindComponent(CompartmentAccessComponent));
			// Failing an unfinished native get-in behavior can eject its occupant.
			if (access && access.IsInCompartment()) m_Activity.Complete();
			else m_Activity.Fail();
		}
		m_Activity = null;
		if (m_Group) m_Group.ReleaseCompartments();
	}

	void ResumeApproach()
	{
		if (!m_Actor || !m_Group || !m_Move) return;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(m_Actor.FindComponent(CompartmentAccessComponent));
		if (access && access.IsInCompartment()) return;
		m_Group.RemoveWaypoint(m_Move);
		m_Group.AddWaypointToGroup(m_Move);
	}
}

// Shared objective for modes that use a Bot Convene marker. Native AI owns seats and entry.
class MS_BotVehicleBoarding
{
	// Defend holds overflow bots near the destination after the approach completes.
	static const ResourceName APPROACH_WAYPOINT = "{93291E72AC23930F}Prefabs/AI/Waypoints/AIWaypoint_Defend.et";
	protected MS_BotBoardVehicleMarkerEntity m_Marker;
	protected MS_BotConveneMarkerEntity m_Convene;
	protected ref array<IEntity> m_Vehicles = {};
	protected ref array<ref MS_BotBoardingOrder> m_Orders = {};

	bool Begin(MS_BotBoardVehicleMarkerEntity marker, MS_BotConveneMarkerEntity convene,
		MS_MatchEntityRegistry registry, out string failureReason)
	{
		m_Marker = marker;
		m_Convene = convene;
		if (!marker.Validate(failureReason)) return false;
		array<IEntity> entities = {};
		registry.GetEntities(entities);
		// Compare containers: a vehicle nested in another prefab, such as a ship's deck cargo, has no resource path.
		Resource resource = Resource.Load(marker.m_rVehiclePrefab);
		BaseContainer target;
		if (resource && resource.IsValid()) target = resource.GetResource().ToBaseContainer();
		foreach (IEntity entity : entities)
		{
			if (!target || !Vehicle.Cast(entity) || !entity.FindComponent(BaseCompartmentManagerComponent)
				|| !entity.FindComponent(SCR_AIVehicleUsageComponent)) continue;
			EntityPrefabData data = entity.GetPrefabData();
			if (!data) continue;
			BaseContainer source = data.GetPrefab();
			while (source)
			{
				if (source == target)
				{
					m_Vehicles.Insert(entity);
					break;
				}
				source = source.GetAncestor();
			}
		}
		if (m_Vehicles.IsEmpty())
		{
			failureReason = "bot_board_vehicle_target_missing:" + marker.GetName();
			return false;
		}
		AIWorld aiWorld = GetGame().GetAIWorld();
		if (aiWorld && marker.m_fNavmeshRebuildRadius > 0)
		{
			vector extent = Vector(marker.m_fNavmeshRebuildRadius, 10, marker.m_fNavmeshRebuildRadius);
			aiWorld.RequestNavmeshRebuild(marker.GetOrigin() - extent, marker.GetOrigin() + extent);
		}
		return true;
	}

	float GetArrivalRadius() { return m_Marker.m_fArrivalRadius; }
	vector GetPosition() { return m_Convene.GetConvenePosition(); }

	void Tick(IEntity actor, SCR_AIGroup group, AIWaypoint move, float now)
	{
		if (!Replication.IsServer()) return;
		ChimeraCharacter character = ChimeraCharacter.Cast(actor);
		if (!character || character.GetCharacterController().IsDead()
			|| GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(actor) != 0)
		{
			Cancel(actor);
			return;
		}
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(actor.FindComponent(SCR_CompartmentAccessComponent));
		if (!access || !group || !move) return;
		MS_BotBoardingOrder order;
		foreach (MS_BotBoardingOrder candidate : m_Orders)
		{
			if (candidate.m_Actor == actor) { order = candidate; break; }
		}
		if (!order)
		{
			order = new MS_BotBoardingOrder();
			order.m_Actor = actor;
			order.m_Group = group;
			order.m_Move = move;
			m_Orders.Insert(order);
		}
		if (access.IsInCompartment())
		{
			if (order.m_Activity && access.GetVehicleIn(actor) == order.m_Activity.m_Vehicle.m_Value)
			{
				order.m_bBoarded = true;
			}
			order.Stop();
			return;
		}
		if (order.m_Activity)
		{
			EAIActionState state = order.m_Activity.GetActionState();
			if (state == EAIActionState.COMPLETED || state == EAIActionState.FAILED || order.m_Activity.GetRemoveAction()
				|| !CanApproach(actor, order.m_Activity.m_Vehicle.m_Value))
			{
				order.Stop();
				order.ResumeApproach();
				order.m_fRetryAt = now + 3;
			}
			return;
		}
		if (access.IsGettingIn() || access.IsGettingOut()) return;
		if (order.m_bBoarded)
		{
			order.m_bBoarded = false;
			order.ResumeApproach();
		}
		if (character.GetCharacterController().IsSwimming() || character.GetCharacterController().IsFalling()) return;
		if (!order.m_bReachedConvene)
		{
			if (vector.DistanceXZ(actor.GetOrigin(), GetPosition()) > GetArrivalRadius()) return;
			order.m_bReachedConvene = true;
			if (m_Convene != m_Marker)
			{
				group.RemoveWaypoint(move);
				move.SetOrigin(m_Marker.GetOrigin());
				group.AddWaypointToGroup(move);
			}
		}
		if (now < order.m_fRetryAt
			|| vector.DistanceXZ(actor.GetOrigin(), m_Marker.GetOrigin()) > GetArrivalRadius()) return;
		IEntity vehicle = FindVehicle(actor);
		SCR_AIGroupUtilityComponent utility = group.GetGroupUtilityComponent();
		if (!vehicle || !utility || !access.CanGetInVehicle(vehicle)) return;
		SCR_AIBoardingParameters allowance = new SCR_AIBoardingParameters();
		allowance.m_bIsDriverAllowed = m_Marker.m_bAllowDriver;
		allowance.m_bIsGunnerAllowed = m_Marker.m_bAllowGunner;
		allowance.m_bIsCargoAllowed = m_Marker.m_bAllowCargo;
		order.m_Allowance = allowance;
		group.RemoveWaypoint(move);
		order.m_Activity = new SCR_AIGetInActivity(utility, null, vehicle, allowance);
		utility.AddAction(order.m_Activity);
	}

	void Cancel(IEntity actor, bool resumeApproach = false)
	{
		for (int index = m_Orders.Count() - 1; index >= 0; index--)
		{
			MS_BotBoardingOrder order = m_Orders[index];
			if (order.m_Actor != actor) continue;
			order.Stop();
			if (resumeApproach) order.ResumeApproach();
			else m_Orders.Remove(index);
		}
	}

	void Stop()
	{
		foreach (MS_BotBoardingOrder order : m_Orders) order.Stop();
		m_Orders.Clear();
	}

	protected bool CanApproach(IEntity actor, IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted() || vector.Distance(actor.GetOrigin(), vehicle.GetOrigin()) > m_Marker.m_fVehicleRange) return false;
		Physics physics = vehicle.GetPhysics();
		if (physics && physics.GetVelocity().Length() > m_Marker.m_fMaximumSpeed) return false;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(vehicle.FindComponent(SCR_DamageManagerComponent));
		return !damage || damage.GetState() != EDamageState.DESTROYED;
	}

	protected IEntity FindVehicle(IEntity actor)
	{
		IEntity nearest;
		float distance = m_Marker.m_fVehicleRange;
		foreach (IEntity vehicle : m_Vehicles)
		{
			if (!CanApproach(actor, vehicle)) continue;
			float candidateDistance = vector.Distance(actor.GetOrigin(), vehicle.GetOrigin());
			if (candidateDistance > distance) continue;
			BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(vehicle.FindComponent(BaseCompartmentManagerComponent));
			array<BaseCompartmentSlot> slots = {};
			manager.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
			{
				if (!slot || !m_Marker.AllowsSeat(slot.GetType()) || slot.IsOccupied()
					|| slot.IsReserved() || !slot.IsCompartmentAccessible()) continue;
				nearest = vehicle;
				distance = candidateDistance;
				break;
			}
		}
		return nearest;
	}
}
