[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Checks that a player, an AI swimmer, and both floating spheres drift at the same speed in ocean or river current")]
class NS_SwimmerParityTrialComponentClass : ScriptComponentClass {}

class NS_SwimmerParityTrialComponent : ScriptComponent
{
	protected static const ResourceName AI_SWIMMER = "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et";
	protected static const ResourceName BEACH_BALL = "{635BA10C871CEBD7}Prefabs/Props/NS_BeachBall.et";
	protected static const ResourceName HEAVY_SPHERE = "{5DE79DB943C1AB08}Prefabs/Props/NS_HeavyFloatSphere.et";
	protected static const int OCEAN_CALM_CODE = 0;
	protected static const int OCEAN_CURRENT_CODE = 6;
	protected static const float MINIMUM_DEPTH = 2;
	protected static const float CHARACTER_START_DEPTH = 1.2;
	protected static const float PLAYER_PLACEMENT_RADIUS = 3;
	protected static const float MINIMUM_MEAN_SPEED = 0.2;
	protected static const float CLIENT_OFF_WAIT_SECONDS = 10;
	// Closer than this, a sphere or swimmer can touch another subject and push
	// it, which would measure the contact instead of the current.
	protected static const float MINIMUM_SEPARATION = 1.5;

	[Attribute("", UIWidgets.Auto, "Start points for the player, AI swimmer, beach ball, and heavy sphere. Set Y near the intended water surface to distinguish raised rivers from water below them. Subjects are placed at the queried surface. Space them across the flow to avoid contact.", category: "Swimmer parity")]
	protected ref array<vector> m_aStartPositions;

	[Attribute("0.8", UIWidgets.EditBox, "River speed in metres per second while current is on. Ocean current is 0.8 metres per second.", category: "Swimmer parity")]
	protected float m_fRiverSpeed;

	[Attribute("12", UIWidgets.EditBox, "Seconds with current off after the subjects are placed.", category: "Swimmer parity")]
	protected float m_fSettleSeconds;

	[Attribute("20", UIWidgets.EditBox, "Seconds after current onset before measuring, so every subject reaches steady drift.", category: "Swimmer parity")]
	protected float m_fSpinUpSeconds;

	[Attribute("10", UIWidgets.EditBox, "Seconds of along-flow travel used for each subject's speed.", category: "Swimmer parity")]
	protected float m_fMeasureSeconds;

	[Attribute("0.1", UIWidgets.EditBox, "Largest allowed fraction by which any subject's speed may differ from the group mean.", category: "Swimmer parity")]
	protected float m_fTolerance;

	protected NS_SeaStateComponent m_Sea;
	protected NS_RiverCurrentComponent m_River;
	protected string m_sWater;
	protected int m_iPhase = -1;
	protected float m_fPhaseStart;
	protected float m_fPlayerReadyAt = -1;
	protected int m_iPlayerId = -1;
	protected bool m_bPlacedPlayer;
	protected bool m_bFinished;
	protected ref array<IEntity> m_aSubjects = {};
	protected ref array<string> m_aSubjectNames = {"player", "ai", "beach_ball", "heavy_sphere"};
	protected ref array<vector> m_aPrevious = {};
	protected ref array<float> m_aAlongFlow = {};
	protected NS_CurrentComponent m_Current;
	protected ref array<string> m_aMotionRows = {};
	protected float m_fMotionStart = -1;
	protected bool m_bMotionWritten;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		NS_ETestSuite suite = NS_TestSettings.Get().m_eSuite;
		if (suite == NS_ETestSuite.SwimmerParity || suite == NS_ETestSuite.RiverSwimmerParity)
			NS_TrialUtils.Begin(this, owner, false);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished)
			return;
		if (!m_River && !m_Sea && !InitializeControllers(owner))
			return;
		if (Replication.IsClient())
			DriveClient(owner);
		else
			DriveServer(owner);
		if (!m_bFinished && m_iPhase >= 0)
			RecordMotion(owner.GetWorld().GetWorldTime() * 0.001);
	}

	protected bool InitializeControllers(IEntity owner)
	{
		if (!m_aStartPositions || m_aStartPositions.Count() != m_aSubjectNames.Count())
		{
			Fail("start_positions_need_four_entries");
			return false;
		}
		m_River = NS_RiverCurrentComponent.Cast(owner.FindComponent(NS_RiverCurrentComponent));
		if (m_River)
		{
			if (!m_River.IsRiverGeometryReady())
			{
				m_River = null;
				return false;
			}
			m_sWater = "river";
		}
		else
		{
			m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
			if (!m_Sea || !NS_CurrentComponent.Cast(owner.FindComponent(NS_CurrentComponent)))
			{
				Fail("controller_missing_component");
				return false;
			}
			m_sWater = "ocean";
		}
		m_Current = NS_CurrentComponent.Cast(owner.FindComponent(NS_CurrentComponent));
		Print(string.Format("NS_NET event=target_ready client=%1 parity=%2", Replication.IsClient(), m_sWater), LogLevel.NORMAL);
		return true;
	}

	protected void DriveServer(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_iPhase < 0)
		{
			IEntity player = NS_TrialUtils.FirstPlayer();
			if (!player)
				return;
			m_iPlayerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(player);
			if (m_Sea)
			{
				ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
				if (world && world.GetTimeAndWeatherManager())
					world.GetTimeAndWeatherManager().SetWindSpeedOverride(true, 0);
			}
			if (!SetCurrent(false))
			{
				Fail("current_off_rejected");
				return;
			}
			m_aSubjects.Insert(player);
			array<ResourceName> prefabs = {AI_SWIMMER, BEACH_BALL, HEAVY_SPHERE};
			foreach (int index, ResourceName prefab : prefabs)
			{
				int slot = index + 1;
				float below;
				if (slot == 1)
					below = CHARACTER_START_DEPTH;
				vector start;
				if (!PlaceInWater(slot, below, start))
					return;
				IEntity subject = NS_TrialUtils.SpawnPrefab(prefab, owner.GetWorld(), start);
				if (!subject)
				{
					Fail("spawn_failed subject=" + m_aSubjectNames[slot]);
					return;
				}
				m_aSubjects.Insert(subject);
			}
			SetPhase(0, now);
			Print(string.Format("NS_NET event=parity_placed water=%1 subjects=%2", m_sWater, m_aSubjects.Count()), LogLevel.DEBUG);
		}
		else if (m_iPhase == 0 && now - m_fPhaseStart >= m_fSettleSeconds)
		{
			if (!SubjectsReady())
				return;
			if (!SetCurrent(true))
			{
				Fail("current_on_rejected");
				return;
			}
			LogSwimSettings(m_aSubjects[1], "ai");
			SetPhase(1, now);
			Print(string.Format("NS_NET event=parity_current_on water=%1 current=%2", m_sWater, CurrentSpeed()), LogLevel.DEBUG);
		}
		else if (m_iPhase == 1 && SubjectsApart() && now - m_fPhaseStart >= m_fSpinUpSeconds)
		{
			StartMeasurement(now);
		}
		else if (m_iPhase == 2)
		{
			if (!SubjectsApart() || !AccumulateAlongFlow() || !PlayerStillControlled())
				return;
			if (!NS_TrialUtils.IsSwimming(m_aSubjects[1]))
			{
				Fail("ai_stopped_swimming");
				return;
			}
			if (now - m_fPhaseStart >= m_fMeasureSeconds)
				Judge(now - m_fPhaseStart);
		}
	}

	protected void DriveClient(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		if (!player)
			return;
		if (m_fPlayerReadyAt < 0)
		{
			m_fPlayerReadyAt = now;
			return;
		}
		if (!m_bPlacedPlayer)
		{
			if (now - m_fPlayerReadyAt < 2)
				return;
			// The server switches current off first; the client must receive it.
			if (CurrentSpeed() > 0.001)
			{
				if (now - m_fPlayerReadyAt >= 2 + CLIENT_OFF_WAIT_SECONDS)
					Fail(string.Format("client_never_saw_current_off speed=%1", CurrentSpeed()));
				return;
			}
			// Only the physics owner can move the player; the server waits for it.
			vector start;
			if (!PlaceInWater(0, CHARACTER_START_DEPTH, start))
				return;
			if (!NS_TrialUtils.Teleport(player, start))
			{
				Fail("player_not_teleportable");
				return;
			}
			m_bPlacedPlayer = true;
			m_aSubjects.Insert(player);
			SetPhase(0, now);
			Print(string.Format("NS_NET_CLIENT event=parity_player_placed water=%1 position=%2", m_sWater, start), LogLevel.DEBUG);
			return;
		}
		if (m_iPhase == 0 && CurrentSpeed() > 0.001)
		{
			LogSwimSettings(player, "player");
			SetPhase(1, now);
		}
		else if (m_iPhase == 1 && now - m_fPhaseStart >= m_fSpinUpSeconds)
		{
			StartMeasurement(now);
		}
		else if (m_iPhase == 2)
		{
			if (!AccumulateAlongFlow())
				return;
			if (!NS_TrialUtils.IsSwimming(player))
			{
				Fail("player_stopped_swimming");
				return;
			}
			if (now - m_fPhaseStart < m_fMeasureSeconds)
				return;
			float speed = m_aAlongFlow[0] / (now - m_fPhaseStart);
			WriteMotion();
			Print(string.Format("NS_NET_CLIENT event=parity_player water=%1 owner_speed=%2 current=%3", m_sWater, speed.ToString(-1, 4), CurrentSpeed()), LogLevel.NORMAL);
			m_bFinished = true;
			Print("NS_NET_CLIENT event=complete parity=" + m_sWater, LogLevel.NORMAL);
		}
	}

	protected bool SubjectsReady()
	{
		if (!PlayerStillControlled())
			return false;
		vector playerStart = m_aStartPositions[0];
		vector playerPosition = m_aSubjects[0].GetOrigin();
		float dx = playerPosition[0] - playerStart[0];
		float dz = playerPosition[2] - playerStart[2];
		if (dx * dx + dz * dz > PLAYER_PLACEMENT_RADIUS * PLAYER_PLACEMENT_RADIUS)
		{
			Fail(string.Format("player_not_at_start position=%1", playerPosition));
			return false;
		}
		if (!NS_TrialUtils.IsSwimming(m_aSubjects[1]))
		{
			Fail("ai_not_swimming");
			return false;
		}
		for (int slot = 2; slot < m_aSubjects.Count(); slot++)
		{
			BuoyancyComponent buoyancy = BuoyancyComponent.Cast(m_aSubjects[slot].FindComponent(BuoyancyComponent));
			if (!buoyancy || !buoyancy.IsInWater())
			{
				Fail("sphere_not_afloat subject=" + m_aSubjectNames[slot]);
				return false;
			}
		}
		return true;
	}

	protected bool SubjectsApart()
	{
		for (int first = 0; first < m_aSubjects.Count(); first++)
		{
			for (int second = first + 1; second < m_aSubjects.Count(); second++)
			{
				if (!m_aSubjects[first] || !m_aSubjects[second])
					continue;
				vector gap = m_aSubjects[second].GetOrigin() - m_aSubjects[first].GetOrigin();
				gap[1] = 0;
				if (gap.LengthSq() >= MINIMUM_SEPARATION * MINIMUM_SEPARATION)
					continue;
				Fail(string.Format("subjects_touched first=%1 second=%2 gap=%3", m_aSubjectNames[first], m_aSubjectNames[second], gap.Length().ToString(-1, 2)));
				return false;
			}
		}
		return true;
	}

	// A respawn leaves the dead body at the start; only the live character counts.
	protected bool PlayerStillControlled()
	{
		if (GetGame().GetPlayerManager().GetPlayerControlledEntity(m_iPlayerId) == m_aSubjects[0])
			return true;
		Fail("player_died_or_respawned");
		return false;
	}

	protected void StartMeasurement(float now)
	{
		if (!Replication.IsClient())
			LogNativeDrag();
		m_aPrevious.Clear();
		m_aAlongFlow.Clear();
		foreach (IEntity subject : m_aSubjects)
		{
			m_aPrevious.Insert(subject.GetOrigin());
			m_aAlongFlow.Insert(0);
		}
		SetPhase(2, now);
	}

	// Sums each frame's horizontal travel along the local flow direction, so
	// river bends do not shorten the measured distance.
	protected bool AccumulateAlongFlow()
	{
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			if (!subject)
			{
				Fail("subject_deleted subject=" + m_aSubjectNames[slot]);
				return false;
			}
			vector previous = m_aPrevious[slot];
			vector flow;
			if (!FlowDirection(previous, flow))
			{
				Fail(string.Format("subject_left_current subject=%1 position=%2", m_aSubjectNames[slot], previous));
				return false;
			}
			vector position = subject.GetOrigin();
			vector travel = position - previous;
			travel[1] = 0;
			m_aAlongFlow[slot] = m_aAlongFlow[slot] + vector.Dot(travel, flow);
			m_aPrevious[slot] = position;
		}
		return true;
	}

	protected void Judge(float elapsed)
	{
		WriteMotion();
		array<float> speeds = {};
		float mean;
		foreach (float along : m_aAlongFlow)
		{
			float speed = along / elapsed;
			speeds.Insert(speed);
			mean += speed;
		}
		mean /= speeds.Count();
		bool valid = mean >= MINIMUM_MEAN_SPEED;
		foreach (int slot, float subjectSpeed : speeds)
		{
			float deviation = 1;
			if (mean > 0)
				deviation = (subjectSpeed - mean) / mean;
			if (Math.AbsFloat(deviation) > m_fTolerance)
				valid = false;
			Print(string.Format("NS_NET event=parity_subject water=%1 subject=%2 speed=%3 deviation=%4", m_sWater, m_aSubjectNames[slot], subjectSpeed.ToString(-1, 4), deviation.ToString(-1, 3)), LogLevel.NORMAL);
		}
		Print(string.Format("NS_NET event=parity_result water=%1 mean=%2 current=%3 tolerance=%4 seconds=%5 valid=%6", m_sWater, mean.ToString(-1, 4), CurrentSpeed(), m_fTolerance, elapsed.ToString(-1, 2), valid), LogLevel.NORMAL);
		if (!valid)
		{
			Fail("speeds_differ");
			return;
		}
		m_bFinished = true;
		Print("NS_NET event=complete parity=" + m_sWater, LogLevel.NORMAL);
	}

	protected bool PlaceInWater(int slot, float belowSurface, out vector position)
	{
		BaseWorld world = GetOwner().GetWorld();
		vector start = m_aStartPositions[slot];
		vector surface;
		EWaterSurfaceType waterType;
		bool found = NS_CurrentComponent.QueryWaterSurface(world, start, surface, waterType);
		float depth = surface[1] - world.GetSurfaceY(start[0], start[2]);
		EWaterSurfaceType expected = EWaterSurfaceType.WST_OCEAN;
		if (m_River)
			expected = EWaterSurfaceType.WST_RIVER;
		if (!found || waterType != expected || depth < MINIMUM_DEPTH)
		{
			Fail(string.Format("start_not_swimming_water subject=%1 found=%2 type=%3 depth=%4", m_aSubjectNames[slot], found, waterType, depth));
			return false;
		}
		position = Vector(start[0], surface[1] - belowSurface, start[2]);
		return true;
	}

	protected bool SetCurrent(bool enabled)
	{
		if (m_River)
		{
			float speed;
			if (enabled)
				speed = m_fRiverSpeed;
			return m_River.SetRiverSpeed(speed);
		}
		int code = OCEAN_CALM_CODE;
		if (enabled)
			code = OCEAN_CURRENT_CODE;
		float oceanSpeed;
		if (enabled) oceanSpeed = 0.8;
		return m_Sea.SetSeaState(code, 0) && m_Sea.SetIndependentCurrent(oceanSpeed, 0);
	}

	protected float CurrentSpeed()
	{
		if (m_River)
			return m_River.GetRiverSpeed();
		return m_Sea.GetCurrentVelocity().Length();
	}

	protected bool FlowDirection(vector position, out vector direction)
	{
		vector velocity;
		if (m_River)
		{
			if (!m_River.SampleRiverVelocity(position, velocity))
				return false;
		}
		else
		{
			velocity = m_Sea.GetCurrentVelocity();
		}
		velocity[1] = 0;
		if (velocity.Length() < 0.001)
			return false;
		direction = velocity.Normalized();
		return true;
	}

	protected void SetPhase(int phase, float now)
	{
		m_iPhase = phase;
		m_fPhaseStart = now;
	}

	// The drag settings the current read for each sphere and the submersion its
	// push uses, which set how hard native drag holds it back.
	protected void LogNativeDrag()
	{
		for (int slot = 2; slot < m_aSubjects.Count(); slot++)
		{
			vector scale;
			float depthOffset, extent, dampingRate, submersion;
			bool known = m_Current && m_Current.GetNativeDrag(m_aSubjects[slot], scale, depthOffset, extent, dampingRate, submersion);
			Print(string.Format("NS_NET event=parity_native_drag subject=%1 known=%2 linear=%3 depth_offset=%4 extent=%5 damping_rate=%6 submersion=%7", m_aSubjectNames[slot], known, scale, depthOffset, extent.ToString(-1, 3), dampingRate.ToString(-1, 4), submersion.ToString(-1, 3)), LogLevel.DEBUG);
		}
	}

	// Native swim drag acts on the whole body velocity, drift included.
	protected void LogSwimSettings(IEntity entity, string label)
	{
		CharacterCommandHandlerComponent handler = CharacterCommandHandlerComponent.Cast(entity.FindComponent(CharacterCommandHandlerComponent));
		CharacterCommandSwimSettings swim;
		if (handler)
			swim = handler.GetCommandSwimSettings();
		if (!swim)
		{
			Print(string.Format("NS_NET event=parity_swim_settings subject=%1 client=%2 available=0", label, Replication.IsClient()), LogLevel.DEBUG);
			return;
		}
		Print(string.Format("NS_NET event=parity_swim_settings subject=%1 client=%2 drag=%3 expected_submersion=%4 water_level_swim=%5", label, Replication.IsClient(), swim.m_fDrag, swim.m_fExpectedSubmersion, swim.m_fWaterLevelSwim), LogLevel.DEBUG);
	}

	// The server records the AI and the owner client its player, from
	// placement to the end of measurement.
	protected void RecordMotion(float now)
	{
		int slot = 1;
		if (Replication.IsClient())
			slot = 0;
		if (m_aSubjects.Count() <= slot)
			return;
		ChimeraCharacter character = ChimeraCharacter.Cast(m_aSubjects[slot]);
		if (!character || !character.GetPhysics())
			return;
		if (m_fMotionStart < 0)
			m_fMotionStart = now;
		BaseWorld world = GetOwner().GetWorld();
		vector position = character.GetOrigin();
		vector velocity = character.GetPhysics().GetVelocity();
		float bed = world.GetSurfaceY(position[0], position[2]);
		vector surface;
		EWaterSurfaceType waterType;
		float surfaceY = -1000;
		if (NS_CurrentComponent.QueryWaterSurface(world, position, surface, waterType))
			surfaceY = surface[1];
		int pushes = -1;
		if (m_Current)
			pushes = m_Current.GetAppliedSwimmerUpdateCount();
		string row = string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9", (now - m_fMotionStart).ToString(-1, 6), m_iPhase, position[0].ToString(-1, 6), position[1].ToString(-1, 6), position[2].ToString(-1, 6), velocity[0].ToString(-1, 6), velocity[1].ToString(-1, 6), velocity[2].ToString(-1, 6), surfaceY.ToString(-1, 6));
		row += string.Format(",%1,%2,%3,%4", bed.ToString(-1, 6), NS_TrialUtils.IsSwimming(character), pushes, character.GetYawPitchRoll()[0].ToString(-1, 3));
		row += string.Format(",%1,%2", System.GetTickCount(), character.GetCharacterController().GetMovementInput().Length());
		m_aMotionRows.Insert(row);
	}

	protected void WriteMotion()
	{
		if (m_bMotionWritten || m_aMotionRows.IsEmpty())
			return;
		m_bMotionWritten = true;
		string subject = "ai";
		if (Replication.IsClient())
			subject = "player";
		string path = string.Format("$profile:parity-%1-%2.csv", subject, m_sWater);
		FileHandle csv = FileIO.OpenFile(path, FileMode.WRITE);
		if (!csv)
		{
			Print(string.Format("NS_NET event=error client=%1 parity=%2 reason=motion_csv_unavailable", Replication.IsClient(), m_sWater), LogLevel.ERROR);
			return;
		}
		csv.WriteLine("age_s,phase,x,y,z,vx,vy,vz,surface_y,bed_y,swimming,pushes,yaw,tick_ms,movement_input");
		foreach (string row : m_aMotionRows)
			csv.WriteLine(row);
		csv.Close();
		Print(string.Format("NS_NET event=parity_motion_file client=%1 subject=%2 rows=%3 path=%4", Replication.IsClient(), subject, m_aMotionRows.Count(), path), LogLevel.NORMAL);
	}

	protected void Fail(string reason)
	{
		WriteMotion();
		m_bFinished = true;
		Print(string.Format("NS_NET event=error client=%1 parity=%2 reason=%3", Replication.IsClient(), m_sWater, reason), LogLevel.ERROR);
	}
}
