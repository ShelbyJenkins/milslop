//! Rounds fired from outside through a fresh production boat's hull at a character inside it, each
//! against an unobstructed control shot at a character on the boat's aft deck.
//!
//! A free flight of each round first measures the speed it keeps at every configured range. A case
//! then starts the round just outside the boat at that speed, on a level line that crosses the hull
//! spot at the case's angle off the spot's outward normal and ends at the inside character's aim
//! point. The control round has the same speed, direction and aim height above the feet. A case
//! logs whether the round reached the character and its damage as a share of the control's. Window
//! panes are cases of their own and stay out of the hull shares; they must never stop a round. Each
//! round class's share of hull hits that hurt the occupant must lie in its configured band.
class CBMC_PenetrationCheck : CBMC_Check
{
	//! Seconds a fresh target boat settles before its first case.
	static const float SETTLE_SECONDS = 4;
	//! Seconds and frames the spawned characters stand before the shots.
	static const float STAND_SECONDS = 0.3;
	static const int STAND_FRAMES = 5;
	//! Attempts at a case whose control round does not hurt its occupant.
	static const int ATTEMPTS = 3;
	//! Seconds from the shots to reading their damage.
	static const float SHOT_SECONDS = 0.25;
	//! Seconds the free flights may take to pass the longest range.
	static const float FLIGHT_SECONDS = 3;
	//! Height of the free flights above the target position, and their spacing.
	static const float FLIGHT_HEIGHT = 80;
	static const float FLIGHT_SPACING = 3;
	//! A round starts this far beyond the outermost boat surface on its line, and at least
	//! START_MIN from the aim point.
	static const float START_MARGIN = 0.5;
	static const float START_MIN = 2;
	//! How far beyond the aim point the line is searched for boat surfaces.
	static const float SEARCH_LENGTH = 6;
	//! Distance of a control round's start from its aim point.
	static const float CONTROL_RUN = 0.8;

	static const int PHASE_FLIGHT = 0;
	static const int PHASE_BOAT = 1;
	static const int PHASE_STAND = 2;
	static const int PHASE_SHOT = 3;

	protected ref array<ResourceName> m_aRounds = {};
	protected ref array<string> m_aRoundClasses = {};
	protected ref array<string> m_aClassNames = {};
	protected ref array<vector> m_aClassBands = {};
	protected ref array<float> m_aRanges = {};
	protected ref array<float> m_aAngles = {};
	protected ref array<string> m_aSpotNames = {};
	protected ref array<vector> m_aSpotFeet = {};
	protected ref array<float> m_aSpotHeights = {};
	protected ref array<vector> m_aSpotNormals = {};
	protected ref array<float> m_aSpotTurns = {};
	protected ref array<string> m_aGlassNames = {};
	protected ref array<vector> m_aGlassFeet = {};
	protected ref array<float> m_aGlassHeights = {};
	protected ref array<vector> m_aGlassNormals = {};
	protected vector m_vControlFeet;
	protected vector m_vTargetOffset;
	protected ResourceName m_sOccupant;

	//! Each round's prefab InitSpeed, and its measured speed at each range (round-major).
	protected ref array<float> m_aInitSpeeds = {};
	protected ref array<float> m_aSpeeds = {};
	protected ref array<IEntity> m_aFlights = {};
	protected ref array<vector> m_aFlightStarts = {};
	protected ref array<float> m_aFlightDistances = {};
	protected ref array<float> m_aFlightSpeeds = {};

	//! Per round: hull cases with a valid control, those that hurt the occupant and their summed
	//! damage share; glass cases and those that hurt.
	protected ref array<int> m_aValid = {};
	protected ref array<int> m_aHurt = {};
	protected ref array<float> m_aHurtShare = {};
	protected ref array<int> m_aGlassHurt = {};
	protected int m_iInvalid;

	protected int m_iPhase;
	protected float m_fPhaseStart;
	protected int m_iRound;
	protected int m_iCase;
	protected int m_iAttempt;
	protected int m_iStandFrames;
	protected IEntity m_Target;
	protected SCR_DamageManagerComponent m_TargetDamage;

	//! The current case.
	protected string m_sCaseLabel;
	protected bool m_bGlass;
	protected float m_fCaseSpeed;
	protected vector m_vAim;
	protected vector m_vDirection;
	protected vector m_vStart;
	protected vector m_vControlAim;
	//! The aim points and direction in the target's frame, and the test round's run to its aim point.
	protected vector m_vLocalAim;
	protected vector m_vLocalControlAim;
	protected vector m_vLocalDirection;
	protected float m_fRun;
	protected IEntity m_TestOccupant;
	protected IEntity m_ControlOccupant;
	protected IEntity m_TestRound;
	protected IEntity m_ControlRound;
	protected float m_fLaunchSpeed;
	protected float m_fTestDamage;
	protected float m_fControlDamage;
	protected float m_fTestSpeed;
	protected float m_fControlSpeed;
	protected int m_iTestHits;
	protected int m_iControlHits;
	protected int m_iStrayHits;
	protected bool m_bSameRound;
	protected string m_sTestZone;
	protected string m_sControlZone;
	protected string m_sHullHits;
	//! The target's parts with a damage manager, such as its window panes, and their health at the shot.
	protected ref array<SCR_DamageManagerComponent> m_aParts = {};
	protected ref array<float> m_aPartHealth = {};

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		string value;
		array<string> rounds = {};
		if (!RequireArgument("cbmcPenetrationCharacter", value)) return false;
		m_sOccupant = value;
		if (!RequireArgument("cbmcPenetrationRounds", value)) return false;
		value.Split(",", rounds, true);
		foreach (string round : rounds)
		{
			m_aRounds.Insert(round);
		}

		if (!RequireArgument("cbmcPenetrationRoundClasses", value)) return false;
		value.Split(",", m_aRoundClasses, true);
		if (!RequireArgument("cbmcPenetrationClassNames", value)) return false;
		value.Split(",", m_aClassNames, true);
		if (!RequireArgument("cbmcPenetrationClassBands", value)) return false;
		ParseVectors(value, m_aClassBands);
		if (!RequireArgument("cbmcPenetrationRanges", value)) return false;
		ParseFloats(value, m_aRanges);
		if (!RequireArgument("cbmcPenetrationAngles", value)) return false;
		ParseFloats(value, m_aAngles);
		if (!RequireArgument("cbmcPenetrationSpotNames", value)) return false;
		value.Split(",", m_aSpotNames, true);
		if (!RequireArgument("cbmcPenetrationSpotFeet", value)) return false;
		ParseVectors(value, m_aSpotFeet);
		if (!RequireArgument("cbmcPenetrationSpotHeights", value)) return false;
		ParseFloats(value, m_aSpotHeights);
		if (!RequireArgument("cbmcPenetrationSpotNormals", value)) return false;
		ParseVectors(value, m_aSpotNormals);
		if (!RequireArgument("cbmcPenetrationSpotTurns", value)) return false;
		ParseFloats(value, m_aSpotTurns);
		if (!RequireArgument("cbmcPenetrationGlassNames", value)) return false;
		value.Split(",", m_aGlassNames, true);
		if (!RequireArgument("cbmcPenetrationGlassFeet", value)) return false;
		ParseVectors(value, m_aGlassFeet);
		if (!RequireArgument("cbmcPenetrationGlassHeights", value)) return false;
		ParseFloats(value, m_aGlassHeights);
		if (!RequireArgument("cbmcPenetrationGlassNormals", value)) return false;
		ParseVectors(value, m_aGlassNormals);
		if (!RequireArgument("cbmcPenetrationControlFeet", value)) return false;
		m_vControlFeet = ParseVector(value);
		if (!RequireArgument("cbmcPenetrationTargetOffset", value)) return false;
		m_vTargetOffset = ParseVector(value);

		int spots = m_aSpotNames.Count();
		int glass = m_aGlassNames.Count();
		bool valid = !m_aRounds.IsEmpty() && m_aRoundClasses.Count() == m_aRounds.Count();
		valid = valid && !m_aClassNames.IsEmpty() && m_aClassBands.Count() == m_aClassNames.Count();
		valid = valid && !m_aRanges.IsEmpty() && !m_aAngles.IsEmpty() && spots > 0;
		valid = valid && m_aSpotFeet.Count() == spots && m_aSpotHeights.Count() == spots;
		valid = valid && m_aSpotNormals.Count() == spots && m_aSpotTurns.Count() == spots;
		valid = valid && m_aGlassFeet.Count() == glass && m_aGlassHeights.Count() == glass && m_aGlassNormals.Count() == glass;
		foreach (string roundClass : m_aRoundClasses)
		{
			valid = valid && m_aClassNames.Contains(roundClass);
		}

		if (!valid)
		{
			Fail("invalid_penetration_settings");
			return false;
		}

		foreach (ResourceName prefab : m_aRounds)
		{
			float initSpeed = ReadInitSpeed(prefab);
			if (initSpeed <= 0)
			{
				Fail("round_without_init_speed prefab=" + prefab);
				return false;
			}

			m_aInitSpeeds.Insert(initSpeed);
			m_aValid.Insert(0);
			m_aHurt.Insert(0);
			m_aHurtShare.Insert(0);
			m_aGlassHurt.Insert(0);
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	static void ParseFloats(string text, notnull array<float> values)
	{
		array<string> parts = {};
		text.Split(",", parts, true);
		foreach (string part : parts)
		{
			values.Insert(part.ToFloat());
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The InitSpeed of a round prefab's ShellMoveComponent, inherited values included.
	static float ReadInitSpeed(ResourceName prefab)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return 0;

		IEntitySource source = resource.GetResource().ToEntitySource();
		for (int index = 0; index < source.GetComponentCount(); index++)
		{
			IEntityComponentSource component = source.GetComponent(index);
			if (component.GetClassName() != "ShellMoveComponent")
				continue;

			float speed;
			component.Get("InitSpeed", speed);
			return speed;
		}

		return 0;
	}

	//------------------------------------------------------------------------------------------------
	//! The round's file name without its folder and extension.
	protected string RoundName(int round)
	{
		string path = m_aRounds[round].GetPath();
		array<string> parts = {};
		path.Split("/", parts, true);
		string file = parts[parts.Count() - 1];
		return file.Substring(0, file.Length() - 3);
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		vector right = m_Boat.VectorToParent("1 0 0");
		vector origin = m_Boat.CoordToParent(m_vTargetOffset);
		foreach (int round, ResourceName prefab : m_aRounds)
		{
			float lift = FLIGHT_HEIGHT + FLIGHT_SPACING * round;
			vector start = origin + Vector(0, lift, 0);
			IEntity flight = Fire(round, start, right, m_aInitSpeeds[round]);
			if (!flight)
				return;

			m_aFlights.Insert(flight);
			m_aFlightStarts.Insert(start);
			m_aFlightDistances.Insert(0);
			ProjectileMoveComponent move = ProjectileMoveComponent.Cast(flight.FindComponent(ProjectileMoveComponent));
			m_aFlightSpeeds.Insert(move.GetVelocity().Length());
			for (int rangeIndex = 0; rangeIndex < m_aRanges.Count(); rangeIndex++)
			{
				m_aSpeeds.Insert(-1);
			}
		}

		m_iPhase = PHASE_FLIGHT;
		m_fPhaseStart = 0;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		float elapsed = t - m_fPhaseStart;
		if (m_iPhase == PHASE_FLIGHT)
		{
			if (TrackFlights() || elapsed >= FLIGHT_SECONDS)
				FinishFlights(t);

			return;
		}

		if (m_iPhase == PHASE_BOAT)
		{
			if (elapsed < SETTLE_SECONDS)
				return;

			m_TargetDamage = SCR_DamageManagerComponent.GetDamageManager(m_Target);
			if (!m_TargetDamage)
			{
				Fail("penetration_target_without_damage_manager");
				return;
			}

			m_TargetDamage.GetOnDamage().Insert(OnTargetDamage);
			m_iCase = 0;
			StartCase(t);
			return;
		}

		if (m_iPhase == PHASE_STAND)
		{
			m_iStandFrames++;
			if (elapsed < STAND_SECONDS || m_iStandFrames < STAND_FRAMES)
				return;

			Shoot(t);
			return;
		}

		if (elapsed < SHOT_SECONDS)
			return;

		if (RecordCase())
		{
			NextCase(t);
			return;
		}

		RemoveOccupants();
		m_TargetDamage.FullHeal();
		StartCase(t);
	}

	//------------------------------------------------------------------------------------------------
	//! Samples each free flight's speed where it passes a range. \return whether every range is
	//! measured
	protected bool TrackFlights()
	{
		int rangeCount = m_aRanges.Count();
		bool done = true;
		foreach (int round, IEntity flight : m_aFlights)
		{
			if (!flight)
				continue;

			ProjectileMoveComponent move = ProjectileMoveComponent.Cast(flight.FindComponent(ProjectileMoveComponent));
			float distance = vector.Distance(flight.GetOrigin(), m_aFlightStarts[round]);
			float speed = move.GetVelocity().Length();
			float lastDistance = m_aFlightDistances[round];
			float lastSpeed = m_aFlightSpeeds[round];
			foreach (int rangeIndex, float range : m_aRanges)
			{
				int slot = round * rangeCount + rangeIndex;
				if (m_aSpeeds[slot] >= 0 || distance < range || distance <= lastDistance)
					continue;

				float along = (range - lastDistance) / (distance - lastDistance);
				m_aSpeeds[slot] = lastSpeed + (speed - lastSpeed) * along;
			}

			m_aFlightDistances[round] = distance;
			m_aFlightSpeeds[round] = speed;
		}

		foreach (float measured : m_aSpeeds)
		{
			done = done && measured >= 0;
		}

		return done;
	}

	//------------------------------------------------------------------------------------------------
	protected void FinishFlights(float t)
	{
		int rangeCount = m_aRanges.Count();
		foreach (int round, IEntity flight : m_aFlights)
		{
			if (flight)
				SCR_EntityHelper.DeleteEntityAndChildren(flight);

			string speeds;
			for (int rangeIndex = 0; rangeIndex < rangeCount; rangeIndex++)
			{
				float speed = m_aSpeeds[round * rangeCount + rangeIndex];
				if (speed < 0)
				{
					Fail(string.Format("round_flight_too_short round=%1 range=%2", RoundName(round), m_aRanges[rangeIndex]));
					return;
				}

				speeds += string.Format(" r%1=%2", m_aRanges[rangeIndex], speed.ToString(-1, 1));
			}

			Log(string.Format("event=penetration_speed round=%1 init_speed=%2%3", RoundName(round), m_aInitSpeeds[round], speeds));
		}

		m_aFlights.Clear();
		m_iRound = 0;
		SpawnTarget(t);
	}

	//------------------------------------------------------------------------------------------------
	//! A fresh boat for each round, so its window panes are whole for the glass cases.
	protected void SpawnTarget(float t)
	{
		RemoveTarget();
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Boat.GetWorldTransform(params.Transform);
		params.Transform[3] = m_Boat.CoordToParent(m_vTargetOffset);
		m_Target = GetGame().SpawnEntityPrefab(Resource.Load(m_Prefab), m_World, params);
		if (!m_Target)
		{
			Fail("penetration_target_spawn");
			return;
		}

		m_iPhase = PHASE_BOAT;
		m_fPhaseStart = t;
	}

	//------------------------------------------------------------------------------------------------
	protected int CaseCount()
	{
		return m_aGlassNames.Count() + m_aSpotNames.Count() * m_aAngles.Count() * m_aRanges.Count();
	}

	//------------------------------------------------------------------------------------------------
	//! Sets up the current case's line and spawns its two characters.
	protected void StartCase(float t)
	{
		int rangeCount = m_aRanges.Count();
		int glassCount = m_aGlassNames.Count();
		int rangeIndex;
		float angle;
		vector feet;
		float height;
		vector normal;
		float turn = 1;
		m_bGlass = m_iCase < glassCount;
		if (m_bGlass)
		{
			int glass = m_iCase;
			rangeIndex = glass % rangeCount;
			feet = m_aGlassFeet[glass];
			height = m_aGlassHeights[glass];
			normal = m_aGlassNormals[glass];
			m_sCaseLabel = string.Format("kind=glass spot=%1 angle=0 range=%2", m_aGlassNames[glass], m_aRanges[rangeIndex]);
		}
		else
		{
			int hull = m_iCase - glassCount;
			int perSpot = m_aAngles.Count() * rangeCount;
			int spot = hull / perSpot;
			int rest = hull - spot * perSpot;
			int angleIndex = rest / rangeCount;
			rangeIndex = rest - angleIndex * rangeCount;
			angle = m_aAngles[angleIndex];
			feet = m_aSpotFeet[spot];
			height = m_aSpotHeights[spot];
			normal = m_aSpotNormals[spot];
			turn = m_aSpotTurns[spot];
			m_sCaseLabel = string.Format("kind=hull spot=%1 angle=%2 range=%3", m_aSpotNames[spot], angle, m_aRanges[rangeIndex]);
		}

		m_fCaseSpeed = m_aSpeeds[m_iRound * rangeCount + rangeIndex];
		vector tangent = Vector(normal[2], 0, -normal[0]) * turn;
		float radians = angle * Math.DEG2RAD;
		vector inward = normal * -Math.Cos(radians) + tangent * Math.Sin(radians);
		inward.Normalize();
		m_vLocalAim = feet + Vector(0, height, 0);
		m_vLocalControlAim = m_vControlFeet + Vector(0, height, 0);
		m_vLocalDirection = inward;
		m_fRun = START_MIN;
		PlaceLines();

		// The round starts outside every boat surface on its line.
		array<float> distances = {};
		array<string> surfaces = {};
		TraceStack(m_vAim, m_vAim - m_vDirection * SEARCH_LENGTH, distances, surfaces);
		if (!distances.IsEmpty())
			m_fRun = Math.Max(m_fRun, distances[distances.Count() - 1] + START_MARGIN);

		PlaceLines();
		if (m_iRound == 0)
		{
			distances.Clear();
			surfaces.Clear();
			TraceStack(m_vStart, m_vAim, distances, surfaces);
			string stack;
			foreach (int hit, string surface : surfaces)
			{
				stack += string.Format(" %1@%2", surface, distances[hit].ToString(-1, 3));
			}

			Log(string.Format("event=penetration_stack %1 run=%2 surfaces=%3%4", m_sCaseLabel, m_fRun.ToString(-1, 2), surfaces.Count(), stack));
		}

		m_TestOccupant = SpawnOccupant(feet);
		m_ControlOccupant = SpawnOccupant(m_vControlFeet);
		if (!m_TestOccupant || !m_ControlOccupant)
		{
			Fail("penetration_occupant_spawn prefab=" + m_sOccupant);
			return;
		}

		m_iPhase = PHASE_STAND;
		m_fPhaseStart = t;
		m_iStandFrames = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Places the case's lines from the target's current transform; a fresh target still drifts.
	protected void PlaceLines()
	{
		m_vAim = m_Target.CoordToParent(m_vLocalAim);
		m_vControlAim = m_Target.CoordToParent(m_vLocalControlAim);
		m_vDirection = m_Target.VectorToParent(m_vLocalDirection);
		m_vStart = m_vAim - m_vDirection * m_fRun;
	}

	//------------------------------------------------------------------------------------------------
	//! Every surface a projectile trace meets from one point to another: its distance from the
	//! first point and its collider and game material.
	protected void TraceStack(vector from, vector to, notnull array<float> distances, notnull array<string> surfaces)
	{
		vector direction = to - from;
		float length = direction.Length();
		direction.Normalize();
		float travelled = 0;
		for (int step = 0; step < 32 && travelled < length; step++)
		{
			TraceParam trace = new TraceParam();
			trace.Start = from + direction * travelled;
			trace.End = to;
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			trace.LayerMask = EPhysicsLayerDefs.Projectile;
			float fraction = m_World.TraceMove(trace, null);
			if (fraction >= 1)
				return;

			travelled += (length - travelled) * fraction;
			distances.Insert(travelled);
			string material = "none";
			if (trace.SurfaceProps)
				material = FilePath.StripPath(trace.SurfaceProps.GetResourceName().GetPath());

			surfaces.Insert(trace.ColliderName + ":" + material);
			travelled += 0.002;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected IEntity SpawnOccupant(vector feet)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(Vector(m_Target.GetAngles()[1], 0, 0), params.Transform);
		params.Transform[3] = m_Target.CoordToParent(feet + Vector(0, 0.02, 0));
		IEntity occupant = GetGame().SpawnEntityPrefab(Resource.Load(m_sOccupant), m_World, params);
		if (!occupant)
			return null;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(occupant);
		if (damage)
			damage.GetOnDamage().Insert(OnOccupantDamage);

		return occupant;
	}

	//------------------------------------------------------------------------------------------------
	protected IEntity Fire(int round, vector from, vector direction, float speed)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = from;
		IEntity projectile = GetGame().SpawnEntityPrefab(Resource.Load(m_aRounds[round]), m_World, params);
		ProjectileMoveComponent move;
		if (projectile)
			move = ProjectileMoveComponent.Cast(projectile.FindComponent(ProjectileMoveComponent));

		if (!move)
		{
			Fail("penetration_round_spawn prefab=" + m_aRounds[round]);
			return null;
		}

		move.Launch(direction, vector.Zero, speed / m_aInitSpeeds[round], projectile, null, null, null, null);
		return projectile;
	}

	//------------------------------------------------------------------------------------------------
	protected void Shoot(float t)
	{
		m_fTestDamage = 0;
		m_fControlDamage = 0;
		m_fTestSpeed = 0;
		m_fControlSpeed = 0;
		m_iTestHits = 0;
		m_iControlHits = 0;
		m_iStrayHits = 0;
		m_bSameRound = false;
		m_sTestZone = "none";
		m_sControlZone = "none";
		m_sHullHits = "";
		m_aParts.Clear();
		m_aPartHealth.Clear();
		CollectParts(m_Target);
		PlaceLines();
		m_iPhase = PHASE_SHOT;
		m_fPhaseStart = t;
		m_TestRound = Fire(m_iRound, m_vStart, m_vDirection, m_fCaseSpeed);
		if (!m_TestRound)
			return;

		ProjectileMoveComponent move = ProjectileMoveComponent.Cast(m_TestRound.FindComponent(ProjectileMoveComponent));
		m_fLaunchSpeed = move.GetVelocity().Length();
		m_ControlRound = Fire(m_iRound, m_vControlAim - m_vDirection * CONTROL_RUN, m_vDirection, m_fCaseSpeed);
	}

	//------------------------------------------------------------------------------------------------
	protected void CollectParts(IEntity parent)
	{
		IEntity child = parent.GetChildren();
		while (child)
		{
			SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(child);
			if (damage)
			{
				m_aParts.Insert(damage);
				m_aPartHealth.Insert(damage.GetHealth());
			}

			CollectParts(child);
			child = child.GetSibling();
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void OnOccupantDamage(notnull BaseDamageContext context)
	{
		if (context.damageType != EDamageType.KINETIC)
			return;

		string zone = "none";
		if (context.struckHitZone)
			zone = context.struckHitZone.GetName();

		// A round that passes the hull may continue as another projectile entity, so the test
		// occupant counts every round but the control's, and the control occupant the reverse.
		if (context.hitEntity == m_TestOccupant && context.damageSource != m_ControlRound)
		{
			if (m_iTestHits == 0)
			{
				m_fTestSpeed = context.impactVelocity.Length();
				m_sTestZone = zone;
				m_bSameRound = context.damageSource == m_TestRound;
			}

			m_iTestHits++;
			m_fTestDamage += context.damageValue;
			return;
		}

		if (context.hitEntity == m_ControlOccupant && context.damageSource != m_TestRound)
		{
			if (m_iControlHits == 0)
			{
				m_fControlSpeed = context.impactVelocity.Length();
				m_sControlZone = zone;
			}

			m_iControlHits++;
			m_fControlDamage += context.damageValue;
			return;
		}

		m_iStrayHits++;
	}

	//------------------------------------------------------------------------------------------------
	//! Logs the speed at which the test round meets each boat surface.
	protected void OnTargetDamage(notnull BaseDamageContext context)
	{
		if (m_iPhase != PHASE_SHOT || context.damageSource == m_ControlRound || context.damageType != EDamageType.KINETIC)
			return;

		m_sHullHits += string.Format("/%1", context.impactVelocity.Length().ToString(-1, 0));
	}

	//------------------------------------------------------------------------------------------------
	//! eturn false when the case is to be tried again
	protected bool RecordCase()
	{
		bool valid = m_fControlDamage > 0;
		if (!valid && m_iAttempt + 1 < ATTEMPTS)
		{
			m_iAttempt++;
			Log(string.Format("event=penetration_retry round=%1 %2 attempt=%3 control_hits=%4 test_hits=%5", RoundName(m_iRound), m_sCaseLabel, m_iAttempt, m_iControlHits, m_iTestHits));
			return false;
		}

		m_iAttempt = 0;
		int partsHit = 0;
		foreach (int part, SCR_DamageManagerComponent damage : m_aParts)
		{
			if (damage && damage.GetHealth() < m_aPartHealth[part])
				partsHit++;
		}

		bool hurt = m_fTestDamage > 0;
		int reached = 0;
		if (m_iTestHits > 0)
			reached = 1;

		float share = 0;
		if (valid)
			share = 100 * m_fTestDamage / m_fControlDamage;

		if (!valid)
			m_iInvalid++;
		else if (m_bGlass && hurt)
			m_aGlassHurt[m_iRound] = m_aGlassHurt[m_iRound] + 1;
		else if (!m_bGlass)
		{
			m_aValid[m_iRound] = m_aValid[m_iRound] + 1;
			if (hurt)
			{
				m_aHurt[m_iRound] = m_aHurt[m_iRound] + 1;
				m_aHurtShare[m_iRound] = m_aHurtShare[m_iRound] + share;
			}
		}

		string first = string.Format("event=penetration_case round=%1 class=%2 %3 speed=%4 launch=%5 reached=%6 damage_pct=%7", RoundName(m_iRound), m_aRoundClasses[m_iRound], m_sCaseLabel, m_fCaseSpeed.ToString(-1, 0), m_fLaunchSpeed.ToString(-1, 0), reached, share.ToString(-1, 1));
		string second = string.Format(" test_damage=%1 control_damage=%2 inside_speed=%3 control_speed=%4 zone=%5 control_zone=%6 same_round=%7 valid=%8", m_fTestDamage.ToString(-1, 2), m_fControlDamage.ToString(-1, 2), m_fTestSpeed.ToString(-1, 0), m_fControlSpeed.ToString(-1, 0), m_sTestZone, m_sControlZone, m_bSameRound, valid);
		Log(first + second + string.Format(" stray_hits=%1 parts_hit=%2 hull_hit_speeds=%3", m_iStrayHits, partsHit, m_sHullHits));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void NextCase(float t)
	{
		RemoveOccupants();
		if (m_TargetDamage)
			m_TargetDamage.FullHeal();

		m_iCase++;
		if (m_iCase < CaseCount())
		{
			StartCase(t);
			return;
		}

		int hurt = m_aHurt[m_iRound];
		int valid = m_aValid[m_iRound];
		float meanShare = 0;
		if (hurt > 0)
			meanShare = m_aHurtShare[m_iRound] / hurt;

		float hurtShare = 0;
		if (valid > 0)
			hurtShare = hurt / (float)valid;

		Log(string.Format("event=penetration_round round=%1 class=%2 hull_hurt=%3/%4 hurt_share=%5 mean_damage_pct=%6 glass_hurt=%7/%8", RoundName(m_iRound), m_aRoundClasses[m_iRound], hurt, valid, hurtShare.ToString(-1, 3), meanShare.ToString(-1, 1), m_aGlassHurt[m_iRound], m_aGlassNames.Count()));
		m_iRound++;
		if (m_iRound < m_aRounds.Count())
		{
			SpawnTarget(t);
			return;
		}

		Judge();
	}

	//------------------------------------------------------------------------------------------------
	protected void Judge()
	{
		RemoveTarget();
		Case("controls_hit", m_iInvalid == 0, string.Format("invalid_cases=%1", m_iInvalid));
		int glassHurt = 0;
		foreach (int glass : m_aGlassHurt)
		{
			glassHurt += glass;
		}

		int glassCases = m_aGlassNames.Count() * m_aRounds.Count();
		Case("glass_never_stops", glassHurt == glassCases, string.Format("glass_hurt=%1/%2", glassHurt, glassCases));
		foreach (int classIndex, string className : m_aClassNames)
		{
			int hurt = 0;
			int valid = 0;
			float share = 0;
			foreach (int round, string roundClass : m_aRoundClasses)
			{
				if (roundClass != className)
					continue;

				hurt += m_aHurt[round];
				valid += m_aValid[round];
				share += m_aHurtShare[round];
			}

			float hurtShare = 0;
			if (valid > 0)
				hurtShare = hurt / (float)valid;

			float meanShare = 0;
			if (hurt > 0)
				meanShare = share / hurt;

			vector band = m_aClassBands[classIndex];
			Case("hurt_share_" + className, valid > 0 && hurtShare >= band[0] && hurtShare <= band[1], string.Format("hull_hurt=%1/%2 hurt_share=%3 band=%4-%5 mean_damage_pct=%6", hurt, valid, hurtShare.ToString(-1, 3), band[0], band[1], meanShare.ToString(-1, 1)));
		}

		Finish();
	}

	//------------------------------------------------------------------------------------------------
	protected void RemoveOccupants()
	{
		array<IEntity> occupants = {m_TestOccupant, m_ControlOccupant};
		foreach (IEntity occupant : occupants)
		{
			if (!occupant)
				continue;

			SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(occupant);
			if (damage)
				damage.GetOnDamage().Remove(OnOccupantDamage);

			SCR_EntityHelper.DeleteEntityAndChildren(occupant);
		}

		m_TestOccupant = null;
		m_ControlOccupant = null;
	}

	//------------------------------------------------------------------------------------------------
	protected void RemoveTarget()
	{
		RemoveOccupants();
		if (m_TargetDamage)
			m_TargetDamage.GetOnDamage().Remove(OnTargetDamage);

		m_TargetDamage = null;
		if (m_Target)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Target);

		m_Target = null;
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		foreach (IEntity flight : m_aFlights)
		{
			if (flight)
				SCR_EntityHelper.DeleteEntityAndChildren(flight);
		}

		RemoveTarget();
		super.End();
	}
}
