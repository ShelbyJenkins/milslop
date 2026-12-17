modded class MS_StartupContext
{
	override void ValidateContentPlacements(string owner, MS_ArenaContentDefinition content)
	{
		super.ValidateContentPlacements(owner, content);

		array<IEntity> exclusions = {};
		int otherEntities = -1;
		foreach (MS_ArenaPrefabPlacement placement : content.m_aPlacements)
		{
			Resource resource = Resource.Load(placement.m_rPrefab);
			if (!resource || !resource.IsValid())
				continue;
			IEntitySource source = resource.GetResource().ToEntitySource();
			if (!TP_TirePlacementValidator.IsTireBarrier(source))
				continue;

			if (otherEntities < 0)
			{
				foreach (string arenaId, MS_ArenaContentDefinition arena : m_Compiled.m_mArenaContent)
					ExcludeOtherTirePlacementContent(content, arena, exclusions);
				foreach (int areaId, MS_ArenaContentDefinition warmup : m_Compiled.m_mWarmupContent)
					ExcludeOtherTirePlacementContent(content, warmup, exclusions);
				otherEntities = exclusions.Count();
			}
			exclusions.Resize(otherEntities);
			ExcludeTirePlacementEntity(placement.m_SourceEntityId, exclusions);
			string problem = TP_TirePlacementValidator.FindProblem(m_World, source, placement.m_aTransform, exclusions);
			if (problem.IsEmpty())
				continue;

			string label = placement.m_sLabel;
			if (label.IsEmpty())
				label = placement.m_rPrefab.GetPath();
			Fail(string.Format("%1 tire placement %2 at %3. %4", owner, label, placement.m_aTransform[3], problem));
		}
	}

	protected void ExcludeOtherTirePlacementContent(MS_ArenaContentDefinition current,
		MS_ArenaContentDefinition other, array<IEntity> exclusions)
	{
		if (other == current)
			return;
		foreach (MS_ArenaPrefabPlacement placement : other.m_aPlacements)
			ExcludeTirePlacementEntity(placement.m_SourceEntityId, exclusions);
	}

	protected void ExcludeTirePlacementEntity(EntityID id, array<IEntity> exclusions)
	{
		IEntity entity = m_World.FindEntityByID(id);
		if (!entity)
			return;
		exclusions.Insert(entity);
		SCR_EntityHelper.GetHierarchyEntityList(entity, exclusions);
	}
}
