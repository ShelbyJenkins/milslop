enum OPZO_BodyIdentityGender
{
	UNASSIGNED = 0,
	MEN = 1,
	WOMEN = 2
}

// Raised for the first profile and when a respawn consumes a queued reset.
void OPZO_IdentityProfileSelectedInvokerMethod(string playerIdentityId);
typedef func OPZO_IdentityProfileSelectedInvokerMethod;
typedef ScriptInvokerBase<OPZO_IdentityProfileSelectedInvokerMethod> OPZO_IdentityProfileSelectedInvoker;

// Raised on the server once an identity's own garment has taken the place of
// the one a character wore, before the replaced garment is deleted. A host
// integration that decorates garments carries its decoration across.
void OPZO_GarmentReplacedInvokerMethod(IEntity replaced, IEntity garment);
typedef func OPZO_GarmentReplacedInvokerMethod;
typedef ScriptInvokerBase<OPZO_GarmentReplacedInvokerMethod> OPZO_GarmentReplacedInvoker;

enum OPZO_IdentityResetResult
{
	INVALID_ARGUMENT = 0,
	NOT_READY = 1,
	NOT_FOUND = 2,
	QUEUED = 3,
	NO_ALTERNATIVE = 5
}

[BaseContainerProps()]
class OPZO_BodyIdentityProfile
{
	[Attribute("0", UIWidgets.ComboBox, "Gender this profile is registered for.", "", ParamEnumArray.FromEnum(OPZO_BodyIdentityGender))]
	OPZO_BodyIdentityGender m_eGender;

	[Attribute(desc: "Stable profile identifier. Must be globally unique across every configured catalog.")]
	string m_sProfileId;

	[Attribute(desc: "Optional human-readable profile name used in diagnostics.")]
	string m_sDisplayName;

	[Attribute(desc: "First name for bots wearing this model. Leave empty to use faction names.")]
	string m_sBotFirstName;

	[Attribute("", UIWidgets.ResourceNamePicker, "Character head prefab.", "et")]
	ResourceName m_rHead;

	[Attribute("", UIWidgets.ResourceNamePicker, "Character base-body prefab.", "et")]
	ResourceName m_rBody;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional base-body prefab worn in place of the body by a character that already wears any profile's outfit body, such as the swimsuit body the race outfit goes over.", "et")]
	ResourceName m_rOutfitBody;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional base-body prefab for this identity in swimwear alone, as a party guest wears.", "et")]
	ResourceName m_rSwimsuitBody;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional hair garment prefab equipped with this identity. A character that already wears authored hair keeps it.", "et")]
	ResourceName m_rHair;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional garments fitted to this identity's body. Each replaces its parent prefab or another fit with the same parent.", "et")]
	ref array<ResourceName> m_aGarments;

	OPZO_BodyIdentityProfile CreateRuntimeCopy()
	{
		OPZO_BodyIdentityProfile copy = new OPZO_BodyIdentityProfile();
		copy.m_eGender = m_eGender;
		copy.m_sProfileId = m_sProfileId;
		copy.m_sDisplayName = m_sDisplayName;
		copy.m_sBotFirstName = m_sBotFirstName;
		copy.m_rHead = m_rHead;
		copy.m_rBody = m_rBody;
		copy.m_rOutfitBody = m_rOutfitBody;
		copy.m_rSwimsuitBody = m_rSwimsuitBody;
		copy.m_rHair = m_rHair;
		copy.m_aGarments = new array<ResourceName>();
		if (m_aGarments)
			copy.m_aGarments.Copy(m_aGarments);
		return copy;
	}
}

[BaseContainerProps(configRoot: true)]
class OPZO_BodyIdentityCatalog
{
	static const string SCHEMA_VERSION = "1";

	[Attribute("", desc: "Catalog schema version.")]
	string m_sSchemaVersion;

	[Attribute("", UIWidgets.Object, "Profiles registered by this content provider.")]
	ref array<ref OPZO_BodyIdentityProfile> m_aProfiles;
}

[BaseContainerProps()]
class OPZO_BodyIdentityCatalogRegistration
{
	[Attribute("", UIWidgets.ResourceNamePicker, "One consumer-provided identity catalog.", "conf class=OPZO_BodyIdentityCatalog")]
	ResourceName Catalog;
}

[BaseContainerProps()]
class OPZO_BodyIdentitySelectionPolicy
{
	[Attribute("", UIWidgets.EditBox, "Stable policy key used by consumers such as a scenario team adapter.")]
	string PolicyKey;

	[Attribute("101", UIWidgets.EditBox, "MEN relative share for identities first created through this policy.", "0 1000000 1")]
	int MenShare;

	[Attribute("100", UIWidgets.EditBox, "WOMEN relative share for identities first created through this policy.", "0 1000000 1")]
	int WomenShare;

	OPZO_BodyIdentitySelectionPolicy CreateRuntimeCopy()
	{
		OPZO_BodyIdentitySelectionPolicy copy =
			new OPZO_BodyIdentitySelectionPolicy();
		copy.PolicyKey = PolicyKey;
		copy.MenShare = MenShare;
		copy.WomenShare = WomenShare;
		return copy;
	}
}

class OPZO_GenderShares : JsonApiStruct
{
	int MEN;
	int WOMEN;

	void OPZO_GenderShares()
	{
		// Missing members remain invalid. A present override must be complete.
		MEN = -1;
		WOMEN = -1;
		RegV("MEN");
		RegV("WOMEN");
	}
}

class OPZO_RuntimeSettings : JsonApiStruct
{
	static const string SCHEMA_VERSION = "1";

	string schemaVersion;
	ref OPZO_GenderShares genderShares;

	void OPZO_RuntimeSettings()
	{
		schemaVersion = "";
		genderShares = new OPZO_GenderShares();
		RegV("schemaVersion");
		RegV("genderShares");
	}
}

// Runtime-only cosmetic profile keyed by an opaque identity supplied by the
// host integration. It deliberately contains no numeric engine player ID or
// character/entity reference.
class OPZO_PlayerIdentityState
{
	string m_sPlayerIdentityId;
	// Compatibility alias retained for existing consumers while they migrate to
	// the opaque-ID terminology. OPZO does not interpret this value as BI data.
	string m_sStableBiIdentityId;
	OPZO_BodyIdentityGender m_eGender;
	string m_sProfileId;
	string m_sDisplayName;
	ResourceName m_rHead;
	ResourceName m_rBody;
	ResourceName m_rHair;
	string m_sSelectionPolicyKey;
	int m_iMenShareAtSelection;
	int m_iWomenShareAtSelection;
	bool m_bResetPending;
	bool m_bDeathObserved;
	ref OPZO_PlayerIdentityState m_RespawnIdentity;
	// Opaque display color supplied by the host integration. OPZO neither
	// generates nor interprets this value: it stores whatever packed integer a
	// consumer hands over and returns the same one for the same identity. A
	// freshly selected state starts unassigned, which is how a consumer knows a
	// reset produced a new profile that still needs a color.
	bool m_bProfileColorAssigned;
	int m_iProfileColor;

	OPZO_PlayerIdentityState CreateRuntimeCopy()
	{
		OPZO_PlayerIdentityState copy = new OPZO_PlayerIdentityState();
		copy.m_sPlayerIdentityId = m_sPlayerIdentityId;
		copy.m_sStableBiIdentityId = m_sStableBiIdentityId;
		copy.m_eGender = m_eGender;
		copy.m_sProfileId = m_sProfileId;
		copy.m_sDisplayName = m_sDisplayName;
		copy.m_rHead = m_rHead;
		copy.m_rBody = m_rBody;
		copy.m_rHair = m_rHair;
		copy.m_sSelectionPolicyKey = m_sSelectionPolicyKey;
		copy.m_iMenShareAtSelection = m_iMenShareAtSelection;
		copy.m_iWomenShareAtSelection = m_iWomenShareAtSelection;
		copy.m_bResetPending = m_bResetPending;
		copy.m_bDeathObserved = m_bDeathObserved;
		copy.m_bProfileColorAssigned = m_bProfileColorAssigned;
		copy.m_iProfileColor = m_iProfileColor;
		return copy;
	}
}

// Per-connection binding state. This is intentionally separate from the
// retained cosmetic profile so disconnect can release transient engine state
// without losing the server-lifetime appearance mapping.
class OPZO_PlayerConnectionState
{
	int m_iPlayerId;
	int m_iConnectionGeneration;
	int m_iIdentityRevision;
	int m_iEntityRevision;
	string m_sPlayerIdentityId;
	IEntity m_Entity;
	ref OPZO_PlayerIdentityState m_SpawnOutfit;
	IEntity m_LastAppliedEntity;
	int m_iLastAppliedIdentityRevision;
	int m_iLastAppliedEntityRevision;
	bool m_bEntityNeedsSpawnApplication;

	void OPZO_PlayerConnectionState(int playerId, int connectionGeneration)
	{
		m_iPlayerId = playerId;
		m_iConnectionGeneration = connectionGeneration;
	}

	OPZO_PlayerConnectionState CreateRuntimeCopy()
	{
		OPZO_PlayerConnectionState copy = new OPZO_PlayerConnectionState(
			m_iPlayerId,
			m_iConnectionGeneration
		);
		copy.m_iIdentityRevision = m_iIdentityRevision;
		copy.m_iEntityRevision = m_iEntityRevision;
		copy.m_sPlayerIdentityId = m_sPlayerIdentityId;
		copy.m_Entity = m_Entity;
		copy.m_LastAppliedEntity = m_LastAppliedEntity;
		copy.m_iLastAppliedIdentityRevision = m_iLastAppliedIdentityRevision;
		copy.m_iLastAppliedEntityRevision = m_iLastAppliedEntityRevision;
		copy.m_bEntityNeedsSpawnApplication = m_bEntityNeedsSpawnApplication;
		return copy;
	}
}

modded class SCR_CharacterIdentityComponent
{
	// The selected outfit stays with the physical character through possession and reconnects.
	ref OPZO_PlayerIdentityState m_OPZOWornOutfit;
}

// Runtime-only cosmetic state for a server-owned logical bot. This is kept
// separate from player state and does not carry reset or death-lifecycle
// fields.
class OPZO_BotIdentityState
{
	string m_sBotKey;
	string m_sFirstName;
	string m_sSurname;
	OPZO_BodyIdentityGender m_eGender;
	string m_sProfileId;
	string m_sDisplayName;
	ResourceName m_rHead;
	ResourceName m_rBody;
	ResourceName m_rHair;
	string m_sSelectionPolicyKey;
	int m_iMenShareAtSelection;
	int m_iWomenShareAtSelection;

	OPZO_BotIdentityState CreateRuntimeCopy()
	{
		OPZO_BotIdentityState copy = new OPZO_BotIdentityState();
		copy.m_sBotKey = m_sBotKey;
		copy.m_sFirstName = m_sFirstName;
		copy.m_sSurname = m_sSurname;
		copy.m_eGender = m_eGender;
		copy.m_sProfileId = m_sProfileId;
		copy.m_sDisplayName = m_sDisplayName;
		copy.m_rHead = m_rHead;
		copy.m_rBody = m_rBody;
		copy.m_rHair = m_rHair;
		copy.m_sSelectionPolicyKey = m_sSelectionPolicyKey;
		copy.m_iMenShareAtSelection = m_iMenShareAtSelection;
		copy.m_iWomenShareAtSelection = m_iWomenShareAtSelection;
		return copy;
	}
}

class OPZO_IdentityResetReport
{
	int m_iRequested;
	int m_iQueued;
	int m_iNoAlternative;
	int m_iInvalid;

	bool IsCompleteSuccess()
	{
		return m_iInvalid == 0 && m_iQueued == m_iRequested;
	}
}
