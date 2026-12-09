[EntityEditorProps(category: "GameScripted/Mil Slop/Teams", description: "Core-owned Teams hierarchy and native faction manager. Parent active MS_TeamEntity prefabs directly beneath it.", color: "90 190 255 255", style: "box")]
class MS_FactionConfiguratorEntityClass : SCR_FactionManagerClass
{
}

class MS_FactionConfiguratorEntity : SCR_FactionManager
{
	// The neutral Mil Slop faction is always registered in the native manager,
	// even when no MS_Team_MilSlop roster team is placed: warm-up staging
	// bodies affiliate with it so nothing reveals a team assignment. Placing
	// the team prefab beneath the configurator (teamless modes) additionally
	// makes it a Salt Line roster team.
	static const FactionKey MILSLOP_FACTION_KEY = "MILSLOP";
	static const ResourceName MILSLOP_FACTION_CONFIG =
		"{66474B75592EF840}Configs/Factions/MS_MilSlop.conf";

	[Attribute("1", UIWidgets.CheckBox, "Reject a world with no enabled child team prefabs.", category: "Mil Slop/Teams")]
	protected bool m_bRequireAtLeastOneTeam;

	// Runtime entity hierarchy traversal is not reliable for hierarchies authored
	// in a world layer. Direct MS_TeamEntity children register through the parent
	// supplied to their constructor instead.
	protected ref array<MS_TeamEntity> m_aRuntimeTeams = {};

	void RegisterRuntimeTeam(notnull MS_TeamEntity team)
	{
		if (!m_aRuntimeTeams.Contains(team))
			m_aRuntimeTeams.Insert(team);
	}

#ifdef WORKBENCH
	protected float m_fWorkbenchSynchronizationElapsed;
	protected string m_sLastWorkbenchSynchronizationError;
	protected static const float WORKBENCH_SYNCHRONIZATION_INTERVAL = 0.5;

	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		// One configurator exists per world. A throttled always-update makes
		// inherited team-prefab edits self-heal when a world is opened.
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		m_fWorkbenchSynchronizationElapsed += timeSlice;
		if (m_fWorkbenchSynchronizationElapsed
			< WORKBENCH_SYNCHRONIZATION_INTERVAL)
		{
			return;
		}
		m_fWorkbenchSynchronizationElapsed = 0;

		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api || api.UndoOrRedoIsRestoring())
			return;

		IEntitySource source = api.EntityToSource(this);
		string rejectionReason;
		if (!TrySynchronizeWorkbench(api, source, null, rejectionReason))
		{
			if (rejectionReason != m_sLastWorkbenchSynchronizationError)
			{
				Print(
					"Mil Slop Teams: Workbench synchronization rejected: "
					+ rejectionReason,
					LogLevel.ERROR
				);
				m_sLastWorkbenchSynchronizationError = rejectionReason;
			}
			return;
		}
		m_sLastWorkbenchSynchronizationError = "";
	}

	static void TrySynchronizeParentWorkbench(
		WorldEditorAPI api,
		IEntitySource parent,
		IEntitySource excludedTeam = null)
	{
		if (!parent
			|| !parent.GetClassName().ToType()
			|| !parent.GetClassName().ToType().IsInherited(
				MS_FactionConfiguratorEntity
			))
		{
			return;
		}

		string rejectionReason;
		if (!TrySynchronizeWorkbench(
			api,
			parent,
			excludedTeam,
			rejectionReason
		))
		{
			Print(
				"Mil Slop Teams: Workbench synchronization rejected: "
				+ rejectionReason,
				LogLevel.ERROR
			);
		}
	}

	protected static bool TrySynchronizeWorkbench(
		WorldEditorAPI api,
		IEntitySource configuratorSource,
		IEntitySource excludedTeam,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!api || !configuratorSource || api.UndoOrRedoIsRestoring())
		{
			rejectionReason = "Workbench API or configurator source is unavailable";
			return false;
		}

		array<ResourceName> nativeFactionConfigs = {};
		array<FactionKey> factionKeys = {};
		if (!TryCollectWorkbenchTeams(
			configuratorSource,
			excludedTeam,
			nativeFactionConfigs,
			factionKeys,
			rejectionReason
		))
		{
			return false;
		}

		// The Mil Slop faction leads the generated array unless a placed roster
		// team (a teamless mode's sole team) already supplies it.
		if (!factionKeys.Contains(MILSLOP_FACTION_KEY))
		{
			factionKeys.InsertAt(MILSLOP_FACTION_KEY, 0);
			nativeFactionConfigs.InsertAt(MILSLOP_FACTION_CONFIG, 0);
		}

		if (WorkbenchFactionsMatch(
			configuratorSource,
			nativeFactionConfigs,
			factionKeys
		))
		{
			return true;
		}

		bool manageEditAction = !api.IsDoingEditAction();
		if (manageEditAction
			&& !api.BeginEntityAction("Synchronize Mil Slop teams"))
		{
			rejectionReason = "could not begin a World Editor entity action";
			return false;
		}

		BaseContainerList factions = configuratorSource.GetObjectArray("Factions");
		int factionCount;
		if (factions)
			factionCount = factions.Count();
		for (int index = factionCount - 1; index >= 0; index--)
		{
			if (!IsGeneratedFaction(configuratorSource.GetObjectArray("Factions").Get(index)))
				continue;

			if (!api.RemoveObjectArrayVariableMember(
				configuratorSource,
				null,
				"Factions",
				index
			))
			{
				rejectionReason = string.Format(
					"could not remove generated native faction at index %1",
					index
				);
				if (manageEditAction)
					api.EndEntityAction();
				return false;
			}
		}

		// The generated factions go after any that other add-ons put in the array.
		factions = configuratorSource.GetObjectArray("Factions");
		int first;
		if (factions)
			first = factions.Count();
		for (int index = first; index < first + factionKeys.Count(); index++)
		{
			if (!api.CreateObjectArrayVariableMember(
				configuratorSource,
				null,
				"Factions",
				"MS_FactionDefinition",
				index
			))
			{
				rejectionReason = string.Format(
					"could not create generated native faction at index %1",
					index
				);
				if (manageEditAction)
					api.EndEntityAction();
				return false;
			}

			factions = configuratorSource.GetObjectArray("Factions");
			BaseContainer factionSource = factions.Get(index);
			if (!factionSource)
			{
				rejectionReason = string.Format(
					"generated native faction source is unavailable at index %1",
					index
				);
				if (manageEditAction)
					api.EndEntityAction();
				return false;
			}

			// WorldEditorAPI has no SetAncestor equivalent. Creation of the
			// array member above makes this change part of the same saved edit.
			factionSource.SetAncestor(nativeFactionConfigs[index - first]);
		}

		if (manageEditAction)
			api.EndEntityAction();
		return true;
	}

	protected static bool TryCollectWorkbenchTeams(
		IEntitySource configuratorSource,
		IEntitySource excludedTeam,
		notnull array<ResourceName> nativeFactionConfigs,
		notnull array<FactionKey> factionKeys,
		out string rejectionReason)
	{
		rejectionReason = "";
		for (int childIndex = 0; childIndex < configuratorSource.GetNumChildren(); childIndex++)
		{
			IEntitySource child = configuratorSource.GetChild(childIndex);
			if (!child
				|| child == excludedTeam
				|| !child.GetClassName().ToType()
				|| !child.GetClassName().ToType().IsInherited(MS_TeamEntity))
			{
				continue;
			}

			bool enabled;
			child.Get("m_bEnabled", enabled);
			if (!enabled)
				continue;

			ResourceName nativeFactionConfig;
			child.Get("m_rNativeFactionConfig", nativeFactionConfig);
			if (nativeFactionConfig.IsEmpty())
			{
				rejectionReason = string.Format(
					"child %1 has no native faction configuration",
					child.GetName()
				);
				return false;
			}

			FactionKey factionKey;
			if (!MS_TeamEntity.TryReadFactionKey(
				nativeFactionConfig,
				factionKey
			))
			{
				rejectionReason = string.Format(
					"child %1 native faction config has no faction key",
					child.GetName()
				);
				return false;
			}
			if (factionKeys.Contains(factionKey))
			{
				rejectionReason = "duplicate faction key " + factionKey;
				return false;
			}

			factionKeys.Insert(factionKey);
			nativeFactionConfigs.Insert(nativeFactionConfig);
		}
		return true;
	}

	// Add-ons may add factions to the base faction manager this configurator
	// inherits, as Bacon Zombies does; the synchronization keeps those.
	protected static bool IsGeneratedFaction(BaseContainer faction)
	{
		return faction && faction.GetClassName() == "MS_FactionDefinition";
	}

	protected static bool WorkbenchFactionsMatch(
		IEntitySource configuratorSource,
		notnull array<ResourceName> nativeFactionConfigs,
		notnull array<FactionKey> factionKeys)
	{
		BaseContainerList factions = configuratorSource.GetObjectArray("Factions");
		int generated;
		for (int index = 0; factions && index < factions.Count(); index++)
		{
			BaseContainer factionSource = factions.Get(index);
			if (!IsGeneratedFaction(factionSource))
				continue;

			if (generated == factionKeys.Count())
				return false;

			FactionKey existingKey;
			factionSource.Get("FactionKey", existingKey);
			BaseContainer ancestor = factionSource.GetAncestor();
			if (existingKey != factionKeys[generated]
				|| !ancestor
				|| ancestor.GetResourceName() != nativeFactionConfigs[generated])
			{
				return false;
			}
			generated++;
		}
		return generated == factionKeys.Count();
	}
#endif

	static MS_FactionConfiguratorEntity GetInstance()
	{
		if (!GetGame())
			return null;
		return MS_FactionConfiguratorEntity.Cast(
			GetGame().GetFactionManager()
		);
	}

	bool TryBuildConfiguration(
		out array<MS_TeamEntity> teams,
		out string rejectionReason)
	{
		teams = {};
		rejectionReason = "";
		foreach (MS_TeamEntity team : m_aRuntimeTeams)
		{
			if (team && team.IsEnabled())
			{
				string teamReason;
				if (!team.TryValidate(teamReason))
				{
					rejectionReason = string.Format(
						"team %1 is invalid: %2",
						team.GetName(),
						teamReason
					);
					return false;
				}

				FactionKey factionKey = team.GetConfiguredFactionKey();
				Faction nativeFaction = GetFactionByKey(factionKey);
				if (!nativeFaction)
				{
					rejectionReason = "native faction manager does not resolve "
						+ factionKey;
					return false;
				}

				foreach (MS_TeamEntity prior : teams)
				{
					if (prior.GetConfiguredFactionKey() == factionKey)
					{
						rejectionReason = "duplicate faction key "
							+ factionKey;
						return false;
					}
				}
				teams.Insert(team);
			}
		}

		if (m_bRequireAtLeastOneTeam && teams.IsEmpty())
		{
			rejectionReason = "faction configurator has no enabled child teams";
			return false;
		}

		// Warm-up staging depends on the neutral Mil Slop faction resolving. A
		// world whose serialized manager predates it must be reopened in
		// Workbench so the synchronization regenerates the native array.
		if (!GetFactionByKey(MILSLOP_FACTION_KEY))
		{
			rejectionReason = "native faction manager does not resolve the "
				+ "Mil Slop faction " + MILSLOP_FACTION_KEY;
			return false;
		}
		return true;
	}
}
