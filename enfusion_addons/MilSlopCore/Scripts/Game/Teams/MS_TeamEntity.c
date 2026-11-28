// Reusable Mil Slop team authoring lives in entity prefabs. A world makes a
// team active by parenting one of those prefab instances beneath its Core-owned
// MS_FactionConfiguratorEntity.

[EntityEditorProps(category: "GameScripted/Mil Slop/Teams", description: "Reusable Mil Slop team. Parent this prefab directly beneath the world's Teams configurator.", color: "90 190 255 255", style: "box")]
class MS_TeamEntityClass : GenericEntityClass
{
	// These values define the reusable team prefab itself. Entity-class data is
	// shared by every prefab instance, so a world cannot create a local override
	// for team identity by editing the placed configurator hierarchy.
	[Attribute("", UIWidgets.ResourceNamePicker, "Base-game or custom SCR_Faction config linked by this reusable team prefab.", "conf class=SCR_Faction", category: "Mil Slop/Prefab Definition")]
	protected ResourceName m_rNativeFactionConfig;

	[Attribute("", UIWidgets.ResourceNamePicker, "Handheld radio issued to players in faction matches.", "et", category: "Mil Slop/Prefab Definition")]
	ResourceName m_rPlayerRadio;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional Mil Slop-specific team-selection signal effect. Edit this on the reusable team prefab.", "ptc", category: "Mil Slop/Prefab Definition")]
	protected ResourceName m_rSelectionSmokeEffect;

	// Reforger's native faction color remains the zero-authoring fallback. A
	// reusable team may override it when Mil Slop presentation needs a darker or
	// otherwise more legible identity color across every Salt Line consumer.
	[Attribute("0 0 0 0", UIWidgets.ColorPicker, "Optional Mil Slop display color. Transparent uses the linked native faction color.", category: "Mil Slop/Prefab Definition")]
	protected ref Color m_DisplayColorOverride;

	[Attribute("", UIWidgets.EditBox, "Optional plain-English name for the Mil Slop display color.", category: "Mil Slop/Prefab Definition")]
	protected string m_sDisplayColorName;

	ResourceName GetNativeFactionConfig() { return m_rNativeFactionConfig; }
	ResourceName GetSelectionSmokeEffect() { return m_rSelectionSmokeEffect; }
	Color GetDisplayColorOverride() { return m_DisplayColorOverride; }
	string GetDisplayColorName() { return m_sDisplayColorName; }

#ifdef WORKBENCH
	// Team definitions are logical authoring objects. Their transform has no
	// gameplay meaning, so do not allow world-space manipulation or edits.
	static override bool _WB_CanTranslate(
		WorldEditorAPI api,
		IEntitySource src)
	{
		return false;
	}

	static override bool _WB_CanRotate(
		WorldEditorAPI api,
		IEntitySource src)
	{
		return false;
	}

	static override bool _WB_CanScale(
		WorldEditorAPI api,
		IEntitySource src)
	{
		return false;
	}

	static override bool _WB_OnKeyChanged(
		WorldEditorAPI api,
		IEntitySource src,
		string key,
		BaseContainerList ownerContainers,
		IEntitySource parent)
	{
		MS_FactionConfiguratorEntity.TrySynchronizeParentWorkbench(
			api,
			parent
		);
		return true;
	}

	static override void _WB_OnCreate(WorldEditorAPI api, IEntitySource src)
	{
		MS_FactionConfiguratorEntity.TrySynchronizeParentWorkbench(
			api,
			src.GetParent()
		);
	}

	static override void _WB_OnParentChange(
		WorldEditorAPI api,
		IEntitySource src,
		IEntitySource prevParentSrc)
	{
		MS_FactionConfiguratorEntity.TrySynchronizeParentWorkbench(
			api,
			prevParentSrc
		);
		MS_FactionConfiguratorEntity.TrySynchronizeParentWorkbench(
			api,
			src.GetParent()
		);
	}

	static override void _WB_OnDelete(WorldEditorAPI api, IEntitySource src)
	{
		// The source is still present during the delete callback, so exclude it
		// while rebuilding the parent's generated native array.
		MS_FactionConfiguratorEntity.TrySynchronizeParentWorkbench(
			api,
			src.GetParent(),
			src
		);
	}
#endif
}

class MS_TeamEntity : GenericEntity
{
	// Salt Line's per-team limit range tops out at 128, so this neutral
	// policy never constrains a real server before a mode configures one.
	protected static const int NEUTRAL_PLAYER_LIMIT = 128;

	[Attribute("1", UIWidgets.CheckBox, "Whether this team participates in the active world roster.", category: "Mil Slop/Team")]
	protected bool m_bEnabled;

	[Attribute("", UIWidgets.EditBox, "Optional player-facing name override. Empty uses the linked native faction's name.", category: "Mil Slop/Team")]
	protected LocalizedString m_sDisplayName;

	void MS_TeamEntity(IEntitySource src, IEntity parent)
	{
		MS_FactionConfiguratorEntity configurator =
			MS_FactionConfiguratorEntity.Cast(parent);
		if (configurator)
			configurator.RegisterRuntimeTeam(this);
	}

	bool IsEnabled() { return m_bEnabled; }

	protected MS_TeamEntityClass GetTeamPrefabData()
	{
		return MS_TeamEntityClass.Cast(GetPrefabData());
	}

	ResourceName GetNativeFactionConfig()
	{
		MS_TeamEntityClass prefabData = GetTeamPrefabData();
		if (!prefabData)
			return ResourceName.Empty;

		return prefabData.GetNativeFactionConfig();
	}

	FactionKey GetConfiguredFactionKey()
	{
		FactionKey factionKey;
		TryReadFactionKey(GetNativeFactionConfig(), factionKey);
		return factionKey;
	}

	static bool TryReadFactionKey(
		ResourceName nativeFactionConfig,
		out FactionKey factionKey)
	{
		factionKey = "";
		if (nativeFactionConfig.IsEmpty())
			return false;

		Resource resource = BaseContainerTools.LoadContainer(
			nativeFactionConfig
		);
		if (!resource || !resource.IsValid())
			return false;

		BaseContainer container = resource.GetResource().ToBaseContainer();
		if (!container || !container.Get("FactionKey", factionKey))
			return false;

		return !factionKey.IsEmpty();
	}

	bool TryValidate(out string rejectionReason)
	{
		rejectionReason = "";
		MS_TeamEntityClass prefabData = GetTeamPrefabData();
		if (!prefabData)
		{
			rejectionReason = "team must be an instance of a reusable team prefab";
			return false;
		}
		ResourceName nativeFactionConfig = prefabData.GetNativeFactionConfig();
		if (nativeFactionConfig.IsEmpty())
		{
			rejectionReason = "native faction configuration is empty";
			return false;
		}

		FactionKey factionKey;
		if (!TryReadFactionKey(nativeFactionConfig, factionKey))
		{
			rejectionReason = "native faction configuration has no faction key";
			return false;
		}
		if (!prefabData.m_rPlayerRadio.IsEmpty() && !SCR_BaseContainerTools.FindComponentSource(Resource.Load(prefabData.m_rPlayerRadio), SCR_RadioComponent))
		{
			rejectionReason = "player radio must be a radio gadget: " + prefabData.m_rPlayerRadio;
			return false;
		}
		return true;
	}

	SL_TeamDefinition CreateSaltLineDefinition(notnull Faction nativeFaction)
	{
		SL_TeamDefinition team = new SL_TeamDefinition();
		team.teamKey = nativeFaction.GetFactionKey();
		team.name = team.teamKey;
		team.displayName = m_sDisplayName;
		if (team.displayName.IsEmpty())
			team.displayName = nativeFaction.GetFactionName();

		UIInfo factionUIInfo = nativeFaction.GetUIInfo();
		if (factionUIInfo)
		{
			team.tagline = factionUIInfo.GetDescription();
			team.logoFavicon = factionUIInfo.GetIconPath();
		}
		team.logoAltText = team.displayName;

		MS_TeamEntityClass prefabData = GetTeamPrefabData();
		Color displayColor;
		if (prefabData)
			displayColor = prefabData.GetDisplayColorOverride();
		if (!displayColor || displayColor.A() <= 0)
			displayColor = nativeFaction.GetFactionColor();
		if (displayColor)
			team.displayColor = displayColor.PackToInt();
		else
			team.displayColor = Color.GRAY;
		team.authoredDisplayColor = Color.FromInt(team.displayColor);

		if (prefabData)
		{
			MS_FactionDefinition milSlopFaction = MS_FactionDefinition.Cast(nativeFaction);
			if (milSlopFaction)
				milSlopFaction.m_rPlayerRadio = prefabData.m_rPlayerRadio;
			team.colorName = prefabData.GetDisplayColorName();
			team.selectionSmokeEffect = prefabData.GetSelectionSmokeEffect();
		}
		// Core teams carry identity and presentation only. Population is a
		// game-mode concern, so the roster hands Salt Line a neutral policy:
		// evenly balanced, no capacity cap, no bots. The owning mode replaces
		// it with its own configuration.
		team.ratio = 1;
		team.softLimit = NEUTRAL_PLAYER_LIMIT;
		team.hardLimit = NEUTRAL_PLAYER_LIMIT;
		team.replacementBotCount = 0;
		team.enabled = m_bEnabled;
		return team;
	}
}

// Native FactionManager storage requires actual SCR_Faction objects. These
// entries are generated from MS_TeamEntity children and inherit their selected
// native faction configurations; authors do not edit them directly.
[BaseContainerProps(configRoot: true)]
class MS_FactionDefinition : SCR_Faction
{
	ResourceName m_rPlayerRadio;

	override bool CanAIMarkTargets() { return false; }

	// Preserve neutral staging's friendliness when the competitive factions
	// are replaced. Other factions keep their authored native relationships.
	override void InitFactionRelationships()
	{
		if (GetFactionKey() == MS_FactionConfiguratorEntity.MILSLOP_FACTION_KEY
			&& GetGame() && GetGame().GetFactionManager())
		{
			m_aFriendlyFactionsIds = {};
			array<Faction> factions = {};
			GetGame().GetFactionManager().GetFactionsList(factions);
			foreach (Faction faction : factions)
			{
				if (faction && faction != this)
					m_aFriendlyFactionsIds.Insert(faction.GetFactionKey());
			}
		}
		super.InitFactionRelationships();
	}
}
