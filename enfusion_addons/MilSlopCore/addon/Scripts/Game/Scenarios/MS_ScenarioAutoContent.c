// AL owns arena semantics; this concrete assembly opts them into Core's
// automatic content capture without adding a component to individual props.
modded class MS_ArenaEntity
{
	protected ref MS_ArenaContentSource m_MS_ContentSource;
	protected bool m_bMS_HasUnmanagedProps;

	void MS_ArenaEntity(IEntitySource src, IEntity parent)
	{
		BaseWorld world = GetWorld();
		m_MS_ContentSource = MS_ArenaContentSource.CaptureEnabled(src, world);
		if (m_MS_ContentSource)
			PrintFormat("MS_ARENA_CAPTURE arena=%1 placements=%2", GetName(), m_MS_ContentSource.m_aEntries.Count(), level: LogLevel.DEBUG);
		else if (src && world && !world.IsEditMode())
		{
			MS_ArenaContentSource unmanaged = MS_ArenaContentSource.Capture(src, world);
			m_bMS_HasUnmanagedProps = !unmanaged.m_aEntries.IsEmpty();
		}
	}

	MS_ArenaAutoContentComponent MS_GetAutoContentSettings()
	{
		return MS_ArenaAutoContentComponent.Cast(FindComponent(MS_ArenaAutoContentComponent));
	}

	bool MS_HasUnmanagedProps()
	{
		MS_ArenaAutoContentComponent settings = MS_GetAutoContentSettings();
		if (settings && settings.IsEnabled())
			return false;
#ifdef WORKBENCH
		MS_ArenaContentSource editorCapture = MS_ArenaContentSource.CaptureInEditor(this);
		if (editorCapture)
			return !editorCapture.m_aEntries.IsEmpty();
#endif
		return m_bMS_HasUnmanagedProps || (m_MS_ContentSource && !m_MS_ContentSource.m_aEntries.IsEmpty());
	}

	bool MS_AppendAutoContent(MS_ArenaContentDefinition definition, out string reason)
	{
		return MS_ArenaContentSource.AppendCaptured(m_MS_ContentSource, this, definition, reason);
	}

	void MS_RemoveContentOriginals(bool localOnly)
	{
		if (m_MS_ContentSource)
			m_MS_ContentSource.RemoveOriginals(GetWorld(), localOnly);
	}

	bool MS_AreContentOriginalsRemoved()
	{
		return !m_MS_ContentSource || m_MS_ContentSource.CountRemainingOriginals(GetWorld()) == 0;
	}
}

// Selection controls construction, not retirement. Even a Solo-excluded or
// disabled arena can have authored copies in the loaded world. Their snapshot
// is not needed to remove them, and they must not survive another arena's play.
class MS_ScenarioContentOriginals
{
	static bool Retire(BaseWorld world, array<string> arenaIds, array<int> warmupIds, out string reason)
	{
		reason = "";
		arenaIds.Clear();
		warmupIds.Clear();
		array<IEntity> authored = {};
		MS_AuthoringSemanticRegistry.Collect(world, authored);
		bool baseWorldOnly = MS_WorldRootEntity.IsBaseWorldOnlyRequested();
		foreach (IEntity entity : authored)
		{
			MS_ArenaEntity arena = MS_ArenaEntity.Cast(entity);
			if (!arena)
				continue;
			MS_ArenaAutoContentComponent settings = arena.MS_GetAutoContentSettings();
			if (!baseWorldOnly && (!settings || !settings.IsEnabled()))
				continue;
			arena.MS_RemoveContentOriginals(false);
			if (!arena.MS_AreContentOriginalsRemoved())
			{
				reason = "arena_content_originals_remaining:" + arena.GetName();
				return false;
			}
			arenaIds.Insert(arena.GetZoneId());
		}
		array<MS_WarmUpAreaDefEntity> areas = {};
		MS_WarmUpAreaDefEntity.CollectRegisteredAreas(world, areas);
		foreach (MS_WarmUpAreaDefEntity area : areas)
		{
			MS_ArenaAutoContentComponent settings = area.GetAutoContentSettings();
			if (!baseWorldOnly && (!settings || !settings.IsEnabled()))
				continue;
			area.RemoveContentOriginals(false);
			if (!area.AreContentOriginalsRemoved())
			{
				reason = "warmup_content_originals_remaining:" + area.GetName();
				return false;
			}
			warmupIds.Insert(area.GetWarmupAreaId());
		}
		return true;
	}
}
