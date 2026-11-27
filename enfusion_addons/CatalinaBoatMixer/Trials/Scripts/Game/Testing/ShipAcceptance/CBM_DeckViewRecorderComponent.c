[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer/Ship Acceptance", description: "Records, every frame, where this machine draws the ship with a flight deck, the bodies on its deck, the camera and the player's character. Goes on an entity of its own in the world, which every machine loads.")]
class CBM_DeckViewRecorderComponentClass : ScriptComponentClass
{
}

//! On the server and on every client, writes each frame's drawn transforms of the ship with a flight
//! deck, every body standing on its deck, the camera and the local player's character to
//! $profile:CBM_DeckView/<machine>_<unix time>.csv. A frame is written once its last placement is done,
//! at PostFrame. The first row "T,<settle seconds>,<observe seconds>,<standing seconds>,<expected bodies>"
//! records the world's Workbench timing for the offline gate. "K,<min x,y,z>,<max x,y,z>"
//! records the deck measurement envelope. Rows: "F,<world ms>,<frame seconds>"
//! starts a frame; "W,<tick ms>" records its wall clock; optional "S,<after seconds>,<freeze ms>"
//! authors one client stall and "H,<start tick ms>,<end tick ms>" follows the last pre-stall frame;
//! optional "M,<mode>,<baseline>,<captain>,<recovery>,<speed>,<plateau>,<spread>,<turn>" authors a
//! maneuver; "D,<stage>,<owned>,<seated>,<speed>,<throttle>,<steering>,<server ms>" records its state;
//! "B,<name>,<bounds min>,<bounds max>" gives an entity's local bounds once;
//! "E,<name>,<origin>,<right>,<up>,<forward>" gives an entity's world transform in the frame;
//! "C,<degrees>" follows the camera's and gives its vertical field of view; "P,<server now>,<newest
//! pose>,<lag read>,<lag>,<drawn moment>,<wall tick>,<sample before>,<sample after>,<clock step>" gives playback in ms,
//! relative to its base except the wall tick. The lag read can be empty. "V,<on deck>,<relative speed>,
//! <bob degrees>,<bob metres>" measures the head-bob added by the character camera. The
//! ship is named @ship, the camera @camera and the player's character @player; a body is named by its
//! prefab and the whole metres across and along the deck it was first found at, since a client's copies
//! of replicated entities carry no names. A body near a metre's edge can take a neighbouring name on
//! another machine.
//! @player_link records the character's local physical transform in its native, upright parent.
//! A,1 marks impact-sound capture; I,<world ms>,<body>,<server ms> records a native sound callback.
//! J adds normal closing speed and velocity change for a locally simulated deck collision.
//! Q,<sea code>,<straight seconds>,<transition seconds> and N,<target>,<wind>,<amplitude>,<rebuilt state> describe rough-sea maneuvers.
//! L,<server ms>,<player>,<mask> records collision-layer changes at the physics hooks.
//!
//! A client creates its copy of the ship from the prefab when it replicates, without the world's
//! edits to it, so the recorder sits on an entity of its own that every machine loads from the world.
class CBM_DeckViewRecorderComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Write what this machine draws each frame to $profile:CBM_DeckView, on the server and on every client.")]
	protected bool m_bRecord;

	[Attribute("5", UIWidgets.Slider, "Seconds to settle after the full deck, moving ship and client player are ready, before judging motion.", "5 60 1")]
	protected float m_fSettleSeconds;
	[Attribute("20", UIWidgets.Slider, "Seconds of client motion required after settling. The automatic launcher ends after this window is recorded. Increase for a soak run.", "10 600 1")]
	protected float m_fObserveSeconds;
	[Attribute("10", UIWidgets.Slider, "Minimum seconds the client player must stand still within the observation window.", "1 600 1")]
	protected float m_fStandingSeconds;
	[Attribute("1", UIWidgets.EditBox, "Number of deck bodies that must arrive before recording. Match the selected ship fixture.")]
	protected int m_iExpectedBodies;
	[Attribute("2.5", UIWidgets.Slider, "Minimum ship speed across the water before recording starts, in metres a second. Zero also records the setup at rest.", "0 10 0.1")]
	protected float m_fMinimumSpeed;
	[Attribute("1", UIWidgets.EditBox, "Player ID that drives scripted actions and receives the deliberate stall. Other clients observe.")]
	protected int m_iActorPlayerId;
	[Attribute("0", UIWidgets.EditBox, "For interaction checks, wait for this many deployed players before starting. Zero keeps the ordinary single-client checks.")]
	protected int m_iRequiredPlayers;

	[Attribute("0", UIWidgets.CheckBox, "Stress test: stall the connected client's game thread once while the dedicated server continues. Use the CBM_DeckClientFreeze scenario for the automatic check.")]
	protected bool m_bFreezeClient;
	[Attribute("10", UIWidgets.Slider, "Earliest recording time for the client stall. With a maneuver, wait for the ship to turn. Leave ten seconds afterwards for recovery.", "7 590 1")]
	protected float m_fFreezeAfterSeconds;
	[Attribute("1100", UIWidgets.Slider, "Real milliseconds to stall the client's game thread once. No frames or script RPCs are processed during this interval.", "100 3000 100")]
	protected int m_iFreezeMilliseconds;

	static const float SEARCH_SECONDS = 2;
	static const float FLUSH_SECONDS = 1;
	static const float MIN_BODY_KG = 50;
	static const string FOLDER = "$profile:CBM_DeckView";

	protected static ref array<CBM_DeckViewRecorderComponent> s_aRecorders;

	protected string m_sPath;
	protected IEntity m_Ship;
	protected CBM_DeckTestComponent m_Settings;
	protected CBM_DeckManeuverComponent m_Maneuver;
	protected ref array<IEntity> m_aBodies = {};
	protected ref array<string> m_aNames = {};
	protected ref array<string> m_aLines = {};
	protected ref set<string> m_aBounded = new set<string>();
	protected ref map<int, int> m_mPeerLayers = new map<int, int>();
	protected float m_fSearchedAt = -1;
	protected float m_fFlushedAt = -1;
	protected float m_fStartedAt = -1;
	protected float m_fMeasurementAt = -1;
	protected bool m_bWindowComplete;
	protected float m_fManeuverCompleteAt = -1;
	protected bool m_bClientFrozen;
	protected float m_fPreviousHeading;
	protected float m_fWaitLoggedAt = -5;

	static int ActorPlayerId()
	{
		if (s_aRecorders && !s_aRecorders.IsEmpty())
			return s_aRecorders[0].m_iActorPlayerId;
		return 1;
	}

	static bool IsActor()
	{
		PlayerController player = GetGame().GetPlayerController();
		return player && player.GetPlayerId() == ActorPlayerId();
	}

	static bool PlayersReady()
	{
		int required;
		if (s_aRecorders && !s_aRecorders.IsEmpty())
			required = s_aRecorders[0].m_iRequiredPlayers;
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		int deployed;
		foreach (int id : players)
		{
			if (manager.GetPlayerControlledEntity(id))
				deployed++;
		}
		return deployed >= required;
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || !m_bRecord)
			return;
		CBM_DeckTestComponent scenario = CBM_DeckTestComponent.Cast(owner.FindComponent(CBM_DeckTestComponent));
		if (scenario && !scenario.IsSelectedScenario())
			return;

		if (!s_aRecorders)
			s_aRecorders = {};

		foreach (CBM_DeckViewRecorderComponent recorder : s_aRecorders)
		{
			if (recorder && recorder.GetOwner() && recorder.GetOwner().GetWorld() == owner.GetWorld())
			{
				Print("CBM_DECK_VIEW event=record_settings_failed: only one recorder may write a world's deck session", LogLevel.FATAL);
				GetGame().RequestClose();
				return;
			}
		}

		s_aRecorders.Insert(this);
		m_Maneuver = CBM_DeckManeuverComponent.Cast(owner.FindComponent(CBM_DeckManeuverComponent));
		if (m_Maneuver && !m_Maneuver.IsEnabled())
			m_Maneuver = null;
	}

	//------------------------------------------------------------------------------------------------
	static void ApplyCaptainControls()
	{
		if (!s_aRecorders)
			return;
		foreach (CBM_DeckViewRecorderComponent recorder : s_aRecorders)
		{
			if (recorder && recorder.m_Maneuver)
				recorder.m_Maneuver.ApplyCaptainControls();
		}
	}

	static void RecordAll(World world, float timeSlice)
	{
		if (!s_aRecorders)
			return;

		foreach (CBM_DeckViewRecorderComponent recorder : s_aRecorders)
		{
			if (recorder && recorder.GetOwner() && recorder.GetOwner().GetWorld() == world)
				recorder.Record(recorder.GetOwner(), world, timeSlice);
		}
	}

	// Suppression can start and finish between rendered frames.
	static void RecordPeerCollisions(World world)
	{
		if (!s_aRecorders || RplSession.Mode() != RplMode.Client)
			return;
		ChimeraWorld peerWorld = GetGame().GetWorld();
		PlayerManager manager = GetGame().GetPlayerManager();
		array<int> players = {};
		manager.GetPlayers(players);
		foreach (CBM_DeckViewRecorderComponent recorder : s_aRecorders)
		{
			if (!recorder || recorder.m_sPath.IsEmpty() || recorder.GetOwner().GetWorld() != world)
				continue;
			foreach (int id : players)
			{
				IEntity character = manager.GetPlayerControlledEntity(id);
				if (!character || character == SCR_PlayerController.GetLocalControlledEntity() || !character.GetPhysics())
					continue;
				int layers = character.GetPhysics().GetInteractionLayer();
				if (recorder.m_mPeerLayers.Contains(id) && recorder.m_mPeerLayers.Get(id) == layers)
					continue;
				recorder.m_mPeerLayers.Set(id, layers);
				recorder.m_aLines.Insert(string.Format("L,%1,%2,%3", peerWorld.GetServerTimestamp().DiffMilliseconds(null).ToString(-1, 2), id, layers));
			}
		}
	}

	static void RecordImpact(IEntity body, float closing = -1, float change = 0)
	{
		if (!s_aRecorders || !body)
			return;
		body = body.GetRootParent();
		foreach (CBM_DeckViewRecorderComponent recorder : s_aRecorders)
		{
			if (!recorder || recorder.m_sPath.IsEmpty() || recorder.GetOwner().GetWorld() != body.GetWorld())
				continue;
			int index = recorder.m_aBodies.Find(body);
			string name = "@ship";
			if (index >= 0)
				name = recorder.m_aNames[index];
			else if (body != recorder.m_Ship)
				continue;
			string kind = "I";
			if (closing >= 0)
				kind = "J";
			ChimeraWorld world = GetGame().GetWorld();
			string row = string.Format("%1,%2,%3,%4", kind, world.GetWorldTime(), name, world.GetServerTimestamp().DiffMilliseconds(null));
			if (closing >= 0)
				row += string.Format(",%1,%2", closing, change);
			recorder.m_aLines.Insert(row);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void Record(IEntity owner, World world, float timeSlice)
	{
		if (!m_Settings)
			m_Settings = CBM_DeckTestComponent.Find(world);
		if (!m_Settings)
		{
			Print("CBM_DECK_VIEW event=record_settings_failed: recorder requires Deck Test configuration", LogLevel.FATAL);
			GetGame().RequestClose();
			return;
		}
		if (!m_Ship)
		{
			m_Ship = CBM_FlightDeckComponent.FindShip(world);
			if (!m_Ship)
				return;
		}

		float now = world.GetWorldTime() / 1000;
		if (m_fSearchedAt < 0 || now - m_fSearchedAt >= SEARCH_SECONDS)
		{
			m_fSearchedAt = now;
			vector centre = (m_Settings.m_vSearchMin + m_Settings.m_vSearchMax) * 0.5;
			float radius = vector.Distance(m_Settings.m_vSearchMin, m_Settings.m_vSearchMax) * 0.5;
			world.QueryEntitiesBySphere(m_Ship.CoordToParent(centre), radius, AddBody);
		}

		// Loading time is not observation time. Start once the scene needed by every case exists.
		// Keep recording after completion so a manual session or longer soak is judged in full.
		if (m_sPath.IsEmpty())
		{
			if (!Ready() || !Open())
				return;

			m_fStartedAt = now;
			m_fPreviousHeading = m_Ship.GetAngles()[1];
		}

		m_aLines.Insert(string.Format("F,%1,%2", world.GetWorldTime().ToString(-1, 2), timeSlice.ToString(-1, 5)));
		m_aLines.Insert(string.Format("W,%1", System.GetTickCount()));
		if (m_Maneuver)
		{
			m_Maneuver.Advance(m_Ship, now - m_fStartedAt, m_fSettleSeconds);
			m_aLines.Insert(m_Maneuver.Sample(m_Ship));
		}
		if (m_fMeasurementAt < 0 && (!m_Maneuver || m_Maneuver.IsSeaReady()))
			m_fMeasurementAt = now;
		Line("@ship", m_Ship);
		ChimeraWorld peerWorld = GetGame().GetWorld();
		m_aLines.Insert(string.Format("R,%1", peerWorld.GetServerTimestamp().DiffMilliseconds(null).ToString(-1, 2)));
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		foreach (int id : players)
		{
			IEntity character = manager.GetPlayerControlledEntity(id);
			if (!character)
				continue;
			RplComponent replication = RplComponent.Cast(character.FindComponent(RplComponent));
			if (!replication)
				continue;
			Line(string.Format("@peer%1", id), character);
			CBMC_CharacterState state = CBMC_CharacterState.Read(character, m_Ship);
			if (state.m_bSeated)
			{
				CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
				IEntity vehicle = access.GetCompartment().GetVehicle();
				RplComponent vehicleReplication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
				if (vehicleReplication)
				{
					string vehicleName = string.Format("@peer%1_vehicle_%2", id, vehicleReplication.Id());
					Line(vehicleName, vehicle);
					if (!m_aBodies.Contains(vehicle))
						RecordTyres(vehicleName, vehicle);
				}
			}
			int layers;
			if (character.GetPhysics())
				layers = character.GetPhysics().GetInteractionLayer();
			m_aLines.Insert(string.Format("G,%1,%2,%3,%4,%5,%6,%7", id, replication.Id(), state.m_bLinked, state.m_bSeated, state.IsAlive(), state.m_fHealth, layers));
		}
		foreach (int index, IEntity body : m_aBodies)
		{
			if (body)
			{
				Line(m_aNames[index], body);
				RecordTyres(m_aNames[index], body);
			}
		}

		CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(m_Ship.FindComponent(CBM_ShipPlaybackComponent));
		if (playback && playback.IsPlaying())
			m_aLines.Insert(playback.DescribeClock());

		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras && cameras.CurrentCamera())
		{
			Line("@camera", cameras.CurrentCamera());
			m_aLines.Insert(string.Format("C,%1", cameras.CurrentCamera().GetVerticalFOV().ToString(-1, 3)));
		}

		PlayerController player = GetGame().GetPlayerController();
		if (player && player.GetControlledEntity())
		{
			// Observe the actor instead of measuring off-screen animation throttling.
			if (CBMC_Check.IsRequested() && !IsActor())
			{
				IEntity actor = manager.GetPlayerControlledEntity(ActorPlayerId());
				ChimeraCharacter observer = ChimeraCharacter.Cast(player.GetControlledEntity());
				if (actor && observer)
				{
					vector direction = vector.Direction(observer.GetOrigin(), actor.GetOrigin());
					CharacterAnimationComponent observerAnimation = observer.GetAnimationComponent();
					if (observerAnimation.PhysicsIsLinked())
					{
						// Linked heading belongs to the upright physical parent's frame.
						vector parent[4];
						observerAnimation.PhysicsGetParentTransform(parent);
						direction = Vector(vector.Dot(direction, parent[0]), vector.Dot(direction, parent[1]), vector.Dot(direction, parent[2]));
					}
					observer.GetCharacterController().SetHeadingAngle(direction.ToYaw() * Math.DEG2RAD, true);
				}
			}
			Line("@player", player.GetControlledEntity());
			CharacterAnimationComponent animation = CharacterAnimationComponent.Cast(player.GetControlledEntity().FindComponent(CharacterAnimationComponent));
			if (animation && animation.PhysicsIsLinked())
			{
				vector transform[4];
				animation.PhysicsGetTransformLS(transform);
				PoseLine("@player_link", transform);
				animation.PhysicsGetParentTransform(transform);
				PoseLine("@player_parent", transform);
			}
			SCR_CharacterCameraHandlerComponent camera = SCR_CharacterCameraHandlerComponent.Cast(player.GetControlledEntity().FindComponent(SCR_CharacterCameraHandlerComponent));
			if (camera)
			{
				string viewSample = camera.CBMC_TakeDeckViewSample(m_Ship);
				if (!viewSample.IsEmpty())
					m_aLines.Insert(viewSample);
			}
		}

		if (m_fFlushedAt < 0 || now - m_fFlushedAt >= FLUSH_SECONDS)
		{
			m_fFlushedAt = now;
			Flush();
		}

		float heading = m_Ship.GetAngles()[1];
		float turn = Math.AbsFloat(heading - m_fPreviousHeading);
		m_fPreviousHeading = heading;
		if (m_bFreezeClient && !m_bClientFrozen && RplSession.Mode() == RplMode.Client && IsActor() && now - m_fStartedAt >= m_fFreezeAfterSeconds)
		{
			if (!m_Maneuver || Math.Min(turn, 360 - turn) > 3 * timeSlice)
				FreezeClient();
		}

		// Leave one complete flush beyond the requested window: the reader drops a partial last frame.
		if (m_Maneuver && m_Maneuver.IsComplete() && m_fManeuverCompleteAt < 0)
			m_fManeuverCompleteAt = now;
		bool maneuverComplete = !m_Maneuver || (m_fManeuverCompleteAt >= 0 && now - m_fManeuverCompleteAt >= FLUSH_SECONDS);
		if (!m_bWindowComplete && maneuverComplete && m_fMeasurementAt >= 0 && now - m_fMeasurementAt >= m_fSettleSeconds + m_fObserveSeconds + FLUSH_SECONDS)
		{
			Flush();
			m_bWindowComplete = true;
			Print(string.Format("CBM_DECK_VIEW event=window_complete settle_seconds=%1 observe_seconds=%2 standing_seconds=%3", m_fSettleSeconds, m_fObserveSeconds, m_fStandingSeconds), LogLevel.NORMAL);
		}
	}

	//------------------------------------------------------------------------------------------------
//! Intentionally block only this client's game thread, just as a long frame would. Runtime Enforce
	//! has no Sleep; the bounded loop uses wall time, not the simulation clock which is stopped here.
	//! Flush both sides of the pause so a failed recovery still leaves the actual disturbance on disk.
	protected void FreezeClient()
	{
		m_bClientFrozen = true;
		Flush();
		Print(string.Format("CBM_DECK_VIEW event=freeze_begin requested_ms=%1", m_iFreezeMilliseconds), LogLevel.NORMAL);
		int start = System.GetTickCount();
		while (System.GetTickCount() - start < m_iFreezeMilliseconds)
		{
		}
		int finish = System.GetTickCount();
		m_aLines.Insert(string.Format("H,%1,%2", start, finish));
		Flush();
		Print(string.Format("CBM_DECK_VIEW event=freeze_end actual_ms=%1", finish - start), LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	protected bool Ready()
	{
		float speed;
		if (m_Ship.GetPhysics())
		{
			vector velocity = m_Ship.GetPhysics().GetVelocity();
			velocity[1] = 0;
			speed = velocity.Length();
		}

		bool playerReady = true;
		if (RplSession.Mode() == RplMode.Client)
		{
			PlayerController player = GetGame().GetPlayerController();
			CameraManager cameras = GetGame().GetCameraManager();
			playerReady = player && player.GetControlledEntity() && cameras && cameras.CurrentCamera();
		}

		if (m_aBodies.Count() >= m_iExpectedBodies && speed >= m_fMinimumSpeed && playerReady)
			return true;

		float now = GetOwner().GetWorld().GetWorldTime() / 1000;
		if (now - m_fWaitLoggedAt >= 5)
		{
			m_fWaitLoggedAt = now;
			Print(string.Format("CBM_DECK_VIEW event=waiting bodies=%1 expected=%2 speed=%3 minimum_speed=%4 player_ready=%5", m_aBodies.Count(), m_iExpectedBodies, speed, m_fMinimumSpeed, playerReady), LogLevel.NORMAL);
		}
		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected bool Open()
	{
		if (m_Maneuver && !m_Maneuver.ValidSettings())
		{
			Print("CBM_DECK_VIEW event=record_settings_failed: invalid maneuver settings", LogLevel.FATAL);
			GetGame().RequestClose();
			return false;
		}
		if (m_fSettleSeconds < 5 || m_fObserveSeconds < 10 || m_fStandingSeconds <= 0 || m_fStandingSeconds > m_fObserveSeconds - 1 || m_iExpectedBodies < 1 || m_fMinimumSpeed < 0 || m_iActorPlayerId < 1 || m_iRequiredPlayers < 0)
		{
			Print("CBM_DECK_VIEW event=record_settings_failed: require Settle >= 5, Observe >= 10, 0 < Standing <= Observe - 1, Expected Bodies >= 1, Minimum Speed >= 0, Actor Player ID >= 1 and Required Players >= 0", LogLevel.FATAL);
			GetGame().RequestClose();
			return false;
		}

		if (m_bFreezeClient && (m_iFreezeMilliseconds < 100 || m_iFreezeMilliseconds > 3000 || m_fFreezeAfterSeconds < m_fSettleSeconds + 2 || m_fFreezeAfterSeconds > m_fSettleSeconds + m_fObserveSeconds - 10))
		{
			Print("CBM_DECK_VIEW event=record_settings_failed: freeze requires 100..3000 milliseconds, two judged seconds before it and ten seconds after it", LogLevel.FATAL);
			GetGame().RequestClose();
			return false;
		}

		string machine = "local";
		if (RplSession.Mode() == RplMode.Dedicated)
			machine = "server";
		else if (RplSession.Mode() == RplMode.Client)
			machine = "client";

		FileIO.MakeDirectory(FOLDER);
		string path = string.Format("%1/%2_%3.csv", FOLDER, machine, System.GetUnixTime());
		FileHandle file = FileIO.OpenFile(path, FileMode.WRITE);
		if (!file)
		{
			Print(string.Format("CBM_DECK_VIEW event=record_open_failed path=%1: switch Record off on the selected scenario entity, or free the profile folder", path), LogLevel.FATAL);
			GetGame().RequestClose();
			s_aRecorders.RemoveItem(this);
			return false;
		}

		file.WriteLine(string.Format("T,%1,%2,%3,%4", m_fSettleSeconds, m_fObserveSeconds, m_fStandingSeconds, m_iExpectedBodies));
		file.WriteLine(string.Format("K,%1,%2", Text(m_Settings.m_vMeasureMin, 4), Text(m_Settings.m_vMeasureMax, 4)));
		file.WriteLine("A,1");
		if (m_bFreezeClient && (RplSession.Mode() != RplMode.Client || IsActor()))
			file.WriteLine(string.Format("S,%1,%2", m_fFreezeAfterSeconds, m_iFreezeMilliseconds));
		if (m_Maneuver)
			file.WriteLine(m_Maneuver.Settings());
		file.Close();
		m_sPath = path;
		Print(string.Format("CBM_DECK_VIEW event=record path=%1 actor=%2 required_players=%3", path, m_iActorPlayerId, m_iRequiredPlayers), LogLevel.NORMAL);
		if (RplSession.Mode() == RplMode.Client)
			Print(string.Format("CBM_DECK_VIEW event=player id=%1", GetGame().GetPlayerController().GetPlayerId()), LogLevel.NORMAL);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddBody(IEntity entity)
	{
		if (entity == m_Ship || entity.GetParent() || m_aBodies.Contains(entity) || ChimeraCharacter.Cast(entity))
			return true;

		Physics physics = entity.GetPhysics();
		if (!physics || (!Vehicle.Cast(entity) && (!physics.IsDynamic() || physics.GetMass() < MIN_BODY_KG)))
			return true;

		vector local = m_Ship.CoordToLocal(entity.GetOrigin());
		for (int axis = 0; axis < 3; axis++)
		{
			if (local[axis] < m_Settings.m_vSearchMin[axis] || local[axis] > m_Settings.m_vSearchMax[axis])
				return true;
		}

		string prefab = "body";
		if (entity.GetPrefabData())
			prefab = FilePath.StripExtension(FilePath.StripPath(entity.GetPrefabData().GetPrefabName()));

		int across = Math.Round(local[0]);
		int along = Math.Round(local[2]);
		string name = string.Format("%1_x%2_z%3", prefab, across, along);
		if (m_aNames.Contains(name))
		{
			Print(string.Format("CBM_DECK_VIEW event=record_name_taken name=%1: two deck bodies stand within a metre of each other", name), LogLevel.FATAL);
			GetGame().RequestClose();
			return false;
		}

		m_aBodies.Insert(entity);
		m_aNames.Insert(name);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void Line(string name, IEntity entity)
	{
		if (!m_aBounded.Contains(name))
		{
			m_aBounded.Insert(name);
			vector mins, maxs;
			entity.GetBounds(mins, maxs);
			m_aLines.Insert(string.Format("B,%1,%2,%3", name, Text(mins, 4), Text(maxs, 4)));
		}

		vector transform[4];
		entity.GetWorldTransform(transform);
		PoseLine(name, transform);
	}

	//! Record the native skid-sound inputs on every peer, including the driver's ownership changes.
	protected void RecordTyres(string name, IEntity body)
	{
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(body.FindComponent(VehicleWheeledSimulation));
		if (!simulation)
			return;
		SignalsManagerComponent signals = SignalsManagerComponent.Cast(body.FindComponent(SignalsManagerComponent));
		int count;
		float slip, physical;
		for (int wheel = 0; wheel < simulation.WheelCount(); wheel++)
		{
			physical = Math.Max(physical, Math.Max(Math.AbsFloat(simulation.WheelGetLateralSlip(wheel)), Math.AbsFloat(simulation.WheelGetLongitudinalSlip(wheel))));
			if (!signals)
				continue;
			array<string> names = {"latslip" + wheel, "longSlip" + wheel};
			foreach (string signalName : names)
			{
				int signal = signals.FindSignal(signalName);
				if (signal < 0)
					continue;
				count++;
				slip = Math.Max(slip, Math.AbsFloat(signals.GetSignalValue(signal)));
			}
		}
		RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
		m_aLines.Insert(string.Format("Y,%1,%2,%3,%4,%5,%6,%7", name, simulation.WheelCount(), count, slip, physical, simulation.GetSpeedKmh(), replication && replication.IsOwner())
			+ string.Format(",%1,%2,%3", simulation.GetThrottle(), simulation.GetBrake(), simulation.IsHandbrakeOn()));
	}

	protected void PoseLine(string name, vector transform[4])
	{
		m_aLines.Insert(string.Format("E,%1,%2,%3,%4,%5", name, Text(transform[3], 4), Text(transform[0], 6), Text(transform[1], 6), Text(transform[2], 6)));
	}

	//------------------------------------------------------------------------------------------------
	//! Axes take 6 decimals: at 4, rounding alone moves a point 100 m out along them by up to 1 cm.
	protected static string Text(vector value, int decimals)
	{
		return string.Format("%1,%2,%3", value[0].ToString(-1, decimals), value[1].ToString(-1, decimals), value[2].ToString(-1, decimals));
	}

	//------------------------------------------------------------------------------------------------
	protected void Flush()
	{
		if (m_aLines.IsEmpty() || m_sPath.IsEmpty())
			return;

		FileHandle file = FileIO.OpenFile(m_sPath, FileMode.APPEND);
		if (!file)
		{
			Print(string.Format("CBM_DECK_VIEW event=record_write_failed path=%1", m_sPath), LogLevel.FATAL);
			GetGame().RequestClose();
			return;
		}

		foreach (string line : m_aLines)
		{
			file.WriteLine(line);
		}

		file.Close();
		m_aLines.Clear();
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		Flush();
		if (s_aRecorders)
			s_aRecorders.RemoveItem(this);

		super.OnDelete(owner);
	}
}

modded class SCR_ImpactEffectComponent
{
	override void OnImpact(notnull IEntity other, float impulse, vector impactPosition, vector impactNormal, GameMaterial mat, vector velocityBefore = vector.Zero, vector velocityAfter = vector.Zero)
	{
		if (m_bCBMDeckImpact && !CBM_IsRemoteDeckProxy())
		{
			vector normal = impactNormal.Normalized();
			float closing = Math.AbsFloat(vector.Dot(velocityBefore - m_vCBMImpactFrame, normal));
			float change = Math.AbsFloat(vector.Dot(velocityBefore - velocityAfter, normal));
			if (closing >= VELOCITY_IMPACT_THRESHOLD && change >= VELOCITY_IMPACT_THRESHOLD)
				CBM_DeckViewRecorderComponent.RecordImpact(GetOwner(), closing, change);
		}
		super.OnImpact(other, impulse, impactPosition, impactNormal, mat, velocityBefore, velocityAfter);
	}

	override protected void PlayImpactSoundOffset(SCR_EImpactSoundEvent eventIndex, vector offset, int surface, float collisionDM)
	{
		CBM_DeckViewRecorderComponent.RecordImpact(GetOwner());
		super.PlayImpactSoundOffset(eventIndex, offset, surface, collisionDM);
	}
}

//! The ship playback clock, for the recording.
modded class CBM_ShipPlaybackComponent
{
	//------------------------------------------------------------------------------------------------
	bool IsPlaying()
	{
		return m_bPlaying;
	}

	//------------------------------------------------------------------------------------------------
	string DescribeClock()
	{
		string read;
		if (m_bLagRead)
			read = m_fLagRead.ToString(-1, 2);

		float now = m_World.GetServerTimestamp().DiffMilliseconds(m_Base);
		int index;
		while (index + 2 < m_aTimes.Count() && m_aTimes[index + 1] <= m_fPlayback)
			index++;
		return string.Format("P,%1,%2,%3,%4,%5,%6,%7,%8,%9", now.ToString(-1, 2), m_aTimes[m_aTimes.Count() - 1].ToString(-1, 2), read, m_fLag.ToString(-1, 2), m_fPlayback.ToString(-1, 2), m_iLastTick, m_aTimes[index].ToString(-1, 2), m_aTimes[index + 1].ToString(-1, 2), m_fClockStep.ToString(-1, 6));
	}
}

//! The ship a recorder follows.
modded class CBM_FlightDeckComponent
{
	//------------------------------------------------------------------------------------------------
	static IEntity FindShip(World world, CBM_DeckTestComponent settings = null)
	{
		if (!s_aDecks)
			return null;
		if (!settings)
			settings = CBM_DeckTestComponent.Find(world);
		IEntity found;
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (!deck || !deck.GetOwner() || deck.GetOwner().GetWorld() != world)
				continue;
			IEntity ship = deck.GetOwner();
			if (settings && !CBMC_Check.InheritsPrefab(ship, settings.m_sShipPrefab))
				continue;
			if (found)
			{
				Print("CBM_DECK_VIEW event=record_settings_failed: target ship is ambiguous; use a distinct test prefab", LogLevel.FATAL);
				GetGame().RequestClose();
				return null;
			}
			found = ship;
		}
		return found;
	}

	protected ref array<IEntity> m_aCBMCAboard;

	//------------------------------------------------------------------------------------------------
	//! Delete every flight-deck ship that inherits none of the given prefabs, with the bodies on it.
	static void CBMC_RemoveShipsExcept(BaseWorld world, notnull array<ResourceName> used)
	{
		if (!s_aDecks)
			return;
		array<CBM_FlightDeckComponent> leaving = {};
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (!deck || !deck.GetOwner() || deck.GetOwner().GetWorld() != world)
				continue;
			bool keep;
			foreach (ResourceName prefab : used)
			{
				if (CBMC_Check.InheritsPrefab(deck.GetOwner(), prefab))
					keep = true;
			}
			if (!keep)
				leaving.Insert(deck);
		}
		foreach (CBM_FlightDeckComponent other : leaving)
			other.CBMC_RemoveWithBodies();
	}

	protected void CBMC_RemoveWithBodies()
	{
		IEntity ship = GetOwner();
		m_aCBMCAboard = {};
		vector mins, maxs;
		ship.GetWorldBounds(mins, maxs);
		maxs[1] = maxs[1] + 20;
		ship.GetWorld().QueryEntitiesByAABB(mins, maxs, CBMC_AddAboard, null, EQueryEntitiesFlags.ALL);
		Print(string.Format("CBM_DECK_VIEW event=other_ship_removed ship=%1 bodies=%2", ship.GetName(), m_aCBMCAboard.Count()), LogLevel.NORMAL);
		foreach (IEntity body : m_aCBMCAboard)
			SCR_EntityHelper.DeleteEntityAndChildren(body);
		SCR_EntityHelper.DeleteEntityAndChildren(ship);
	}

	protected bool CBMC_AddAboard(IEntity entity)
	{
		IEntity root = entity.GetRootParent();
		if (root == GetOwner() || m_aCBMCAboard.Contains(root) || root.FindComponent(CBM_FlightDeckComponent))
			return true;
		Physics physics = root.GetPhysics();
		if (Vehicle.Cast(root) || (physics && physics.IsDynamic()))
			m_aCBMCAboard.Insert(root);
		return true;
	}
}

//! Records what each machine draws once the frame's placements are done.
modded class FireDamageSystem
{
	//------------------------------------------------------------------------------------------------
	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.FrameStart || args.GetPoint() == WorldSystemPoint.BeforeFixedFrame)
		{
			CBMC_DeckMpCheck.ApplyCarControls();
			CBMC_DeckInteraction.ApplyWalk(args.GetPoint() == WorldSystemPoint.FrameStart);
			CBM_DeckViewRecorderComponent.ApplyCaptainControls();
		}
		super.OnUpdatePoint(args);
		if (args.GetPoint() == WorldSystemPoint.BeforeFixedFrame || args.GetPoint() == WorldSystemPoint.BeforePhysics)
			CBM_DeckViewRecorderComponent.RecordPeerCollisions(GetWorld());
		if (args.GetPoint() == WorldSystemPoint.PostFrame)
		{
			CBMC_DeckMpCheck.RecordClientMotion();
			CBM_DeckViewRecorderComponent.RecordAll(GetWorld(), args.GetTimeSliceSeconds());
		}
	}
}
