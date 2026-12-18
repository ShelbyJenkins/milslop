modded class TP_TireNavigationComponent
{
	override protected void StartTracking()
	{
		if (GetOwner().IsLoaded() && GetGame().GetWorldFile().EndsWith("Worlds/MS_Everon.ent"))
			return;
		super.StartTracking();
	}

	IEntity CreateRoadObstacle(SCR_AIWorld ai, array<vector> corners)
	{
		IEntity obstacle = CreateObstacle(GetOwner());
		if (!obstacle) return null;

		vector minimum, maximum;
		obstacle.GetPhysics().GetGeomWorldBounds(0, minimum, maximum);
		BaseRoad road;
		float distance;
		ai.GetRoadNetworkManager().GetClosestRoad((minimum + maximum) * 0.5, road, distance, true);
		if (!road || distance > (road.GetWidth() + vector.DistanceXZ(minimum, maximum)) * 0.5)
		{
			delete obstacle;
			return null;
		}

		corners.Insert(minimum);
		corners.Insert(maximum);
		QueueRefresh(ai, minimum, maximum);
		return obstacle;
	}

	static void RemoveRoadObstacle(IEntity obstacle, bool refresh)
	{
		Physics body = obstacle.GetPhysics();
		if (refresh && body)
		{
			vector minimum, maximum;
			body.GetGeomWorldBounds(0, minimum, maximum);
			QueueRefresh(GetGame().GetAIWorld(), minimum, maximum);
		}
		delete obstacle;
	}
}

modded class MS_ScenarioHostComponent
{
	protected ref array<IEntity> m_aRoadObstacles = {};

	override protected void BeforeOriginalsRetire(MS_ScenarioCompiledAuthoring compiled)
	{
		super.BeforeOriginalsRetire(compiled);
		if (!GetGame().GetWorldFile().EndsWith("Worlds/MS_Everon.ent")) return;
		SCR_AIWorld ai = SCR_AIWorld.Cast(GetGame().GetAIWorld());
		if (!ai || !ai.GetRoadNetworkManager() || !ai.GetNavmeshWorldComponent("BTRlike")) return;
		if (!CanRefreshRaceRoads(ai))
		{
			Print("MS_RACE_ROADS skipped startup rebuild with active vehicle AI or seated driver", LogLevel.WARNING);
			return;
		}

		// Keep only static navigation geometry while the server retires the authored physics bodies.
		BaseWorld world = GetOwner().GetWorld();
		array<vector> corners = {};
		foreach (string id, MS_ArenaContentDefinition arena : compiled.m_mArenaContent)
		{
			foreach (MS_ArenaPrefabPlacement placement : arena.m_aPlacements)
			{
				IEntity owner = world.FindEntityByID(placement.m_SourceEntityId);
				if (!owner) continue;
				TP_TireNavigationComponent prop = TP_TireNavigationComponent.Cast(owner.FindComponent(TP_TireNavigationComponent));
				if (!prop) continue;
				IEntity obstacle = prop.CreateRoadObstacle(ai, corners);
				if (obstacle) m_aRoadObstacles.Insert(obstacle);
			}
		}
		if (corners.IsEmpty()) return;
		SCR_AABB bounds = new SCR_AABB(corners);
		ai.RequestRoadNetworkRebuild(bounds.m_vMin, bounds.m_vMax);
		PrintFormat("MS_RACE_ROADS startup obstacles=%1", m_aRoadObstacles.Count());
		// Startup buffer only. Native road work has no completion event.
		GetGame().GetCallqueue().CallLater(RemoveRoadObstacles, 60000, false, true);
	}

	override protected bool IsWaitingForScenario()
	{
		return super.IsWaitingForScenario() || !m_aRoadObstacles.IsEmpty();
	}

	protected void RemoveRoadObstacles(bool refresh)
	{
		foreach (IEntity obstacle : m_aRoadObstacles)
			if (obstacle && !obstacle.IsDeleted()) TP_TireNavigationComponent.RemoveRoadObstacle(obstacle, refresh);
		m_aRoadObstacles.Clear();
	}

	override protected void StopHost()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(RemoveRoadObstacles);
		RemoveRoadObstacles(false);
		super.StopHost();
	}

	protected bool CanRefreshRaceRoads(SCR_AIWorld ai)
	{
		array<AIAgent> agents = {};
		ai.GetAIAgents(agents);
		foreach (AIAgent agent : agents)
		{
			if (agent.IsAIActivated() && AICarMovementComponent.Cast(agent.GetMovementComponent())) return false;

			// A paused driver can still own a route.
			Vehicle car = Vehicle.Cast(agent.GetControlledEntity());
			if (!car || !car.FindComponent(AICarMovementComponent)) continue;
			BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(car);
			if (seat && seat.GetOccupant()) return false;
		}
		return true;
	}
}
