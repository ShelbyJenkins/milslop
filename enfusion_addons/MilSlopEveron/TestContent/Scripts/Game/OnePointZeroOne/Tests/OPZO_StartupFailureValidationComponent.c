enum OPZO_StartupFailureCase
{
	ZERO_COMPONENT = 0,
	DUPLICATE_COMPONENT = 1,
	SHARES_BOTH_ZERO = 2,
	SHARE_OUT_OF_RANGE = 3,
	SETTINGS_SCHEMA = 4,
	NO_CATALOGS = 5,
	DUPLICATE_CATALOG = 6,
	WRONG_CATALOG_ROOT = 7,
	CATALOG_SCHEMA = 8,
	INVALID_GENDER = 9,
	INVALID_PROFILE = 10,
	INVALID_RESOURCE = 11,
	MEN_MISSING_ZERO_SHARE = 12,
	SETTINGS_NON_INTEGER = 13,
	WRONG_RESOURCE_KIND = 14
}

// The expectation table is shared by the input fixture and the independent
// observer component. Rejections still come from production OPZO code; the fixture only
// supplies deliberately invalid authored inputs and checks the exact result.
class OPZO_StartupFailureExpectations
{
	static const ResourceName VALID_CATALOG =
		"{D392F3506E3742BC}Configs/OPZO_BodyIdentityTestCatalog.conf";
	static const ResourceName WRONG_ROOT_CATALOG =
		"{FD79075CFB4C9161}Configs/Factions/FreeForAll.conf";
	static const ResourceName INVALID_SCHEMA_CATALOG =
		"{A110000000000001}Configs/StartupFailure/OPZO_InvalidSchemaCatalog.conf";
	static const ResourceName INVALID_GENDER_CATALOG =
		"{A110000000000002}Configs/StartupFailure/OPZO_InvalidGenderCatalog.conf";
	static const ResourceName INVALID_PROFILE_CATALOG =
		"{A110000000000003}Configs/StartupFailure/OPZO_InvalidProfileCatalog.conf";
	static const ResourceName INVALID_RESOURCE_CATALOG =
		"{A110000000000004}Configs/StartupFailure/OPZO_InvalidResourceCatalog.conf";
	static const ResourceName WOMEN_ONLY_CATALOG =
		"{A110000000000005}Configs/StartupFailure/OPZO_WomenOnlyCatalog.conf";
	static const ResourceName WRONG_RESOURCE_KIND_CATALOG =
		"{A110000000000006}Configs/StartupFailure/OPZO_WrongResourceKindCatalog.conf";

	static string GetCaseName(OPZO_StartupFailureCase failureCase)
	{
		switch (failureCase)
		{
			case OPZO_StartupFailureCase.ZERO_COMPONENT:
				return "zero-component";
			case OPZO_StartupFailureCase.DUPLICATE_COMPONENT:
				return "duplicate-component";
			case OPZO_StartupFailureCase.SHARES_BOTH_ZERO:
				return "shares-both-zero";
			case OPZO_StartupFailureCase.SHARE_OUT_OF_RANGE:
				return "share-out-of-range";
			case OPZO_StartupFailureCase.SETTINGS_SCHEMA:
				return "settings-schema";
			case OPZO_StartupFailureCase.NO_CATALOGS:
				return "no-catalogs";
			case OPZO_StartupFailureCase.DUPLICATE_CATALOG:
				return "duplicate-catalog";
			case OPZO_StartupFailureCase.WRONG_CATALOG_ROOT:
				return "wrong-catalog-root";
			case OPZO_StartupFailureCase.CATALOG_SCHEMA:
				return "catalog-schema";
			case OPZO_StartupFailureCase.INVALID_GENDER:
				return "invalid-gender";
			case OPZO_StartupFailureCase.INVALID_PROFILE:
				return "invalid-profile";
			case OPZO_StartupFailureCase.INVALID_RESOURCE:
				return "invalid-resource";
			case OPZO_StartupFailureCase.MEN_MISSING_ZERO_SHARE:
				return "men-missing-zero-share";
			case OPZO_StartupFailureCase.SETTINGS_NON_INTEGER:
				return "settings-non-integer";
			case OPZO_StartupFailureCase.WRONG_RESOURCE_KIND:
				return "wrong-resource-kind";
		}

		return "unknown";
	}

	static int GetExpectedComponentCount(OPZO_StartupFailureCase failureCase)
	{
		if (failureCase == OPZO_StartupFailureCase.ZERO_COMPONENT)
			return 0;

		if (failureCase == OPZO_StartupFailureCase.DUPLICATE_COMPONENT)
			return 2;

		return 1;
	}

	static string GetExpectedReason(OPZO_StartupFailureCase failureCase)
	{
		switch (failureCase)
		{
			case OPZO_StartupFailureCase.ZERO_COMPONENT:
				return "authoritative game mode must contain exactly one OPZO_BodyIdentityComponent; found 0";
			case OPZO_StartupFailureCase.DUPLICATE_COMPONENT:
				return "authoritative game mode must contain exactly one OPZO_BodyIdentityComponent; found 2";
			case OPZO_StartupFailureCase.SHARES_BOTH_ZERO:
				return "relative gender shares are missing: configure global shares or at least one named selection policy";
			case OPZO_StartupFailureCase.SHARE_OUT_OF_RANGE:
				return "authored relative gender shares are invalid: MEN share must be an integer in [0, 1000000]";
			case OPZO_StartupFailureCase.SETTINGS_SCHEMA:
				return "profile settings schema or required members are invalid";
			case OPZO_StartupFailureCase.NO_CATALOGS:
				return "at least one consumer catalog must be configured";
			case OPZO_StartupFailureCase.DUPLICATE_CATALOG:
				return "catalog resource is registered more than once: " + VALID_CATALOG;
			case OPZO_StartupFailureCase.WRONG_CATALOG_ROOT:
				return "catalog could not be loaded or has the wrong root type: " + WRONG_ROOT_CATALOG;
			case OPZO_StartupFailureCase.CATALOG_SCHEMA:
				return "catalog schema is unsupported: " + INVALID_SCHEMA_CATALOG;
			case OPZO_StartupFailureCase.INVALID_GENDER:
				return "catalog " + INVALID_GENDER_CATALOG
					+ " profile 0 is invalid: gender must be MEN or WOMEN";
			case OPZO_StartupFailureCase.INVALID_PROFILE:
				return "catalog " + INVALID_PROFILE_CATALOG
					+ " profile 0 is invalid: profile ID is empty or exceeds 64 characters";
			case OPZO_StartupFailureCase.INVALID_RESOURCE:
				return "catalog " + INVALID_RESOURCE_CATALOG
					+ " profile 0 is invalid: head resource is empty, unresolved, or not a mesh-bearing entity prefab";
			case OPZO_StartupFailureCase.MEN_MISSING_ZERO_SHARE:
				return "MEN has no applicable profiles";
			case OPZO_StartupFailureCase.SETTINGS_NON_INTEGER:
				return "profile settings relative gender shares are invalid: MEN share must be an integer in [0, 1000000]";
			case OPZO_StartupFailureCase.WRONG_RESOURCE_KIND:
				return "catalog " + WRONG_RESOURCE_KIND_CATALOG
					+ " profile 0 is invalid: head resource is empty, unresolved, or not a mesh-bearing entity prefab";
		}

		return "";
	}
}

[ComponentEditorProps(
	category: "GameScripted/OnePointZeroOne/Testing",
	description: "Authors one deliberate startup-preflight failure for the negative validation suite."
)]
class OPZO_StartupFailureFixtureComponentClass : OPZO_TestBodyIdentityComponentClass
{
}

class OPZO_StartupFailureFixtureComponent : OPZO_TestBodyIdentityComponent
{
	static const string INVALID_SETTINGS_PATH =
		"$profile:OPZO-startup-invalid-settings-schema.json";
	static const string NON_INTEGER_SETTINGS_PATH =
		"$profile:OPZO-startup-invalid-settings-non-integer.json";

	[Attribute(
		"2",
		UIWidgets.ComboBox,
		"Startup failure case authored by this fixture.",
		"",
		ParamEnumArray.FromEnum(OPZO_StartupFailureCase)
	)]
	protected OPZO_StartupFailureCase m_eFailureCase;

	override void OnPostInit(IEntity owner)
	{
		PrepareFixture(owner);
		super.OnPostInit(owner);
	}

	OPZO_StartupFailureCase GetStartupFailureCase()
	{
		return m_eFailureCase;
	}

	int GetBoundConnectionCountForTesting()
	{
		return GetBoundPlayerConnectionCount();
	}

	protected void PrepareFixture(IEntity owner)
	{
		DefaultMenShare = 101;
		DefaultWomenShare = 100;
		UseProfileSettingsOverride = false;
		ProfileSettingsPath = INVALID_SETTINGS_PATH;
		Catalogs = {};
		Catalogs.Insert(CreateRegistration(
			OPZO_StartupFailureExpectations.VALID_CATALOG
		));

		switch (m_eFailureCase)
		{
			case OPZO_StartupFailureCase.SHARES_BOTH_ZERO:
				DefaultMenShare = 0;
				DefaultWomenShare = 0;
				break;

			case OPZO_StartupFailureCase.SHARE_OUT_OF_RANGE:
				DefaultMenShare = 1000001;
				break;

			case OPZO_StartupFailureCase.SETTINGS_SCHEMA:
				UseProfileSettingsOverride = true;
				WriteInvalidSettingsSchema(owner);
				break;

			case OPZO_StartupFailureCase.NO_CATALOGS:
				Catalogs.Clear();
				break;

			case OPZO_StartupFailureCase.DUPLICATE_CATALOG:
				Catalogs.Insert(CreateRegistration(
					OPZO_StartupFailureExpectations.VALID_CATALOG
				));
				break;

			case OPZO_StartupFailureCase.WRONG_CATALOG_ROOT:
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.WRONG_ROOT_CATALOG
					)
				);
				break;

			case OPZO_StartupFailureCase.CATALOG_SCHEMA:
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.INVALID_SCHEMA_CATALOG
					)
				);
				break;

			case OPZO_StartupFailureCase.INVALID_GENDER:
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.INVALID_GENDER_CATALOG
					)
				);
				break;

			case OPZO_StartupFailureCase.INVALID_PROFILE:
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.INVALID_PROFILE_CATALOG
					)
				);
				break;

			case OPZO_StartupFailureCase.INVALID_RESOURCE:
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.INVALID_RESOURCE_CATALOG
					)
				);
				break;

			case OPZO_StartupFailureCase.MEN_MISSING_ZERO_SHARE:
				DefaultMenShare = 0;
				DefaultWomenShare = 1;
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.WOMEN_ONLY_CATALOG
					)
				);
				break;

			case OPZO_StartupFailureCase.SETTINGS_NON_INTEGER:
				UseProfileSettingsOverride = true;
				ProfileSettingsPath = NON_INTEGER_SETTINGS_PATH;
				WriteNonIntegerSettings(owner);
				break;

			case OPZO_StartupFailureCase.WRONG_RESOURCE_KIND:
				Catalogs.Set(
					0,
					CreateRegistration(
						OPZO_StartupFailureExpectations.WRONG_RESOURCE_KIND_CATALOG
					)
				);
				break;
		}
	}

	protected OPZO_BodyIdentityCatalogRegistration CreateRegistration(
		ResourceName catalog)
	{
		OPZO_BodyIdentityCatalogRegistration registration =
			new OPZO_BodyIdentityCatalogRegistration();
		registration.Catalog = catalog;
		return registration;
	}

	protected void WriteInvalidSettingsSchema(IEntity owner)
	{
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (rpl && rpl.IsProxy())
			return;

		OPZO_RuntimeSettings settings = new OPZO_RuntimeSettings();
		settings.schemaVersion = "2";
		settings.genderShares.MEN = 101;
		settings.genderShares.WOMEN = 100;
		if (!settings.SaveToFile(INVALID_SETTINGS_PATH))
		{
			PrintFormat(
				"OnePointZeroOne StartupValidation: FIXTURE_ERROR case='settings-schema' reason='could not write invalid settings fixture'",
				level: LogLevel.ERROR
			);
		}
	}

	protected void WriteNonIntegerSettings(IEntity owner)
	{
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (rpl && rpl.IsProxy())
			return;

		string json =
			"{\"schemaVersion\":\"1\",\"genderShares\":{\"MEN\":1.5,\"WOMEN\":1}}";
		FileHandle file =
			FileIO.OpenFile(NON_INTEGER_SETTINGS_PATH, FileMode.WRITE);
		if (!file)
		{
			PrintFormat(
				"OnePointZeroOne StartupValidation: FIXTURE_ERROR case='settings-non-integer' reason='could not open invalid settings fixture for writing'",
				level: LogLevel.ERROR
			);
			return;
		}

		file.Write(json, json.Length());
		file.Close();
	}
}

[ComponentEditorProps(
	category: "GameScripted/OnePointZeroOne/Testing",
	description: "Checks one real fail-closed startup result against the negative-suite expectation table."
)]
class OPZO_StartupFailureValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class OPZO_StartupFailureValidationComponent : SCR_BaseGameModeComponent
{
	static const int MAX_ATTEMPTS = 5;

	[Attribute(
		"0",
		UIWidgets.ComboBox,
		"Expected startup failure case.",
		"",
		ParamEnumArray.FromEnum(OPZO_StartupFailureCase)
	)]
	protected OPZO_StartupFailureCase m_eFailureCase;

	protected int m_iAttempts;
	protected bool m_bFinished;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		Evaluate(owner);
	}

	protected void Evaluate(IEntity owner)
	{
		if (m_bFinished)
			return;

		ref array<Managed> components = {};
		int componentCount =
			owner.FindComponents(OPZO_BodyIdentityComponent, components);
		int expectedCount =
			OPZO_StartupFailureExpectations.GetExpectedComponentCount(
				m_eFailureCase
			);
		string expectedReason =
			OPZO_StartupFailureExpectations.GetExpectedReason(m_eFailureCase);
		string actualReason;
		bool serviceReady;
		int acceptedConnections;

		if (componentCount == 0 || componentCount > 1)
		{
			actualReason = string.Format(
				"authoritative game mode must contain exactly one OPZO_BodyIdentityComponent; found %1",
				componentCount
			);
		}
		else
		{
			OPZO_BodyIdentityComponent service =
				OPZO_BodyIdentityComponent.Cast(components[0]);
			if (!service || service.GetStartupError().IsEmpty())
			{
				Retry(owner);
				return;
			}

			actualReason = service.GetStartupError();
			serviceReady = service.IsReady();

			OPZO_StartupFailureFixtureComponent fixture =
				OPZO_StartupFailureFixtureComponent.Cast(service);
			if (fixture)
			{
				acceptedConnections =
					fixture.GetBoundConnectionCountForTesting();
				if (fixture.GetStartupFailureCase() != m_eFailureCase)
				{
					Fail("fixture and expectation case do not match");
					return;
				}
			}
		}

		if (componentCount != expectedCount)
		{
			Fail(string.Format(
				"expected componentCount=%1 actual=%2",
				expectedCount,
				componentCount
			));
			return;
		}

		if (actualReason != expectedReason)
		{
			Fail(string.Format(
				"expectedReason='%1' actualReason='%2'",
				expectedReason,
				actualReason
			));
			return;
		}

		if (serviceReady)
		{
			Fail("invalid service reached READY");
			return;
		}

		if (acceptedConnections != 0)
		{
			Fail(string.Format(
				"invalid service accepted boundConnections=%1",
				acceptedConnections
			));
			return;
		}

		m_bFinished = true;
		PrintFormat(
			"OnePointZeroOne StartupValidation: PASS case='%1' reason='%2' componentCount=%3 serviceReady=0 acceptedConnections=0 shutdownExpected=1",
			OPZO_StartupFailureExpectations.GetCaseName(m_eFailureCase),
			actualReason,
			componentCount
		);
	}

	protected void Retry(IEntity owner)
	{
		m_iAttempts++;
		if (m_iAttempts >= MAX_ATTEMPTS || !GetGame())
		{
			Fail("startup rejection was not observable before the bounded retry limit");
			return;
		}

		GetGame().GetCallqueue().CallLater(Evaluate, 0, false, owner);
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		PrintFormat(
			"OnePointZeroOne StartupValidation: FAIL case='%1' reason='%2'",
			OPZO_StartupFailureExpectations.GetCaseName(m_eFailureCase),
			reason,
			level: LogLevel.ERROR
		);
	}
}
