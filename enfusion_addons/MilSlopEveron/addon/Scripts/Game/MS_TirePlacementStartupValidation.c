modded class MS_StartupContext
{
	override void ValidateContentPlacements(string owner, MS_ArenaContentDefinition content)
	{
		super.ValidateContentPlacements(owner, content);

		TP_TirePlacementValidator validator;
		foreach (MS_ArenaPrefabPlacement placement : content.m_aPlacements)
		{
			Resource resource = Resource.Load(placement.m_rPrefab);
			if (!resource || !resource.IsValid())
				continue;
			IEntitySource source = resource.GetResource().ToEntitySource();
			if (!TP_TirePlacementValidator.IsTireBarrier(source))
				continue;

			if (!validator)
			{
				validator = new TP_TirePlacementValidator();
				foreach (string arenaId, MS_ArenaContentDefinition arena : m_Compiled.m_mArenaContent)
					ExcludeOtherTirePlacementContent(content, arena, validator);
				foreach (int areaId, MS_ArenaContentDefinition warmup : m_Compiled.m_mWarmupContent)
					ExcludeOtherTirePlacementContent(content, warmup, validator);
			}
			string problem = validator.FindProblem(m_World, source, placement.m_aTransform, m_World.FindEntityByID(placement.m_SourceEntityId));
			if (problem.IsEmpty())
				continue;

			string label = placement.m_sLabel;
			if (label.IsEmpty())
				label = placement.m_rPrefab.GetPath();
			Fail(string.Format("%1 tire placement %2 at %3. %4", owner, label, placement.m_aTransform[3], problem));
		}
	}

	protected void ExcludeOtherTirePlacementContent(MS_ArenaContentDefinition current,
		MS_ArenaContentDefinition other, TP_TirePlacementValidator validator)
	{
		if (other == current)
			return;
		foreach (MS_ArenaPrefabPlacement placement : other.m_aPlacements)
			validator.ExcludeRoot(m_World.FindEntityByID(placement.m_SourceEntityId));
	}
}
