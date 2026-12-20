class TP_TireNavigationObstacleClass : GenericEntityClass {}
class TP_TireNavigationObstacle : GenericEntity {}

[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Refreshes native navigation when a barricade box, stack pole or cargo container is placed, settles, or is removed.")]
class TP_TireNavigationComponentClass : ScriptComponentClass {}

class TP_TireNavigationComponent : ScriptComponent
{
	protected static const int REFRESH_DELAY_MS = 250;
	protected static const int REFRESH_INTERVAL_MS = 50;
	protected static const int SETTLE_DELAY_MS = 500;
	protected static const float MAX_MERGED_SPAN = 48;
	protected static const float MERGE_GAP = 8;
	protected static const float BOUNDS_TOLERANCE = 0.2;

	protected static AIWorld s_AIWorld;
	protected static ref array<ref Tuple3<vector, vector, WorldTimestamp>> s_PendingAreas = {};

	protected AIWorld m_AIWorld;
	protected IEntity m_Obstacle;
	protected vector m_vLastMin;
	protected vector m_vLastMax;
	protected bool m_bHasFootprint;

	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner) && !Replication.IsClient())
			GetGame().GetCallqueue().CallLater(StartTracking);
	}

	protected void StartTracking()
	{
		IEntity owner = GetOwner();
		m_AIWorld = GetGame().GetAIWorld();
		if (!m_AIWorld || m_AIWorld.GetWorld() != owner.GetWorld() || !m_AIWorld.GetNavmeshWorldComponent("BTRlike"))
			return;

		m_Obstacle = CreateObstacle(owner);
		if (!m_Obstacle)
			return;

		SetEventMask(owner, EntityEvent.PHYSICSACTIVE);
		UpdateFootprint(m_Obstacle.GetPhysics());
	}

	protected IEntity CreateObstacle(IEntity owner)
	{
		VObject model = owner.GetVObject();
		if (!model)
			return null;

		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		owner.GetWorldTransform(spawn.Transform);
		spawn.Scale = owner.GetScale();
		IEntity obstacle = GetGame().SpawnEntity(TP_TireNavigationObstacle, owner.GetWorld(), spawn);
		if (!obstacle)
			return null;

		obstacle.SetObject(model, "");
		obstacle.ClearFlags(EntityFlags.VISIBLE);
		int navLayers = EPhysicsLayerDefs.Navmesh | EPhysicsLayerDefs.NavmeshVehicle;
		Physics body = Physics.CreateStatic(obstacle, navLayers);
		if (body)
		{
			// Ordinary props also use the navmesh layers and can collide with their own footprint.
			body.SetResponseIndex(SCR_EPhysicsResponseIndex.NO_COLLISION);
			return obstacle;
		}

		delete obstacle;
		return null;
	}

	override protected void EOnPhysicsActive(IEntity owner, bool activeState)
	{
		if (!m_AIWorld)
			return;

		ScriptCallQueue calls = GetGame().GetCallqueue();
		calls.Remove(RefreshSettledFootprint);
		if (!activeState)
			calls.CallLater(RefreshSettledFootprint, SETTLE_DELAY_MS);
	}

	protected void RefreshSettledFootprint()
	{
		IEntity owner = GetOwner();
		Physics body = owner.GetPhysics();
		if (!m_Obstacle || !body || body.IsActive())
			return;

		vector transform[4];
		owner.GetWorldTransform(transform);
		m_Obstacle.SetTransform(transform);
		m_Obstacle.Update();
		UpdateFootprint(m_Obstacle.GetPhysics());
	}

	protected void UpdateFootprint(Physics body)
	{
		if (!body)
			return;

		vector minimum, maximum;
		GetFootprint(body, minimum, maximum);

		if (m_bHasFootprint)
		{
			if (FootprintMatches(minimum, maximum))
				return;

			QueueRefresh(m_AIWorld, m_vLastMin, m_vLastMax);
		}

		m_vLastMin = minimum;
		m_vLastMax = maximum;
		m_bHasFootprint = true;
		QueueRefresh(m_AIWorld, minimum, maximum);
	}

	protected static void GetFootprint(Physics body, out vector minimum, out vector maximum)
	{
		body.GetGeomWorldBounds(0, minimum, maximum);
		for (int i = body.GetNumGeoms() - 1; i > 0; i--)
		{
			vector shapeMin, shapeMax;
			body.GetGeomWorldBounds(i, shapeMin, shapeMax);
			minimum = SCR_Math3D.Min(minimum, shapeMin);
			maximum = SCR_Math3D.Max(maximum, shapeMax);
		}
	}

	protected bool FootprintMatches(vector minimum, vector maximum)
	{
		return vector.Distance(minimum, m_vLastMin) < BOUNDS_TOLERANCE && vector.Distance(maximum, m_vLastMax) < BOUNDS_TOLERANCE;
	}

	override void OnDelete(IEntity owner)
	{
		if (!GetGame() || Replication.IsClient())
			return;

		GetGame().GetCallqueue().Remove(StartTracking);
		GetGame().GetCallqueue().Remove(RefreshSettledFootprint);
		vector minimum = m_vLastMin;
		vector maximum = m_vLastMax;
		if (m_Obstacle && !m_Obstacle.IsDeleted())
		{
			Physics body = m_Obstacle.GetPhysics();
			if (body && m_bHasFootprint)
			{
				vector currentMin, currentMax;
				GetFootprint(body, currentMin, currentMax);
				minimum = SCR_Math3D.Min(minimum, currentMin);
				maximum = SCR_Math3D.Max(maximum, currentMax);
			}
			delete m_Obstacle;
		}
		if (m_bHasFootprint)
			QueueRefresh(m_AIWorld, minimum, maximum);
	}

	protected static void QueueRefresh(AIWorld aiWorld, vector minimum, vector maximum)
	{
		if (!aiWorld || aiWorld != GetGame().GetAIWorld())
			return;

		if (s_AIWorld != aiWorld)
		{
			s_PendingAreas.Clear();
			s_AIWorld = aiWorld;
		}

		WorldTimestamp readyAt = aiWorld.GetWorld().GetTimestamp().PlusMilliseconds(REFRESH_DELAY_MS);
		foreach (Tuple3<vector, vector, WorldTimestamp> area : s_PendingAreas)
		{
			if (minimum[0] > area.param2[0] + MERGE_GAP || maximum[0] < area.param1[0] - MERGE_GAP
				|| minimum[2] > area.param2[2] + MERGE_GAP || maximum[2] < area.param1[2] - MERGE_GAP)
				continue;

			vector mergedMin = SCR_Math3D.Min(minimum, area.param1);
			vector mergedMax = SCR_Math3D.Max(maximum, area.param2);
			vector span = mergedMax - mergedMin;
			if (span[0] > MAX_MERGED_SPAN || span[2] > MAX_MERGED_SPAN)
				continue;

			area.param1 = mergedMin;
			area.param2 = mergedMax;
			// Deletion callbacks run before all their physics geometry is gone.
			area.param3 = readyAt;
			return;
		}

		if (s_PendingAreas.IsEmpty())
			GetGame().GetCallqueue().CallLater(FlushRefreshes, REFRESH_DELAY_MS, false, aiWorld);
		s_PendingAreas.Insert(new Tuple3<vector, vector, WorldTimestamp>(minimum, maximum, readyAt));
	}

	protected static void FlushRefreshes(AIWorld aiWorld)
	{
		if (aiWorld != s_AIWorld)
			return;
		if (!aiWorld || !GetGame() || aiWorld != GetGame().GetAIWorld())
		{
			s_PendingAreas.Clear();
			s_AIWorld = null;
			return;
		}

		WorldTimestamp now = aiWorld.GetWorld().GetTimestamp();
		for (int i = 0; i < s_PendingAreas.Count(); i++)
		{
			Tuple3<vector, vector, WorldTimestamp> area = s_PendingAreas[i];
			if (area.param3.Greater(now))
				continue;

			// The road graph rebuild can invalidate a native driver's in-flight route.
			aiWorld.RequestNavmeshRebuild(area.param1, area.param2);
			s_PendingAreas.RemoveOrdered(i);
			break;
		}

		// Submit one area at a time so placing or retiring an arena cannot flood the engine in one frame.
		if (!s_PendingAreas.IsEmpty())
			GetGame().GetCallqueue().CallLater(FlushRefreshes, REFRESH_INTERVAL_MS, false, aiWorld);
	}
}
