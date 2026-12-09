// Shared body/group setup; modes retain slot, respawn and participant policy.
class MS_BotActor
{
	static const ResourceName GROUP_PREFAB = "{4D8F21C7B3A95E10}Prefabs/AI/MS_Group_Base.et";
	static const ResourceName MOVE_WAYPOINT_PREFAB = "{750A8D1695BD6998}Prefabs/AI/Waypoints/AIWaypoint_Move.et";

	IEntity m_Actor;
	SCR_AIGroup m_Group;
	AIWaypoint m_Waypoint;

	bool ReplacePlayer(MS_MatchEntityRegistry entities, Resource group, Resource waypoint,
		IEntity body, FactionKey faction, vector convene, float radius)
	{
		if (!PrepareGroup(entities, group, waypoint, faction, body.GetOrigin(), convene, radius, "stand_in")) return false;
		if (!TakeControl(body, m_Group)) return false;
		m_Actor = body;
		if (m_Waypoint) m_Group.AddWaypointToGroup(m_Waypoint);
		return true;
	}

	bool Materialize(MS_MatchEntityRegistry entities, Resource groupResource, Resource waypointResource,
		Resource characterResource, FactionKey faction, VDEP_SpawnResult result,
		vector convene, float completionRadius, string label)
	{
		if (!PrepareGroup(entities, groupResource, waypointResource, faction, result.m_vPosition, convene, completionRadius, label)) return false;
		IEntity actor = SpawnOwned(entities, characterResource, result.m_vPosition, result.GetFacingYawPitchRoll(), label + "_bot");
		// A team loadout's character joins the team, whichever faction its prefab names.
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(actor);
		if (character && character.m_pFactionComponent && character.GetFactionKey() != faction)
			character.m_pFactionComponent.SetAffiliatedFactionByKey(faction);
		if (!TakeControl(actor, m_Group))
		{
			if (actor) SCR_EntityHelper.DeleteEntityAndChildren(actor);
			return false;
		}
		m_Group.RemoveWaypoint(m_Waypoint);
		m_Waypoint.SetOrigin(convene);
		m_Group.AddWaypointToGroup(m_Waypoint);
		m_Actor = actor;
		m_Group.ActivateAI();
		return true;
	}

	// Keeping the entity preserves its inventory, medical state and compartment.
	static bool TakeControl(IEntity actor, SCR_AIGroup group)
	{
		if (!actor || !group) return false;
		AIControlComponent control = AIControlComponent.Cast(actor.FindComponent(AIControlComponent));
		if (!control || !control.GetControlAIAgent()) return false;
		AIAgent agent = control.GetControlAIAgent();
		AIGroup previous = agent.GetParentGroup();
		if (previous && previous != group) previous.RemoveAgent(agent);
		if (!group.AddAIEntityToGroup(actor)) return false;
		agent.SetPermanentLOD(0);
		return true;
	}

	// Direct character creation bypasses SCR_AIGroup.SpawnGroupMember's tile
	// request. A remote spawn can otherwise keep an unloaded tile indefinitely.
	static void RequestNavigation(SCR_AIGroup group, vector position)
	{
		AIPathfindingComponent pathfinding = AIPathfindingComponent.Cast(group.FindComponent(AIPathfindingComponent));
		if (!pathfinding) return;
		NavmeshWorldComponent navmesh = pathfinding.GetNavmeshComponent();
		if (navmesh && !navmesh.IsTileLoaded(position))
			navmesh.LoadTileIn(position);
	}

	protected bool PrepareGroup(MS_MatchEntityRegistry entities, Resource groupResource, Resource waypointResource,
		FactionKey faction, vector position, vector convene, float completionRadius, string label)
	{
		if (!m_Group)
		{
			m_Group = SCR_AIGroup.Cast(SpawnOwned(entities, groupResource, position, vector.Zero, label + "_group"));
			if (!m_Group) return false;
			m_Group.SetDeleteWhenEmpty(false);
			if (!m_Group.InitFactionKey(faction))
			{
				SCR_EntityHelper.DeleteEntityAndChildren(m_Group);
				m_Group = null;
				return false;
			}
			RequestNavigation(m_Group, position);
		}
		if (waypointResource && !m_Waypoint)
		{
			m_Waypoint = AIWaypoint.Cast(SpawnOwned(entities, waypointResource, convene, vector.Zero, label + "_waypoint"));
			if (!m_Waypoint) return false;
			m_Waypoint.SetCompletionRadius(completionRadius);
		}
		return true;
	}

	protected IEntity SpawnOwned(MS_MatchEntityRegistry entities, Resource resource, vector position, vector angles, string label)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(angles, params.Transform);
		params.Transform[3] = position;
		IEntity entity = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
		if (entity && entities.Adopt(entity, label)) return entity;
		return null;
	}
}
