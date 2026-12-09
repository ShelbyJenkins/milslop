// Generic data types shared by Salt Line's configuration and roster APIs.
// Team keys are intentionally opaque to this addon. An empty key means that
// no team is assigned; faction-backed consumers use their native FactionKey.

enum SL_SelectionMode
{
	SL_MODE_AUTO_ASSIGN = 0,
	SL_MODE_GEOGRAPHIC = 1,
	SL_MODE_HYBRID = 2
}

enum SL_ConfigCaller
{
	SL_CONFIG_CALLER_STARTUP = 0,
	SL_CONFIG_CALLER_ADMIN = 1
}

class SL_TeamKey
{
	static const string UNASSIGNED = "";

	static bool IsAssigned(string teamKey)
	{
		return !teamKey.IsEmpty();
	}
}

enum SL_TeamLogoKind
{
	SL_TEAM_LOGO_NONE = 0,
	SL_TEAM_LOGO_FAVICON = 1,
	SL_TEAM_LOGO_IMAGE = 2
}

enum SL_TeamAvailabilityReason
{
	SL_TEAM_AVAILABLE = 0,
	SL_TEAM_UNAVAILABLE_DISABLED = 1,
	SL_TEAM_UNAVAILABLE_FULL = 2,
	SL_TEAM_UNAVAILABLE_SELECTION_CLOSED = 3
}

enum SL_TeamAssignmentDecision
{
	SL_TEAM_ASSIGNMENT_ACCEPTED_EXACT = 0,
	SL_TEAM_ASSIGNMENT_ACCEPTED_AUTO = 1,
	SL_TEAM_ASSIGNMENT_REJECTED_FULL = 2,
	SL_TEAM_ASSIGNMENT_REJECTED_SELECTION_CLOSED = 3,
	SL_TEAM_ASSIGNMENT_REJECTED_INELIGIBLE = 4,
	SL_TEAM_ASSIGNMENT_REJECTED_ALREADY_ASSIGNED = 5,
	SL_TEAM_ASSIGNMENT_REJECTED_RATE_LIMIT = 6,
	SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION = 7,
	SL_TEAM_ASSIGNMENT_REJECTED_INVALID_REQUEST = 8
}

enum SL_TeamDefinitionPreset
{
	SL_TEAM_PRESET_CUSTOM = 0,
	SL_TEAM_PRESET_US_USSR_FIA = 1
}

// Authored data rule: the game runtime applies prefab values BEFORE the
// script constructor runs, so a constructor that assigns an [Attribute]
// field erases the authored value on every dedicated/game launch. Workbench
// runs the constructor first, silently hiding the loss. Keep constructors on
// authored classes limited to non-attribute runtime fields, and keep the
// JSON document contract on SL_TeamDefinitionJson below.
[BaseContainerProps()]
class SL_TeamDefinition
{
	[Attribute("", UIWidgets.EditBox, "Stable logical team key. Faction-backed consumers use the native faction key.")]
	string teamKey;
	// Optional team/faction label for logs and diagnostics only.
	[Attribute("", UIWidgets.EditBox, "Human-readable team or faction name used in logs and roster diagnostics.")]
	string name;

	[Attribute("", UIWidgets.EditBox, "Localized player-facing team name. Empty values use a deterministic Team <key> fallback.")]
	LocalizedString displayName;

	[Attribute("", UIWidgets.EditBox, "Localized one-sentence player-facing team description.")]
	LocalizedString tagline;

	// Runtime JSON uses the packed ARGB integer. Prefab authors use the color
	// picker below; an alpha of zero leaves this packed value in control so a
	// startup JSON document round-trips without an editor-only Color object.
	[Attribute("-8355712", UIWidgets.EditBox, "Packed ARGB display color used by JSON and the replicated UI read model.")]
	int displayColor;

	[Attribute("0 0 0 0", UIWidgets.ColorPicker, "Prefab color picker. A non-zero alpha overrides the packed ARGB value when the runtime copy is built.")]
	ref Color authoredDisplayColor;

	[Attribute("", UIWidgets.EditBox, "Plain-English color name used by accessibility text and diagnostics.")]
	string colorName;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional world-space smoke effect used by team-selection signal markers. The effect's particle lifecycle color should match this team's display color.", "ptc")]
	ResourceName selectionSmokeEffect;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional compact square logo texture. Author a PNG/TIFF source and reference its imported .edds resource; this is the Enfusion equivalent of a favicon.", "edds")]
	ResourceName logoFavicon;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional full team logo texture. Takes precedence over the favicon in the included selector.", "edds")]
	ResourceName logoImage;

	[Attribute("", UIWidgets.EditBox, "Localized accessible description of the configured logo.")]
	LocalizedString logoAltText;

	[Attribute("1", UIWidgets.EditBox, "Positive team-balancing ratio weight.", "0.01 1000 0.01")]
	float ratio;

	[Attribute("10", UIWidgets.EditBox, "Replacement-bot backfill ceiling. Only the hard limit caps human assignment.", "0 128 1")]
	int softLimit;

	[Attribute("10", UIWidgets.EditBox, "Absolute human-player limit.", "0 128 1")]
	int hardLimit;

	[Attribute("0", UIWidgets.EditBox, "Stable bot slots that backfill vacant human soft-limit seats.", "0 128 1")]
	int replacementBotCount;

	string botKeyNamespace;
	int declarationIndex;
	int explicitTargetOverride;

	[Attribute("1", UIWidgets.CheckBox, "Whether this team participates in assignment and population.")]
	bool enabled;

	void SL_TeamDefinition()
	{
		// Only non-attribute runtime fields may be initialized here; see the
		// authored data rule above the class.
		botKeyNamespace = "saltline";
		declarationIndex = -1;
		explicitTargetOverride = -1;
	}

	void SetDisplayMetadata(
		LocalizedString teamDisplayName,
		LocalizedString teamTagline,
		int packedDisplayColor,
		string plainEnglishColorName)
	{
		displayName = teamDisplayName;
		tagline = teamTagline;
		displayColor = packedDisplayColor;
		authoredDisplayColor = Color.FromInt(packedDisplayColor);
		colorName = plainEnglishColorName;
	}

	void SetLogoMetadata(
		ResourceName favicon,
		ResourceName image,
		LocalizedString altText)
	{
		logoFavicon = favicon;
		logoImage = image;
		logoAltText = altText;
	}

	int GetResolvedDisplayColor()
	{
		if (authoredDisplayColor && authoredDisplayColor.A() > 0)
			return authoredDisplayColor.PackToInt();

		return displayColor;
	}

	void Set(
		string key,
		float teamRatio,
		int soft,
		int hard,
		bool isEnabled = true,
		string teamName = "")
	{
		teamKey = key;
		name = teamName;
		ratio = teamRatio;
		softLimit = soft;
		hardLimit = hard;
		enabled = isEnabled;
		// Runtime-constructed definitions start from script defaults, not the
		// attribute defaults container loading applies, so give bare teams the
		// neutral gray the constructor used to provide.
		if (displayColor == 0)
			displayColor = Color.GRAY;
		if (!authoredDisplayColor)
			authoredDisplayColor = new Color(0, 0, 0, 0);
	}

	SL_TeamDefinition CreateRuntimeCopy()
	{
		SL_TeamDefinition copy = new SL_TeamDefinition();
		copy.teamKey = teamKey;
		copy.name = name;
		copy.displayName = displayName;
		copy.tagline = tagline;
		copy.displayColor = GetResolvedDisplayColor();
		copy.authoredDisplayColor = Color.FromInt(copy.displayColor);
		copy.colorName = colorName;
		copy.selectionSmokeEffect = selectionSmokeEffect;
		copy.logoFavicon = logoFavicon;
		copy.logoImage = logoImage;
		copy.logoAltText = logoAltText;
		copy.ratio = ratio;
		copy.softLimit = softLimit;
		copy.hardLimit = hardLimit;
		copy.replacementBotCount = replacementBotCount;
		copy.botKeyNamespace = botKeyNamespace;
		copy.declarationIndex = declarationIndex;
		copy.explicitTargetOverride = explicitTargetOverride;
		copy.enabled = enabled;
		return copy;
	}
}

// JSON document shape for one team inside SL_RuntimeConfig. Field names are
// the schema; keep them identical to SL_TeamDefinition so existing documents
// keep loading. Only this class talks to the JSON API.
class SL_TeamDefinitionJson : JsonApiStruct
{
	string teamKey;
	string name;
	string displayName;
	string tagline;
	int displayColor;
	string colorName;
	string selectionSmokeEffect;
	string logoFavicon;
	string logoImage;
	string logoAltText;
	float ratio;
	int softLimit;
	int hardLimit;
	int replacementBotCount;
	string botKeyNamespace;
	bool enabled;

	void SL_TeamDefinitionJson()
	{
		displayColor = Color.GRAY;
		ratio = 1.0;
		botKeyNamespace = "saltline";
		enabled = true;
		RegV("teamKey");
		RegV("name");
		RegV("displayName");
		RegV("tagline");
		RegV("displayColor");
		RegV("colorName");
		RegV("selectionSmokeEffect");
		RegV("logoFavicon");
		RegV("logoImage");
		RegV("logoAltText");
		RegV("ratio");
		RegV("softLimit");
		RegV("hardLimit");
		RegV("replacementBotCount");
		RegV("botKeyNamespace");
		RegV("enabled");
	}

	SL_TeamDefinition ToDefinition()
	{
		SL_TeamDefinition definition = new SL_TeamDefinition();
		definition.teamKey = teamKey;
		definition.name = name;
		definition.displayName = displayName;
		definition.tagline = tagline;
		definition.displayColor = displayColor;
		definition.colorName = colorName;
		definition.selectionSmokeEffect = selectionSmokeEffect;
		definition.logoFavicon = logoFavicon;
		definition.logoImage = logoImage;
		definition.logoAltText = logoAltText;
		definition.ratio = ratio;
		definition.softLimit = softLimit;
		definition.hardLimit = hardLimit;
		definition.replacementBotCount = replacementBotCount;
		definition.botKeyNamespace = botKeyNamespace;
		definition.enabled = enabled;
		return definition;
	}

	static SL_TeamDefinitionJson FromDefinition(SL_TeamDefinition definition)
	{
		SL_TeamDefinitionJson document = new SL_TeamDefinitionJson();
		if (!definition)
			return document;

		document.teamKey = definition.teamKey;
		document.name = definition.name;
		document.displayName = definition.displayName;
		document.tagline = definition.tagline;
		document.displayColor = definition.GetResolvedDisplayColor();
		document.colorName = definition.colorName;
		document.selectionSmokeEffect = definition.selectionSmokeEffect;
		document.logoFavicon = definition.logoFavicon;
		document.logoImage = definition.logoImage;
		document.logoAltText = definition.logoAltText;
		document.ratio = definition.ratio;
		document.softLimit = definition.softLimit;
		document.hardLimit = definition.hardLimit;
		document.replacementBotCount = definition.replacementBotCount;
		document.botKeyNamespace = definition.botKeyNamespace;
		document.enabled = definition.enabled;
		return document;
	}
}

// Lightweight definitions for the three factions included with Reforger.
// The textures are base-game resources, so consumers do not need to copy or
// package additional image files when using this preset.
class SL_TeamDefinitionPresetFactory
{
	static array<ref SL_TeamDefinition> Create(int preset)
	{
		array<ref SL_TeamDefinition> teams = {};
		if (preset != SL_TeamDefinitionPreset.SL_TEAM_PRESET_US_USSR_FIA)
			return teams;

		teams.Insert(CreateTeam(
			"US",
			"US",
			"United States",
			"Mobile NATO-equipped force with flexible combined-arms options.",
			Color.FromRGBA(28, 64, 107, 255).PackToInt(),
			"navy blue",
			"UI/Textures/Editor/EditableEntities/Factions/EditableEntity_Faction_USA.edds",
			"United States faction emblem"
		));
		teams.Insert(CreateTeam(
			"USSR",
			"USSR",
			"Soviet Union",
			"Durable Warsaw Pact force built around mass and momentum.",
			Color.FromRGBA(158, 26, 20, 255).PackToInt(),
			"deep red",
			"UI/Textures/Editor/EditableEntities/Factions/EditableEntity_Faction_USSR.edds",
			"Soviet faction emblem"
		));
		teams.Insert(CreateTeam(
			"FIA",
			"FIA",
			"FIA",
			"Local resistance force relying on concealment and improvisation.",
			Color.FromRGBA(38, 92, 43, 255).PackToInt(),
			"forest green",
			"UI/Textures/Editor/EditableEntities/Factions/EditableEntity_Faction_Fia.edds",
			"FIA resistance emblem"
		));

		return teams;
	}

	protected static SL_TeamDefinition CreateTeam(
		string teamKey,
		string diagnosticName,
		LocalizedString displayName,
		LocalizedString tagline,
		int displayColor,
		string colorName,
		ResourceName favicon,
		LocalizedString logoAltText)
	{
		SL_TeamDefinition team = new SL_TeamDefinition();
		team.Set(teamKey, 1.0, 24, 32, true, diagnosticName);
		team.SetDisplayMetadata(displayName, tagline, displayColor, colorName);
		team.SetLogoMetadata(favicon, "", logoAltText);
		return team;
	}
}

// Display-safe, read-only runtime data exposed to optional client UIs. It
// deliberately omits ratios, limits, connector state, and mutable definitions.
class SL_TeamDisplayInfo
{
	string teamKey;
	LocalizedString displayName;
	LocalizedString tagline;
	int displayColor;
	string colorName;
	ResourceName selectionSmokeEffect;
	ResourceName logoFavicon;
	ResourceName logoImage;
	LocalizedString logoAltText;
	int humanPlayerCount;
	int botPlayerCount;
	int totalPlayerCount;
	int maxPlayerCount;
	bool selectable;
	int unavailableReason;

	void Set(
		string resolvedTeamKey,
		LocalizedString resolvedDisplayName,
		LocalizedString resolvedTagline,
		int resolvedDisplayColor,
		string resolvedColorName,
		bool isSelectable,
		ResourceName resolvedLogoFavicon = "",
		ResourceName resolvedLogoImage = "",
		LocalizedString resolvedLogoAltText = "",
		int resolvedHumanPlayerCount = 0,
		int resolvedBotPlayerCount = 0,
		int resolvedTotalPlayerCount = 0,
		int resolvedMaxPlayerCount = 0,
		int resolvedUnavailableReason = SL_TeamAvailabilityReason.SL_TEAM_AVAILABLE)
	{
		teamKey = resolvedTeamKey;
		displayName = resolvedDisplayName;
		tagline = resolvedTagline;
		displayColor = resolvedDisplayColor;
		colorName = resolvedColorName;
		logoFavicon = resolvedLogoFavicon;
		logoImage = resolvedLogoImage;
		logoAltText = resolvedLogoAltText;
		humanPlayerCount = resolvedHumanPlayerCount;
		botPlayerCount = resolvedBotPlayerCount;
		totalPlayerCount = resolvedTotalPlayerCount;
		maxPlayerCount = resolvedMaxPlayerCount;
		selectable = isSelectable;
		unavailableReason = resolvedUnavailableReason;
	}

	void SetPopulation(
		int humans,
		int bots,
		int total,
		int maximum,
		int reason)
	{
		humanPlayerCount = humans;
		botPlayerCount = bots;
		totalPlayerCount = total;
		maxPlayerCount = maximum;
		unavailableReason = reason;
	}

	void SetSelectionSmokeEffect(ResourceName effect)
	{
		selectionSmokeEffect = effect;
	}

	ResourceName GetPreferredLogoResource()
	{
		if (!logoImage.IsEmpty())
			return logoImage;

		return logoFavicon;
	}

	int GetLogoKind()
	{
		if (!logoImage.IsEmpty())
			return SL_TeamLogoKind.SL_TEAM_LOGO_IMAGE;
		if (!logoFavicon.IsEmpty())
			return SL_TeamLogoKind.SL_TEAM_LOGO_FAVICON;
		return SL_TeamLogoKind.SL_TEAM_LOGO_NONE;
	}

	string GetLogoValue()
	{
		switch (GetLogoKind())
		{
			case SL_TeamLogoKind.SL_TEAM_LOGO_IMAGE:
				return logoImage;
			case SL_TeamLogoKind.SL_TEAM_LOGO_FAVICON:
				return logoFavicon;
		}

		return "";
	}

	void SetNormalizedLogo(
		int logoKind,
		string logoValue,
		LocalizedString altText)
	{
		logoFavicon = "";
		logoImage = "";
		logoAltText = altText;

		switch (logoKind)
		{
			case SL_TeamLogoKind.SL_TEAM_LOGO_IMAGE:
				logoImage = logoValue;
				break;
			case SL_TeamLogoKind.SL_TEAM_LOGO_FAVICON:
				logoFavicon = logoValue;
				break;
		}
	}

	Color GetColor()
	{
		return Color.FromInt(displayColor);
	}

	SL_TeamDisplayInfo CreateRuntimeCopy()
	{
		SL_TeamDisplayInfo copy = new SL_TeamDisplayInfo();
		copy.Set(
			teamKey,
			displayName,
			tagline,
			displayColor,
			colorName,
			selectable,
			logoFavicon,
			logoImage,
			logoAltText,
			humanPlayerCount,
			botPlayerCount,
			totalPlayerCount,
			maxPlayerCount,
			unavailableReason
		);
		copy.SetSelectionSmokeEffect(selectionSmokeEffect);
		return copy;
	}
}

class SL_TeamAssignmentResult
{
	int requestId;
	bool accepted;
	string requestedTeamKey;
	string assignedTeamKey;
	int decisionReason;
	int displayRevision;

	void Set(
		int resolvedRequestId,
		bool wasAccepted,
		string resolvedRequestedTeamKey,
		string resolvedAssignedTeamKey,
		int resolvedDecisionReason,
		int resolvedDisplayRevision)
	{
		requestId = resolvedRequestId;
		accepted = wasAccepted;
		requestedTeamKey = resolvedRequestedTeamKey;
		assignedTeamKey = resolvedAssignedTeamKey;
		decisionReason = resolvedDecisionReason;
		displayRevision = resolvedDisplayRevision;
	}

	SL_TeamAssignmentResult CreateRuntimeCopy()
	{
		SL_TeamAssignmentResult copy = new SL_TeamAssignmentResult();
		copy.Set(
			requestId,
			accepted,
			requestedTeamKey,
			assignedTeamKey,
			decisionReason,
			displayRevision
		);
		return copy;
	}
}

// Each enabled point is an exact horizontal geographic signal for its team.
// A team may expose one or more signals; assignment uses the nearest signal
// distance. capacity and priority remain consumer metadata; ratio targets own
// team capacity and declaration order owns deterministic ties.
class SL_TeamPoint
{
	string teamKey;
	vector position;
	int capacity;
	int priority;
	bool enabled;

	void SL_TeamPoint()
	{
		enabled = true;
	}

	void Set(
		string resolvedTeamKey,
		vector resolvedPosition,
		bool isEnabled = true,
		int pointCapacity = 0,
		int pointPriority = 0)
	{
		teamKey = resolvedTeamKey;
		position = resolvedPosition;
		enabled = isEnabled;
		capacity = pointCapacity;
		priority = pointPriority;
	}

	SL_TeamPoint CreateRuntimeCopy()
	{
		SL_TeamPoint copy = new SL_TeamPoint();
		copy.Set(teamKey, position, enabled, capacity, priority);
		return copy;
	}
}
