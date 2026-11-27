//! Catalina Boat Mixer - Check
//! ===========================
//!
//! Engine checks of a boat in its free-drive world, run on a dedicated server or in Workbench Play.
//! The game mode creates the authored acceptance check (or the diagnostic named by the runner)
//! on the first frame and runs it every frame until
//! it ends. Every check calms the sea, asking a Nobody's Sea controller in the world for its calm
//! state too, finds the boat by its helm, waits CALM_SECONDS and runs its
//! cases, each logging one CBMC event=case line with result PASS or FAIL. A check ends with one
//! line: CBMC event=done with the overall result, or CBMC event=failed when it could not run.
//!
//! Deck acceptance reads a CBM_DeckTestComponent authored in the world. Other diagnostics read
//! the runner's existing -cbmc<Key>=<value> arguments from the boat config.
class CBMC_Check
{
	//! Seconds from the sea calm to the first case, enough for the server's ocean to fall flat.
	static const float CALM_SECONDS = 20;
	//! The boat's floating depth is the mean over this last part of the calm.
	static const float FLOAT_WINDOW_SECONDS = 5;
	static const float WAIT_BOAT_SECONDS = 60;
	//! The WMO sea state a Nobody's Sea controller is asked for: calm.
	static const int CALM_SEA_STATE = 0;

	protected static ref array<IEntity> s_aWatchedCharacters;

	protected string m_sName;
	protected BaseWorld m_World;
	protected IEntity m_Boat;
	protected CBM_HelmComponent m_Helm;
	protected ResourceName m_Prefab;
	protected ResourceName m_CharacterPrefab;
	protected ResourceName m_OceanMaterial;
	protected float m_fCalmWindSpeed;
	//! The ocean material's own OceanWindSpeed, written back when the check ends.
	protected float m_fAuthoredWindSpeed;
	protected ref Material m_Ocean;
	protected bool m_bSeaWritten;
	//! The world's Nobody's Sea controller, which the calm asked for its calm state.
	protected NS_SeaStateComponent m_Sea;
	//! The sea state the controller held before the calm, given back when the check ends; -1 when
	//! it had none yet.
	protected int m_iSeaCode = -1;

	protected float m_fStart = -1;
	protected float m_fBegin = -1;
	protected float m_fFloatDepthSum;
	protected int m_iFloatDepthSamples;
	//! Depth of the boat's centre of mass below the water at the end of the calm.
	protected float m_fFloatDepth;

	//! The captain's door and its model-space entry and exit points. -1 when the boat has none.
	protected int m_iHelmDoor = -1;
	protected vector m_vHelmDoorEntry;
	protected vector m_vHelmDoorExit;

	protected int m_iPassed;
	protected int m_iFailed;
	protected bool m_bFinished;
	//! Bound scenarios are concurrent parts; only their parent emits the session's done event.
	protected CBM_DeckTestComponent m_Settings;

	//------------------------------------------------------------------------------------------------
	//! The check -cbmCheck names, or null for a name no check has. A new check adds its case here.
	static CBMC_Check Create(string name, CBM_DeckTestComponent settings = null)
	{
		array<string> names = {"beach", "deck", "helm", "spawnpoint", "shots", "flooding", "flood-override", "overtopping", "held-wreck", "engine-flood", "fuel", "runway", "compass", "movement", "reverse-key"};
		array<typename> checks = {CBMC_BeachCheck, CBMC_DeckCheck, CBMC_HelmCheck, CBMC_SpawnPointCheck, CBMC_ShotsCheck, CBMC_FloodingCheck, CBMC_FloodOverrideCheck, CBMC_OvertoppingCheck, CBMC_HeldWreckCheck, CBMC_EngineFloodCheck, CBMC_FuelCheck, CBMC_RunwayCheck, CBMC_CompassCheck, CBMC_MovementCheck, CBMC_ReverseKeyCheck};
		names.Insert("hull-flood");
		checks.Insert(CBMC_HullFloodingCheck);
		names.Insert("damage");
		checks.Insert(CBMC_DamageCheck);
		names.Insert("heli-load");
		checks.Insert(CBMC_HeliLoadCheck);
		names.Insert("spring-scale");
		checks.Insert(CBMC_SpringScaleCheck);
		names.Insert("wheel-frame");
		checks.Insert(CBMC_WheelFrameCheck);
		names.Insert("deck-frame");
		checks.Insert(CBMC_DeckFrameCheck);
		names.Insert("deck-drive");
		checks.Insert(CBMC_DeckDriveCheck);
		names.Insert("deck-lock");
		checks.Insert(CBMC_DeckLockCheck);
		names.Insert("physics-block");
		checks.Insert(CBMC_PhysicsBlockCheck);
		names.Insert("deck-world");
		checks.Insert(CBMC_DeckWorldCheck);
		names.Insert("deck-bench");
		checks.Insert(CBMC_DeckBenchCheck);
		names.Insert("deck-mp");
		checks.Insert(CBMC_DeckMpCheck);
		names.Insert("deck-bots");
		checks.Insert(CBMC_DeckBotsCheck);
		names.Insert("deck-helicopters");
		checks.Insert(CBMC_DeckHelicoptersCheck);
		names.Insert("deck-arrivals");
		checks.Insert(CBMC_DeckArrivalsCheck);
		names.Insert("penetration");
		checks.Insert(CBMC_PenetrationCheck);
		names.Insert("sequence");
		checks.Insert(CBMC_SequenceCheck);
		names.Insert("route-preview");
		checks.Insert(CBMC_RoutePredictionCheck);
		names.Insert("helm-mp");
		checks.Insert(CBMC_HelmMpCheck);
		int index = names.Find(name);
		if (index < 0)
			return null;

		CBMC_Check check = CBMC_Check.Cast(checks[index].Spawn());
		string springScenario;
		if (name == "spring-scale" && System.GetCLIParam("cbmcSpringScenario", springScenario) && springScenario == "cargo")
			check = new CBMC_DeckCargoCheck();
		check.m_sName = name;
		check.m_Settings = settings;
		return check;
	}

	//------------------------------------------------------------------------------------------------
	//! Deck acceptance is selected in Workbench. Other diagnostics retain their existing runner.
	static CBM_DeckTestComponent DeckSettings()
	{
		return CBM_DeckTestComponent.Find(GetGame().GetWorld());
	}

	protected CBM_DeckTestComponent GetDeckSettings()
	{
		if (m_Settings)
			return m_Settings;
		return DeckSettings();
	}

	bool IsFinished() { return m_bFinished; }

	protected void IncludeResult(CBMC_Check check)
	{
		m_iPassed += check.m_iPassed;
		m_iFailed += check.m_iFailed;
		if (check.m_iPassed == 0 && check.m_iFailed == 0)
			m_iFailed++;
	}

	static string SelectedName()
	{
		CBM_DeckTestComponent settings = DeckSettings();
		if (settings && !settings.CheckName().IsEmpty())
			return settings.CheckName();
		string name;
		System.GetCLIParam("cbmCheck", name);
		return name;
	}

	static bool IsRequested()
	{
		return !SelectedName().IsEmpty();
	}

	//------------------------------------------------------------------------------------------------
	static void Log(string line)
	{
		Print("CBMC " + line, LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	//! Characters whose contacts and damage the damage manager logs.
	static bool IsWatched(IEntity character)
	{
		return s_aWatchedCharacters && s_aWatchedCharacters.Contains(character);
	}

	//------------------------------------------------------------------------------------------------
	//! "x,y,z" as a vector; missing components are 0.
	static vector ParseVector(string text)
	{
		array<string> parts = {};
		text.Split(",", parts, true);
		vector parsed;
		for (int axis = 0; axis < 3 && axis < parts.Count(); axis++)
		{
			parsed[axis] = parts[axis].ToFloat();
		}

		return parsed;
	}

	//------------------------------------------------------------------------------------------------
	//! "x,y,z;x,y,z" as a list of vectors.
	static void ParseVectors(string text, notnull array<vector> vectors)
	{
		array<string> parts = {};
		text.Split(";", parts, true);
		foreach (string part : parts)
		{
			vectors.Insert(ParseVector(part));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the check also runs on clients. A check that drives a client overrides it.
	bool RunsOnClients() { return false; }
	//! Whether this client runs it: by default only the deck actor's. A check every client runs overrides it.
	bool RunsOnThisClient() { return RunsOnClients() && CBM_DeckViewRecorderComponent.IsActor(); }

	//! Reported in place of a phase once a client's part has ended, passed or not.
	static const int CLIENT_ENDED = -2;

	protected void ReportClientPhase(int phase)
	{
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		RplComponent replication = RplComponent.Cast(m_Boat.FindComponent(RplComponent));
		if (player && replication)
			player.CBMC_ReportPhase(replication.Id(), phase);
	}

	//------------------------------------------------------------------------------------------------
	void Frame(IEntity gameMode, float timeSlice)
	{
		if (m_bFinished)
			return;

		m_World = gameMode.GetWorld();
		float now = m_World.GetWorldTime() / 1000;
		if (m_fStart < 0)
		{
			m_fStart = now;
			if (!ReadArguments() || !ReadCheckArguments())
				return;

			CalmSea();
			if (m_bFinished)
				return;
		}

		if (!m_Boat && !FindBoat())
		{
			if (now - m_fStart >= GetWaitBoatSeconds())
				Fail("no_boat");

			return;
		}

		if (m_fBegin < 0)
		{
			float sinceStart = now - m_fStart;
			float calmSeconds = GetCalmSeconds();
			if (sinceStart >= calmSeconds - FLOAT_WINDOW_SECONDS)
				SampleFloatDepth();

			if (sinceStart < calmSeconds)
				return;

			if (m_iFloatDepthSamples > 0)
				m_fFloatDepth = m_fFloatDepthSum / m_iFloatDepthSamples;

			m_fBegin = now;
			Log(string.Format("event=begin check=%1 float_depth=%2 samples=%3", m_sName, m_fFloatDepth, m_iFloatDepthSamples));
			Begin();
			return;
		}

		if (!CBM_DeckViewRecorderComponent.PlayersReady())
		{
			m_fBegin += timeSlice;
			return;
		}
		Update(now - m_fBegin, timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	//! Seconds from the sea calm to Begin; less on a machine whose own sea need not fall flat.
	protected float GetCalmSeconds()
	{
		return CALM_SECONDS;
	}

	protected float GetWaitBoatSeconds() { return WAIT_BOAT_SECONDS; }

	//------------------------------------------------------------------------------------------------
	//! Reads the check's own arguments. \return false after failing the check
	protected bool ReadCheckArguments()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Runs once, when the calm ends.
	protected void Begin()
	{
	}

	//------------------------------------------------------------------------------------------------
	//! Runs every frame after Begin. \param t seconds since Begin
	protected void Update(float t, float timeSlice)
	{
	}

	//------------------------------------------------------------------------------------------------
	//! Reads a -cbmc<Key>=<value> argument, failing the check when it is missing.
	bool RequireArgument(string name, out string value)
	{
		if (System.GetCLIParam(name, value))
			return true;

		Fail("missing_argument name=" + name);
		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected bool ReadArguments()
	{
		CBM_DeckTestComponent settings = GetDeckSettings();
		if (settings && !settings.CheckName().IsEmpty())
		{
			m_Prefab = settings.m_sShipPrefab;
			m_CharacterPrefab = settings.m_sCharacter;
			m_OceanMaterial = settings.m_sOceanMaterial;
			m_fCalmWindSpeed = settings.m_fCalmWindSpeed;
			return true;
		}
		string text;
		if (!RequireArgument("cbmcPrefab", text))
			return false;

		m_Prefab = text;
		if (!RequireArgument("cbmcCharacter", text))
			return false;

		m_CharacterPrefab = text;
		if (!RequireArgument("cbmcOceanMaterial", text))
			return false;

		m_OceanMaterial = text;
		if (!RequireArgument("cbmcCalmWindSpeed", text))
			return false;

		m_fCalmWindSpeed = text.ToFloat();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Reads the material's class from its resource without loading it as a material. Loading
	//! another class, such as the ocean surface material, through the material API fails with
	//! "Material cannot create clone", and the first call on the handle it returns crashes.
	static bool IsOceanSimulation(ResourceName material)
	{
		Resource resource = Resource.Load(material);
		if (!resource || !resource.IsValid())
			return false;

		BaseContainer container = resource.GetResource().ToBaseContainer();
		if (!container)
			return false;

		return container.GetClassName() == "OceanSimulation";
	}

	//------------------------------------------------------------------------------------------------
	//! Writes the calm wind speed into the ocean simulation material. The authored value comes
	//! from the material's own resource, since the material API only writes. A Nobody's Sea
	//! controller writes its own waves over the material, so it is asked for its calm state first.
	//! Its calm template is Everon's authored sea with a calm wind, so a check that writes the
	//! authored wind back afterwards still gets the authored waves.
	protected void CalmSea()
	{
		if (!IsOceanSimulation(m_OceanMaterial))
		{
			Fail("ocean_material_not_simulation material=" + m_OceanMaterial);
			return;
		}

		// The resource must outlive the container read from it.
		Resource resource = Resource.Load(m_OceanMaterial);
		BaseContainer authored = resource.GetResource().ToBaseContainer();
		float authoredWindSpeed;
		if (!authored.Get("OceanWindSpeed", authoredWindSpeed))
		{
			Fail("ocean_material_without_wind material=" + m_OceanMaterial);
			return;
		}

		m_fAuthoredWindSpeed = authoredWindSpeed;
		CalmSeaController();
		m_Ocean = Material.GetOrLoadMaterial(m_OceanMaterial, 0);
		// SetParam with a name the material lacks crashes the engine instead of returning false.
		if (m_Ocean && m_Ocean.GetParamIndex("OceanWindSpeed") >= 0)
			m_bSeaWritten = m_Ocean.SetParam("OceanWindSpeed", m_fCalmWindSpeed);

		Log(string.Format("event=sea material=%1 calm_wind=%2 authored_wind=%3 written=%4", m_OceanMaterial, m_fCalmWindSpeed, m_fAuthoredWindSpeed, m_bSeaWritten));
	}

	//------------------------------------------------------------------------------------------------
	//! Asks the world's Nobody's Sea controller, where it has one, for its calm state at once. Only
	//! the authority's controller takes requests; clients receive its sea.
	protected void CalmSeaController()
	{
		if (Replication.IsClient())
			return;

		array<IEntity> active = {};
		m_World.GetActiveEntities(active);
		foreach (IEntity entity : active)
		{
			m_Sea = NS_SeaStateComponent.Cast(entity.FindComponent(NS_SeaStateComponent));
			if (m_Sea)
				break;
		}

		if (!m_Sea)
			return;

		m_iSeaCode = m_Sea.GetTargetSeaState();
		bool calmed = m_Sea.SetSeaState(CALM_SEA_STATE, 0);
		Log(string.Format("event=sea_state check=%1 code=%2 previous=%3 accepted=%4", m_sName, CALM_SEA_STATE, m_iSeaCode, calmed));
	}

	//------------------------------------------------------------------------------------------------
	//! Restores the sea and lets go of the helm, however the check ends.
	protected void End()
	{
		m_bFinished = true;
		// The server stops waiting for a client whose part has ended.
		if (Replication.IsClient() && m_Boat)
			ReportClientPhase(CLIENT_ENDED);
		if (m_bSeaWritten)
			m_Ocean.SetParam("OceanWindSpeed", m_fAuthoredWindSpeed);

		m_bSeaWritten = false;
		// The controller's own sea state comes back over the authored wind.
		if (m_Sea && m_iSeaCode >= 0)
			m_Sea.SetSeaState(m_iSeaCode, 0);

		m_Sea = null;
		if (m_Helm)
		{
			m_Helm.ReleaseHelm();
			m_Helm.EndOriginalThrottle();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Authored acceptance requires the unique selected flight deck. Other checks use a physical helm.
	protected bool FindBoat()
	{
		CBM_DeckTestComponent settings = GetDeckSettings();
		if (settings && !settings.CheckName().IsEmpty())
		{
			m_Boat = CBM_FlightDeckComponent.FindShip(m_World, settings);
			if (!m_Boat)
				return false;
			m_Helm = CBM_HelmComponent.Cast(m_Boat.FindComponent(CBM_HelmComponent));
			if (!m_Helm || !m_Boat.GetPhysics())
			{
				Fail("configured_ship_requires_helm_and_physics");
				return false;
			}
			ReadHelmDoor();
			return true;
		}
		CBM_HelmComponent found;
		bool inherits;
		array<CBM_HelmComponent> helms = CBM_HelmComponent.CBMC_GetHelms();
		foreach (CBM_HelmComponent helm : helms)
		{
			IEntity owner = helm.GetOwner();
			if (!owner.GetPhysics())
				continue;

			if (InheritsPrefab(owner, m_Prefab))
			{
				found = helm;
				inherits = true;
				break;
			}

			if (!found)
				found = helm;
		}

		if (!found)
			return false;

		m_Helm = found;
		m_Boat = found.GetOwner();
		Log(string.Format("event=boat entity=%1 inherits_config_prefab=%2 origin=%3 helms=%4", m_Boat.GetName(), inherits, m_Boat.GetOrigin(), helms.Count()));
		ReadHelmDoor();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether an entity is the prefab or inherits it. A world-placed entity's own prefab data is
	//! its instance in the layer, which names no resource; its ancestors do.
	static bool InheritsPrefab(IEntity entity, ResourceName prefab)
	{
		EntityPrefabData data = entity.GetPrefabData();
		if (!data)
			return false;

		BaseContainer container = data.GetPrefab();
		while (container)
		{
			if (container.GetResourceName().GetPath() == prefab.GetPath())
				return true;

			container = container.GetAncestor();
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected BaseCompartmentSlot GetPilotSlot()
	{
		CarControllerComponent controller = CarControllerComponent.Cast(m_Boat.FindComponent(CarControllerComponent));
		if (!controller)
			return null;

		return controller.GetPilotCompartmentSlot();
	}

	//------------------------------------------------------------------------------------------------
	//! Reads the captain's door from the pilot compartment and logs it with the helm_door action
	//! context, where players find the get-in action.
	protected void ReadHelmDoor()
	{
		SCR_BaseCompartmentManagerComponent compartments = SCR_BaseCompartmentManagerComponent.Cast(m_Boat.FindComponent(SCR_BaseCompartmentManagerComponent));
		BaseCompartmentSlot pilot = GetPilotSlot();
		array<int> doors = {};
		if (pilot)
			pilot.GetAvailableDoorIndices(doors);

		CompartmentDoorInfo door;
		if (compartments && !doors.IsEmpty())
			door = compartments.GetDoorInfo(doors[0]);

		if (door)
		{
			m_iHelmDoor = doors[0];
			vector point[4];
			door.GetEntryPointInfo().GetModelTransform(point);
			m_vHelmDoorEntry = point[3];
			door.GetExitPointInfo().GetModelTransform(point);
			m_vHelmDoorExit = point[3];
		}

		ActionsManagerComponent actions = ActionsManagerComponent.Cast(m_Boat.FindComponent(ActionsManagerComponent));
		UserActionContext context;
		if (actions)
			context = actions.GetContext("helm_door");

		vector contextPoint[4];
		if (context)
			context.GetTransformationModel(contextPoint);

		Log(string.Format("event=helm_door door=%1 entry=%2 exit=%3 context=%4 context_point=%5", m_iHelmDoor, m_vHelmDoorEntry, m_vHelmDoorExit, context != null, contextPoint[3]));
	}

	//------------------------------------------------------------------------------------------------
	protected void SampleFloatDepth()
	{
		Physics physics = m_Boat.GetPhysics();
		vector center = m_Boat.CoordToParent(physics.GetCenterOfMass());
		float water;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, center[0], center[1], center[2], water))
			return;

		m_fFloatDepthSum += water - center[1];
		m_iFloatDepthSamples++;
	}

	//------------------------------------------------------------------------------------------------
	//! Spawns the check's character at a boat-local point, facing the boat's heading, and watches it.
	protected IEntity SpawnCharacter(vector local)
	{
		Resource resource = Resource.Load(m_CharacterPrefab);
		if (!resource || !resource.IsValid())
		{
			Fail("character_prefab_invalid prefab=" + m_CharacterPrefab);
			return null;
		}

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(Vector(m_Boat.GetAngles()[1], 0, 0), params.Transform);
		params.Transform[3] = m_Boat.CoordToParent(local);
		IEntity character = GetGame().SpawnEntityPrefab(resource, m_World, params);
		if (!character)
		{
			Fail("character_not_spawned prefab=" + m_CharacterPrefab);
			return null;
		}

		if (!s_aWatchedCharacters)
			s_aWatchedCharacters = {};

		s_aWatchedCharacters.Insert(character);
		return character;
	}

	//------------------------------------------------------------------------------------------------
	protected void Case(string caseName, bool pass, string details)
	{
		string result = "FAIL";
		if (pass)
		{
			result = "PASS";
			m_iPassed++;
		}
		else
		{
			m_iFailed++;
		}

		Log(string.Format("event=case check=%1 case=%2 result=%3 %4", m_sName, caseName, result, details));
	}

	//------------------------------------------------------------------------------------------------
	//! Ends the check with its overall result: PASS when at least one case ran and none failed.
	protected void Finish()
	{
		End();
		string result = "FAIL";
		if (m_iFailed == 0 && m_iPassed > 0)
			result = "PASS";

		string eventName = "done";
		if (m_Settings)
			eventName = "part_done";
		Log(string.Format("event=%1 check=%2 result=%3 passed=%4 failed=%5", eventName, m_sName, result, m_iPassed, m_iFailed));
	}

	//------------------------------------------------------------------------------------------------
	//! Ends a check that could not run.
	protected void Fail(string reason)
	{
		End();
		m_iFailed++;
		string eventName = "failed";
		if (m_Settings)
			eventName = "part_failed";
		Print("CBMC event=" + eventName + " check=" + m_sName + " reason=" + reason, LogLevel.ERROR);
	}
}

//! What a check reads off a character it watches: where it stands in the boat's frame, whether it
//! sits in a seat, whether the deck carries it, and whether it lives. A deleted character reads dead.
class CBMC_CharacterState
{
	vector m_vLocal;
	ECharacterLifeState m_eLife = ECharacterLifeState.DEAD;
	bool m_bSeated;
	bool m_bLinked;
	bool m_bRagdoll;
	float m_fHealth = -1;

	//------------------------------------------------------------------------------------------------
	static CBMC_CharacterState Read(IEntity character, IEntity boat)
	{
		CBMC_CharacterState state = new CBMC_CharacterState();
		ChimeraCharacter chimera = ChimeraCharacter.Cast(character);
		if (!chimera)
			return state;

		state.m_vLocal = boat.CoordToLocal(chimera.GetOrigin());
		CharacterControllerComponent controller = chimera.GetCharacterController();
		if (controller)
			state.m_eLife = controller.GetLifeState();

		CharacterAnimationComponent animation = chimera.GetAnimationComponent();
		if (animation)
		{
			state.m_bLinked = animation.PhysicsIsLinked();
			state.m_bRagdoll = animation.IsRagdollActive();
		}

		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(chimera.FindComponent(SCR_CompartmentAccessComponent));
		state.m_bSeated = access && access.IsInCompartment();
		SCR_CharacterDamageManagerComponent damage = SCR_CharacterDamageManagerComponent.Cast(chimera.GetDamageManager());
		if (damage)
			state.m_fHealth = damage.GetHealth();

		return state;
	}

	//------------------------------------------------------------------------------------------------
	bool IsAlive() { return m_eLife == ECharacterLifeState.ALIVE; }
	bool IsDead() { return m_eLife == ECharacterLifeState.DEAD; }

	//------------------------------------------------------------------------------------------------
	//! Whether the character stands within across metres of a boat-local point along the deck and
	//! within up metres of its height.
	bool IsNear(vector local, float across, float up)
	{
		vector offset = m_vLocal - local;
		float height = offset[1];
		offset[1] = 0;
		return offset.Length() <= across && Math.AbsFloat(height) <= up;
	}

	//------------------------------------------------------------------------------------------------
	string Describe()
	{
		return string.Format("life=%1 seated=%2 local=%3 linked=%4 ragdoll=%5 health=%6", typename.EnumToString(ECharacterLifeState, m_eLife), m_bSeated, m_vLocal, m_bLinked, m_bRagdoll, m_fHealth.ToString(-1, 1));
	}
}

//! Runs the selected check on the server, and on clients when the check asks to.
modded class SCR_BaseGameMode
{
	protected ref CBMC_Check m_CBMCCheck;
	protected bool m_bCBMCCheckRead;

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (!CBMC_Check.IsRequested())
			return;

		if (!m_bCBMCCheckRead)
		{
			m_bCBMCCheckRead = true;
			string name = CBMC_Check.SelectedName();
			if (!name.IsEmpty())
			{
				m_CBMCCheck = CBMC_Check.Create(name);
				if (!m_CBMCCheck)
					Print("CBMC event=failed check=" + name + " reason=unknown_check", LogLevel.ERROR);
			}
		}

		if (!m_CBMCCheck || (Replication.IsClient() && !m_CBMCCheck.RunsOnThisClient()))
			return;

		m_CBMCCheck.Frame(owner, timeSlice);
	}
}

//! Test seams on the helm: find boats, drive under a seated captain, hear the boat's contacts.
modded class CBM_HelmComponent
{
	int m_iCBMCClientPhase = -1;
	bool m_bCBMCClientEnded;
	[RplProp()]
	vector m_vCBMCReference;

	void CBMC_SetReference(vector place)
	{
		m_vCBMCReference = place;
		Replication.BumpMe();
	}

	[RplProp()]
	protected int m_iCBMCPhase = -1;

	int CBMC_GetCheckPhase()
	{
		return m_iCBMCPhase;
	}

	void CBMC_SetCheckPhase(int phase)
	{
		if (!CBMC_Check.IsRequested() || Replication.IsClient())
			return;
		m_iCBMCPhase = phase;
		Replication.BumpMe();
	}

	[RplProp()]
	protected bool m_bCBMCSteady;

	bool CBMC_IsSteady()
	{
		return m_bCBMCSteady;
	}

	//! The server's answer to whether the ship holds its speed; clients time their steps by it.
	void CBMC_SetSteady(bool steady)
	{
		if (steady == m_bCBMCSteady || Replication.IsClient())
			return;
		m_bCBMCSteady = steady;
		Replication.BumpMe();
	}

	protected static ref array<CBM_HelmComponent> s_aCBMCHelms;
	//------------------------------------------------------------------------------------------------
	static array<CBM_HelmComponent> CBMC_GetHelms()
	{
		if (!s_aCBMCHelms)
			s_aCBMCHelms = {};

		return s_aCBMCHelms;
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!CBMC_Check.IsRequested() || SCR_Global.IsEditMode())
			return;

		CBMC_GetHelms().Insert(this);
		SetEventMask(owner, EntityEvent.CONTACT);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		if (CBMC_Check.IsRequested() && s_aCBMCHelms)
			s_aCBMCHelms.RemoveItem(this);

		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	override protected bool IsCaptainSeated()
	{
		if (CBMC_Check.IsRequested() && CBMC_Beaching.s_bDriveUnderCaptain)
			return false;

		return super.IsCaptainSeated();
	}

	//------------------------------------------------------------------------------------------------
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		super.EOnContact(owner, other, contact);
		if (CBMC_Check.IsRequested())
		{
			CBMC_Beaching.RecordContact(owner, other, contact);
			CBMC_DeckCheck.RecordContact(owner, other, contact);
			CBMC_FloodingCheck.RecordContact(owner, other);
			CBMC_HeldWreckCheck.RecordContact(owner, other, contact);
		}
	}
}

//! Client acknowledgements schedule checks; each peer still judges its own observations.
modded class SCR_PlayerController
{
	void CBMC_ReportPhase(RplId boat, int phase)
	{
		Rpc(CBMC_RpcReportPhase, boat, phase);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBMC_RpcReportPhase(RplId boat, int phase)
	{
		if (!CBMC_Check.IsRequested())
			return;
		if (!GetControlledEntity())
			return;
		RplComponent replication = RplComponent.Cast(Replication.FindItem(boat));
		if (!replication)
			return;
		CBM_HelmComponent helm = CBM_HelmComponent.Find(replication.GetEntity());
		if (helm && phase == CBMC_Check.CLIENT_ENDED)
			helm.m_bCBMCClientEnded = true;
		else if (helm)
			helm.m_iCBMCClientPhase = phase;
	}
}

//! Measured motion, independent of the throttle and rudder orders.
class CBMC_ManeuverWatch
{
	float MinimumSpeed = float.MAX;
	float Degrees;
	float MinimumYaw = float.MAX;
	int Samples;
	protected float m_fHeading;
	protected float m_fWindowAt = -1;
	protected float m_fWindowDegrees;

	void Sample(IEntity boat)
	{
		float heading = boat.GetAngles()[1];
		if (Samples > 0)
		{
			float change = heading - m_fHeading;
			if (change > 180) change -= 360;
			if (change < -180) change += 360;
			Degrees += change;
		}
		m_fHeading = heading;
		MinimumSpeed = Math.Min(MinimumSpeed, vector.Dot(boat.GetPhysics().GetVelocity(), boat.GetTransformAxis(2)));
		float now = boat.GetWorld().GetWorldTime() / 1000;
		if (m_fWindowAt < 0) m_fWindowAt = now;
		if (now - m_fWindowAt >= 0.25)
		{
			MinimumYaw = Math.Min(MinimumYaw, Math.AbsFloat(Degrees - m_fWindowDegrees) / (now - m_fWindowAt));
			m_fWindowDegrees = Degrees;
			m_fWindowAt = now;
		}
		Samples++;
	}

	bool Passed(float speed, float turn = 10)
	{
		return Samples > 60 && MinimumSpeed >= speed && MinimumYaw >= 0.5 && Math.AbsFloat(Degrees) >= turn;
	}

	string Describe()
	{
		return string.Format("minimum_speed_mps=%1 heading_change_deg=%2 minimum_yaw_dps=%3 samples=%4", MinimumSpeed, Degrees, MinimumYaw, Samples);
	}
}

//! Observe native collision audio during the empty moving-deck check without suppressing it.
modded class SCR_ImpactEffectComponent
{
	override protected void PlayImpactSoundOffset(SCR_EImpactSoundEvent eventIndex, vector offset, int surface, float collisionDM)
	{
		if (CBMC_Check.IsRequested())
			CBMC_DeckCheck.RecordImpactSound(GetOwner(), GetOwner().CoordToParent(offset), collisionDM);
		super.PlayImpactSoundOffset(eventIndex, offset, surface, collisionDM);
	}
}

//! Logs a watched character's contacts (filter verdict, relative speed), fall and collision damage.
modded class SCR_CharacterDamageManagerComponent
{
	//------------------------------------------------------------------------------------------------
	override bool FilterContact(IEntity owner, IEntity other, Contact contact)
	{
		bool pass = super.FilterContact(owner, other, contact);
		if (!CBMC_Check.IsRequested() || !CBMC_Check.IsWatched(owner))
			return pass;

		float relative = contact.GetRelativeNormalVelocityBefore();
		if (pass || Math.AbsFloat(relative) > 1)
		{
			string otherName = "null";
			if (other)
				otherName = other.ClassName();

			string linkedTo = "none";
			CharacterAnimationComponent animation = ChimeraCharacter.Cast(owner).GetAnimationComponent();
			if (animation && animation.PhysicsIsLinked() && animation.GetLinkedEntity())
				linkedTo = animation.GetLinkedEntity().GetRootParent().ClassName();
			else if (animation && animation.PhysicsIsLinked())
				linkedTo = "unnamed";
			CBMC_Check.Log(string.Format("event=character_contact character=%1 other=%2 relative=%3 falling_vehicle=%4 pass=%5 normal=%6 linked_to=%7", owner, otherName, relative.ToString(-1, 3), IsFallingVehicle(owner, other, contact), pass, contact.Normal, linkedTo));
		}

		return pass;
	}

	//------------------------------------------------------------------------------------------------
	override void OnHandleFallDamage(EFallDamageType fallDamageType, vector velocityVector)
	{
		if (CBMC_Check.IsRequested() && CBMC_Check.IsWatched(GetOwner()))
			CBMC_Check.Log(string.Format("event=character_fall character=%1 type=%2 speed=%3", GetOwner(), typename.EnumToString(EFallDamageType, fallDamageType), velocityVector.Length().ToString(-1, 2)));

		super.OnHandleFallDamage(fallDamageType, velocityVector);
	}

	//------------------------------------------------------------------------------------------------
	override protected void ApplyCollisionDamage(IEntity other, vector collisionPosition, float damageValue)
	{
		if (CBMC_Check.IsRequested() && CBMC_Check.IsWatched(GetOwner()))
		{
			string otherName = "null";
			if (other)
				otherName = other.ClassName();

			CBMC_Check.Log(string.Format("event=character_collision_damage character=%1 other=%2 damage=%3", GetOwner(), otherName, damageValue.ToString(-1, 1)));
		}

		super.ApplyCollisionDamage(other, collisionPosition, damageValue);
	}
}
