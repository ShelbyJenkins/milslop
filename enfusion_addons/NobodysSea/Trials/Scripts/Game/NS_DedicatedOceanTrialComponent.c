[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Dedicated ocean investigation. Configure on NS_EveronSeaPlayground; the dedicated launchers enable it in an isolated copy of NS_OceanTest.")]
class NS_DedicatedOceanTrialComponentClass : ScriptComponentClass {}

class NS_DedicatedOceanTrialComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Enable the dedicated investigation in this world. The dedicated launchers enable their temporary world only.")]
	protected bool m_bRunDedicatedTrial;
	[Attribute("", UIWidgets.Auto, "Sea codes in run order. State 7 is the authored approximately 10 m H1/3 case. Each code gets a transition followed by a full hold.")]
	protected ref array<int> m_aSeaCodes;
	[Attribute("330", UIWidgets.EditBox, "Seconds held after each transition; analysis excludes the first 30 seconds. Detailed captures require 330; frame-only controls require 90.")]
	protected float m_fHoldSeconds;
	[Attribute("60", UIWidgets.EditBox, "Seconds for each transition after the first state.")]
	protected float m_fTransitionSeconds;
	[Attribute("2", UIWidgets.EditBox, "Real clients to launch and wait for before the sequence. Use two for actor and observer.")]
	protected int m_iClients;
	[Attribute("300", UIWidgets.EditBox, "Launcher frame cap on each peer. Keep fixed between performance comparisons and disable VSync in the game's graphics settings.")]
	protected int m_iMaxFps;
	[Attribute("1", UIWidgets.EditBox, "Pairs of original beach balls and heavy spheres. Increase for a matched population performance run.")]
	protected int m_iSpherePairs;
	[Attribute("1", UIWidgets.CheckBox, "Record water and subject poses as well as frame times. Disable for an instrumentation-cost control.")]
	protected bool m_bDetailedCapture;
	[Attribute("1", UIWidgets.CheckBox, "Use the existing float height smoother. Disable only for the paired diagnostic control.")]
	protected bool m_bSmoothFloats;
	[Attribute("1", UIWidgets.CheckBox, "Use precise server ship playback, including the captain. Disable only for the native-playback control.")]
	protected bool m_bExactShips;
	[Attribute("0", UIWidgets.ComboBox, "Initial placement of each deployed player. Respawn repeats the placement. Captain mode seats player 1; the other player starts on deck.", enums: {new ParamEnum("Dock", "0"), new ParamEnum("Swimming", "1"), new ParamEnum("Large ship deck", "2"), new ParamEnum("Large ship captain and deck", "3")})]
	protected int m_iPlayerStart;
	[Attribute("0 17.2 0", UIWidgets.Coords, "Player position in the large ship's local coordinates for deck starts.")]
	protected vector m_vDeckStart;
	[Attribute("0", UIWidgets.EditBox, "Initial scripted throttle on both ships, -1 to 1. A seated captain takes over normally.")]
	protected float m_fThrottle;
	[Attribute("0", UIWidgets.EditBox, "Initial scripted rudder on both ships, -1 to 1.")]
	protected float m_fRudder;
	[Attribute("0 0 6100", UIWidgets.Coords, "Lower-left corner of the fixed offshore 8 by 8 probe grid. Span is read from the controller's ocean material.")]
	protected vector m_vProbeOrigin;

	[RplProp()] protected ref array<RplId> m_aIds = {};
	[RplProp()] protected ref array<string> m_aLabels = {};
	[RplProp()] protected int m_iPhase = -1;
	[RplProp()] protected float m_fHoldAt;
	[RplProp()] protected bool m_bComplete;
	protected static NS_DedicatedOceanTrialComponent s_Trial;
	protected NS_SeaStateComponent m_Sea;
	protected ref array<IEntity> m_aPlaced = {};
	protected ref map<IEntity, vector> m_Raw = new map<IEntity, vector>();
	protected ref array<string> m_WaterRows = {};
	protected ref array<string> m_MotionRows = {};
	protected ref array<string> m_FrameRows = {};
	protected float m_fNextWater;
	protected float m_fNextFlush;
	protected float m_fSpan;
	protected int m_iSeenPhase = -2;
	protected bool m_bOpened;
	protected bool m_bFailed;
	protected bool m_bHelmSet;
	protected float m_fSpawnedAt;
	protected IEntity m_LargeShip;
	protected IEntity m_LocalPlayer;
	protected float m_fPlayerReadyAt;
	static const string FOLDER = "$profile:NSOceanTrial";
	static const ResourceName LARGE_SHIP = "{ADE1A1DE00000020}Prefabs/Vehicles/Boats/HMAS_Adelaide/CBM_HMASAdelaide.et";

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || !m_bRunDedicatedTrial)
			return;
		float minimumHold = 90;
		if (m_bDetailedCapture) minimumHold = 330;
		if (s_Trial || !m_aSeaCodes || m_aSeaCodes.IsEmpty() || m_fHoldSeconds < minimumHold || m_fTransitionSeconds < 0 || m_iClients < 1 || m_iClients > 2 || m_iSpherePairs < 1 || m_iSpherePairs > 500 || m_iPlayerStart < 0 || m_iPlayerStart > 3 || Math.AbsFloat(m_fThrottle) > 1 || Math.AbsFloat(m_fRudder) > 1)
		{
			Fail("invalid_configuration");
			return;
		}
		foreach (int code : m_aSeaCodes)
		{
			if (code < 0 || code > 9) { Fail("invalid_sea_code"); return; }
		}
		s_Trial = this;
		m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
		if (!m_Sea) { Fail("sea_controller_missing"); return; }
		GetGame().GetCallqueue().Call(Start);
	}

	protected void Start()
	{
		BaseWorld world = GetOwner().GetWorld();
		ResourceName simulation, surface;
		if (!NS_OceanMaterialBinding.GetWorldSource(world, simulation, surface)) { Fail("ocean_material_unknown"); return; }
		Resource resource = Resource.Load(simulation);
		if (!resource || !resource.IsValid()) { Fail("ocean_material_missing"); return; }
		BaseContainer material = resource.GetResource().ToBaseContainer();
		if (!material || !material.Get("OceanPatchSize", m_fSpan) || m_fSpan <= 0) { Fail("ocean_patch_unknown"); return; }
		if (!Replication.IsClient())
		{
			for (int pair = 0; pair < m_iSpherePairs; pair++)
			{
				vector point = Vector(1220 + Math.Mod(pair, 10) * 3, 1, 7070 - Math.Floor(pair / 10) * 3);
				Spawn("ball_" + pair, "{635BA10C871CEBD7}Prefabs/Props/NS_BeachBall.et", point);
				point[2] = point[2] - 1.5;
				Spawn("heavy_" + pair, "{5DE79DB943C1AB08}Prefabs/Props/NS_HeavyFloatSphere.et", point);
			}
			Spawn("ai", "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", "1232 -1 7055");
			Spawn("small_ship", "{B4B6956EA386C127}Prefabs/Vehicles/Boats/Montique/Montique.et", "1160 1 7070");
			m_LargeShip = Spawn("large_ship", LARGE_SHIP, "1100 1 6930");
			m_fSpawnedAt = world.GetWorldTime() * 0.001;
			Replication.BumpMe();
		}
		string waterHeader = "server_ms,world_ms,phase,hold_at_s";
		for (int probe = 0; probe < 64; probe++) waterHeader += ",h" + probe;
		Open("water.csv", waterHeader);
		Open("motion.csv", "server_ms,world_ms,phase,label,hook,x,y,z,yaw,pitch,roll,vx,vy,vz,water_m,wet,swimming,health,role,owner_proxy,simulation,active,playback_ms,surface_eligible,raw_x,raw_y,raw_z,bow_water_m,stern_water_m,raw_valid,query_displace_x,query_height,query_displace_z,ship_local_x,ship_local_y,ship_local_z,seated");
		Open("frames.csv", "server_ms,phase,tick_ms,engine_dt_s,dynamic_bodies,target_code,shown_correction,wind,amplitude,flash_time");
		Open("phases.csv", "server_ms,phase,code,hold_at_s,complete,detailed,sphere_pairs,clients,exact_ships,smooth_floats,probe_x,probe_z,probe_span_m");
		m_bOpened = true;
		Print(string.Format("NS_OCEAN event=ready client=%1 subjects=%2", Replication.IsClient(), m_aIds.Count()), LogLevel.NORMAL);
	}

	protected IEntity Spawn(string label, ResourceName prefab, vector point)
	{
		IEntity entity = NS_TrialUtils.SpawnPrefab(prefab, GetOwner().GetWorld(), point);
		if (!entity) { Fail("spawn_" + label); return null; }
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!rpl) { Fail("replication_" + label); return null; }
		m_aLabels.Insert(label);
		m_aIds.Insert(rpl.Id());
		return entity;
	}

	protected IEntity Subject(int index)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(m_aIds[index]));
		if (rpl) return rpl.GetEntity();
		return null;
	}

	protected void Advance(float now)
	{
		if (Replication.IsClient() || m_bComplete)
			return;
		PlayerManager manager = GetGame().GetPlayerManager();
		array<int> players = {};
		manager.GetPlayers(players);
		int deployed;
		foreach (int id : players)
		{
			IEntity player = manager.GetPlayerControlledEntity(id);
			if (!player) continue;
			deployed++;
		}
		if (deployed < m_iClients) return;
		if (m_iPhase >= 0 && now < m_fHoldAt + m_fHoldSeconds) return;
		if (m_iPhase + 1 == m_aSeaCodes.Count())
		{
			m_bComplete = true;
			Replication.BumpMe();
			return;
		}
		m_iPhase++;
		float transition = m_fTransitionSeconds;
		if (m_iPhase == 0) transition = 0;
		if (!m_Sea.SetSeaState(m_aSeaCodes[m_iPhase], transition)) { Fail("sea_request_rejected"); return; }
		// Allow the controller's published flash lead after the requested transition.
		m_fHoldAt = now + transition + 2;
		Replication.BumpMe();
	}

	protected void PlaceLocalPlayer()
	{
		PlayerController controller = GetGame().GetPlayerController();
		if (!controller) return;
		IEntity player = controller.GetControlledEntity();
		if (!player || m_aPlaced.Contains(player)) return;
		if (m_iPlayerStart == 0) { m_aPlaced.Insert(player); return; }
		float now = GetOwner().GetWorld().GetWorldTime() * 0.001;
		if (m_LocalPlayer != player) { m_LocalPlayer = player; m_fPlayerReadyAt = now; return; }
		RplComponent rpl = RplComponent.Cast(player.FindComponent(RplComponent));
		if (now < m_fPlayerReadyAt + 2 || !rpl || !rpl.IsOwnerProxy()) return;
		int id = controller.GetPlayerId();
		vector point = Vector(1232 + id * 3, -1, 7055);
		point[1] = GetOwner().GetWorld().GetOceanHeight(point[0], point[2]) - 1.4;
		if (m_iPlayerStart >= 2)
		{
			if (!m_LargeShip)
			{
				int index = m_aLabels.Find("large_ship");
				if (index < 0 || index >= m_aIds.Count()) return;
				m_LargeShip = Subject(index);
			}
			if (!m_LargeShip) return;
			if (m_iPlayerStart == 3 && id == 1)
			{
				BaseCompartmentSlot slot = MP_VehicleCrew.PilotSeat(m_LargeShip);
				SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(player.FindComponent(SCR_CompartmentAccessComponent));
				if (!slot || !access) return;
				if (slot.GetOccupant() != player)
				{
					if (!slot.GetOccupant() && !access.IsGettingIn()) access.GetInVehicle(slot.GetOwner(), slot, true, -1, ECloseDoorAfterActions.INVALID, false);
					return;
				}
				m_aPlaced.Insert(player);
				Print(string.Format("NS_OCEAN event=placed player=%1 mode=3 captain=1", id), LogLevel.NORMAL);
				return;
			}
			point = m_LargeShip.CoordToParent(m_vDeckStart + Vector(id * 2, 0, 0));
		}
		// Native character movement belongs to its local owner.
		if (NS_TrialUtils.Teleport(player, point))
		{
			m_aPlaced.Insert(player);
			Print(string.Format("NS_OCEAN event=placed player=%1 mode=%2", id, m_iPlayerStart), LogLevel.NORMAL);
		}
	}

	static void CaptureRaw(World world, bool ships)
	{
		if (!s_Trial || !s_Trial.m_bOpened || !s_Trial.m_bDetailedCapture || s_Trial.GetOwner().GetWorld() != world) return;
		for (int i = 0; i < s_Trial.m_aIds.Count(); i++)
		{
			IEntity entity = s_Trial.Subject(i);
			if (!entity) continue;
			bool ship = entity.FindComponent(CBM_ShipPlaybackComponent) != null;
			if (ship == ships) s_Trial.m_Raw.Set(entity, entity.GetOrigin());
		}
		if (!ships)
		{
			array<int> players = {};
			GetGame().GetPlayerManager().GetPlayers(players);
			foreach (int id : players)
			{
				IEntity player = GetGame().GetPlayerManager().GetPlayerControlledEntity(id);
				if (player) s_Trial.m_Raw.Set(player, player.GetOrigin());
			}
		}
	}

	static void CapturePhysics(World world)
	{
		if (!s_Trial || !s_Trial.m_bOpened || !s_Trial.m_bDetailedCapture || s_Trial.GetOwner().GetWorld() != world) return;
		ChimeraWorld peer = ChimeraWorld.CastFrom(world);
		string prefix = peer.GetServerTimestamp().DiffMilliseconds(null).ToString(-1, 3) + "," + world.GetWorldTime().ToString(-1, 3) + "," + s_Trial.m_iPhase;
		for (int i = 0; i < Math.Min(s_Trial.m_aIds.Count(), s_Trial.m_aLabels.Count()); i++) s_Trial.PhysicsMotion(prefix, s_Trial.m_aLabels[i], s_Trial.Subject(i));
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int id : players) s_Trial.PhysicsMotion(prefix, "player_" + id, GetGame().GetPlayerManager().GetPlayerControlledEntity(id));
	}

	protected void PhysicsMotion(string prefix, string label, IEntity entity)
	{
		if (!entity || !entity.GetPhysics()) return;
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (rpl && rpl.IsProxy() && !rpl.IsOwnerProxy()) return;
		if (entity.GetPhysics().GetSimulationState() != SimulationState.SIMULATION)
		{
			if (!ChimeraCharacter.Cast(entity)) return;
			if (GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(entity) > 0 && (!rpl || !rpl.IsOwnerProxy())) return;
		}
		Motion(prefix, label, entity, "physics");
	}

	static void RecordAll(World world, float dt)
	{
		if (s_Trial && s_Trial.m_bOpened && !s_Trial.m_bFailed && s_Trial.GetOwner().GetWorld() == world) s_Trial.Record(dt);
	}

	protected void Record(float dt)
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(GetOwner().GetWorld());
		float now = world.GetWorldTime() * 0.001;
		float stamp = world.GetServerTimestamp().DiffMilliseconds(null);
		PlaceLocalPlayer();
		Advance(now);
		string prefix = stamp.ToString(-1, 3) + "," + world.GetWorldTime().ToString(-1, 3) + "," + m_iPhase;
		string frame = string.Format("%1,%2,%3,%4,%5", stamp.ToString(-1, 3), m_iPhase, System.GetTickCount(), dt, PhysicsWorld.GetNumDynamicBodies(GetOwner()));
		frame += string.Format(",%1,%2,%3,%4,%5", m_Sea.GetTargetSeaState(), m_Sea.GetShownOceanHeightCorrection(), m_Sea.GetCurrentOceanWindSpeed(), m_Sea.GetCurrentOceanAmplitude(), m_Sea.GetFlashTime());
		m_FrameRows.Insert(frame);
		if (m_iSeenPhase != m_iPhase || m_bComplete)
		{
			m_iSeenPhase = m_iPhase;
			int code = -1;
			if (m_iPhase >= 0) code = m_aSeaCodes[m_iPhase];
			string phase = string.Format("%1,%2,%3,%4,%5,%6,%7,%8", stamp, m_iPhase, code, m_fHoldAt, m_bComplete, m_bDetailedCapture, m_iSpherePairs, m_iClients);
			array<string> phaseRows = {phase + string.Format(",%1,%2,%3,%4,%5", m_bExactShips, m_bSmoothFloats, m_vProbeOrigin[0], m_vProbeOrigin[2], m_fSpan)};
			Append("phases.csv", phaseRows);
			Print(string.Format("NS_OCEAN event=phase client=%1 phase=%2 code=%3 hold_at=%4", Replication.IsClient(), m_iPhase, code, m_fHoldAt), LogLevel.NORMAL);
		}
		for (int i = 0; i < Math.Min(m_aIds.Count(), m_aLabels.Count()); i++)
		{
			IEntity entity = Subject(i);
			if (!entity) continue;
			if (!m_bSmoothFloats) NS_ProxyHeightSmoother.NSO_Remove(entity);
			CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(entity.FindComponent(CBM_ShipPlaybackComponent));
			if (playback) playback.NSO_Exact(m_bExactShips);
			if (m_bDetailedCapture) Motion(prefix, m_aLabels[i], entity, "post");
		}
		if (!Replication.IsClient() && m_iPhase >= 0 && !m_bHelmSet && now >= m_fSpawnedAt + 5)
		{
			m_bHelmSet = true;
			if (m_fThrottle != 0 || m_fRudder != 0)
			{
				for (int ship = 0; ship < m_aIds.Count(); ship++)
				{
					CBM_HelmComponent helm = CBM_HelmComponent.Find(Subject(ship));
					if (!helm) continue;
					if (!helm.StartEngine()) { Fail("engine_start"); return; }
					helm.SetThrottle(m_fThrottle);
					helm.SetRudder(m_fRudder);
				}
			}
		}
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int playerId : players)
		{
			IEntity player = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
			if (m_bDetailedCapture && player) Motion(prefix, "player_" + playerId, player, "post");
		}
		CameraManager cameras = GetGame().GetCameraManager();
		if (m_bDetailedCapture && cameras && cameras.CurrentCamera()) Motion(prefix, "camera", cameras.CurrentCamera(), "post");
		if (m_bDetailedCapture && now >= m_fNextWater)
		{
			string row = prefix + "," + m_fHoldAt.ToString(-1, 3);
			for (int probe = 0; probe < 64; probe++) row += "," + world.GetOceanHeight(m_vProbeOrigin[0] + Math.Mod(probe, 8) * m_fSpan / 8, m_vProbeOrigin[2] + Math.Floor(probe / 8) * m_fSpan / 8).ToString(-1, 6);
			m_WaterRows.Insert(row);
			m_fNextWater = now + 0.1;
		}
		if (now >= m_fNextFlush || m_bComplete)
		{
			Flush();
			m_fNextFlush = now + 1;
		}
		if (m_bComplete)
		{
			Print(string.Format("NS_OCEAN event=complete client=%1; capture completed, gameplay verdict requires review", Replication.IsClient()), LogLevel.NORMAL);
			m_bOpened = false;
		}
	}

	protected void Motion(string prefix, string label, IEntity entity, string hook)
	{
		vector point = entity.GetOrigin();
		vector angles = entity.GetYawPitchRoll();
		vector raw = point;
		bool rawValid = m_Raw.Find(entity, raw);
		Physics body = entity.GetPhysics();
		vector velocity;
		int simulation = -1;
		bool active;
		if (body) { velocity = body.GetVelocity(); simulation = body.GetSimulationState(); active = body.IsActive(); }
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(entity.FindComponent(BuoyancyComponent));
		CharacterBuoyancyComponent swimmer = CharacterBuoyancyComponent.Cast(entity.FindComponent(CharacterBuoyancyComponent));
		bool wet = (buoyancy && buoyancy.IsInWater()) || (swimmer && swimmer.IsInWater());
		float health = -1;
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		SCR_CharacterDamageManagerComponent damage;
		if (character) damage = SCR_CharacterDamageManagerComponent.Cast(character.GetDamageManager());
		if (damage) health = damage.GetHealth();
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		int role = -1;
		bool ownerProxy;
		if (rpl) { role = rpl.Role(); ownerProxy = rpl.IsOwnerProxy(); }
		float played = -1;
		CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(entity.FindComponent(CBM_ShipPlaybackComponent));
		if (playback) played = playback.NSO_PlaybackStamp();
		BaseWorld world = entity.GetWorld();
		float water = world.GetOceanHeight(point[0], point[2]);
		vector mins, maxs;
		entity.GetBounds(mins, maxs);
		vector bow = entity.CoordToParent(Vector(0, 0, maxs[2]));
		vector stern = entity.CoordToParent(Vector(0, 0, mins[2]));
		string row = prefix + "," + label + "," + hook;
		row += "," + Coordinates(point) + "," + Coordinates(angles) + "," + Coordinates(velocity);
		row += string.Format(",%1,%2,%3,%4", water.ToString(-1, 6), wet, NS_TrialUtils.IsSwimming(entity), health);
		row += string.Format(",%1,%2,%3,%4,%5,%6", role, ownerProxy, simulation, active, played, NS_ProxyHeightSmoother.NSO_Eligible(entity));
		row += "," + Coordinates(raw) + "," + world.GetOceanHeight(bow[0], bow[2]).ToString(-1, 6) + "," + world.GetOceanHeight(stern[0], stern[2]).ToString(-1, 6);
		row += string.Format(",%1", rawValid);
		row += "," + Coordinates(world.GetOceanHeightAndDisplace(point[0], point[2]));
		vector local;
		if (m_LargeShip) local = m_LargeShip.CoordToLocal(point);
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(entity.FindComponent(SCR_CompartmentAccessComponent));
		row += "," + Coordinates(local) + string.Format(",%1", access && access.IsInCompartment());
		m_MotionRows.Insert(row);
	}

	protected string Coordinates(vector value)
	{
		return value[0].ToString(-1, 6) + "," + value[1].ToString(-1, 6) + "," + value[2].ToString(-1, 6);
	}

	protected void Open(string name, string header)
	{
		FileIO.MakeDirectory(FOLDER);
		FileHandle file = FileIO.OpenFile(FOLDER + "/" + name, FileMode.WRITE);
		if (!file) { Fail("open_" + name); return; }
		file.WriteLine(header);
		file.Close();
	}

	protected void Append(string name, array<string> rows)
	{
		if (rows.IsEmpty()) return;
		FileHandle file = FileIO.OpenFile(FOLDER + "/" + name, FileMode.APPEND);
		if (!file) { Fail("append_" + name); return; }
		foreach (string row : rows) file.WriteLine(row);
		file.Close();
		rows.Clear();
	}

	protected void Flush()
	{
		Append("water.csv", m_WaterRows);
		Append("motion.csv", m_MotionRows);
		Append("frames.csv", m_FrameRows);
	}

	protected void Fail(string reason)
	{
		m_bFailed = true;
		Print("NS_OCEAN event=error reason=" + reason, LogLevel.ERROR);
	}

	override void OnDelete(IEntity owner)
	{
		if (s_Trial == this) { if (m_bOpened) Flush(); s_Trial = null; }
		if (GetGame()) GetGame().GetCallqueue().Remove(Start);
		super.OnDelete(owner);
	}
}

modded class FireDamageSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.FrameStart) NS_DedicatedOceanTrialComponent.CaptureRaw(GetWorld(), true);
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics) NS_DedicatedOceanTrialComponent.CapturePhysics(GetWorld());
		super.OnUpdatePoint(args);
		if (args.GetPoint() == WorldSystemPoint.PostFrame) NS_DedicatedOceanTrialComponent.RecordAll(GetWorld(), args.GetTimeSliceSeconds());
	}
}

modded class MotorExhaustSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.FrameStart) NS_DedicatedOceanTrialComponent.CaptureRaw(GetWorld(), false);
		super.OnUpdatePoint(args);
	}
}

modded class NS_ProxyHeightSmoother
{
	static void NSO_Remove(IEntity entity)
	{
		for (int i = s_aTracks.Count() - 1; i >= 0; i--) { if (s_aTracks[i].m_Entity == entity) s_aTracks.Remove(i); }
	}
	static int NSO_Eligible(IEntity entity)
	{
		foreach (NS_ProxyHeightTrack track : s_aTracks) { if (track.m_Entity == entity) return track.m_bInWater; }
		return -1;
	}
}

modded class CBM_ShipPlaybackComponent
{
	void NSO_Exact(bool enabled) { m_bExact = enabled; }
	float NSO_PlaybackStamp()
	{
		if (!m_bExact || !m_bPlaying || !m_Base) return -1;
		return m_Base.DiffMilliseconds(null) + m_fWrittenMoment;
	}
}
