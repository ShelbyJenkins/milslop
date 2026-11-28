// Opt-in native-world regression observer. No shipping resources enable it.
// Source probes walk all visible/component-bearing authored objects, without
// consulting the production capture's selected placements or deletion list.
class MS_IsolationSourceProbe
{
	IEntity m_Owner;
	ref array<EntityID> m_Ids = {};
	ref array<EntityID> m_ConfigurationIds = {};

	void Capture(IEntitySource parent)
	{
		for (int i; i < parent.GetNumChildren(); i++)
		{
			IEntitySource child = parent.GetChild(i);
			// These straight-arena controls must remain authored entities after
			// prop retirement. Identify them independently of the capture filter.
			typename type = child.GetClassName().ToType();
			if (type && (type.IsInherited(MS_SpawnAreaStraightEntity)
				|| type.IsInherited(RV_StraightWallPathEntity)))
			{
				m_ConfigurationIds.Insert(child.GetID());
				continue;
			}
			if (MS_ArenaContentSource.IsConfiguration(child))
				continue;
			bool content = child.GetAncestor() != null;
			for (int component; component < child.GetComponentCount(); component++)
				content = content || child.GetComponent(component).GetClassName() != "Hierarchy";
			if (content)
				m_Ids.Insert(child.GetID());
			Capture(child);
		}
	}

	int CountRemaining(BaseWorld world)
	{
		int count;
		foreach (EntityID id : m_Ids)
		{
			IEntity entity = world.FindEntityByID(id);
			if (entity && !entity.IsDeleted())
				count++;
		}
		return count;
	}

	int CountMissingConfiguration(BaseWorld world)
	{
		int count;
		foreach (EntityID id : m_ConfigurationIds)
		{
			IEntity entity = world.FindEntityByID(id);
			if (!entity || entity.IsDeleted())
				count++;
		}
		return count;
	}
}

class MS_IsolationBuildProbe
{
	int m_iGeneration;
	string m_sArena;
	string m_sScope;
	ref array<EntityID> m_Roots = {};
	ref MS_MatchEntityRegistry m_Registry;
	bool m_bReported;

	int CountRemaining(BaseWorld world)
	{
		int count;
		foreach (EntityID id : m_Roots)
		{
			IEntity entity = world.FindEntityByID(id);
			if (entity && !entity.IsDeleted())
				count++;
		}
		return count;
	}
}

class MS_ArenaIsolationValidation
{
	protected static BaseWorld s_World;
	protected static ref array<ref MS_IsolationSourceProbe> s_Sources = {};
	protected static ref array<ref MS_IsolationBuildProbe> s_Builds = {};

	static bool Requested()
	{
		return System.IsCLIParam("msValidateArenaIsolation");
	}

	static void Capture(IEntity owner, IEntitySource source)
	{
		if (!Requested() || !owner || owner.GetWorld().IsEditMode())
			return;
		if (s_World != owner.GetWorld())
		{
			s_World = owner.GetWorld();
			s_Sources.Clear();
			s_Builds.Clear();
		}
		// Components are not attached yet during the entity constructor. Read
		// only the opt-in setting from source while its child IDs are available.
		bool enabled;
		for (int component; component < source.GetComponentCount(); component++)
		{
			IEntityComponentSource settings = source.GetComponent(component);
			if (settings.GetClassName() == "MS_ArenaAutoContentComponent")
				settings.Get("m_bEnabled", enabled);
		}
		if (!enabled)
			return;
		MS_IsolationSourceProbe probe = new MS_IsolationSourceProbe();
		probe.m_Owner = owner;
		probe.Capture(source);
		s_Sources.Insert(probe);
	}

	static bool CheckOriginals(BaseWorld world, string phase, bool report = false)
	{
		if (world != s_World || s_Sources.IsEmpty())
			return Fail("missing_source_probes");
		bool passed = true;
		foreach (MS_IsolationSourceProbe source : s_Sources)
		{
			int remaining = source.CountRemaining(world);
			int missingConfiguration = source.CountMissingConfiguration(world);
			if (report || remaining > 0 || missingConfiguration > 0)
				PrintFormat("MS_ISOLATION event=originals phase=%1 area=%2 recorded=%3 remaining=%4 configuration=%5 missingConfiguration=%6",
					phase, source.m_Owner.GetName(), source.m_Ids.Count(), remaining, source.m_ConfigurationIds.Count(), missingConfiguration);
			passed = passed && remaining == 0 && missingConfiguration == 0;
		}
		if (!passed)
			return Fail("authored_props_survived_or_configuration_removed:" + phase);
		return true;
	}

	static MS_IsolationBuildProbe BeginBuild(MS_MatchContext context, bool warmup)
	{
		if (!Requested() || !context)
			return null;
		MS_IsolationBuildProbe probe = new MS_IsolationBuildProbe();
		probe.m_iGeneration = context.m_iGeneration;
		probe.m_sArena = context.m_sArenaId;
		probe.m_sScope = "arena";
		probe.m_Registry = context.m_Entities;
		if (warmup)
		{
			probe.m_sScope = "warmup";
			probe.m_Registry = context.m_WarmupEntities;
		}
		s_Builds.Insert(probe);
		return probe;
	}

	static bool CompleteBuild(MS_IsolationBuildProbe current, int expected)
	{
		BaseWorld world = GetGame().GetWorld();
		if (!CheckOriginals(world, current.m_sScope) || current.m_Roots.Count() != expected
			|| current.CountRemaining(world) != expected)
			return Fail("incomplete_build");
		int otherRoots, otherEntities;
		foreach (MS_IsolationBuildProbe build : s_Builds)
		{
			if (build == current)
				continue;
			otherRoots += build.CountRemaining(world);
			otherEntities += build.m_Registry.CountRemaining();
		}
		PrintFormat("MS_ISOLATION event=build generation=%1 arena=%2 scope=%3 roots=%4 otherRoots=%5 otherEntities=%6",
			current.m_iGeneration, current.m_sArena, current.m_sScope, expected, otherRoots, otherEntities);
		if (otherRoots != 0 || otherEntities != 0)
			return Fail("overlapping_content_scopes");
		return true;
	}

	static bool Fail(string reason)
	{
		PrintFormat("MS_ISOLATION event=failed reason=%1", reason, level: LogLevel.ERROR);
		return false;
	}
}

modded class MS_ArenaEntity
{
	void MS_ArenaEntity(IEntitySource src, IEntity parent)
	{
		MS_ArenaIsolationValidation.Capture(this, src);
	}

}

modded class MS_WarmUpAreaDefEntity
{
	void MS_WarmUpAreaDefEntity(IEntitySource src, IEntity parent)
	{
		MS_ArenaIsolationValidation.Capture(this, src);
	}
}

modded class MS_ArenaContentBuild
{
	protected ref MS_IsolationBuildProbe m_MS_IsolationProbe;

	void MS_ArenaContentBuild(MS_ArenaContentDefinition definition, MS_MatchContext context, bool warmup = false)
	{
		m_MS_IsolationProbe = MS_ArenaIsolationValidation.BeginBuild(context, warmup);
	}

	override protected void OnPlacementCreated(MS_ArenaPrefabPlacement placement, IEntity entity, bool logical)
	{
		super.OnPlacementCreated(placement, entity, logical);
		if (m_MS_IsolationProbe)
			m_MS_IsolationProbe.m_Roots.Insert(entity.GetID());
	}

	override MS_EOperationStatus Poll(out string failureReason)
	{
		MS_EOperationStatus status = super.Poll(failureReason);
		if (status != MS_EOperationStatus.SUCCEEDED || !m_MS_IsolationProbe || m_MS_IsolationProbe.m_bReported)
			return status;
		m_MS_IsolationProbe.m_bReported = true;
		if (!MS_ArenaIsolationValidation.CompleteBuild(m_MS_IsolationProbe, m_Definition.m_aPlacements.Count()))
		{
			failureReason = "arena_isolation_regression";
			return MS_EOperationStatus.FAILED;
		}
		return status;
	}
}

modded class MS_ScenarioHostComponent
{
	override protected bool BuildHostConfiguration(out string worldId, out MS_HostPolicy policy,
		out MS_Playlist playlist, out MS_ArenaCatalog arenas, out string rejectionReason)
	{
		if (!super.BuildHostConfiguration(worldId, policy, playlist, arenas, rejectionReason))
			return false;
		if (!MS_ArenaIsolationValidation.Requested())
			return true;
		if (MS_ArenaSnapshotPairingTestSuite.RunAll()
			&& MS_ArenaIsolationValidation.CheckOriginals(GetGame().GetWorld(), "configured", true))
			return true;
		rejectionReason = "arena_isolation_regression";
		return false;
	}
}

#ifdef WORKBENCH
modded class MS_ScenarioWorkbenchPreview
{
	protected bool m_MS_IsolationReported;

	override protected void Tick()
	{
		super.Tick();
		if (!MS_ArenaIsolationValidation.Requested() || m_MS_IsolationReported || !m_bReady || !m_Arena)
			return;
		m_MS_IsolationReported = true;
		bool passed = MS_ArenaSnapshotPairingTestSuite.RunAll()
			&& MS_ArenaIsolationValidation.CheckOriginals(m_Host.GetWorld(), "preview", true);
		PrintFormat("MS_ISOLATION event=preview arena=%1 passed=%2", m_Arena.GetZoneId(), passed);
	}
}
#endif
