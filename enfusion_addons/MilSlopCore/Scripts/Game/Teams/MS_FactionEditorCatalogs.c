modded class SCR_EntityCatalogManagerComponent
{
	protected ref set<ResourceName> m_MSSharedEditorPrefabs;

	override int GetFilteredEditorPrefabsOfAllFactions(
		EEntityCatalogType catalogType, EEditorMode editorMode,
		notnull out array<ResourceName> filteredPrefabsList,
		array<EEditableEntityLabel> includedLabels = null,
		array<EEditableEntityLabel> excludedLabels = null,
		bool needsAllIncludedLabels = true, bool getFactionLessPrefabs = false)
	{
		set<ResourceName> previousPrefabs = m_MSSharedEditorPrefabs;
		m_MSSharedEditorPrefabs = null;
		MS_FactionConfiguratorEntity teams = MS_FactionConfiguratorEntity.Cast(GetGame().GetFactionManager());
		if (teams && MS_FactionDefinition.Cast(teams.GetFactionByKey("FFA")) && teams.GetFactionByKey("US"))
			m_MSSharedEditorPrefabs = new set<ResourceName>();

		int count = super.GetFilteredEditorPrefabsOfAllFactions(
			catalogType, editorMode, filteredPrefabsList, includedLabels,
			excludedLabels, needsAllIncludedLabels, getFactionLessPrefabs);
		m_MSSharedEditorPrefabs = previousPrefabs;
		return count;
	}

	override int GetFilteredEditorPrefabs(
		EEntityCatalogType catalogType, EEditorMode editorMode, SCR_Faction faction,
		notnull out array<ResourceName> filteredPrefabsList,
		array<EEditableEntityLabel> includedLabels = null,
		array<EEditableEntityLabel> excludedLabels = null,
		bool needsAllIncludedLabels = true)
	{
		int count = super.GetFilteredEditorPrefabs(
			catalogType, editorMode, faction, filteredPrefabsList,
			includedLabels, excludedLabels, needsAllIncludedLabels);
		if (!m_MSSharedEditorPrefabs || !faction || count == 0)
			return count;
		FactionKey key = faction.GetFactionKey();
		if (key != "US" && key != "FFA")
			return count;

		// FFA inherits US catalogs. Keep the first occurrence so Game Master prefab IDs stay stable.
		int kept = 0;
		for (int index = 0; index < count; index++)
		{
			ResourceName prefab = filteredPrefabsList[index];
			if (m_MSSharedEditorPrefabs.Insert(prefab))
				filteredPrefabsList[kept++] = prefab;
		}

		filteredPrefabsList.Resize(kept);
		return kept;
	}
}
