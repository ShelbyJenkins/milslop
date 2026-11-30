[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Removes an inherited entity at this position during play. Place with the Remove at Runtime plugin.", color: "255 110 40 255", visible: false, style: "box", dynamicBox: true)]
class MS_RemovalEntityClass : GenericEntityClass
{
#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	static override int _WB_GetAfterWorldUpdateSpecs(WorldEditorAPI api, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	//------------------------------------------------------------------------------------------------
	static override void _WB_AfterWorldUpdate(WorldEditorAPI api, IEntitySource src, float timeSlice)
	{
		MS_RemovalEntity removal = MS_RemovalEntity.Cast(api.SourceToEntity(src));
		if (removal)
			removal.HideTarget(api, src, timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	static override void _WB_OnCreate(WorldEditorAPI api, IEntitySource src)
	{
		MS_RemovalEntity removal = MS_RemovalEntity.Cast(api.SourceToEntity(src));
		if (removal)
			removal.Register();
	}

	//------------------------------------------------------------------------------------------------
	static override void _WB_OnDelete(WorldEditorAPI api, IEntitySource src)
	{
		MS_RemovalEntity removal = MS_RemovalEntity.Cast(api.SourceToEntity(src));
		if (removal)
			removal.ShowTarget(api, src);
	}

	//------------------------------------------------------------------------------------------------
	static override bool _WB_CanTranslate(WorldEditorAPI api, IEntitySource src)
	{
		return false;
	}
#endif
}

class MS_RemovalEntity : GenericEntity
{
	[Attribute("", UIWidgets.EditBox, "Target identity recorded by Remove at Runtime.", category: "Removal")]
	protected string m_sTarget;

	protected static const float SAME_PLACE_SQ = 0.05 * 0.05;
	protected static const float LOOK_WITHIN = 1;
	protected static const int LOOK_AGAIN_MS = 500;
	protected static const int WARN_AFTER_MS = 60000;
	protected static const int TERRAIN_WARN_AFTER_MS = 10000;
	protected static const float OBSERVER_RANGE_SQ = 128 * 128;

	protected ref array<IEntity> m_aCandidates = {};

	protected bool m_bTerrainTarget;
	protected bool m_bWarned;
	protected float m_fMissingSince = -1;

#ifdef WORKBENCH
	protected float m_fEditorRetry;
	protected static ref array<MS_RemovalEntity> s_aRemovals = {};
	// The source survives editor entity rebuilds. Preserve visibility changes made by hand.
	protected static ref array<IEntitySource> s_aPreviewedSources = {};
#endif

	//------------------------------------------------------------------------------------------------
	void MS_RemovalEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
#ifdef WORKBENCH
		Register();
#endif
	}

	//------------------------------------------------------------------------------------------------
	void ~MS_RemovalEntity()
	{
		if (GetGame() && GetGame().GetCallqueue())
			GetGame().GetCallqueue().Remove(Remove);
#ifdef WORKBENCH
		Unregister();
#endif
	}

	//------------------------------------------------------------------------------------------------
	override void EOnInit(IEntity owner)
	{
		m_bTerrainTarget = IsTerrainTarget();
		if (!GetGame() || !GetGame().InPlayMode() || !GetGame().GetCallqueue())
			return;

		if (m_sTarget.IsEmpty())
		{
			if (!Replication.IsClient())
				PrintFormat("MS_REMOVAL marker at %1 has no target", GetOrigin().ToString(false), level: LogLevel.WARNING);
			return;
		}

		// Inherited entities can finish loading after the marker.
		GetGame().GetCallqueue().CallLater(Remove, 0, false);
	}

	//------------------------------------------------------------------------------------------------
	protected void Remove()
	{
		IEntity target = FindTarget();
		if (!target)
		{
			WarnIfMissing(GetWorld().GetWorldTime());
			GetGame().GetCallqueue().CallLater(Remove, LOOK_AGAIN_MS, false);
			return;
		}

		RplComponent rpl = SCR_EntityHelper.GetEntityRplComponent(target);
		if (rpl && rpl.IsProxy())
			return;

		SCR_EntityHelper.DeleteBuilding(target);
		if (m_bWarned)
			PrintFormat("MS_REMOVAL recovered: removed %1 at %2", m_sTarget, GetOrigin().ToString(false));
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsTerrainTarget()
	{
		ResourceName target = m_sTarget;
		string path = target.GetPath();
		path.Replace("\\", "/");
		path.ToLower();
		return (path.StartsWith("prefabs/") || path.StartsWith("prefablibrary/") || path.StartsWith("assets/"))
			&& (path.Contains("/vegetation/") || path.Contains("/rocks/"));
	}

	//------------------------------------------------------------------------------------------------
	protected void WarnIfMissing(float now)
	{
		// A joining client can receive a world where the authority already removed the target.
		if (m_bWarned || Replication.IsClient())
			return;

		World world = GetWorld();
		vector origin = GetOrigin();
		int warnAfterMs = WARN_AFTER_MS;
		string context;
		if (m_bTerrainTarget)
		{
			ObserversSystem observers = ObserversSystem.Cast(world.FindSystem(ObserversSystem));
			if (!observers || !observers.HasObserverWithinRangeSq(origin[0], origin[2], OBSERVER_RANGE_SQ))
			{
				m_fMissingSince = -1;
				return;
			}
			warnAfterMs = TERRAIN_WARN_AFTER_MS;
			context = " with a nearby streaming observer";
		}

		if (m_fMissingSince < 0)
			m_fMissingSince = now;
		if (now - m_fMissingSince < warnAfterMs)
			return;

		m_bWarned = true;
		PrintFormat("MS_REMOVAL missing target %1 at %2 after %3 s%4, still looking", m_sTarget, origin.ToString(false), warnAfterMs / 1000, context, level: LogLevel.WARNING);
	}

	//------------------------------------------------------------------------------------------------
	IEntity FindTarget()
	{
		if (m_sTarget.IsEmpty())
			return null;

		// Matching inside the query callback misses some inherited bridges and rocks in Workbench.
		GetWorld().QueryEntitiesBySphere(GetOrigin(), LOOK_WITHIN, CollectCandidate, null, EQueryEntitiesFlags.ALL);
		IEntity found;
		foreach (IEntity candidate : m_aCandidates)
		{
			if (!candidate || candidate.IsDeleted())
				continue;
			IEntity root = candidate.GetRootParent();
			if (root && Matches(root))
			{
				found = root;
				break;
			}
		}
		m_aCandidates.Clear();
		return found;
	}

	//------------------------------------------------------------------------------------------------
	protected bool CollectCandidate(IEntity entity)
	{
		m_aCandidates.Insert(entity);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected bool Matches(notnull IEntity entity)
	{
		if (entity == this || entity.IsDeleted() || vector.DistanceSq(entity.GetOrigin(), GetOrigin()) > SAME_PLACE_SQ)
			return false;

		// Everon's streamed PrefabLibrary variants inherit the prefab selected in Workbench.
		EntityPrefabData prefab = entity.GetPrefabData();
		if (prefab && prefab.GetPrefab() && SCR_BaseContainerTools.IsKindOf(prefab.GetPrefab(), m_sTarget))
			return true;

		return IdentityOf(entity) == m_sTarget;
	}

	//------------------------------------------------------------------------------------------------
	static string IdentityOf(notnull IEntity entity)
	{
		EntityPrefabData prefab = entity.GetPrefabData();
		if (prefab && !prefab.GetPrefabName().IsEmpty())
			return prefab.GetPrefabName();

		VObject mesh = entity.GetVObject();
		if (mesh)
			return mesh.GetResourceName();

		return entity.ClassName();
	}

#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	void HideTarget(notnull WorldEditorAPI api, IEntitySource src, float timeSlice)
	{
		if (m_fEditorRetry < 0)
			return;
		m_fEditorRetry -= timeSlice;
		if (m_fEditorRetry > 0)
			return;

		m_fEditorRetry = -1;
		if (s_aPreviewedSources.Contains(src))
			return;
		IEntity target = FindTarget();
		if (!target)
		{
			m_fEditorRetry = LOOK_AGAIN_MS * 0.001;
			if (!m_bTerrainTarget && !m_sTarget.IsEmpty())
				WarnIfMissing(System.GetTickCount());
			return;
		}

		s_aPreviewedSources.Insert(src);
		IEntitySource targetSrc = api.EntityToSource(target);
		if (targetSrc)
			api.SetEntityVisible(targetSrc, false, true);
	}

	//------------------------------------------------------------------------------------------------
	void ShowTarget(notnull WorldEditorAPI api, IEntitySource src)
	{
		Unregister();
		s_aPreviewedSources.RemoveItem(src);
		IEntity target = FindTarget();
		if (!target)
			return;

		IEntitySource targetSrc = api.EntityToSource(target);
		if (targetSrc)
			api.SetEntityVisible(targetSrc, true, true);
	}

	//------------------------------------------------------------------------------------------------
	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		IEntity target = FindTarget();
		if (!target)
			return;

		target.GetWorldBounds(min, max);
		min = min - GetOrigin();
		max = max - GetOrigin();
	}

	//------------------------------------------------------------------------------------------------
	void Register()
	{
		m_fEditorRetry = 0;
		if (!s_aRemovals.Contains(this))
			s_aRemovals.Insert(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void Unregister()
	{
		s_aRemovals.RemoveItem(this);
	}

	//------------------------------------------------------------------------------------------------
	static MS_RemovalEntity Removing(notnull IEntity entity)
	{
		foreach (MS_RemovalEntity removal : s_aRemovals)
		{
			if (removal && removal.GetWorld() == entity.GetWorld() && removal.Matches(entity) && removal.FindTarget() == entity)
				return removal;
		}

		return null;
	}
#endif
}
