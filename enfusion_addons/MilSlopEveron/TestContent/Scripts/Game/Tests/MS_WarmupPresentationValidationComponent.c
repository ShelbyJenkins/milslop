// Visual integration fixture for Mil Slop's warm-up presentation.
//
// The fixture deliberately does not create engine player connections or bots.
// It registers deterministic test connectors through SaltLine's trusted seam,
// seeds every sealed profile through the fixture-only OPZO subclass, then
// lets the production SaltLine -> OPZO -> Mil Slop adapter pipeline select
// the MEN/WOMEN staging prefab, apply the profile, and issue a retained
// TastyWax color. Bodies are created through the production
// MS_SpawnLogic.SpawnCharacter helper, but remain unpossessed display subjects rather than participants.

[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Fixture-only OPZO service with deterministic sealed-profile selection")]
class MS_WarmupPresentationIdentityComponentClass :
	OPZO_BodyIdentityComponentClass
{
}

class MS_WarmupPresentationIdentityComponent :
	OPZO_BodyIdentityComponent
{
	// The visual fixture must show each authored profile exactly once. Keeping
	// this mutating seam on the fixture subclass avoids widening OPZO's
	// production selection API or retrying random draws until coverage happens.
	bool TestOnly_EnsureIdentityProfileAtIndex(
		string stableBiIdentityId,
		OPZO_BodyIdentityGender gender,
		int profileIndex,
		string policyKey,
		out string selectedProfileId)
	{
		selectedProfileId = "";
		stableBiIdentityId = NormalizeOpaquePlayerIdentityId(
			stableBiIdentityId
		);
		if (m_bIsProxy || !m_bReady || stableBiIdentityId.IsEmpty()
			|| !IsOpaquePlayerIdentityUsable(stableBiIdentityId)
			|| !HasSelectionPolicy(policyKey))
		{
			return false;
		}

		array<ref OPZO_BodyIdentityProfile> profiles = GetProfiles(gender);
		if (!profiles || profileIndex < 0 || profileIndex >= profiles.Count())
			return false;

		OPZO_BodyIdentityProfile profile = profiles[profileIndex];
		if (!profile)
			return false;

		selectedProfileId = profile.m_sProfileId;
		if (m_mIdentities.Contains(stableBiIdentityId))
		{
			OPZO_PlayerIdentityState retained =
				m_mIdentities.Get(stableBiIdentityId);
			return retained
				&& retained.m_eGender == gender
				&& retained.m_sProfileId == selectedProfileId;
		}

		OPZO_BodyIdentitySelectionPolicy policy =
			m_mSelectionPolicies.Get(policyKey);
		OPZO_PlayerIdentityState selected = CreateState(
			stableBiIdentityId,
			profile,
			policy
		);
		if (!selected)
			return false;

		m_mIdentities.Set(stableBiIdentityId, selected);
		NotifyIdentityProfileSelected(stableBiIdentityId);
		return true;
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Spawns a test-only lineup of gender-matched, OPZO-colored warm-up bodies")]
class MS_WarmupPresentationValidationComponentClass :
	SCR_BaseGameModeComponentClass
{
}

class MS_WarmupPresentationValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int INITIALIZE_DELAY_MS = 500;
	protected static const int READINESS_RETRY_MS = 250;
	protected static const int MAX_READINESS_ATTEMPTS = 40;
	protected static const int PRESENTATION_RETRY_MS = 100;
	protected static const int MAX_PRESENTATION_ATTEMPTS = 30;
	protected static const int TEST_PLAYER_ID_BASE = 700000;
	protected static const string MEN_POLICY_KEY = "visual.men";
	protected static const string WOMEN_POLICY_KEY = "visual.women";

	[Attribute("{B448D64887931DC6}Prefabs/Characters/MS_Character_MilSlop_Men.et", UIWidgets.ResourceNamePicker, "Production MEN warm-up character displayed by the fixture.", "et", category: "Mil Slop Test/Warm-up Presentation")]
	protected ResourceName m_rMenCharacterPrefab;

	[Attribute("{D1BC8B23F0EE3FA1}Prefabs/Characters/MS_Character_MilSlop_Women.et", UIWidgets.ResourceNamePicker, "Production WOMEN warm-up character displayed by the fixture.", "et", category: "Mil Slop Test/Warm-up Presentation")]
	protected ResourceName m_rWomenCharacterPrefab;

	[Attribute("2.5", UIWidgets.EditBox, "Horizontal distance between adjacent display bodies, in metres.", "1 10 0.1", category: "Mil Slop Test/Warm-up Presentation")]
	protected float m_fColumnSpacing;

	[Attribute("4", UIWidgets.EditBox, "Distance between the MEN and WOMEN rows, in metres.", "2 20 0.1", category: "Mil Slop Test/Warm-up Presentation")]
	protected float m_fRowSpacing;

	[Attribute("0", UIWidgets.EditBox, "Yaw applied to every display body. Zero faces local +Z.", "-180 180 1", category: "Mil Slop Test/Warm-up Presentation")]
	protected float m_fFacingYawDegrees;

	protected IEntity m_Owner;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected OPZO_BodyIdentityComponent m_OPZO;
	protected MS_WarmupPresentationIdentityComponent m_FixtureOPZO;
	protected MS_OPZOIdentityAdapterComponent m_Adapter;
	protected MS_WarmupLoadoutComponent m_WarmupLoadout;
	protected ref array<int> m_aTestPlayerIds = {};
	protected ref array<string> m_aIdentityIds = {};
	protected ref array<IEntity> m_aBodies = {};
	protected ref array<bool> m_aWomen = {};
	protected ref array<string> m_aExpectedProfileIds = {};
	protected ref set<int> m_sPresentationReadyPlayerIds = new set<int>();
	protected ref set<int> m_sPackedColors = new set<int>();
	protected ref set<string> m_sMenProfileIds = new set<string>();
	protected ref set<string> m_sWomenProfileIds = new set<string>();
	protected bool m_bInitializeScheduled;
	protected bool m_bFinished;
	protected bool m_bCleanedUp;
	protected int m_iReadinessAttempts;
	protected int m_iPresentationAttempts;
	protected int m_iMenProfileCount;
	protected int m_iWomenProfileCount;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		ScheduleInitialization();
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		ScheduleInitialization();
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Cleanup();
		super.OnGameModeEnd(data);
	}

	override void OnDelete(IEntity owner)
	{
		Cleanup();
		super.OnDelete(owner);
	}

	protected void ScheduleInitialization()
	{
		if (m_bFinished || m_bInitializeScheduled || !GetGame()
			|| !Replication.IsServer())
		{
			return;
		}

		m_bInitializeScheduled = true;
		GetGame().GetCallqueue().CallLater(
			TryInitialize,
			INITIALIZE_DELAY_MS,
			false
		);
	}

	protected void TryInitialize()
	{
		m_bInitializeScheduled = false;
		if (m_bFinished || !m_Owner || m_Owner.IsDeleted())
			return;

		m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		m_OPZO = OPZO_BodyIdentityComponent.GetInstance();
		m_FixtureOPZO = MS_WarmupPresentationIdentityComponent.Cast(m_OPZO);
		m_WarmupLoadout = MS_WarmupLoadoutComponent.GetInstance();
		m_Adapter = MS_OPZOIdentityAdapterComponent.Cast(
			m_Owner.FindComponent(MS_OPZOIdentityAdapterComponent)
		);
		if (!m_SaltLine || !m_SaltLine.IsServerAuthoritative()
			|| !m_OPZO || !m_OPZO.IsReady() || !m_FixtureOPZO
			|| !m_WarmupLoadout || !m_Adapter
			|| !m_Adapter.TestOnly_IsInitialized())
		{
			m_iReadinessAttempts++;
			if (m_iReadinessAttempts < MAX_READINESS_ATTEMPTS && GetGame())
			{
				m_bInitializeScheduled = true;
				GetGame().GetCallqueue().CallLater(
					TryInitialize,
					READINESS_RETRY_MS,
					false
				);
				return;
			}

			Fail("integration_not_ready");
			return;
		}

		if (!ValidateAuthoring())
			return;

		if (!SpawnLineup())
			return;

		ValidatePresentation();
	}

	protected bool ValidateAuthoring()
	{
		m_iMenProfileCount = m_OPZO.GetMenProfileCount();
		if (m_iMenProfileCount <= 0 || m_iMenProfileCount > 32)
		{
			Fail("men_profile_count_out_of_range");
			return false;
		}

		m_iWomenProfileCount = m_OPZO.GetWomenProfileCount();
		if (m_iWomenProfileCount <= 0 || m_iWomenProfileCount > 32)
		{
			Fail("women_profile_count_out_of_range");
			return false;
		}

		if (m_fColumnSpacing <= 0 || m_fRowSpacing <= 0)
		{
			Fail("layout_spacing_invalid");
			return false;
		}

		if (m_rMenCharacterPrefab.IsEmpty()
			|| m_rWomenCharacterPrefab.IsEmpty())
		{
			Fail("character_prefab_missing");
			return false;
		}

		if (!m_OPZO.HasSelectionPolicy(MEN_POLICY_KEY)
			|| !m_OPZO.HasSelectionPolicy(WOMEN_POLICY_KEY))
		{
			Fail("forced_gender_policy_missing");
			return false;
		}

		return true;
	}

	protected bool SpawnLineup()
	{
		vector origin = m_Owner.GetOrigin();
		for (int menColumn = 0; menColumn < m_iMenProfileCount; menColumn++)
		{
			if (!SpawnDisplayBody(menColumn, menColumn, false, menColumn, origin))
				return false;
		}

		for (int womenColumn = 0; womenColumn < m_iWomenProfileCount; womenColumn++)
		{
			int lineupIndex = m_iMenProfileCount + womenColumn;
			if (!SpawnDisplayBody(
				lineupIndex,
				womenColumn,
				true,
				womenColumn,
				origin
			))
			{
				return false;
			}
		}

		if (m_sMenProfileIds.Count() != m_iMenProfileCount
			|| m_sWomenProfileIds.Count() != m_iWomenProfileCount)
		{
			Fail("profile_coverage_incomplete");
			return false;
		}

		return true;
	}

	protected bool SpawnDisplayBody(
		int lineupIndex,
		int column,
		bool women,
		int exactProfileIndex,
		vector origin)
	{
		int playerId = TEST_PLAYER_ID_BASE + lineupIndex + 1;
		string identityId = CreateIdentityId(lineupIndex);
		string policyKey = MEN_POLICY_KEY;
		string genderName = "MEN";
		ResourceName expectedPrefab = m_rMenCharacterPrefab;
		string expectedProfileId;
		if (women)
		{
			policyKey = WOMEN_POLICY_KEY;
			genderName = "WOMEN";
			expectedPrefab = m_rWomenCharacterPrefab;
		}

		if (!m_OPZO.SetConnectionSelectionPolicy(playerId, policyKey)
			|| !m_SaltLine.RegisterConnector(playerId))
		{
			Fail("test_connector_registration_failed");
			return false;
		}

		m_aTestPlayerIds.Insert(playerId);
		m_aIdentityIds.Insert(identityId);
		m_SaltLine.SetConnectorEligible(playerId, false);
		m_SaltLine.SetConnectorPlayerName(
			playerId,
			string.Format(
				"Warm-up visual %1 %2",
				genderName,
				column + 1
			)
		);
		OPZO_BodyIdentityGender expectedGender = OPZO_BodyIdentityGender.MEN;
		if (women)
			expectedGender = OPZO_BodyIdentityGender.WOMEN;
		if (!m_FixtureOPZO.TestOnly_EnsureIdentityProfileAtIndex(
				identityId,
				expectedGender,
				exactProfileIndex,
				policyKey,
				expectedProfileId
			))
		{
			Fail("exact_profile_selection_failed");
			return false;
		}

		if (!m_SaltLine.SetConnectorIdentity(playerId, identityId))
		{
			Fail("test_connector_identity_failed");
			return false;
		}

		OPZO_PlayerIdentityState identity = m_OPZO.GetIdentity(identityId);
		if (!identity || identity.m_eGender != expectedGender)
		{
			Fail("forced_gender_selection_failed");
			return false;
		}
		if (identity.m_sProfileId != expectedProfileId)
		{
			Fail("exact_profile_mismatch");
			return false;
		}
		if (women)
		{
			if (m_sWomenProfileIds.Contains(identity.m_sProfileId))
			{
				Fail("duplicate_profile");
				return false;
			}
			m_sWomenProfileIds.Insert(identity.m_sProfileId);
		}
		else
		{
			if (m_sMenProfileIds.Contains(identity.m_sProfileId))
			{
				Fail("duplicate_profile");
				return false;
			}
			m_sMenProfileIds.Insert(identity.m_sProfileId);
		}

		expectedPrefab = m_Adapter.GetWarmupCharacterPrefabForIdentity(identity);
		if (expectedPrefab.IsEmpty() || !m_Adapter.PrepareWarmupCharacterForSpawn(playerId))
		{
			Fail("warmup_prefab_resolution_failed");
			return false;
		}
		ResourceName selectedPrefab =
			m_WarmupLoadout.GetWarmupCharacterPrefab(playerId);
		if (selectedPrefab != expectedPrefab)
		{
			Fail("warmup_prefab_selection_failed");
			return false;
		}

		int rowBodyCount = m_iMenProfileCount;
		if (women)
			rowBodyCount = m_iWomenProfileCount;
		float width = (rowBodyCount - 1) * m_fColumnSpacing;
		vector position = origin;
		position[0] = origin[0] + column * m_fColumnSpacing - width * 0.5;
		float rowOffset = -m_fRowSpacing * 0.5;
		if (women)
			rowOffset = m_fRowSpacing * 0.5;
		position[2] = origin[2] + rowOffset;
		vector angles = Vector(m_fFacingYawDegrees, 0, 0);
		IEntity body = MS_SpawnLogic.SpawnCharacter(
			selectedPrefab,
			position,
			angles,
			playerId
		);
		if (!body)
		{
			Fail("warmup_body_spawn_failed");
			return false;
		}

		m_aBodies.Insert(body);
		m_aWomen.Insert(women);
		m_aExpectedProfileIds.Insert(expectedProfileId);
		int connectionGeneration =
			m_SaltLine.GetConnectorConnectionGeneration(playerId);
		if (connectionGeneration <= 0
			|| !m_OPZO.BindPlayerEntity(
				playerId,
				connectionGeneration,
				body,
				true
			))
		{
			Fail("opzo_body_application_failed");
			return false;
		}

		if (!m_WarmupLoadout.PrestageWarmupLoadout(playerId, body))
		{
			Fail("warmup_presentation_announcement_failed");
			return false;
		}
		return true;
	}

	protected string CreateIdentityId(int lineupIndex)
	{
		int ordinal = lineupIndex + 1;
		if (ordinal < 10)
		{
			return "00bbbddd-0000-4000-8001-00000000000"
				+ ordinal.ToString();
		}

		return "00bbbddd-0000-4000-8001-0000000000"
			+ ordinal.ToString();
	}

	protected void ValidatePresentation()
	{
		if (m_bFinished)
			return;

		m_iPresentationAttempts++;
		for (int index = 0; index < m_aBodies.Count(); index++)
		{
			int playerId = m_aTestPlayerIds[index];
			if (m_sPresentationReadyPlayerIds.Contains(playerId))
				continue;

			IEntity body = m_aBodies[index];
			string identityId = m_aIdentityIds[index];
			OPZO_PlayerIdentityState identity = m_OPZO.GetIdentity(identityId);
			string expectedProfileId = m_aExpectedProfileIds[index];
			if (!expectedProfileId.IsEmpty()
				&& (!identity
					|| identity.m_sProfileId != expectedProfileId))
			{
				Fail("profile_changed_after_spawn");
				return;
			}
			array<string> appearanceErrors;
			bool appearanceReady =
				m_OPZO.ValidateAppliedIdentityForTesting(
					identityId,
					body,
					appearanceErrors
				);
			IEntity garment = ResolveGarment(body);
			TW_WarmupGarmentColorComponent colorComponent;
			if (garment)
			{
				colorComponent = TW_WarmupGarmentColorComponent.Cast(
					garment.FindComponent(TW_WarmupGarmentColorComponent)
				);
			}

			int expectedColor;
			int appliedColor;
			bool colorReady = m_OPZO.TryGetProfileColor(
				identityId,
				expectedColor
			) && colorComponent
				&& colorComponent.TryGetPackedColor(appliedColor)
				&& appliedColor == expectedColor;
			if (!colorReady)
				m_WarmupLoadout.PrestageWarmupLoadout(playerId, body);

			bool outfitReady;
			if (m_aWomen[index])
				outfitReady = HasWomenOutfit(body);
			else
				outfitReady = HasMenOutfit(body);
			if (!appearanceReady || !colorReady || !outfitReady)
				continue;

			m_sPresentationReadyPlayerIds.Insert(playerId);
			m_sPackedColors.Insert(appliedColor);
		}

		if (m_sPresentationReadyPlayerIds.Count() == m_aBodies.Count())
		{
			if (m_sPackedColors.Count() != m_aBodies.Count())
			{
				Fail("identity_colors_not_unique");
				return;
			}
			if (m_sMenProfileIds.Count() != m_iMenProfileCount
				|| m_sWomenProfileIds.Count() != m_iWomenProfileCount)
			{
				Fail("profile_coverage_incomplete");
				return;
			}

			m_bFinished = true;
			PrintFormat(
				"MS_WARMUP_PRESENTATION_VALIDATION result=pass bodies=%1 men=%2 women=%3 menProfiles=%4 womenProfiles=%5 uniqueColors=%6 attempts=%7 possessed=0",
				m_aBodies.Count(),
				m_iMenProfileCount,
				m_iWomenProfileCount,
				m_sMenProfileIds.Count(),
				m_sWomenProfileIds.Count(),
				m_sPackedColors.Count(),
				m_iPresentationAttempts
			);
			return;
		}

		if (m_iPresentationAttempts >= MAX_PRESENTATION_ATTEMPTS || !GetGame())
		{
			Fail("presentation_not_ready");
			return;
		}

		GetGame().GetCallqueue().CallLater(
			ValidatePresentation,
			PRESENTATION_RETRY_MS,
			false
		);
	}

	protected bool HasMenOutfit(IEntity body)
	{
		SCR_InventoryStorageManagerComponent inventory =
			SCR_InventoryStorageManagerComponent.Cast(
				body.FindComponent(SCR_InventoryStorageManagerComponent)
			);
		if (!inventory || !inventory.GetCharacterStorage())
			return false;

		SCR_CharacterInventoryStorageComponent storage = inventory.GetCharacterStorage();
		IEntity shorts = storage.GetClothFromArea(LoadoutPantsArea);
		IEntity hat = storage.GetClothFromArea(LoadoutHeadCoverArea);
		return shorts && shorts.GetPrefabData() && hat && hat.GetPrefabData()
			&& shorts.GetPrefabData().GetPrefabName()
				== "{F94CF081355152AA}Prefabs/Characters/Uniforms/MS_StreetwearShorts.et"
			&& hat.GetPrefabData().GetPrefabName()
				== "{C5CA10467AE443FB}Prefabs/Characters/HeadGear/MS_CowboyHat.et";
	}

	protected bool HasWomenOutfit(IEntity body)
	{
		SCR_InventoryStorageManagerComponent inventory =
			SCR_InventoryStorageManagerComponent.Cast(
				body.FindComponent(SCR_InventoryStorageManagerComponent)
			);
		if (!inventory || !inventory.GetCharacterStorage())
			return false;

		SCR_CharacterInventoryStorageComponent storage = inventory.GetCharacterStorage();
		IEntity skirt = storage.GetClothFromArea(LoadoutPantsArea);
		if (!skirt || !skirt.GetPrefabData() || storage.GetClothFromArea(LoadoutBootsArea))
			return false;

		BaseContainer skirtParent = skirt.GetPrefabData().GetPrefab().GetAncestor();
		if (!skirtParent || skirtParent.GetResourceName()
			!= "{196067DA75EA55FA}Prefabs/Characters/Uniforms/MS_CargoSkirt.et")
			return false;

		BaseInventoryStorageComponent pockets = BaseInventoryStorageComponent.Cast(
			skirt.FindComponent(BaseInventoryStorageComponent)
		);
		array<IEntity> contents = {};
		if (!pockets || pockets.GetAll(contents) != 2)
			return false;

		array<ResourceName> prefabs = {};
		foreach (IEntity item : contents)
			prefabs.Insert(item.GetPrefabData().GetPrefabName());
		return prefabs.Contains("{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et")
			&& prefabs.Contains("{C643000000000037}Prefabs/Weapons/TW_Flare_M127A1_ColorSelectable.et");
	}

	protected IEntity ResolveGarment(IEntity body)
	{
		if (!body || body.IsDeleted())
			return null;

		SCR_InventoryStorageManagerComponent inventory =
			SCR_InventoryStorageManagerComponent.Cast(
				body.FindComponent(SCR_InventoryStorageManagerComponent)
			);
		if (!inventory)
			return null;

		SCR_CharacterInventoryStorageComponent characterStorage =
			inventory.GetCharacterStorage();
		if (!characterStorage)
			return null;

		return characterStorage.GetClothFromArea(LoadoutJacketArea);
	}

	protected void Fail(string reason)
	{
		if (m_bFinished)
			return;

		m_bFinished = true;
		PrintFormat(
			"MS_WARMUP_PRESENTATION_VALIDATION result=fail reason=%1 readinessAttempts=%2 presentationAttempts=%3 spawned=%4 ready=%5",
			reason,
			m_iReadinessAttempts,
			m_iPresentationAttempts,
			m_aBodies.Count(),
			m_sPresentationReadyPlayerIds.Count(),
			level: LogLevel.ERROR
		);
	}

	protected void Cleanup()
	{
		if (m_bCleanedUp)
			return;

		m_bCleanedUp = true;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryInitialize);
			GetGame().GetCallqueue().Remove(ValidatePresentation);
		}

		foreach (IEntity body : m_aBodies)
		{
			if (body && !body.IsDeleted())
				RplComponent.DeleteRplEntity(body, false);
		}
		m_aBodies.Clear();

		foreach (int playerId : m_aTestPlayerIds)
		{
			int connectionGeneration;
			if (m_SaltLine)
			{
				connectionGeneration =
					m_SaltLine.GetConnectorConnectionGeneration(playerId);
				m_SaltLine.UnregisterConnector(playerId);
			}
			if (m_OPZO && connectionGeneration > 0)
				m_OPZO.UnbindPlayerConnection(playerId, connectionGeneration);
			if (m_WarmupLoadout)
				m_WarmupLoadout.ClearWarmupCharacterPrefabForPlayer(playerId);
		}

		m_aTestPlayerIds.Clear();
		m_aIdentityIds.Clear();
		m_aWomen.Clear();
		m_aExpectedProfileIds.Clear();
		m_sPresentationReadyPlayerIds.Clear();
		m_sPackedColors.Clear();
		m_sMenProfileIds.Clear();
		m_sWomenProfileIds.Clear();
		m_Adapter = null;
		m_WarmupLoadout = null;
		m_FixtureOPZO = null;
		m_OPZO = null;
		m_SaltLine = null;
		m_Owner = null;
	}
}
