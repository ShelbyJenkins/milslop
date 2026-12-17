// Individual vehicle race using the shared hostile FFA affiliation and roster.
// Each competitor's vehicle comes from one of the game mode's MotorPool pads.
// A matchup with two or more teams is a team race instead: see MS_TeamRace.c.
enum MS_ERaceFinishWait
{
	FIXED_TIME,
	SECOND_PLACE_LAST_CHECKPOINT
}

[EntityEditorProps(insertable: false)]
class MS_RaceCourseMatchupEntityClass : MS_MatchupEntityClass {}

// What every race on a course shares. The checkpoint settings read here are
// those of a course that authors none.
class MS_RaceCourseMatchupEntity : MS_MatchupEntity
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Individual races only. The server draws one prefab per heat for every racer, including respawns. Leave empty to use each pad's vehicle choices.", "et", category: "Race/Vehicles")]
	ref array<ResourceName> m_aRaceVehicles;

	bool HasRaceVehicles() { return m_aRaceVehicles && !m_aRaceVehicles.IsEmpty(); }

	[Attribute("10", UIWidgets.EditBox, "Holds vehicles after racers are seated. Audio plays for countdowns of at least 4 seconds. Team races skip the countdown.", "0 60 1", category: "Race/Start")]
	int m_iStartCountdownSeconds;
	[Attribute("0", UIWidgets.ComboBox, "Starting view for players seated by MotorPool, including respawns. Players can switch views after spawning.", enums: { new ParamEnum("Use Pad Setting", "0"), new ParamEnum("First Person", "1"), new ParamEnum("Third Person", "2") }, category: "Race/Camera")]
	MP_ESpawnCamera m_eSpawnCamera;
	[Attribute("-1", UIWidgets.Slider, "-1 stands the race camera over the course's last line and aims it at the checkpoint before it. 10 to 90 instead looks down at that line at that many degrees below the horizon, facing that checkpoint; 90 looks straight down.", "-1 90 1", category: "Race/Camera")]
	float m_fFinishCameraAngle;

	override MS_AuthoredModeFactory CreateModeFactory() { return new MS_RaceModeFactory(); }
	override string GetModeId() { return "race"; }
	MS_ModeModule CreateRaceModule() { return new MS_RaceModeModule(); }
	bool IsLastSurvivor() { return false; }
	int GetStandardTimeLimitSeconds() { return MS_RaceModeFactory.DEFAULT_TIME_LIMIT_SECONDS; }
	int ResolveRaceTimeLimitSeconds() { return ResolveTimeLimitSeconds(GetStandardTimeLimitSeconds()); }
	int GetStartCheckpoint() { return 0; }
	bool RearmsAtCheckpoints() { return false; }
	int GetRespawnSeconds() { return 3; }
	int GetBotRespawnSeconds() { return -1; }
	string GetFinishPoint() { return ""; }
	string GetAircraftRoute() { return ""; }
	MS_ERaceFinishWait GetFinishWaitRule() { return MS_ERaceFinishWait.SECOND_PLACE_LAST_CHECKPOINT; }
	int GetFinishWaitSeconds() { return 20; }
	int GetShortFinishWaitSeconds() { return 5; }

	// Built once when the server compiles its matchups; every match shares it.
	protected ref MS_RaceTrack m_Track;
	MS_RaceTrack GetTrack() { return m_Track; }

	bool BuildTrack(out string failureReason)
	{
		m_Track = new MS_RaceTrack();
		return m_Track.Build(this, failureReason);
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Race", description: "Vehicle race. Place the course track beneath the matchup and checkpoint markers beneath the track. With one Free for All team, every racer drives a vehicle of their own: each checkpoint owns its respawn pads and the track carries the VoroDeploy pad arena configuration. With two or more teams, each team crews the one vehicle its spawn zones are on: the first across the finish checkpoint wins, a team that can no longer spawn on its vehicle is out, and the round ends Finish Wait Seconds later.")]
class MS_RaceMatchupEntityClass : MS_RaceCourseMatchupEntityClass {}

class MS_RaceMatchupEntity : MS_RaceCourseMatchupEntity
{
	[Attribute("0", UIWidgets.EditBox, "Checkpoint to start everyone at. 0 uses the normal start. The selected checkpoint must have enabled vehicle pads or spawn areas; checkpoints up to it count as completed.", "0 inf 1", category: "Race/Checkpoints")]
	int m_iStartCheckpoint;
	[Attribute("0", UIWidgets.CheckBox, "Restore healthy mounted weapons to their starting ammunition when the racer drives the assigned vehicle through a checkpoint.", category: "Race/Checkpoints")]
	bool m_bRearmAtCheckpoints;
	[Attribute("3", UIWidgets.EditBox, "Respawn delay in seconds before a dead player gets a new vehicle. The player spectates meanwhile. Bots inherit this unless Bot Respawn Seconds is set.", "0 300 1", category: "Race/Respawns")]
	int m_iRespawnSeconds;
	[Attribute("-1", UIWidgets.EditBox, "Respawn delay for dead bots and disconnected players' AI stand-ins, in seconds. -1 inherits Respawn Seconds; zero allows immediate respawn.", "-1 300 1", category: "Race/Respawns")]
	int m_iBotRespawnSeconds;
	[Attribute("", UIWidgets.EditBox, "Optional MS_RaceFinishPoint entity name. The final leg follows this target and uses its finish condition. Blank requires a placed Finish checkpoint.", category: "Race/Finish")]
	string m_sFinishPoint;
	[Attribute("", UIWidgets.EditBox, "Required for aircraft pads. Name of the MotorPool Aircraft Route entity that supplies flight tuning and the optional landing approach. Blank uses native driving.", category: "Race/Bots")]
	string m_sAircraftRoute;
	[Attribute("1", UIWidgets.ComboBox, "Fixed Time uses Finish Wait Seconds. Second Place Last Checkpoint uses the longer wait if second place is already on the final leg when the winner finishes, and the shorter wait otherwise. With no intermediate checkpoints, the start begins the final leg.", "", ParamEnumArray.FromEnum(MS_ERaceFinishWait), category: "Race/Finish")]
	MS_ERaceFinishWait m_eFinishWaitRule;
	[Attribute("20", UIWidgets.EditBox, "Countdown after the first finish for team races and Fixed Time. For Second Place Last Checkpoint, this is the longer wait. Zero goes straight to results.", "0 300 1", category: "Race/Finish")]
	int m_iFinishWaitSeconds;
	[Attribute("5", UIWidgets.EditBox, "Countdown under Second Place Last Checkpoint when second place is still before the last checkpoint or there is no runner-up. Capped at one second below Finish Wait Seconds when that value exceeds one.", "1 299 1", category: "Race/Finish")]
	int m_iShortFinishWaitSeconds;

	override string GetRulesetId() { return "airfield-sprint"; }
	override int GetStartCheckpoint() { return m_iStartCheckpoint; }
	override bool RearmsAtCheckpoints() { return m_bRearmAtCheckpoints; }
	override int GetRespawnSeconds() { return m_iRespawnSeconds; }
	override int GetBotRespawnSeconds() { return m_iBotRespawnSeconds; }
	override string GetFinishPoint() { return m_sFinishPoint; }
	override string GetAircraftRoute() { return m_sAircraftRoute; }
	override MS_ERaceFinishWait GetFinishWaitRule() { return m_eFinishWaitRule; }
	override int GetFinishWaitSeconds() { return m_iFinishWaitSeconds; }
	override int GetShortFinishWaitSeconds() { return m_iShortFinishWaitSeconds; }
}

class MS_RaceModeFactory : MS_AuthoredModeFactory
{
	static const int DEFAULT_TIME_LIMIT_SECONDS = 180;

	override int ResolveTimeLimitSeconds(MS_MatchupEntity matchup) { return MS_RaceCourseMatchupEntity.Cast(matchup).ResolveRaceTimeLimitSeconds(); }
	override int ResolveStartDelaySeconds(MS_MatchupEntity matchup) { return MS_RaceCourseMatchupEntity.Cast(matchup).m_iStartCountdownSeconds; }

	// Two or more teams race as crews, hosted by the team match controller.
	override MS_ModeModule CreateMode(MS_MatchContext context)
	{
		MS_CompiledArenaAuthoring arena;
		MS_CompiledMatchupAuthoring entry;
		string reason;
		if (MS_MatchupCompiler.FindArenaById(GetGame().GetWorld(), context.m_sArenaId, arena, reason))
			entry = arena.FindCompiledMatchupById(context.m_sPlaylistEntryId);
		if (!entry) return new MS_RaceModeModule();
		if (entry.m_aTeams.Count() > 1) return new MS_TeamRaceModeModule(entry);
		return MS_RaceCourseMatchupEntity.Cast(entry.m_Matchup).CreateRaceModule();
	}

	override void ValidateServices(MS_StartupContext context)
	{
		context.RequireComponent(MP_PadVehicleSpawnComponent, "race");
		context.RequireComponent(MS_StandingsLineComponent, "race");
		context.RequireNamedEntity(MS_RaceFinishCamera.CAMERA_NAME, MS_RaceFinishCamera, "race");
		context.RequireSelfHostileFaction("FFA", "race");
		context.RequireResource(MS_BotActor.GROUP_PREFAB, SCR_AIGroup, "race");
		MP_PadVehicleSpawnComponent pads = FindPads(context);
		if (pads && (pads.GetCrewFactionKey() != "FFA" || pads.GetCrewSize() != 1))
			context.Fail("race: MotorPool pad crews must be one FFA driver");
	}

	// Resolves the race's pads and route the way BeginStart will.
	override void ValidateEntry(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry)
	{
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(entry.m_Matchup);
		string owner = "race " + entry.m_sMatchupId;
		int previousErrors = context.m_aErrors.Count();
		if (race.IsLastSurvivor())
			context.RequireComponent(MS_SurvivalPresentationComponent, owner);
		MS_RacePursuerModifierComponent pursuer = MS_RacePursuerModifierComponent.Of(race);
		if (pursuer)
		{
			string marker = owner + " Pursuer " + pursuer.GetOwner().GetName();
			if (!race.IsLastSurvivor()) context.Fail(marker + ": place the marker beneath a Last Survivor matchup");
			context.RequireResource(pursuer.m_rPrefab, ChimeraCharacter, marker);
			Resource character = Resource.Load(pursuer.m_rPrefab);
			if (character && character.IsValid() && !SCR_BaseContainerTools.FindComponentSource(character, AIControlComponent))
				context.Fail(marker + ": the character needs an AIControlComponent");
			context.RequireResource(MS_BotActor.MOVE_WAYPOINT_PREFAB, AIWaypoint, marker);
		}
		if (entry.m_aTeams.Count() > 1)
		{
			if (race.HasRaceVehicles())
				context.Fail(owner + ": Race Vehicles requires an individual race; team spawn zones own their vehicles");
			MS_AggressiveLoiteringModeFactory.ValidateTeams(context, entry, owner);
			return;
		}
		MP_PadVehicleSpawnComponent pads = FindPads(context);
		if (!pads)
			return;
		string reason;
		MS_RaceTrack track = new MS_RaceTrack();
		if (!track.Build(race, reason))
		{
			context.Fail(owner + ": " + reason);
			return;
		}
		bool flown = !race.GetAircraftRoute().IsEmpty();
		if (flown)
		{
			IEntity routeOwner = context.m_World.FindEntityByName(race.GetAircraftRoute());
			MP_AircraftRouteComponent route;
			if (routeOwner)
				route = MP_AircraftRouteComponent.Cast(routeOwner.FindComponent(MP_AircraftRouteComponent));
			if (!route || !route.Validate(reason))
			{
				if (!route) reason = "aircraft route not found: " + race.GetAircraftRoute();
				context.Fail(owner + ": " + reason);
			}
		}
		IEntity padRoot = MS_RaceModeModule.FindPadRoot(race, reason);
		array<ref MP_PadCrewRecord> records = {};
		array<string> errors = {};
		if (!padRoot || !pads.ValidatePadRoot(padRoot, records, reason, race.m_aRaceVehicles, errors))
		{
			if (errors.IsEmpty()) errors.Insert(reason);
			foreach (string problem : errors) context.Fail(owner + ": " + problem);
			if (records.IsEmpty()) return;
		}
		bool hasStart;
		bool hasStartRespawn;
		array<int> checkpoints = {};
		MS_RaceVehicleClearance clearance;
		if (race.HasRaceVehicles()) clearance = new MS_RaceVehicleClearance();
		MS_RaceVehicleClearance connectorVehicles;
		foreach (MP_PadCrewRecord record : records)
		{
			int checkpoint;
			if (!MS_RaceModeModule.ResolvePadCheckpoint(record.m_PadEntity, race, track.GetCheckpointCount(), checkpoint))
				context.Fail(owner + ": race pad must be beneath a checkpoint or a starting group: " + record.m_sPadKey);
			if (!flown && !MS_RaceSpawnConnectorEntity.Validate(record.m_PadEntity, checkpoint, reason))
				context.Fail(owner + ": " + reason);
			checkpoints.Insert(checkpoint);
			if (checkpoint == race.GetStartCheckpoint())
			{
				hasStart = true;
				if (record.m_Binding.IsEligibleForStandardTiming()) hasStartRespawn = true;
			}
			if (!record.m_Binding.Allows(VDEP_ESpawnAffiliation.NAMED_TEAM, "FFA"))
				context.Fail(owner + ": race pad does not admit team FFA: " + record.m_sPadKey);
			MS_RaceSpawnConnectorEntity connector;
			if (!flown) connector = MS_RaceSpawnConnectorEntity.Find(record.m_PadEntity);
			bool waterConnection;
			MS_RaceNavigationOrder directConnection;
			if (connector)
			{
				vector point;
				float distance;
				if (connector.m_bDirectConnection)
				{
					if (connector.Resolve(point, distance))
						directConnection = track.GetNavigation().GetDirectConnectionOrder(distance);
					if (!directConnection)
						context.Fail(owner + " pad " + record.m_sPadKey + ": direct spawn connector needs a Direct navigation order after its destination");
					if (!clearance && !connectorVehicles) connectorVehicles = new MS_RaceVehicleClearance();
				}
				else if (clearance && connector.Resolve(point, distance) && connector.UsesWaterConnection(point))
				{
					waterConnection = true;
					int next = track.GetNavigation().Next(-1, distance);
					if (next < 0 || !track.GetNavigation().Get(next).SupportsWaterConnection())
						context.Fail(owner + " pad " + record.m_sPadKey + ": water spawn connector needs a water navigation order at its destination");
				}
			}
			string pad = owner + " pad " + record.m_sPadKey;
			if (checkpoint >= 0) pad = owner + " checkpoint " + checkpoint + " pad " + record.m_sPadKey;
			foreach (Resource choice : record.m_aVehicleChoices)
			{
				string source = pad + " vehicle " + choice.GetResource().GetResourceName();
				bool alreadyChecked;
				MS_RaceVehicleProfile profile;
				if (clearance) profile = clearance.Inspect(choice, alreadyChecked);
				else if (directConnection)
				{
					bool inspected;
					MS_RaceVehicleProfile connectorProfile = connectorVehicles.Inspect(choice, inspected);
					if (!inspected && !directConnection.ValidateVehicle(choice, connectorProfile, reason))
						context.Fail(source + ": " + reason);
				}
				if (!alreadyChecked)
				{
					ValidatePadVehicle(context, source, choice, flown, race.IsLastSurvivor());
					if (profile && MS_RaceDeckFinishEntity.Cast(track.GetFinishPoint()) && profile.m_iWheels < 2)
						context.Fail(source + ": deck finish needs at least two wheels for deck contact");
					for (int order = 0; profile && !flown && order < track.GetNavigation().Count(); order++)
					{
						if (track.GetNavigation().Get(order).ValidateVehicle(choice, profile, reason)) continue;
						context.Fail(source + ": " + reason);
						break;
					}
				}
				if (!profile) continue;
				if (!profile.Fits(record, reason)) context.Fail(source + ": " + reason);
				if (connector && !waterConnection && !profile.m_Navigation)
					context.Fail(source + ": ground spawn connector needs MotorPool vehicle navigation");
			}
		}
		if (!hasStart)
			context.Fail(owner + ": race requires enabled vehicle pads or spawn areas at Start Checkpoint " + race.GetStartCheckpoint().ToString());
		else if (race.HasRaceVehicles() && !race.IsLastSurvivor() && !hasStartRespawn)
			context.Fail(owner + ": Start Checkpoint needs a vehicle source that admits respawns after the countdown");
		if (clearance && hasStart && !race.IsLastSurvivor())
		{
			for (int lineCheckpoint = 1; lineCheckpoint <= track.GetCheckpointCount(); lineCheckpoint++)
			{
				if (checkpoints.Contains(lineCheckpoint) || lineCheckpoint <= race.GetStartCheckpoint()) continue;
				int previous = MS_RaceModeModule.RespawnCheckpoint(checkpoints, lineCheckpoint);
				int line = track.GetCheckpointLine(lineCheckpoint);
				foreach (int index, MP_PadCrewRecord from : records)
				{
					if (checkpoints[index] != previous || !from.m_Binding.IsEligibleForStandardTiming()
						|| from.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE) continue;
					vector transform[4];
					if (!MS_RaceVehicleClearance.LateJoinTransform(from.m_PadEntity, track.GetLinePoint(line), track.GetLineDirection(line), null, transform))
						context.Fail(string.Format("%1 checkpoint %2: no safe late-join position for the slot from %3; place a respawn source here",
							owner, lineCheckpoint, from.m_sPadKey));
				}
			}
		}
#ifdef WORKBENCH
		if (!context.m_bServer && previousErrors == context.m_aErrors.Count())
			ValidateEditorSpawnAreas(context, arena, race, pads, padRoot, records, owner);
#endif
	}

#ifdef WORKBENCH
	protected void ValidateEditorSpawnAreas(MS_StartupContext context, MS_CompiledArenaAuthoring arena,
		MS_RaceCourseMatchupEntity race, MP_PadVehicleSpawnComponent pads, IEntity root, array<ref MP_PadCrewRecord> records, string owner)
	{
		RV_CompiledZoneAuthoring zone = arena.m_RainbowVeilZone;
		RV_CompiledVeilDescriptor veil = zone.m_Veil;
		RV_ZoneShape shape;
		string reason;
		IEntity previousHost = zone.m_Configuration.GetSelectedOverrideHost();
		IEntity overrideHost;
		if (RV_SettingsComponent.HasAny(race)) overrideHost = race;
		zone.m_Configuration.SelectOverrideHost(overrideHost);
		bool valid;
		if (veil)
		{
			RV_CompiledVeilDescriptor selected;
			valid = RV_ZoneAuthoringCompiler.BuildVeilDescriptor(zone.m_ZoneEntity,
				veil.m_LineEntity, veil.m_MotionEntity, selected, reason)
				&& RV_VeilShapeEvaluator.BuildStaticVeil(selected, shape, reason);
		}
		else
			valid = RV_ZoneAuthoringCompiler.TryBuildZoneShape(zone.m_ZoneEntity, shape);
		zone.m_Configuration.SelectOverrideHost(previousHost);
		if (!valid)
		{
			context.Fail(owner + ": " + reason);
			return;
		}
		VDEP_TeamSpawnAreaRouter router = context.GetEditorSpawnRouter(reason);
		if (!router) { context.Fail(owner + ": " + reason); return; }
		ValidatePlacements(context, owner, race, pads, root, records, shape, router);
	}
#endif

	override void ValidateSpawnAreas(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry)
	{
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(entry.m_Matchup);
		// Teams spawn on their vehicles' zones and use no race pads.
		if (entry.m_aTeams.Count() > 1) return;
		MP_PadVehicleSpawnComponent pads = FindPads(context);
		string reason;
		IEntity root = MS_RaceModeModule.FindPadRoot(race, reason);
		array<ref MP_PadCrewRecord> records = {};
		if (!pads || !root || !pads.ValidatePadRoot(root, records, reason, race.m_aRaceVehicles))
		{
			context.Fail("race " + entry.m_sMatchupId + ": " + reason);
			return;
		}
		RV_PlayZoneComponent playZone = RV_PlayZoneComponent.Cast(context.m_GameMode.FindComponent(RV_PlayZoneComponent));
		IEntity overrideHost;
		if (RV_SettingsComponent.HasAny(race))
			overrideHost = race;
		RV_ZoneShape shape;
		if (!playZone.ValidateZoneSelection(arena.GetArenaId(), overrideHost, shape, reason))
		{
			context.Fail("race " + entry.m_sMatchupId + ": " + reason);
			return;
		}
		ValidatePlacements(context, "race " + entry.m_sMatchupId, race, pads, root, records, shape);
	}

	// Slot containment is common to every candidate that fits the slot.
	protected void ValidatePlacements(MS_StartupContext context, string owner, MS_RaceCourseMatchupEntity race,
		MP_PadVehicleSpawnComponent pads, IEntity root, array<ref MP_PadCrewRecord> records, RV_ZoneShape shape, VDEP_TeamSpawnAreaRouter router = null)
	{
		MS_VoroRainbowVeilPlayArea overall = new MS_VoroRainbowVeilPlayArea();
		overall.SetZoneShape(shape);
		MS_RacePursuerModifierComponent pursuer = MS_RacePursuerModifierComponent.Of(race);
		if (pursuer && !shape.Contains(pursuer.GetOwner().GetOrigin()))
			context.Fail(owner + ": Pursuer " + pursuer.GetOwner().GetName() + " must be inside the starting arena boundary");
		VDEP_SpawnArenaConfigurationComponent config = VDEP_SpawnArenaConfigurationComponent.Cast(root.FindComponent(VDEP_SpawnArenaConfigurationComponent));
		VDEP_SpawnServiceComponent service = VDEP_SpawnServiceComponent.Cast(context.m_GameMode.FindComponent(VDEP_SpawnServiceComponent));
		if (!service) { context.Fail(owner + ": missing spawn service"); return; }
		string arenaKey = config.GetArenaKey();
		string reason;
		MP_AreaVehicleRequest request = new MP_AreaVehicleRequest();
		request.m_sTeamKey = "FFA";
		bool pooled = race.HasRaceVehicles();
		int controllerCount = 1;
		if (pooled) controllerCount = 2;
		foreach (MP_PadCrewRecord area : records)
		{
			int checkpoint;
			// ValidateEntry checked the track before the server retired its moving finish.
			if (!MS_RaceModeModule.ResolvePadCheckpoint(area.m_PadEntity, race, int.MAX, checkpoint) || checkpoint < 0)
				continue;
			if (!pooled && area.m_PadEntity.IsExactPadSource())
			{
				if (!service.ValidateExactPad(arenaKey, "FFA", area.m_sPadKey, pads.CreatePadVehicleProfile(area), overall, reason, router))
					context.Fail(string.Format("%1: pad %2 at checkpoint %3, world position %4: %5", owner, area.m_sPadKey,
						checkpoint, area.m_Binding.GetCurrentPosition(), reason));
				continue;
			}
			array<VDEP_ESpawnTiming> timings = {};
			if (checkpoint == race.GetStartCheckpoint()) timings.Insert(VDEP_ESpawnTiming.ROUND_START);
			if (timings.IsEmpty() || (pooled && !race.IsLastSurvivor() && area.m_Binding.IsEligibleForStandardTiming()))
				timings.Insert(VDEP_ESpawnTiming.STANDARD);
			bool checkSlot = true;
			bool valid;
			foreach (VDEP_ESpawnTiming timing : timings)
			{
				request.m_eTiming = timing;
				for (int ai = 0; ai < controllerCount; ai++)
				{
					request.m_bAIControlled = ai == 1;
					valid = pads.ValidatePlacement(area, arenaKey, request, overall, router, checkSlot, reason);
					if (!valid) break;
					checkSlot = false;
				}
				if (valid) continue;
				context.Fail(string.Format("%1 checkpoint %2 pad %3: %4 (AI=%5): %6", owner, checkpoint, area.m_sPadKey,
					typename.EnumToString(VDEP_ESpawnTiming, timing), request.m_bAIControlled, reason));
				break;
			}
		}
	}

	// What the race's AI drivers, late joiners and aircraft need from a pad's vehicle.
	protected static void ValidatePadVehicle(MS_StartupContext context, string owner, Resource vehicle, bool flown, bool survival)
	{
		IEntityComponentSource airplane = SCR_BaseContainerTools.FindComponentSource(vehicle, MP_AirplaneSpawnComponent);
		if (airplane && !flown)
			context.Fail(owner + ": aircraft requires an Aircraft Route");
		if (survival && !MP_VehicleNavigationComponent.FindNavigationSource(vehicle))
			context.Fail(owner + ": last-survivor vehicles need MotorPool navigation");
		if (!SCR_BaseContainerTools.FindComponentSource(vehicle, FactionAffiliationComponent))
			context.Fail(owner + ": needs FactionAffiliationComponent");
		if (!SCR_BaseContainerTools.FindComponentSource(vehicle, SCR_AIVehicleUsageComponent))
			context.Fail(owner + ": needs SCR_AIVehicleUsageComponent for its AI driver");
		if (!SCR_BaseContainerTools.FindComponentSource(vehicle, SCR_EditableVehicleComponent))
			context.Fail(owner + ": needs SCR_EditableVehicleComponent to place late joiners");
		if (!SCR_BaseContainerTools.FindComponentSource(vehicle, RplComponent))
			context.Fail(owner + ": needs RplComponent for the starting hold");
		if (!HasPilotSeat(vehicle))
			context.Fail(owner + ": needs SCR_BaseCompartmentManagerComponent with a pilot seat");
		if (flown)
		{
			if (!airplane || !airplane.GetClassName().ToType().IsInherited(MP_AircraftAdapterComponent)
				|| airplane.GetClassName() == "MP_AircraftAdapterComponent" || !airplane.GetObject("m_FlightProfile"))
				context.Fail(owner + ": needs a concrete aircraft adapter with a flight profile");
			else if (airplane.GetClassName().ToType().IsInherited(MP_PropellerFlightAdapterComponent)
				&& (!SCR_BaseContainerTools.FindComponentSource(vehicle, PFC_FlightController)
				|| !SCR_BaseContainerTools.FindComponentSource(vehicle, PFC_FlightModel)))
				context.Fail(owner + ": propeller flight adapter needs its flight controller and model");
		}
		context.ValidatePrefab(owner, vehicle);
	}

	protected static bool HasPilotSeat(Resource vehicle)
	{
		IEntityComponentSource compartments = SCR_BaseContainerTools.FindComponentSource(vehicle, SCR_BaseCompartmentManagerComponent);
		if (!compartments)
			return false;
		BaseContainerList slots = compartments.GetObjectArray("CompartmentSlots");
		for (int index = 0; slots && index < slots.Count(); index++)
		{
			typename slot = slots.Get(index).GetClassName().ToType();
			if (slot && slot.IsInherited(PilotCompartmentSlot))
				return true;
		}
		return false;
	}

	protected static MP_PadVehicleSpawnComponent FindPads(MS_StartupContext context)
	{
		if (!context.m_GameMode)
			return null;
		return MP_PadVehicleSpawnComponent.Cast(context.m_GameMode.FindComponent(MP_PadVehicleSpawnComponent));
	}

	override bool AddMatchup(MS_ScenarioCompiledAuthoring compiled, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry, out string failureReason)
	{
		failureReason = "";
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(entry.m_Matchup);
		if (race.IsLastSurvivor() && entry.m_aTeams.Count() != 1)
		{
			failureReason = "last-survivor requires one FFA pool: " + entry.m_sMatchupId;
			return false;
		}
		if ((race.GetFinishWaitRule() != MS_ERaceFinishWait.FIXED_TIME
				&& race.GetFinishWaitRule() != MS_ERaceFinishWait.SECOND_PLACE_LAST_CHECKPOINT)
			|| race.GetFinishWaitSeconds() < 0 || race.GetFinishWaitSeconds() > 300
			|| race.GetShortFinishWaitSeconds() < 1 || race.GetShortFinishWaitSeconds() > 299)
		{
			failureReason = "race requires valid finish-wait settings: " + entry.m_sMatchupId;
			return false;
		}
		if (race.m_iStartCountdownSeconds < 0 || race.m_iStartCountdownSeconds > 60)
		{
			failureReason = "Race / Start / Start Countdown Seconds must be 0 to 60: " + entry.m_sMatchupId;
			return false;
		}
		if (!race.BuildTrack(failureReason))
		{
			failureReason += ": " + entry.m_sMatchupId;
			return false;
		}
		if (entry.m_aTeams.Count() > 1)
		{
			MS_TeamRaceRules teamRace = new MS_TeamRaceRules();
			if (!teamRace.Build(entry, null, failureReason))
			{
				failureReason += ": " + entry.m_sMatchupId;
				return false;
			}
			// A team race plays on the team match controller.
			compiled.ShareMode(new MS_AggressiveLoiteringModeFactory());
			return true;
		}
		if (race.GetRespawnSeconds() < 0 || race.GetRespawnSeconds() > 300
			|| race.GetBotRespawnSeconds() < -1 || race.GetBotRespawnSeconds() > 300)
		{
			failureReason = "race respawn delays must be 0 to 300 seconds; bot delay may be -1 to inherit: " + entry.m_sMatchupId;
			return false;
		}
		array<MS_MatchModifierComponent> modifiers = {};
		MS_MatchModifierComponent.Collect(race, modifiers);
		foreach (MS_MatchModifierComponent modifier : modifiers)
		{
			MS_RaceModifierComponent raceModifier = MS_RaceModifierComponent.Cast(modifier);
			failureReason = "this modifier does not belong beneath a race";
			if (raceModifier && raceModifier.Validate(race, failureReason)) continue;
			failureReason = modifier.GetOwner().GetName() + ": " + failureReason + ": " + entry.m_sMatchupId;
			return false;
		}
		foreach (MS_CompiledMatchupTeamAuthoring team : entry.m_aTeams)
		{
			if (team.m_sTeamKey != "FFA" || !team.m_bRandomSpawnInArena)
			{
				failureReason = "individual race requires the FFA affiliation and individual arena spawns: " + entry.m_sMatchupId;
				return false;
			}
		}
		return true;
	}
}

class MS_Racer
{
	// Bound when the competitor's first vehicle is handed over.
	MS_Participant m_Participant;
	// A pending possession can finish later without taking this result with it.
	ref MS_Participant m_FinishedParticipant;
	int m_iPlayerId;
	PlayerController m_PlayerController;
	// The pad this competitor's vehicle comes from, and the bot that drives it when
	// the pad seats its own crew.
	string m_sPadKey;
	MP_VehiclePadEntity m_SourcePad;
	// Every starting slot was taken at the start: this competitor does not hold
	// up the start and gets a vehicle from the first slot the field clears.
	bool m_bWaitingForStartingSlot;
	bool m_bAreaRequest;
	int m_iRequestedPad;
	ref array<int> m_aFailedPads = {};
	bool m_bSpawnUnavailable;
	int m_iRespawnCheckpoint;
	int m_iRecoveryCheckpoint;
	string m_sBotKey;
	bool m_bHandedOver;
	bool m_bReady;
	IEntity m_Vehicle;
	ref MS_RaceVehicleAmmo m_Ammo;
	IEntity m_Driver;
	SCR_AIGroup m_Group;
	SCR_AIWaypoint m_NavigationWaypoint;
	MS_RaceNavigationOrder m_NativeOrderToPrepare;
	ref MP_VehicleSequence m_Sequence;
	ref array<AIWaypoint> m_FootWaypoints = {};
	vector m_PreviousPosition;
	// Distance along the track, and checkpoint and finish lines crossed.
	float m_fTrackDistance;
	// The last poll survives death or a pad handover; progress jumps are timed separately.
	float m_fPreviousTrackDistance;
	float m_fHandoverAt = -1;
	float m_fHandoverTrackDistance;
	int m_iLinesCrossed;
	// Current physical leg resets at respawn; earned checkpoints remain crossed.
	int m_iProgressLine;
	MS_RaceSpawnConnectorEntity m_SpawnConnector;
	vector m_vConnectionPoint;
	float m_fConnectionDistance;
	float m_fLastCheckpointAt = -1;
	float m_fFinishedAt = -1;
	bool m_bEliminated;
	float m_fDeckStoppedAt = -1;
	// When a dead competitor may get a new vehicle, and whom a dead player watches:
	// a player id, -1 for the race camera, -2 for a bot, or 0 for nobody.
	float m_fRespawnAt;
	int m_iWatchedPlayerId;
	IEntity m_WatchedDriver;
	// The loadout whose character the pad creates as a player's driver.
	SCR_BasePlayerLoadout m_Loadout;
	ResourceName m_rCharacterPrefab;
	// The player whose face and skin the driver wears; empty for a bot's own.
	string m_sCharacterIdentity;
	// AI controls the departed player's driver until they return.
	bool m_bStandIn;
	bool m_bStandInSpawned;
	bool m_bStandInControlFailed;
	float m_fSeatDeadline;
	// A late join uses this exact checkpoint even when its vehicle comes from an earlier pad group.
	int m_iJoinCheckpoint;
	int m_iJoiningPlayerId;
	PlayerController m_JoiningController;
	ref MS_RaceTakeover m_Takeover;
	ref MP_AircraftRoute m_Flight;
	// Waiting for the seat or for a bot to regain flight control.
	bool m_bRoutePending;
	bool m_bOnFoot;
	// Current authored AI order; -1 when no ground route is owned.
	int m_iNavigationOrder = -1;

	void UpdateNativeRetries(bool newDestination = false)
	{
		if (!m_NavigationWaypoint || !m_Vehicle) return;
		float progress = m_fTrackDistance;
		if (m_SpawnConnector) progress = -vector.DistanceXZ(m_Vehicle.GetOrigin(), m_vConnectionPoint);
		m_NavigationWaypoint.MP_UpdateSeatedRetries(progress, newDestination);
	}
}

class MS_RaceTakeover : MS_BotTakeover
{
	MS_RaceModeModule m_Owner;
	ref MS_Racer m_Racer;
	bool m_bPadSpawn;

	bool AcceptsMatch(int sequence, int phase, bool started, bool open, float now)
	{
		if (!open || sequence != m_iSequence || now - m_fStartedAt >= 60) return false;
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING) return m_bPadSpawn && !started;
		return phase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE && started;
	}

	void Cancel() { if (m_Request) m_Request.MS_CancelTakeover(); }
	override bool IsValid() { return m_Owner && m_Owner.CanCompleteTakeover(this); }
	override void Finish(bool succeeded) { m_Owner.OnTakeoverFinished(this, succeeded); }
}

class MS_RaceDeploymentPolicy : MS_DeploymentPolicy
{
	MS_RaceModeModule m_Owner;
	void MS_RaceDeploymentPolicy(MS_RaceModeModule owner) { m_Owner = owner; }
	override bool HandlePlayerDisconnect(int playerId) { return m_Owner && m_Owner.PreserveDisconnectedDriver(playerId); }
	override MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry) { return MS_EPlayerAdmission.DEFER; }
}

class MS_RaceModeModule : MS_EnvironmentModeModule
{
	// How long a stand-in waits for the departed player's seat before it comes
	// with a new vehicle instead.
	protected static const float STAND_IN_SEAT_MS = 3000;
	protected static const float STANDINGS_INTERVAL_MS = 250;

	protected static MS_RaceModeModule s_DecidedRace;
	protected MS_RaceCourseMatchupEntity m_Race;
	protected ref array<ref MS_Racer> m_aRacers = {};
	protected float m_fStartedAt;
	protected float m_fCountdownEndsAt = -1;
	protected float m_fDeadline;
	protected float m_fPreviousPoll;
	protected float m_fNextStandingsAt;
	protected bool m_bStarted;
	protected string m_sWinner;
	protected string m_sResultDetail;
	protected ref MS_ParticipantRoster m_Roster = new MS_ParticipantRoster();
	protected MS_DeploymentStateComponent m_State;
	protected MS_SpawnLogic m_Spawn;
	protected SL_TeamSelectionComponent m_Teams;
	protected MP_PadVehicleSpawnComponent m_Pads;
	protected IEntity m_OverriddenPadRoot;
	protected MS_SpectatorComponent m_Spectator;
	protected MS_RaceFinishCamera m_Camera;
	protected ref MS_RaceTrack m_Track;
	protected ref MS_RaceFinishSmoke m_FinishSmoke = new MS_RaceFinishSmoke();
	// Checkpoint per fixed pad, then area; -1 belongs to another matchup.
	protected ref array<int> m_aPadCheckpoints = {};
	protected int m_iNextPad;
	protected MP_AircraftRouteComponent m_AircraftRoute;
	protected MS_StandingsLineComponent m_Progress;

	static bool IsDriverInDecidedRace(IEntity driver)
	{
		if (!driver || !s_DecidedRace) return false;
		foreach (MS_Racer racer : s_DecidedRace.m_aRacers)
		{
			if (racer.m_Participant && racer.m_Driver == driver) return true;
		}
		return false;
	}

	static string FormatRaceTime(float seconds)
	{
		int centiseconds = Math.Max(0, Math.Round(seconds * 100));
		int hours = centiseconds / 360000;
		int minutes = (centiseconds / 6000) % 60;
		int wholeSeconds = (centiseconds / 100) % 60;
		int hundredths = centiseconds % 100;
		return string.Format("%1:%2:%3.%4", hours.ToString(2), minutes.ToString(2), wholeSeconds.ToString(2), hundredths.ToString(2));
	}

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		MS_CompiledArenaAuthoring arena;
		if (!MS_MatchupCompiler.FindArenaById(GetGame().GetWorld(), m_Context.m_sArenaId, arena, failureReason))
			return MS_EOperationStatus.FAILED;
		MS_CompiledMatchupAuthoring entry = arena.FindCompiledMatchupById(m_Context.m_sPlaylistEntryId);
		if (entry) m_Race = MS_RaceCourseMatchupEntity.Cast(entry.m_Matchup);
		if (!m_Race || entry.m_aTeams.Count() != 1)
		{
			failureReason = "race authoring disappeared";
			return MS_EOperationStatus.FAILED;
		}
		m_State = MS_DeploymentStateComponent.GetInstance();
		m_Spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
		m_Teams = SL_TeamSelectionComponent.GetInstance();
		Faction faction = GetGame().GetFactionManager().GetFactionByKey("FFA");
		if (!m_State || !m_Spawn || !m_Teams || !faction || faction.IsFactionFriendly(faction))
		{
			failureReason = "race requires shared deployment and a self-hostile FFA faction";
			return MS_EOperationStatus.FAILED;
		}
		m_Pads = MP_PadVehicleSpawnComponent.Cast(GetGame().GetGameMode().FindComponent(MP_PadVehicleSpawnComponent));
		m_Spectator = MS_SpectatorComponent.GetInstance();
		m_Camera = MS_RaceFinishCamera.Cast(GetGame().GetWorld().FindEntityByName(MS_RaceFinishCamera.CAMERA_NAME));
		if (!m_Spectator || !m_Camera)
		{
			failureReason = "race requires the spectator component and the game mode's finish camera";
			return MS_EOperationStatus.FAILED;
		}
		m_Progress = MS_StandingsLineComponent.Cast(GetGame().GetGameMode().FindComponent(MS_StandingsLineComponent));
		if (!m_Progress)
		{
			failureReason = "race requires the standings line component on the game mode";
			return MS_EOperationStatus.FAILED;
		}
		// The previous match on this course may have left its finish elsewhere.
		m_Track = m_Race.GetTrack();
		if (!m_Track || !m_Track.RefreshFinish(m_Race))
		{
			failureReason = "race track or its finish point is unavailable";
			return MS_EOperationStatus.FAILED;
		}
		int finish = m_Track.GetLineCount() - 1;
		vector checkpoint = m_Track.GetStart();
		if (finish > 0) checkpoint = m_Track.GetLinePoint(finish - 1);
		m_Camera.Aim(m_Race.GetFinishPoint(), m_Track.GetLinePoint(finish), checkpoint, m_Race.m_fFinishCameraAngle);
		if (!m_FinishSmoke.Start(m_Race, m_Track, m_Context.m_Entities, failureReason)
			|| !StartRacePads(failureReason) || !BuildPadCheckpoints(failureReason))
			return MS_EOperationStatus.FAILED;
		if (!m_Race.GetAircraftRoute().IsEmpty() && !ResolveAircraftRoute(failureReason))
			return MS_EOperationStatus.FAILED;
		m_Pads.GetOnPadVehicleSpawned().Insert(OnPadVehicleSpawned);
		m_Pads.SetVehiclesHeld(true);
		// Shared deployment admits nobody: the race creates every racer's body in
		// a vehicle, and a player who joins later takes over a driver or gets a vehicle.
		m_State.ConfigureGameplay(null, 0, 0, new MS_RaceDeploymentPolicy(this));
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_STARTING, 0, m_Context.m_sArenaId, "");
		return PollStart(failureReason);
	}

	static IEntity FindPadRoot(MS_RaceCourseMatchupEntity race, out string failureReason)
	{
		failureReason = "";
		IEntity child = race.GetChildren();
		while (child)
		{
			if (MS_RaceTrackEntity.Cast(child) && child.FindComponent(VDEP_SpawnArenaConfigurationComponent)) return child;
			child = child.GetSibling();
		}
		failureReason = "race track requires a VoroDeploy pad arena configuration";
		return null;
	}

	// Checkpoint ownership follows the hierarchy. Only a direct track group
	// supplies starting pads; the finish cannot own respawns.
	static bool ResolvePadCheckpoint(IEntity pad, MS_RaceCourseMatchupEntity race, int checkpointCount, out int checkpoint)
	{
		checkpoint = -1;
		IEntity ancestor = pad;
		MS_RaceCheckpointEntity marker;
		bool start;
		while (ancestor && ancestor != race)
		{
			if (!marker) marker = MS_RaceCheckpointEntity.Cast(ancestor);
			MS_RaceTrackEntity parentTrack = MS_RaceTrackEntity.Cast(ancestor.GetParent());
			if (MS_RaceRespawnPadsEntity.Cast(ancestor) && parentTrack && parentTrack.GetParent() == race) start = true;
			ancestor = ancestor.GetParent();
		}
		if (ancestor != race) return true;
		if (marker)
		{
			MS_RaceTrackEntity track = MS_RaceTrackEntity.Cast(marker.GetParent());
			if (!track || track.GetParent() != race || marker.m_eType == MS_ERaceCheckpoint.FINISH
				|| marker.m_iCheckpoint < 1 || marker.m_iCheckpoint > checkpointCount) return false;
			checkpoint = marker.m_iCheckpoint;
			return true;
		}
		if (!start) return false;
		checkpoint = 0;
		return true;
	}

	protected bool StartRacePads(out string failureReason)
	{
		IEntity padRoot = FindPadRoot(m_Race, failureReason);
		if (!padRoot)
			return false;
		ResourceName vehicle;
		if (m_Race.HasRaceVehicles())
		{
			vehicle = m_Race.m_aRaceVehicles.GetRandomElement();
			if (vehicle.IsEmpty()) { failureReason = "Race Vehicles contains an empty prefab"; return false; }
		}
		if (!m_Pads || !m_Pads.StartRound(padRoot, vehicle, m_Race.m_eSpawnCamera))
		{
			failureReason = "race could not select its MotorPool pad arena";
			return false;
		}
		if (!vehicle.IsEmpty() || m_Race.m_eSpawnCamera != MP_ESpawnCamera.USE_PAD_SETTING)
			m_OverriddenPadRoot = padRoot;
		return true;
	}

	protected bool ResolveAircraftRoute(out string failureReason)
	{
		IEntity route = GetGame().GetWorld().FindEntityByName(m_Race.GetAircraftRoute());
		if (route) m_AircraftRoute = MP_AircraftRouteComponent.Cast(route.FindComponent(MP_AircraftRouteComponent));
		if (!m_AircraftRoute) { failureReason = "race aircraft route not found: " + m_Race.GetAircraftRoute(); return false; }
		m_AircraftRoute.GetOnFailed().Insert(OnFlightFailed);
		return m_AircraftRoute.Validate(failureReason);
	}

	protected IEntity SpawnOwned(ResourceName prefab, vector position, vector angles, string label)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid()) return null;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(angles, spawn.Transform);
		spawn.Transform[3] = position;
		IEntity entity = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), spawn);
		if (!entity || !m_Context.m_Entities.Adopt(entity, label)) return null;
		return entity;
	}

	protected bool BuildPadCheckpoints(out string failureReason)
	{
		failureReason = "";
		m_aPadCheckpoints.Clear();
		bool hasStart;
		for (int pad = 0; pad < m_Pads.GetPadCount() + m_Pads.GetSpawnAreaCount(); pad++)
		{
			string padKey = m_Pads.GetPadKeyAt(pad);
			IEntity entity = m_Pads.GetPadEntity(padKey);
			if (pad >= m_Pads.GetPadCount())
			{
				MP_PadCrewRecord area = m_Pads.GetSpawnAreaAt(pad - m_Pads.GetPadCount());
				padKey = area.m_sPadKey;
				entity = area.m_PadEntity;
			}
			int checkpoint;
			if (!ResolvePadCheckpoint(entity, m_Race, m_Track.GetCheckpointCount(), checkpoint))
			{
				failureReason = "race pad must be beneath a checkpoint or a starting group: " + padKey;
				return false;
			}
			if (m_Race.GetAircraftRoute().IsEmpty() && !MS_RaceSpawnConnectorEntity.Validate(entity, checkpoint, failureReason)) return false;
			m_aPadCheckpoints.Insert(checkpoint);
			if (checkpoint == m_Race.GetStartCheckpoint())
				hasStart = true;
		}
		if (!hasStart)
			failureReason = "race requires enabled vehicle pads or spawn areas at Start Checkpoint " + m_Race.GetStartCheckpoint().ToString();
		return hasStart;
	}

	// A checkpoint without pads keeps the previous respawn group.
	protected int FindRespawnCheckpoint(int linesCrossed)
	{
		return RespawnCheckpoint(m_aPadCheckpoints, linesCrossed);
	}

	static int RespawnCheckpoint(array<int> checkpoints, int linesCrossed)
	{
		int checkpoint = 0;
		foreach (int linked : checkpoints)
		{
			if (linked > checkpoint && linked <= linesCrossed)
				checkpoint = linked;
		}
		return checkpoint;
	}

	// Staged racers keep their assigned pads until the start releases them.
	protected bool IsPadClaimed(string padKey)
	{
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_sPadKey == padKey && (!m_bStarted || !racer.m_bHandedOver))
				return true;
		}
		return false;
	}

	// Orders pads by a random share of the squared distance to the nearest
	// claimed pad, so the starting field spreads out in a new pattern each race.
	protected void SpreadStartingPads(notnull array<int> pads)
	{
		array<vector> claimed = {};
		foreach (MS_Racer racer : m_aRacers)
		{
			if (!racer.m_bAreaRequest && !racer.m_sPadKey.IsEmpty())
				claimed.Insert(m_Pads.GetPadPosition(racer.m_sPadKey));
		}
		array<float> keys = {};
		foreach (int pad : pads)
		{
			vector position = m_Pads.GetPadPosition(m_Pads.GetPadKeyAt(pad));
			float nearest = float.MAX;
			foreach (vector other : claimed)
				nearest = Math.Min(nearest, vector.DistanceSq(position, other));
			keys.Insert(Math.RandomFloat01() * nearest);
		}
		for (int i = 1; i < pads.Count(); i++)
		{
			for (int j = i; j > 0 && keys[j] > keys[j - 1]; j--)
			{
				keys.SwapItems(j, j - 1);
				pads.SwapItems(j, j - 1);
			}
		}
	}

	protected void InitializeStartCheckpoint(MS_Racer racer)
	{
		int checkpoint = m_Race.GetStartCheckpoint();
		racer.m_iLinesCrossed = Math.Min(checkpoint, m_Track.GetLineCount() - 1);
		racer.m_iRecoveryCheckpoint = checkpoint;
		racer.m_iRespawnCheckpoint = checkpoint;
		if (checkpoint > 0)
			racer.m_fTrackDistance = m_Track.GetLineDistance(m_Track.GetCheckpointLine(checkpoint));
		if (m_bStarted && racer.m_iLinesCrossed >= m_Track.GetLineCount() - 1)
			racer.m_fLastCheckpointAt = GetGame().GetWorld().GetWorldTime();
	}

	// An AI navigation marker's Test Start: a racer joining the course before it continues from it.
	protected bool MoveToTestStart(MS_Racer racer)
	{
		float distance;
		vector position, direction;
		BaseGameEntity vehicle = BaseGameEntity.Cast(racer.m_Vehicle);
		if (m_AircraftRoute || !vehicle || !m_Track.GetNavigation().GetTestStart(distance, position, direction)
			|| racer.m_fConnectionDistance >= distance) return false;
		TraceParam trace = new TraceParam();
		trace.Start = position + vector.Up * 10;
		trace.End = position - vector.Up * 20;
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS | TraceFlags.OCEAN;
		trace.LayerMask = EPhysicsLayerPresets.Vehicle;
		trace.Exclude = vehicle;
		float fraction = GetGame().GetWorld().TraceMove(trace, null);
		vector transform[4];
		transform[0] = Vector(direction[2], 0, -direction[0]);
		transform[1] = vector.Up;
		transform[2] = direction;
		// A metre above the surface, so any vehicle settles onto it.
		transform[3] = trace.Start + (trace.End - trace.Start) * fraction + vector.Up;
		vehicle.Teleport(transform);
		Physics physics = vehicle.GetPhysics();
		if (physics)
		{
			physics.SetVelocity(vector.Zero);
			physics.SetAngularVelocity(vector.Zero);
		}
		racer.m_PreviousPosition = transform[3];
		int lastCheckpointLine = m_Track.GetLineCount() - 1;
		int line;
		while (line < lastCheckpointLine && m_Track.GetLineDistance(line) < distance) line++;
		racer.m_iLinesCrossed = Math.Max(racer.m_iLinesCrossed, line);
		racer.m_iProgressLine = line;
		racer.m_fTrackDistance = distance;
		if (line == lastCheckpointLine && racer.m_fLastCheckpointAt < 0)
			racer.m_fLastCheckpointAt = GetGame().GetWorld().GetWorldTime();
		PrintFormat("MS_RACE event=test_start competitor=%1 distance=%2", racer.m_Participant.m_sId, distance, level: LogLevel.DEBUG);
		return true;
	}

	// Each competitor requests a pad for a vehicle. A player joins once their
	// loadout is assigned. The vehicle is set up when the pad hands it over.
	protected void AddRacer(int playerId, string botKey)
	{
		SCR_BasePlayerLoadout loadout;
		if (playerId > 0 && !m_Spawn.ResolveVoroPlayerLoadout(playerId, loadout))
			return;
		MS_Racer racer = new MS_Racer();
		InitializeStartCheckpoint(racer);
		racer.m_iPlayerId = playerId;
		racer.m_sBotKey = botKey;
		if (playerId > 0)
			racer.m_PlayerController = GetGame().GetPlayerManager().GetPlayerController(playerId);
		m_aRacers.Insert(racer);
		RequestVehicle(racer);
	}

	protected void AddMissingBotRacers()
	{
		if (!HasBotVacancy()) return;
		array<string> racingBots = {};
		foreach (MS_Racer racer : m_aRacers)
		{
			if (!racer.m_sBotKey.IsEmpty()) racingBots.Insert(racer.m_sBotKey);
		}
		foreach (SL_BotSlot slot : m_Teams.GetDesiredBotSlots())
		{
			if (slot.teamKey != "FFA" || racingBots.Contains(slot.botKey)) continue;
			AddRacer(0, slot.botKey);
			if (!HasBotVacancy()) return;
		}
	}

	// MotorPool admits requests and reclaims eligible vehicles. Busy pads are
	// retried; the race chooses only the checkpoint and distributes requests.
	protected void RequestVehicle(MS_Racer racer)
	{
		string reason;
		if (TryRequestVehicle(racer, reason)) return;
		racer.m_bSpawnUnavailable = true;
		PrintFormat("MS_RACE event=spawn_unavailable playerId=%1 bot=%2 reason=%3", racer.m_iPlayerId, racer.m_sBotKey, reason, level: LogLevel.WARNING);
	}

	protected bool TryRequestVehicle(MS_Racer racer, out string reason)
	{
		reason = "";
		array<ResourceName> created = {};
		MS_OPZOIdentityAdapterComponent identityAdapter = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		ResourceName character;
		if (racer.m_iPlayerId > 0)
		{
			SCR_BasePlayerLoadout loadout;
			if (!m_Spawn.ResolveVoroPlayerLoadout(racer.m_iPlayerId, loadout))
				return true;
			racer.m_Loadout = loadout;
			if (identityAdapter && !identityAdapter.ResolveCharacter(racer.m_iPlayerId, "", "FFA", character))
				return true;
			if (character.IsEmpty())
				character = MS_FFARiflemanKits.PlayerCharacter(racer.m_iPlayerId, loadout);
			if (character.IsEmpty()) return true;
			racer.m_rCharacterPrefab = character;
			racer.m_sCharacterIdentity = MS_DisconnectStandIns.GetIdentity(racer.m_iPlayerId);
			created.Insert(character);
		}
		else if (!racer.m_sBotKey.IsEmpty())
		{
			if (identityAdapter && !identityAdapter.ResolveCharacter(0, racer.m_sBotKey, "FFA", character))
			{
				reason = "race bot has no profile to choose its team loadout by";
				return false;
			}
			if (character.IsEmpty() && m_Pads.GetDefaultCrewCharacter() == MS_FFARiflemanKits.PREFAB)
				character = m_State.GetBotRiflemanKit(racer.m_sBotKey);
			if (!character.IsEmpty())
				racer.m_rCharacterPrefab = character;
			racer.m_sCharacterIdentity = "";
		}
		int checkpoint = FindRespawnCheckpoint(Math.Max(racer.m_iLinesCrossed, racer.m_iRecoveryCheckpoint));
		bool aiControlled = racer.m_iPlayerId <= 0 || racer.m_bStandIn;
		VDEP_ESpawnTiming timing = VDEP_ESpawnTiming.STANDARD;
		if (!m_bStarted) timing = VDEP_ESpawnTiming.ROUND_START;
		for (int index = 0; index < m_Pads.GetSpawnAreaCount(); index++)
		{
			int area = m_Pads.GetPadCount() + index;
			if (m_aPadCheckpoints[area] != checkpoint || racer.m_aFailedPads.Contains(area))
				continue;
			MP_AreaVehicleRequest request = new MP_AreaVehicleRequest();
			request.m_sTeamKey = "FFA";
			request.m_bAIControlled = aiControlled;
			request.m_bStartEngine = true;
			request.m_eTiming = timing;
			request.m_aOccupantPrefabs.Copy(created);
			request.m_rCrewCharacterPrefab = racer.m_rCharacterPrefab;
			if (!m_Pads.QueueAreaVehicle(m_Pads.GetSpawnAreaAt(index).m_sPadKey, request, racer.m_sPadKey))
				continue;
			racer.m_iRequestedPad = area;
			racer.m_bAreaRequest = true;
			racer.m_iRespawnCheckpoint = checkpoint;
			racer.m_bWaitingForStartingSlot = false;
			return true;
		}
		bool busy;
		// Fixed pads on courses with their own vehicles use standard requests.
		if (!m_Race.HasRaceVehicles())
		{
			timing = VDEP_ESpawnTiming.STANDARD;
			aiControlled = false;
		}
		int count = m_Pads.GetPadCount();
		array<int> pads = {};
		for (int offset = 0; offset < count; offset++)
		{
			int next = (m_iNextPad + offset) % count;
			if (m_aPadCheckpoints[next] == checkpoint && !racer.m_aFailedPads.Contains(next))
				pads.Insert(next);
		}
		if (!m_bStarted)
			SpreadStartingPads(pads);
		foreach (int pad : pads)
		{
			string padKey = m_Pads.GetPadKeyAt(pad);
			if (IsPadClaimed(padKey) || (racer.m_bWaitingForStartingSlot && m_Pads.GetPadVehicle(padKey)))
			{
				busy = true;
				continue;
			}
			MP_EPadRequestStatus status = m_Pads.TryRequestPadVehicle(padKey, null, "FFA", created,
				racer.m_rCharacterPrefab, startEngine: true, timing: timing, aiControlled: aiControlled);
			if (status == MP_EPadRequestStatus.BUSY)
				busy = true;
			if (status != MP_EPadRequestStatus.ACCEPTED)
				continue;
			racer.m_sPadKey = padKey;
			racer.m_iRequestedPad = pad;
			racer.m_bAreaRequest = false;
			racer.m_iRespawnCheckpoint = checkpoint;
			racer.m_bWaitingForStartingSlot = false;
			m_iNextPad = (pad + 1) % count;
			return true;
		}
		if (busy)
		{
			racer.m_fRespawnAt = GetGame().GetWorld().GetWorldTime() + MP_PadVehicleSpawnComponent.PAD_CHECK_MS;
			if (!m_bStarted && !racer.m_bWaitingForStartingSlot)
			{
				PrintFormat("MS_RACE event=starting_slots_full playerId=%1 bot=%2 queued=1", racer.m_iPlayerId, racer.m_sBotKey, level: LogLevel.DEBUG);
				racer.m_bWaitingForStartingSlot = true;
			}
			return true;
		}
		reason = "race pads cannot serve checkpoint " + checkpoint.ToString();
		return false;
	}

	// A departed player's controller is gone, and so is the reference to it.
	protected bool IsConnected(int playerId, PlayerController controller)
	{
		return controller && GetGame().GetPlayerManager().GetPlayerController(playerId) == controller;
	}

	protected bool IsRacing(int playerId)
	{
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_iPlayerId == playerId)
				return true;
		}
		return false;
	}

	// A competitor who dies requests a new vehicle from a pad under the same
	// identity once the respawn delay has passed, and waits while MotorPool
	// reports busy pads; a dead bot or stand-in is replaced by the pad's crew. A player takes
	// over the body the pad created in the driver's seat. Until then a dead
	// player spectates, and one coming from the warm-up, who has no body yet,
	// keeps the loading screen.
	protected void RespawnRacers()
	{
		string reason;
		PlayerManager manager = GetGame().GetPlayerManager();
		float now = GetGame().GetWorld().GetWorldTime();
		for (int index = m_aRacers.Count() - 1; index >= 0; index--)
		{
			MS_Racer racer = m_aRacers[index];
			if (racer.m_bEliminated)
			{
				if (racer.m_iPlayerId > 0 && IsConnected(racer.m_iPlayerId, racer.m_PlayerController)) Spectate(racer);
				continue;
			}
			if (!racer.m_bHandedOver && !racer.m_sPadKey.IsEmpty() && !m_Pads.IsPadRequestPending(racer.m_sPadKey))
				RejectPad(racer, "request ended before vehicle handover");
			bool bot = !racer.m_sBotKey.IsEmpty();
			int playerId = racer.m_iPlayerId;
			// During staging PollStart lets a departed player go; in the live race a
			// stand-in takes over.
			if (!bot && !racer.m_bStandIn && !IsConnected(playerId, racer.m_PlayerController))
			{
				if (!m_bStarted) continue;
				// A competitor who never had a vehicle leaves nothing to stand in for.
				if (!racer.m_Participant)
				{
					if (racer.m_bAreaRequest) m_Pads.ReleasePadSet(racer.m_sPadKey);
					m_aRacers.Remove(index);
					continue;
				}
				StandIn(racer, now);
			}
			if (racer.m_bStandIn && !racer.m_bStandInControlFailed && IsAlive(racer.m_Driver) && !racer.m_Group)
			{
				if (!StartStandInDriver(racer, reason)) StandInControlFailed(racer, reason);
			}
			// A bot races on while a player takes it over, until the possession
			// answers or the player leaves.
			if (racer.m_Takeover)
			{
				if (CanCompleteTakeover(racer.m_Takeover)) continue;
				if (!m_bStarted && racer.m_Takeover.m_bPadSpawn) racer.m_bWaitingForStartingSlot = true;
				CancelDriverPossession(racer);
			}
			if (racer.m_fFinishedAt >= 0)
			{
				MaintainFinisher(racer);
				continue;
			}
			if ((racer.m_bStandIn || racer.m_iJoiningPlayerId > 0) && racer.m_bHandedOver && !racer.m_Driver && IsDrivable(racer.m_Vehicle)
				&& now < racer.m_fSeatDeadline)
			{
				if (!SeatStandIn(racer, reason)) StandInControlFailed(racer, reason);
				if (!racer.m_Driver)
					continue;
			}
			if (racer.m_bHandedOver && !IsAlive(racer.m_Driver))
			{
				StopRoute(racer);
				racer.m_SpawnConnector = null;
				ReleaseDriverGroup(racer);
				if (m_bStarted && m_Race.IsLastSurvivor())
				{
					CancelDriverPossession(racer);
					racer.m_bEliminated = true;
					if (bot) m_Teams.SetBotActorPresent(racer.m_sBotKey, false);
					if (playerId > 0) Spectate(racer);
					continue;
				}
				if (racer.m_bStandIn && racer.m_bStandInSpawned && !HasBotVacancy(racer))
				{
					m_aRacers.Remove(index);
					continue;
				}
				if (bot)
					m_Teams.SetBotActorPresent(racer.m_sBotKey, false);
				racer.m_Driver = null;
				racer.m_bStandInSpawned = false;
				racer.m_bStandInControlFailed = false;
				racer.m_Vehicle = null;
				racer.m_Ammo = null;
				racer.m_sPadKey = "";
				racer.m_bHandedOver = false;
				racer.m_bReady = false;
				racer.m_iRespawnCheckpoint = FindRespawnCheckpoint(Math.Max(racer.m_iLinesCrossed, racer.m_iRecoveryCheckpoint));
				racer.m_fTrackDistance = 0;
				if (racer.m_iRespawnCheckpoint > 0)
					racer.m_fTrackDistance = m_Track.GetLineDistance(m_Track.GetCheckpointLine(racer.m_iRespawnCheckpoint));
				// Publish the setback during the wait, preserving progress before this poll for timeout resolution.
				racer.m_fHandoverAt = now;
				racer.m_fHandoverTrackDistance = racer.m_fTrackDistance;
				int respawnSeconds = m_Race.GetRespawnSeconds();
				if ((bot || racer.m_bStandIn) && m_Race.GetBotRespawnSeconds() >= 0)
					respawnSeconds = m_Race.GetBotRespawnSeconds();
				racer.m_fRespawnAt = now;
				if (m_bStarted) racer.m_fRespawnAt += respawnSeconds * 1000;
			}
			if (!bot && !racer.m_bStandIn)
			{
				if (racer.m_bSpawnUnavailable) Spectate(racer);
				IEntity body = manager.GetPlayerControlledEntity(playerId);
				if (body && !IsAlive(body))
					Spectate(racer);
				// The player takes over the new driver once it is in its seat.
				if (racer.m_bHandedOver && body != racer.m_Driver && !racer.m_Takeover && IsSeated(racer)
					&& PlaceLateJoin(racer))
					RequestDriverPossession(racer, playerId, racer.m_PlayerController, true);
			}
			if (bot && !racer.m_bHandedOver && !CanFieldBot(racer))
			{
				if (!racer.m_sPadKey.IsEmpty()) m_Pads.ReleasePadSet(racer.m_sPadKey);
				m_aRacers.Remove(index);
				continue;
			}
			if (racer.m_bSpawnUnavailable || !racer.m_sPadKey.IsEmpty() || now < racer.m_fRespawnAt) continue;
			if (!m_bStarted && m_fCountdownEndsAt >= 0) continue;
			RequestVehicle(racer);
		}
	}

	protected bool CanFieldBot(MS_Racer racer)
	{
		SL_BotSlot slot = m_Teams.GetBotSlot(racer.m_sBotKey);
		return slot && slot.desired && HasBotVacancy(racer);
	}

	protected bool HasBotVacancy(MS_Racer subject = null)
	{
		int desired = m_Teams.GetDesiredBotSlotCount();
		if (m_aRacers.Count() < desired) return true;
		int occupied;
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer == subject || (!racer.m_bStandIn && racer.m_sBotKey.IsEmpty())) continue;
			if (racer.m_Takeover || (!racer.m_bHandedOver && !racer.m_sPadKey.IsEmpty()) || IsAlive(racer.m_Driver)) occupied++;
		}
		return occupied < desired;
	}

	protected void MaintainFinisher(MS_Racer racer)
	{
		if (racer.m_iPlayerId <= 0) return;
		if (!IsAlive(GetGame().GetPlayerManager().GetPlayerControlledEntity(racer.m_iPlayerId)))
			Spectate(racer);
		else if (racer.m_iWatchedPlayerId != 0)
		{
			m_Spectator.EndSpectating(racer.m_iPlayerId);
			racer.m_iWatchedPlayerId = 0;
		}
	}

	// The last human includes a connected competitor waiting for a respawn.
	protected MS_Racer FindLastHuman()
	{
		MS_Racer last;
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_iPlayerId <= 0 || !IsConnected(racer.m_iPlayerId, racer.m_PlayerController)) continue;
			if (!last || racer.m_fTrackDistance < last.m_fTrackDistance) last = racer;
		}
		return last;
	}

	protected bool PlaceLateJoin(MS_Racer racer)
	{
		if (racer.m_iJoinCheckpoint <= 0) return true;
		MP_VehiclePadEntity pad = racer.m_SourcePad;
		bool airborne = pad && pad.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE;
		if (!airborne && racer.m_iRespawnCheckpoint != racer.m_iJoinCheckpoint)
		{
			int line = m_Track.GetCheckpointLine(racer.m_iJoinCheckpoint);
			vector position = m_Track.GetLinePoint(line);
			vector transform[4];
			if (m_Race.HasRaceVehicles())
			{
				if (!MS_RaceVehicleClearance.LateJoinTransform(pad, position, m_Track.GetLineDirection(line), racer.m_Vehicle, transform)) return false;
				position = transform[3];
			}
			else
			{
				foreach (MS_Racer other : m_aRacers)
				{
					if (other != racer && other.m_Vehicle && vector.DistanceXZ(other.m_Vehicle.GetOrigin(), position) < 8) return false;
				}
				position[1] = GetGame().GetWorld().GetSurfaceY(position[0], position[2]) + 0.3;
				Math3D.DirectionAndUpMatrix(m_Track.GetLineDirection(line), vector.Up, transform);
				transform[3] = position;
			}
			SCR_EditableVehicleComponent editable = SCR_EditableVehicleComponent.Cast(racer.m_Vehicle.FindComponent(SCR_EditableEntityComponent));
			if (!editable || !editable.SetTransform(transform)) return false;
			racer.m_SpawnConnector = null;
			racer.m_PreviousPosition = position;
			racer.m_iProgressLine = Math.Min(racer.m_iJoinCheckpoint, m_Track.GetLineCount() - 1);
			racer.m_fTrackDistance = m_Track.GetLineDistance(line);
		}
		racer.m_fHandoverAt = GetGame().GetWorld().GetWorldTime();
		racer.m_fHandoverTrackDistance = racer.m_fTrackDistance;
		if (racer.m_iLinesCrossed >= m_Track.GetLineCount() - 1)
			racer.m_fLastCheckpointAt = racer.m_fHandoverAt;
		racer.m_iJoinCheckpoint = 0;
		return true;
	}

	// A dead player follows the leading living racer, human or bot, until that
	// racer dies, or watches the race camera while nobody else is racing.
	protected void Spectate(MS_Racer racer)
	{
		if (racer.m_iWatchedPlayerId != 0 && IsAlive(racer.m_WatchedDriver))
			return;
		int leader = -1;
		foreach (int index, MS_Racer other : m_aRacers)
		{
			if (other == racer || !other.m_Participant || !IsAlive(other.m_Driver)) continue;
			if (leader < 0 || IsAhead(index, leader))
				leader = index;
		}
		int playerId = racer.m_iPlayerId;
		IEntity driver;
		int watched = -1;
		bool watching;
		if (leader < 0)
		{
			if (racer.m_iWatchedPlayerId == -1)
				return;
			watching = m_Spectator.BeginCameraSpectating(playerId, MS_RaceFinishCamera.CAMERA_NAME);
		}
		else
		{
			driver = m_aRacers[leader].m_Driver;
			watched = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(driver);
			if (watched > 0)
				watching = m_Spectator.BeginSpectating(playerId, watched);
			else
			{
				watched = -2;
				watching = m_Spectator.BeginEntitySpectating(playerId, driver);
			}
		}
		if (!watching)
			return;
		racer.m_iWatchedPlayerId = watched;
		racer.m_WatchedDriver = driver;
	}

	bool PreserveDisconnectedDriver(int playerId)
	{
		if (!m_bStarted || !m_Context.m_Entities.IsOpen()) return false;
		IEntity body = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_iPlayerId != playerId) continue;
			if (!racer.m_Participant) return false;
			StandIn(racer, GetGame().GetWorld().GetWorldTime());
			return body == racer.m_Driver && IsAlive(body) && m_Context.m_Entities.Contains(body);
		}
		return false;
	}

	// Preserve the existing driver, seat and state. The next poll activates AI
	// after the departing controller has released the body.
	protected void StandIn(MS_Racer racer, float now)
	{
		CancelDriverPossession(racer);
		racer.m_bStandIn = true;
		racer.m_bStandInControlFailed = false;
		racer.m_fDeckStoppedAt = -1;
		racer.m_bStandInSpawned = IsAlive(racer.m_Driver);
		racer.m_iPlayerId = 0;
		racer.m_PlayerController = null;
		// The match card no longer shows the vehicle as anyone's own.
		racer.m_Participant.m_iPlayerId = 0;
		racer.m_iWatchedPlayerId = 0;
		racer.m_fSeatDeadline = now + STAND_IN_SEAT_MS;
	}

	protected void RemoveBody(IEntity body)
	{
		if (body && !body.IsDeleted())
			RplComponent.DeleteRplEntity(body, false);
	}

	// Each replacement driver gets a new group. Retire the previous one without
	// removing its body, which can still be a corpse or the player's new body.
	protected void ReleaseDriverGroup(MS_Racer racer)
	{
		SCR_AIGroup group = racer.m_Group;
		racer.m_Group = null;
		racer.m_bOnFoot = false;
		if (!group) return;
		MP_VehicleAI.ClearWaypoints(group);
		if (racer.m_Driver) group.RemoveAIEntityFromGroup(racer.m_Driver);
		GetGame().GetCallqueue().CallLater(SCR_EntityHelper.DeleteEntityAndChildren, 1, false, group);
	}

	// A stand-in retraces the course when its vehicle respawned behind lines the
	// departed player already crossed. Nothing is seated while the seat is taken.
	protected bool SeatStandIn(MS_Racer racer, out string reason)
	{
		reason = "";
		SCR_AIGroup group;
		IEntity driver = m_Pads.SeatDriver(racer.m_Vehicle, group, racer.m_rCharacterPrefab);
		if (!driver)
			return true;
		if (!group)
		{
			RemoveBody(driver);
			reason = "race stand-in has no AI group";
			return false;
		}
		m_Context.m_Entities.Adopt(driver, "race_driver");
		m_Context.m_Entities.Adopt(group, "race_group");
		racer.m_Driver = driver;
		racer.m_Group = group;
		if (!racer.m_sBotKey.IsEmpty() && !m_Roster.BindBot(racer.m_sBotKey, driver))
		{
			reason = "race bot participant identity unavailable";
			return false;
		}
		ApplyRacerAppearance(racer, racer.m_iJoiningPlayerId);
		SampleSpawnPosition(racer);
		if (!StartStandInDriver(racer, reason)) return false;
		return true;
	}

	protected void StandInControlFailed(MS_Racer racer, string reason)
	{
		StopRoute(racer);
		ReleaseDriverGroup(racer);
		racer.m_bStandInControlFailed = true;
		racer.m_fSeatDeadline = 0;
		PrintFormat("MS_RACE event=stand_in_failed playerId=%1 bot=%2 reason=%3", racer.m_iJoiningPlayerId, racer.m_sBotKey, reason, level: LogLevel.WARNING);
	}

	protected bool StartStandInDriver(MS_Racer racer, out string reason)
	{
		if (!TakeControlOfStandIn(racer, reason)) return false;
		if (racer.m_fFinishedAt >= 0)
		{
			StartBot(racer, m_Track.GetLineCount() - 1);
			return true;
		}
		// A surviving driver may be on foot after MotorPool removed its vehicle.
		// Keep that body under AI control and reclaimable without a vehicle.
		if (IsDrivable(racer.m_Vehicle) && !ResumeStandInVehicle(racer, reason)) return false;
		int firstWaypoint = racer.m_iLinesCrossed;
		while (firstWaypoint > 0 && m_Track.GetLineDistance(firstWaypoint - 1) > racer.m_fTrackDistance)
			firstWaypoint--;
		StartBot(racer, firstWaypoint);
		racer.m_bStandInSpawned = racer.m_bStandIn;
		return true;
	}

	protected bool TakeControlOfStandIn(MS_Racer racer, out string reason)
	{
		reason = "";
		if (!racer.m_Group)
		{
			racer.m_Group = SCR_AIGroup.Cast(SpawnOwned(MS_BotActor.GROUP_PREFAB,
				racer.m_Driver.GetOrigin(), vector.Zero, "race_group"));
			if (!racer.m_Group || !racer.m_Group.InitFactionKey("FFA"))
			{
				reason = "could not create race stand-in group";
				return false;
			}
			racer.m_Group.SetDeleteWhenEmpty(false);
		}
		if (!MS_BotActor.TakeControl(racer.m_Driver, racer.m_Group))
		{
			reason = "could not take control of race stand-in";
			return false;
		}
		return true;
	}

	protected bool ResumeStandInVehicle(MS_Racer racer, out string reason)
	{
		if (!ConfigureDriver(racer, racer.m_Vehicle, reason))
			return false;
		// Vanilla parks the vehicle before offering the driver for preservation.
		MP_VehicleAI.ResumeVehicle(racer.m_Vehicle);
		return true;
	}

	protected bool IsDrivable(IEntity vehicle)
	{
		return MP_VehicleCrew.IsAlive(vehicle);
	}

	// A player who joined after the warm-up takes over a seated driver through
	// native possession, keeping its vehicle, seat, race position and color: a
	// player coming back takes over their stand-in; anyone else prefers the closest
	// bot behind the last human, then the closest bot, then that human's checkpoint.
	protected void TakeOverBots()
	{
		string reason;
		PlayerManager manager = GetGame().GetPlayerManager();
		array<int> players = {};
		manager.GetPlayers(players);
		foreach (int playerId : players)
		{
			PlayerController controller = manager.GetPlayerController(playerId);
			if (!controller || IsRacing(playerId) || FindTakeover(playerId)
				|| m_Teams.GetAssignedTeam(playerId) != "FFA" || !m_Teams.IsPlayerTeamDisplayMetadataReady(playerId))
				continue;
			// A player races under their connector identity, which can resolve
			// after they join.
			MS_Participant participant = m_Roster.AddPlayer(playerId);
			if (!participant)
				continue;
			MS_Racer racer = FindRacer(participant);
			if (racer && racer.m_bEliminated)
			{
				racer.m_iPlayerId = playerId;
				racer.m_PlayerController = controller;
				Spectate(racer);
				continue;
			}
			if (racer && racer.m_fFinishedAt >= 0)
			{
				if (racer.m_bStandIn && IsAlive(racer.m_Driver) && !IsAlive(manager.GetPlayerControlledEntity(playerId)))
				{
					participant.m_iPlayerId = 0;
					RequestDriverPossession(racer, playerId, controller, false);
				}
				else
				{
					racer.m_iPlayerId = playerId;
					racer.m_PlayerController = controller;
					racer.m_bStandIn = false;
					MaintainFinisher(racer);
				}
				continue;
			}
			if (IsAlive(manager.GetPlayerControlledEntity(playerId))) continue;
			MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
			ResourceName character;
			if (identity && !identity.ResolveCharacter(playerId, "", "FFA", character, reserve: false)) continue;
			if (racer) participant.m_iPlayerId = 0;
			if (!racer) racer = FindJoiningRacer(playerId);
			if (!racer) racer = FindTakeoverBot(playerId);
			if (!racer)
			{
				JoinAtPads(playerId, participant);
				continue;
			}
			// Owners can reclaim their living body on foot; new racers need a seat.
			if (racer.m_Takeover || !CanTakeDriver(racer))
				continue;
			if (!PrepareTakeoverDriver(playerId, racer, reason))
			{
				StandInControlFailed(racer, reason);
				continue;
			}
			if (!CanTakeDriver(racer)) continue;
			if (!racer.m_bStandIn && !character.IsEmpty() && !OPZO_BodyIdentityComponent.GetInstance().ApplySpawnOutfit(playerId, racer.m_Driver))
				continue;
			RequestDriverPossession(racer, playerId, controller, false);
		}
	}

	protected bool CanTakeDriver(MS_Racer racer)
	{
		return IsAlive(racer.m_Driver) && (racer.m_bStandIn || IsSeated(racer));
	}

	// Initial drivers, checkpoint respawns and bot takeovers share one request lifetime.
	protected void RequestDriverPossession(MS_Racer racer, int playerId, PlayerController controller, bool padSpawn)
	{
		if (racer.m_Takeover || !controller) return;
		SCR_PossessSpawnRequestComponent request = SCR_PossessSpawnRequestComponent.Cast(controller.FindComponent(SCR_PossessSpawnRequestComponent));
		if (!request)
		{
			if (!m_bStarted && padSpawn) racer.m_bWaitingForStartingSlot = true;
			return;
		}
		MS_RaceTakeover takeover = new MS_RaceTakeover();
		takeover.m_Owner = this;
		takeover.m_Racer = racer;
		takeover.m_bPadSpawn = padSpawn;
		takeover.m_Actor = racer.m_Driver;
		takeover.m_Request = request;
		takeover.m_Controller = controller;
		takeover.m_Data = SCR_PossessSpawnData.FromEntity(racer.m_Driver);
		takeover.m_iPlayerId = playerId;
		takeover.m_iSequence = m_Context.m_iMatchSequence;
		takeover.m_sIdentity = MS_DisconnectStandIns.GetIdentity(playerId);
		takeover.m_fStartedAt = m_State.GetSynchronizedTimeSeconds();
		// The answer can arrive before the request returns.
		racer.m_Takeover = takeover;
		request.MS_RequestTakeover(takeover);
	}

	protected void CancelDriverPossession(MS_Racer racer)
	{
		MS_RaceTakeover takeover = racer.m_Takeover;
		// Detach first: a synchronous failure response cannot mutate this racer again.
		racer.m_Takeover = null;
		if (takeover) takeover.Cancel();
	}

	protected MS_Racer FindRacer(MS_Participant participant)
	{
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_Participant == participant)
				return racer;
		}
		return null;
	}

	protected MS_Racer FindJoiningRacer(int playerId)
	{
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_iJoiningPlayerId > 0 && !IsConnected(racer.m_iJoiningPlayerId, racer.m_JoiningController))
				racer.m_iJoiningPlayerId = 0;
			if (racer.m_iJoiningPlayerId == playerId) return racer;
		}
		return null;
	}

	// With no available bot, join at the last human's latest checkpoint.
	protected void JoinAtPads(int playerId, MS_Participant participant)
	{
		MS_Racer last = FindLastHuman();
		MS_Racer racer = new MS_Racer();
		racer.m_iPlayerId = playerId;
		racer.m_PlayerController = GetGame().GetPlayerManager().GetPlayerController(playerId);
		racer.m_Participant = participant;
		if (last)
		{
			racer.m_iLinesCrossed = Math.Min(last.m_iLinesCrossed, m_Track.GetLineCount() - 1);
			racer.m_iRecoveryCheckpoint = last.m_iRecoveryCheckpoint;
			racer.m_iJoinCheckpoint = Math.Max(racer.m_iLinesCrossed, racer.m_iRecoveryCheckpoint);
			if (racer.m_iLinesCrossed > 0) racer.m_fTrackDistance = m_Track.GetLineDistance(racer.m_iLinesCrossed - 1);
		}
		else
			InitializeStartCheckpoint(racer);
		m_aRacers.Insert(racer);
		RequestVehicle(racer);
	}

	// When the beach outfits differ, replace just the driver in the selected
	// vehicle. Progress and bot choice must not depend on the player's gender.
	protected bool PrepareTakeoverDriver(int playerId, MS_Racer racer, out string reason)
	{
		reason = "";
		if (racer.m_bStandIn) return true;
		MS_OPZOIdentityAdapterComponent identityAdapter = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		ResourceName prefab;
		if (!identityAdapter || !identityAdapter.ResolveCharacter(playerId, "", "FFA", prefab)) return true;
		if (prefab.IsEmpty() || racer.m_rCharacterPrefab == prefab) return true;
		racer.m_iJoiningPlayerId = playerId;
		racer.m_JoiningController = GetGame().GetPlayerManager().GetPlayerController(playerId);
		StopRoute(racer);
		ReleaseDriverGroup(racer);
		RemoveBody(racer.m_Driver);
		racer.m_Driver = null;
		racer.m_rCharacterPrefab = prefab;
		racer.m_sCharacterIdentity = MS_DisconnectStandIns.GetIdentity(playerId);
		racer.m_fSeatDeadline = GetGame().GetWorld().GetWorldTime() + STAND_IN_SEAT_MS;
		return SeatStandIn(racer, reason);
	}

	// Prefer the closest bot behind the last human, then the closest in either direction.
	// No humans yet: admit the first arrival into the leading available bot.
	protected MS_Racer FindTakeoverBot(int playerId)
	{
		string identity = MS_DisconnectStandIns.GetIdentity(playerId);
		MS_Racer last = FindLastHuman();
		MS_Racer candidate;
		MS_Racer closest;
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_sBotKey.IsEmpty() || racer.m_fFinishedAt >= 0 || racer.m_Takeover || racer.m_iJoiningPlayerId > 0 || !IsSeated(racer)
				|| GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(racer.m_Driver) > 0
				|| !m_State.m_RiflemanKits.CanTakeOver(identity, racer.m_Driver))
				continue;
			if ((!last || racer.m_fTrackDistance < last.m_fTrackDistance)
				&& (!candidate || racer.m_fTrackDistance > candidate.m_fTrackDistance))
				candidate = racer;
			if (last && (!closest || Math.AbsFloat(racer.m_fTrackDistance - last.m_fTrackDistance)
				< Math.AbsFloat(closest.m_fTrackDistance - last.m_fTrackDistance)))
				closest = racer;
		}
		if (candidate) return candidate;
		return closest;
	}

	protected MS_Racer FindTakeover(int playerId)
	{
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_Takeover && racer.m_Takeover.m_iPlayerId == playerId)
				return racer;
		}
		return null;
	}

	// A delayed possession cannot claim a dead driver or a retired race.
	bool CanCompleteTakeover(MS_RaceTakeover takeover)
	{
		MS_Racer racer = takeover.m_Racer;
		return racer && racer.m_Takeover == takeover && m_aRacers.Contains(racer)
			&& IsPossessionMatchCurrent(takeover)
			&& racer.m_Driver == takeover.m_Actor && IsAlive(takeover.m_Actor)
			&& IsPossessionPlayerCurrent(takeover);
	}

	protected bool IsPossessionMatchCurrent(MS_RaceTakeover takeover)
	{
		return m_Context && m_State && !m_State.HasHostFailed() && !m_State.IsWarmupRetiring()
			&& takeover.AcceptsMatch(m_State.GetMatchSequence(), m_State.GetMatchPhase(), m_bStarted,
				m_Context.m_Entities.IsOpen(), m_State.GetSynchronizedTimeSeconds());
	}

	protected bool IsPossessionPlayerCurrent(MS_RaceTakeover takeover)
	{
		return IsConnected(takeover.m_iPlayerId, takeover.m_Controller)
			&& MS_DisconnectStandIns.GetIdentity(takeover.m_iPlayerId) == takeover.m_sIdentity
			&& (takeover.m_bPadSpawn || takeover.m_Racer.m_bStandIn || m_State.m_RiflemanKits.CanTakeOver(takeover.m_sIdentity, takeover.m_Actor))
			&& m_Teams.GetAssignedTeam(takeover.m_iPlayerId) == "FFA"
			&& GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(takeover.m_Actor) == 0
			&& !IsAlive(GetGame().GetPlayerManager().GetPlayerControlledEntity(takeover.m_iPlayerId));
	}

	void OnTakeoverFinished(MS_RaceTakeover takeover, bool succeeded)
	{
		int playerId = takeover.m_iPlayerId;
		MS_Racer racer = takeover.m_Racer;
		if (racer.m_Takeover != takeover) return;
		racer.m_Takeover = null;
		if (!succeeded
			|| GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId) != racer.m_Driver)
		{
			racer.m_iJoiningPlayerId = 0;
			if (!m_bStarted && takeover.m_bPadSpawn) racer.m_bWaitingForStartingSlot = true;
			PrintFormat("MS_RACE event=takeover_failed playerId=%1 competitor=%2", playerId, racer.m_Participant.m_sId, level: LogLevel.WARNING);
			return;
		}
		if (takeover.m_bPadSpawn)
		{
			racer.m_bWaitingForStartingSlot = false;
			if (racer.m_iWatchedPlayerId != 0) m_Spectator.EndSpectating(playerId);
			racer.m_iWatchedPlayerId = 0;
			m_Spawn.OnVoroPlayerPossessed(playerId, racer.m_Driver, takeover.m_iSequence, false);
			return;
		}
		StopRoute(racer);
		ReleaseDriverGroup(racer);
		if (!m_Track.GetNavigation().HasTestStart()) racer.m_SpawnConnector = null;
		MS_Participant previous = racer.m_Participant;
		if (racer.m_bStandIn)
		{
			racer.m_Participant = m_Roster.BindPlayer(playerId, racer.m_Driver);
		}
		else
		{
			m_Teams.SetBotActorPresent(racer.m_sBotKey, false);
			racer.m_Participant = m_Roster.TransferBotToPlayer(racer.m_sBotKey, playerId, racer.m_Driver,
				racer.m_FinishedParticipant != null);
		}
		if (!racer.m_Participant)
		{
			racer.m_Participant = previous;
			racer.m_iJoiningPlayerId = 0;
			racer.m_Driver = null;
			racer.m_Vehicle = null;
			PrintFormat("MS_RACE event=takeover_failed playerId=%1 reason=identity_unavailable", playerId, level: LogLevel.WARNING);
			return;
		}
		m_State.m_RiflemanKits.RememberTakeover(takeover.m_sIdentity, racer.m_Driver);
		// The player races on in the color of the driver they took over.
		m_Progress.InheritColor(previous, racer.m_Participant);
		racer.m_sCharacterIdentity = takeover.m_sIdentity;
		ApplyRacerAppearance(racer);
		racer.m_iPlayerId = playerId;
		racer.m_iJoiningPlayerId = 0;
		racer.m_PlayerController = takeover.m_Controller;
		racer.m_sBotKey = "";
		racer.m_bStandIn = false;
		racer.m_fDeckStoppedAt = -1;
	}

	// The race's side of the pad handover: the vehicle, and a bot's crew and group,
	// join the match before the vehicle goes into play.
	protected void OnPadVehicleSpawned(string padKey, IEntity vehicle)
	{
		bool adopted = m_Context.m_Entities.Adopt(vehicle, "race_vehicle");
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_sPadKey != padKey || racer.m_bHandedOver)
				continue;
			if (!racer.m_sBotKey.IsEmpty() && !CanFieldBot(racer))
			{
				racer.m_sPadKey = "";
				racer.m_bAreaRequest = false;
				SCR_EntityHelper.DeleteEntityAndChildren(vehicle);
				return;
			}
			if (!adopted)
			{
				RejectPad(racer, "vehicle was refused by the match");
				return;
			}
			string reason;
			MS_Participant previous = racer.m_Participant;
			if (!SetUpRacer(racer, vehicle, reason))
			{
				racer.m_Participant = previous;
				// MotorPool releases the set and its crew when a handover rejects its vehicle.
				SCR_EntityHelper.DeleteEntityAndChildren(vehicle);
				RejectPad(racer, reason);
				return;
			}
			SampleSpawnPosition(racer);
			if (m_bStarted && racer.m_Group) StartBot(racer, racer.m_iRespawnCheckpoint);
			racer.m_bHandedOver = true;
			racer.m_bWaitingForStartingSlot = false;
			return;
		}
	}

	protected void RejectPad(MS_Racer racer, string reason)
	{
		PrintFormat("MS_RACE event=pad_failed pad=%1 playerId=%2 bot=%3 reason=%4", racer.m_sPadKey, racer.m_iPlayerId, racer.m_sBotKey, reason, level: LogLevel.WARNING);
		racer.m_aFailedPads.Insert(racer.m_iRequestedPad);
		racer.m_sPadKey = "";
		racer.m_bAreaRequest = false;
		racer.m_bHandedOver = false;
		racer.m_bReady = false;
		racer.m_Vehicle = null;
		racer.m_Driver = null;
		racer.m_Group = null;
		racer.m_SpawnConnector = null;
	}

	protected bool SetUpRacer(MS_Racer racer, IEntity vehicle, out string reason)
	{
		reason = "";
		racer.m_Vehicle = vehicle;
		racer.m_SourcePad = MP_VehiclePadEntity.Cast(m_Pads.GetPadEntity(racer.m_sPadKey));
		if (m_Race.RearmsAtCheckpoints())
			racer.m_Ammo = new MS_RaceVehicleAmmo(vehicle);
		racer.m_fDeckStoppedAt = -1;
		racer.m_iProgressLine = Math.Min(racer.m_iRespawnCheckpoint, m_Track.GetLineCount() - 1);
		bool bot = !racer.m_sBotKey.IsEmpty();
		// A stand-in is the pad's crew too, still racing for the departed player.
		bool crewed = bot || racer.m_bStandIn;
		racer.m_SpawnConnector = null;
		racer.m_fConnectionDistance = 0;
		if (!m_AircraftRoute && (crewed || m_Track.GetNavigation().HasTestStart()))
			racer.m_SpawnConnector = MS_RaceSpawnConnectorEntity.Find(racer.m_SourcePad);
		if (racer.m_SpawnConnector)
		{
			if (!racer.m_SpawnConnector.Resolve(racer.m_vConnectionPoint, racer.m_fConnectionDistance))
			{
				reason = "race spawn connector could not resolve its course position";
				return false;
			}
			if (racer.m_SpawnConnector.StartsPast(vehicle.GetOrigin(), racer.m_fConnectionDistance))
				racer.m_SpawnConnector = null;
		}
		if (crewed)
		{
			array<IEntity> crew = {};
			m_Pads.GetPadCrew(racer.m_sPadKey, crew);
			racer.m_Group = m_Pads.GetPadGroup(racer.m_sPadKey);
			// The player left while the pad created their body, which goes; the
			// stand-in takes the seat once it is free.
			if (racer.m_bStandIn && crew.IsEmpty())
			{
				array<IEntity> created = {};
				m_Pads.GetPadOccupants(racer.m_sPadKey, created);
				foreach (IEntity occupant : created)
					RemoveBody(occupant);
				racer.m_Group = null;
				racer.m_fSeatDeadline = GetGame().GetWorld().GetWorldTime() + STAND_IN_SEAT_MS;
				FactionAffiliationComponent vehicleFaction = FactionAffiliationComponent.Cast(vehicle.FindComponent(FactionAffiliationComponent));
				if (vehicleFaction)
					vehicleFaction.SetAffiliatedFaction(GetGame().GetFactionManager().GetFactionByKey("FFA"));
				return true;
			}
			if (crew.Count() != 1 || !crew[0] || !racer.m_Group)
			{
				reason = "race pads must seat a one-man AI crew";
				return false;
			}
			racer.m_Driver = crew[0];
			racer.m_bStandInSpawned = racer.m_bStandIn;
			if (!m_Context.m_Entities.Adopt(racer.m_Driver, "race_driver") || !m_Context.m_Entities.Adopt(racer.m_Group, "race_group"))
			{
				reason = "race crew was refused by the match";
				return false;
			}
		}
		else
		{
			// The pad created the player's body for the driver's seat.
			array<IEntity> occupants = {};
			m_Pads.GetPadOccupants(racer.m_sPadKey, occupants);
			GenericEntity body;
			if (occupants.Count() == 1)
				body = GenericEntity.Cast(occupants[0]);
			if (!body || !racer.m_Loadout || !m_Context.m_Entities.Adopt(body, "player"))
			{
				reason = "race pad must create a player's driver";
				return false;
			}
			racer.m_Participant = m_Roster.BindPlayer(racer.m_iPlayerId, body);
			if (!racer.m_Participant)
			{
				reason = "race participant identity unavailable";
				return false;
			}
			racer.m_Loadout.OnLoadoutSpawned(body, racer.m_iPlayerId);
			racer.m_Driver = body;
		}
		Faction faction = GetGame().GetFactionManager().GetFactionByKey("FFA");
		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(racer.m_Driver.FindComponent(FactionAffiliationComponent));
		FactionAffiliationComponent vehicleFaction = FactionAffiliationComponent.Cast(vehicle.FindComponent(FactionAffiliationComponent));
		if (!affiliation || affiliation.GetAffiliatedFaction() != faction || !vehicleFaction)
		{
			reason = "race driver must use FFA affiliation and vehicle must support faction affiliation";
			return false;
		}
		vehicleFaction.SetAffiliatedFaction(faction);
		if (!crewed)
		{
			ApplyRacerAppearance(racer, racer.m_iPlayerId);
			return true;
		}

		if (bot)
		{
			racer.m_Participant = m_Roster.BindBot(racer.m_sBotKey, racer.m_Driver);
			if (!racer.m_Participant)
			{
				reason = "race participant identity unavailable";
				return false;
			}
		}
		ApplyRacerAppearance(racer);
		if (!ConfigureDriver(racer, vehicle, reason))
			return false;
		if (bot)
			m_Teams.SetBotActorPresent(racer.m_sBotKey, true);
		return true;
	}

	protected void SampleSpawnPosition(MS_Racer racer)
	{
		if (!IsAlive(racer.m_Driver)) return;
		racer.m_PreviousPosition = MP_VehicleCrew.GetCharacterPosition(racer.m_Driver);
		if (m_Track.HasFinishPoint() && racer.m_iLinesCrossed >= m_Track.GetLineCount() - 1)
			racer.m_fTrackDistance = m_Track.ProjectFinalLeg(racer.m_PreviousPosition);
		else racer.m_fTrackDistance = m_Track.Project(racer.m_PreviousPosition, racer.m_iProgressLine, racer.m_fTrackDistance);
		if (m_bStarted)
		{
			racer.m_fHandoverAt = GetGame().GetWorld().GetWorldTime();
			racer.m_fHandoverTrackDistance = racer.m_fTrackDistance;
		}
		else racer.m_fPreviousTrackDistance = racer.m_fTrackDistance;
	}

	// Vehicles without a MotorPool color component keep their own paint.
	protected void ApplyRacerAppearance(MS_Racer racer, int spawningPlayerId = 0)
	{
		if (!racer.m_Participant)
			return;
		int packedColor = m_Progress.GetParticipantColor(racer.m_Participant);
		MS_OPZOIdentityAdapterComponent identityAdapter = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		if (identityAdapter)
		{
			identityAdapter.ApplyLoadoutCharacterIdentity(racer.m_Driver, racer.m_sCharacterIdentity, racer.m_sBotKey, spawningPlayerId);
			identityAdapter.ApplyLoadoutCharacterColor(racer.m_Driver, packedColor);
		}
		MP_VehicleColorComponent paint;
		if (racer.m_Vehicle)
			paint = MP_VehicleColorComponent.Cast(racer.m_Vehicle.FindComponent(MP_VehicleColorComponent));
		if (paint)
			paint.SetColor(packedColor);
	}

	// The race selects the affiliation and staging time; MotorPool prepares native driving.
	protected bool ConfigureDriver(MS_Racer racer, IEntity vehicle, out string reason)
	{
		reason = "";
		Faction faction = GetGame().GetFactionManager().GetFactionByKey("FFA");
		if (racer.m_Group.GetFaction() != faction)
		{
			reason = "could not configure individual race AI group";
			return false;
		}
		// Scripted flight needs a seated pilot, without native ground navigation.
		if (!m_Race.GetAircraftRoute().IsEmpty())
			MP_VehicleAI.PauseDriver(racer.m_Driver, racer.m_Group);
		else if (!MP_VehicleAI.PrepareDriver(vehicle, racer.m_Driver, racer.m_Group, reason, false)) return false;
		racer.m_bOnFoot = false;
		// Stage drivers until every human has finished boarding.
		if (!m_bStarted)
			MP_VehicleAI.PauseDriver(racer.m_Driver, racer.m_Group);
		return true;
	}

	// Hold fire belongs to driving; a dismounted racer uses ordinary infantry combat.
	protected void UpdateBotCombat(MS_Racer racer)
	{
		if (!racer.m_Group || !IsAlive(racer.m_Driver) || MP_VehicleCrew.IsPlayer(racer.m_Driver)) return;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(racer.m_Driver.FindComponent(CompartmentAccessComponent));
		bool onFoot = !access || !access.IsInCompartment();
		// A pad's crew is seated after the handover. A driver still waiting for its
		// seat has not dismounted, and activating its AI can stop the seating.
		if (onFoot == racer.m_bOnFoot || (onFoot && racer.m_bRoutePending)) return;
		racer.m_bOnFoot = onFoot;
		SCR_AIGroupUtilityComponent utility = racer.m_Group.GetGroupUtilityComponent();
		if (!utility) { NavigationFailed(racer, "race driver group has no combat utility"); return; }
		if (onFoot)
		{
			int nextOrder = racer.m_iNavigationOrder;
			StopRoute(racer);
			// A group can board its assigned vehicle again when given a walking order.
			if (!m_AircraftRoute && racer.m_Vehicle && !racer.m_Vehicle.IsDeleted())
			{
				SCR_AIVehicleUsageComponent usage = SCR_AIVehicleUsageComponent.Cast(racer.m_Vehicle.FindComponent(SCR_AIVehicleUsageComponent));
				if (usage) utility.RemoveUsableVehicle(usage);
			}
			utility.SetCombatMode(EAIGroupCombatMode.FIRE_AT_WILL);
			// Direct driving pauses both agents, including when its driver leaves.
			AIControlComponent control = AIControlComponent.Cast(racer.m_Driver.FindComponent(AIControlComponent));
			racer.m_Group.ActivateAI();
			if (control) control.ActivateAI();
			StartFootRoute(racer, nextOrder);
		}
		else
		{
			utility.SetCombatMode(EAIGroupCombatMode.HOLD_FIRE);
			StartBot(racer, racer.m_iRespawnCheckpoint);
		}
	}

	protected void NavigationFailed(MS_Racer racer, string reason)
	{
		StopRoute(racer);
		PrintFormat("MS_RACE event=navigation_failed bot=%1 pad=%2 reason=%3", racer.m_sBotKey, racer.m_sPadKey, reason, level: LogLevel.WARNING);
	}

	protected void UpdateBotSequence(MS_Racer racer, float now)
	{
		if (!racer.m_Sequence) return;
		racer.m_Sequence.Update((now - Math.Max(m_fPreviousPoll, racer.m_fHandoverAt)) / 1000);
		if (racer.m_Sequence.GetState() == MP_EVehicleSequenceState.FAILED)
			NavigationFailed(racer, "race navigation sequence failed to acquire vehicle controls");
	}

	// Queue the remaining destinations once; native AI handles walking and combat.
	protected void StartFootRoute(MS_Racer racer, int nextOrder)
	{
		if (m_AircraftRoute || racer.m_fFinishedAt >= 0) return;
		MS_RaceNavigationRoute route = m_Track.GetNavigation();
		array<vector> targets = {};
		if (racer.m_SpawnConnector)
		{
			targets.Insert(racer.m_vConnectionPoint);
			nextOrder = route.Next(-1, racer.m_fConnectionDistance);
		}
		else if (nextOrder < 0) nextOrder = route.Next(-1, racer.m_fTrackDistance);
		for (int index = nextOrder; index >= 0 && index < route.Count(); index++) targets.Insert(route.Get(index).m_vTarget);
		foreach (vector target : targets)
		{
			// The stock waypoint's normal priority lets infantry combat interrupt the move.
			AIWaypoint waypoint = AIWaypoint.Cast(SpawnOwned(MS_BotActor.MOVE_WAYPOINT_PREFAB,
				target, vector.Zero, "race_foot_waypoint"));
			if (!waypoint)
			{
				NavigationFailed(racer, "could not create race infantry navigation waypoint");
				return;
			}
			racer.m_FootWaypoints.Insert(waypoint);
		}
		MP_VehicleAI.FollowWaypoints(racer.m_Driver, racer.m_Group, racer.m_FootWaypoints);
	}

	// Ground drivers resume at their spawn or departing player's track projection.
	// Aircraft fly the track itself from their progress.
	protected void StartBot(MS_Racer racer, int firstWaypoint)
	{
		if (m_AircraftRoute)
		{
			bool rejoinFlight = racer.m_bRoutePending;
			if (!rejoinFlight)
			{
				StopRoute(racer);
				MP_VehicleAI.PauseDriver(racer.m_Driver, racer.m_Group);
			}
			racer.m_bRoutePending = false;
			if (racer.m_fFinishedAt >= 0 || MP_VehicleCrew.IsPlayer(racer.m_Driver) || !IsDrivable(racer.m_Vehicle)) return;
			RplComponent replication = RplComponent.Cast(racer.m_Vehicle.FindComponent(RplComponent));
			racer.m_bRoutePending = !IsSeated(racer) || !MP_VehicleCrew.IsConscious(racer.m_Driver) || (replication && !replication.IsOwner());
			if (racer.m_bRoutePending) return;
			MP_VehiclePilotComponent pilot = MP_VehiclePilotComponent.Cast(racer.m_Vehicle.FindComponent(MP_VehiclePilotComponent));
			if (pilot && !pilot.IsReady()) pilot.Start(racer.m_Driver, racer.m_Group);
			float progress = Math.Max(0, racer.m_fTrackDistance);
			if (firstWaypoint > 0 && firstWaypoint <= m_Track.GetCheckpointCount())
				progress = Math.Max(progress, m_Track.GetLineDistance(m_Track.GetCheckpointLine(firstWaypoint)));
			// A landing route leaves the course after the last required checkpoint.
			float end = m_Track.GetLength();
			bool landAfterCheckpoint = m_AircraftRoute.HasLandingTarget() && m_Track.GetLineCount() > 1;
			if (landAfterCheckpoint)
				end = m_Track.GetLineDistance(m_Track.GetLineCount() - 2);
			MP_AircraftLine line = m_Track.GetFlightLine(end);
			if (rejoinFlight && landAfterCheckpoint && racer.m_iProgressLine >= m_Track.GetLineCount() - 1)
				progress = end;
			else if (rejoinFlight)
			{
				vector position = racer.m_Vehicle.GetOrigin();
				progress = Math.Clamp(m_Track.Project(position, racer.m_iProgressLine, progress), 0, end);
				line = m_Track.GetRejoinFlightLine(position, progress, end);
				progress = 0;
			}
			racer.m_Flight = m_AircraftRoute.Start(racer.m_Vehicle, racer.m_SourcePad, line, progress, racer.m_Driver, racer.m_Group);
			if (!racer.m_Flight) { NavigationFailed(racer, "could not start race aircraft route"); return; }
			MP_VehicleGunfireComponent guns = MP_VehicleGunfireComponent.Cast(racer.m_Vehicle.FindComponent(MP_VehicleGunfireComponent));
			if (guns && !racer.m_Flight.IsLanding()) guns.SetBotPilot(racer.m_Driver);
			return;
		}
		StartGroundNavigation(racer, racer.m_fTrackDistance);
	}

	protected void StartGroundNavigation(MS_Racer racer, float progress)
	{
		StopRoute(racer);
		if (racer.m_fFinishedAt >= 0) return;
		MP_VehicleAI.PauseDriver(racer.m_Driver, racer.m_Group);
		MP_VehicleAI.ClearWaypoints(racer.m_Group);
		racer.m_bRoutePending = !IsSeated(racer);
		if (racer.m_bRoutePending) return;
		AdvanceNavigation(racer, progress);
	}

	protected void AdvanceNavigation(MS_Racer racer, float progress)
	{
		if (racer.m_fFinishedAt >= 0) { StopRoute(racer); return; }
		if (!IsSeated(racer) || !MP_VehicleCrew.IsConscious(racer.m_Driver) || MP_VehicleCrew.IsPlayer(racer.m_Driver)) return;
		MS_RaceNavigationRoute route = m_Track.GetNavigation();
		if (racer.m_SpawnConnector)
		{
			if (racer.m_SpawnConnector.m_bDirectConnection)
			{
				vector start = racer.m_Vehicle.GetOrigin();
				if (MS_RaceSpawnConnectorEntity.Reached(racer.m_vConnectionPoint, start, start)) return;
				MS_RaceNavigationOrder connection = route.GetDirectConnectionOrder(racer.m_fConnectionDistance);
				MP_VehicleNavigationComponent connectorNavigation = MP_VehicleNavigationComponent.FindNavigation(racer.m_Vehicle);
				array<vector> connectorLine = {start, racer.m_vConnectionPoint};
				if (!connection || !connectorNavigation || !connectorNavigation.StartDirectCourse(racer.m_Driver, racer.m_Group,
					connectorLine, false, connection.m_fDirectSpeedKmh, connection.m_fDirectThrottle))
					NavigationFailed(racer, "could not start direct race spawn connection");
			}
			else if (racer.m_SpawnConnector.UsesWaterConnection(racer.m_vConnectionPoint))
			{
				if (racer.m_Sequence) return;
				int connectionOrder = route.Next(-1, racer.m_fConnectionDistance);
				if (connectionOrder >= 0)
					racer.m_Sequence = route.Get(connectionOrder).StartConnection(racer.m_Vehicle, racer.m_vConnectionPoint);
				if (!racer.m_Sequence) NavigationFailed(racer, "could not start water spawn connection");
				else racer.m_Sequence.Update(0);
			}
			else SetNativeDestination(racer, racer.m_vConnectionPoint, MP_VehicleAI.DEFAULT_CRUISE_SPEED_KMH);
			return;
		}
		int next = route.Next(racer.m_iNavigationOrder, progress);
		if (next < 0)
		{
			StopRoute(racer);
			MP_VehicleAI.PauseDriver(racer.m_Driver, racer.m_Group);
			return;
		}
		if (next != racer.m_iNavigationOrder) StartGroundOrder(racer, route, next, progress);
		if (!racer.m_NativeOrderToPrepare) return;
		Physics physics = racer.m_Vehicle.GetPhysics();
		if (physics && route.Get(next).m_fReleaseDistance - progress <= physics.GetVelocity().Length() * MP_VehicleAI.NATIVE_PATH_LEAD_SECONDS)
		{
			// Direct keeps the controls while the native driver finds its path.
			StartNativeWaypoint(racer, racer.m_NativeOrderToPrepare.m_vTarget);
			racer.m_NativeOrderToPrepare = null;
		}
	}

	protected void StartGroundOrder(MS_Racer racer, MS_RaceNavigationRoute route, int next, float progress)
	{
		MS_RaceNavigationOrder order = route.Get(next);
		if (racer.m_Sequence) racer.m_Sequence.Cancel();
		racer.m_Sequence = null;
		if (order.UsesSequence())
		{
			ClearNavigationWaypoints(racer);
			MP_VehicleNavigationDriver previous = MP_VehicleSequenceComponent.FindNavigation(racer.m_Vehicle);
			if (previous) previous.Stop();
			racer.m_Sequence = order.StartSequence(racer.m_Vehicle);
			if (!racer.m_Sequence) { NavigationFailed(racer, "could not start race navigation sequence"); return; }
			racer.m_Sequence.Update(0);
		}
		else if (order.m_eNavigation == MS_ERaceNavigation.DIRECT)
		{
			ClearNavigationWaypoints(racer);
			MP_VehicleNavigationComponent navigation = MP_VehicleNavigationComponent.FindNavigation(racer.m_Vehicle);
			array<vector> line = {};
			float end = order.m_fDistance;
			// Steering can see through a control change before the vehicle reaches it.
			if (navigation && next + 1 < route.Count())
			{
				end += navigation.GetDriver().GetDirectCourseLead(order.m_fDirectSpeedKmh);
				MS_RaceNavigationOrder following = route.Get(next + 1);
				if (!following.UsesSequence() && following.m_eNavigation == MS_ERaceNavigation.NATIVE)
					racer.m_NativeOrderToPrepare = following;
			}
			route.GetCourseLine(progress, end, line);
			if (!navigation || !navigation.StartDirectCourse(racer.m_Driver, racer.m_Group, line, next == route.Count() - 1,
				order.m_fDirectSpeedKmh, order.m_fDirectThrottle))
			{
				NavigationFailed(racer, "could not start race direct move");
				return;
			}
		}
		else if (!SetNativeDestination(racer, order.m_vTarget, order.m_fNativeCruiseSpeedKmh)) return;
		racer.m_iNavigationOrder = next;
	}

	protected bool StartNativeWaypoint(MS_Racer racer, vector target)
	{
		racer.m_NavigationWaypoint = MP_VehicleAI.CreateWaypoint(GetGame().GetWorld(), target, 1);
		if (!racer.m_NavigationWaypoint) return false;
		racer.m_NavigationWaypoint.m_MPSeatedVehicle = racer.m_Vehicle;
		racer.UpdateNativeRetries(true);
		MP_VehicleAI.FollowWaypoints(racer.m_Driver, racer.m_Group, {racer.m_NavigationWaypoint});
		return true;
	}

	protected bool SetNativeDestination(MS_Racer racer, vector target, float cruiseSpeedKmh)
	{
		MP_VehicleNavigationComponent navigation = MP_VehicleNavigationComponent.FindNavigation(racer.m_Vehicle);
		if (!navigation) { NavigationFailed(racer, "race vehicle navigation unavailable"); return false; }
		bool newDestination = racer.m_NavigationWaypoint && racer.m_NavigationWaypoint.GetOrigin() != target;
		AICarMovementComponent movement = AICarMovementComponent.Cast(racer.m_Vehicle.FindComponent(AICarMovementComponent));
		if (movement) movement.SetCruiseSpeed(cruiseSpeedKmh);
		bool following = racer.m_Group && racer.m_Group.IsAIActivated() && MP_VehicleAI.RetargetWaypoint(racer.m_Group, racer.m_NavigationWaypoint, target);
		navigation.Stop(pauseDriver: !following);
		if (following)
		{
			if (newDestination) racer.UpdateNativeRetries(true);
			return true;
		}
		ClearNavigationWaypoints(racer);
		MP_VehicleAI.ResumeVehicle(racer.m_Vehicle);
		if (StartNativeWaypoint(racer, target)) return true;
		NavigationFailed(racer, "could not create race navigation waypoint");
		return false;
	}

	protected void ClearNavigationWaypoints(MS_Racer racer)
	{
		racer.m_NativeOrderToPrepare = null;
		if (!racer.m_NavigationWaypoint && racer.m_FootWaypoints.IsEmpty()) return;
		MP_VehicleAI.ClearWaypoints(racer.m_Group);
		if (racer.m_NavigationWaypoint) SCR_EntityHelper.DeleteEntityAndChildren(racer.m_NavigationWaypoint);
		racer.m_NavigationWaypoint = null;
		foreach (AIWaypoint waypoint : racer.m_FootWaypoints)
			if (waypoint) SCR_EntityHelper.DeleteEntityAndChildren(waypoint);
		racer.m_FootWaypoints.Clear();
	}

	protected void OnFlightFailed(MP_AircraftRoute route, string reason)
	{
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_Flight != route) continue;
			racer.m_Flight = null;
			StopRoute(racer);
			if (racer.m_fFinishedAt >= 0 || !IsAlive(racer.m_Driver) || MP_VehicleCrew.IsPlayer(racer.m_Driver)) return;
			if (IsDrivable(racer.m_Vehicle) && (reason == "no_progress" || reason == "off_course" || reason == "flight_control_lost"))
			{
				// A dismounted pilot resumes through UpdateBotCombat on boarding.
				racer.m_bRoutePending = IsSeated(racer);
				return;
			}
			LogLevel level = LogLevel.WARNING;
			if (reason == "flight_control_lost" && racer.m_Vehicle && !racer.m_Vehicle.IsDeleted() && !IsAlive(racer.m_Vehicle))
				level = LogLevel.DEBUG;
			PrintFormat("MS_RACE event=flight_failed bot=%1 reason=%2", racer.m_sBotKey, reason, level: level);
			SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(racer.m_Driver);
			if (damage) damage.Kill(Instigator.CreateInstigator(GetGame().GetGameMode()));
			return;
		}
	}

	protected void StopRoute(MS_Racer racer)
	{
		ClearNavigationWaypoints(racer);
		if (racer.m_Sequence) racer.m_Sequence.Cancel();
		racer.m_Sequence = null;
		if (racer.m_Flight) racer.m_Flight.Stop();
		racer.m_Flight = null;
		racer.m_bRoutePending = false;
		racer.m_iNavigationOrder = -1;
		if (!racer.m_Vehicle) return;
		MP_VehicleNavigationComponent navigation = MP_VehicleNavigationComponent.FindNavigation(racer.m_Vehicle);
		if (navigation) navigation.Stop();
		if (!m_AircraftRoute) return;
		MP_VehicleGunfireComponent guns = MP_VehicleGunfireComponent.Cast(racer.m_Vehicle.FindComponent(MP_VehicleGunfireComponent));
		if (guns) guns.SetBotPilot(null);
	}

	protected bool IsAlive(IEntity character)
	{
		return MP_VehicleCrew.IsAlive(character);
	}

	protected bool IsSeated(MS_Racer racer)
	{
		return IsAlive(racer.m_Driver) && MP_VehicleCrew.IsPilotSeated(racer.m_Vehicle, racer.m_Driver);
	}

	protected bool ControlsDriver(MS_Racer racer)
	{
		return racer.m_iPlayerId <= 0
			|| GetGame().GetPlayerManager().GetPlayerControlledEntity(racer.m_iPlayerId) == racer.m_Driver;
	}

	protected bool PrepareGridRelease(out string failureReason)
	{
		failureReason = "";
		return true;
	}

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		failureReason = "";
		RespawnRacers();
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		for (int i = m_aRacers.Count() - 1; i >= 0; i--)
		{
			MS_Racer staged = m_aRacers[i];
			int playerId = staged.m_iPlayerId;
			if (playerId <= 0) continue;
			// A player stays a competitor while they have no body.
			if (players.Contains(playerId) && staged.m_PlayerController
				&& manager.GetPlayerController(playerId) == staged.m_PlayerController) continue;
			// Keep the abandoned vehicle under match ownership until normal disposal.
			// Its pad must not be reused by a later arrival.
			CancelDriverPossession(staged);
			if (staged.m_bAreaRequest && !staged.m_bHandedOver)
				m_Pads.ReleasePadSet(staged.m_sPadKey);
			m_aRacers.Remove(i);
		}
		bool allSeated = true;
		foreach (int player : players)
		{
			// A player who joined after the warm-up has no team and waits for the
			// next one. Everyone else holds the start until they are racing.
			if (IsRacing(player) || m_Teams.GetAssignedTeam(player) != "FFA"
				|| !m_Teams.IsPlayerTeamDisplayMetadataReady(player)) continue;
			AddRacer(player, "");
			if (!IsRacing(player))
				allSeated = false;
		}
		AddMissingBotRacers();
		int candidateCount, readyCount, unavailableCount;
		foreach (MS_Racer racer : m_aRacers)
		{
			if (!racer.m_sBotKey.IsEmpty() && !racer.m_bHandedOver && !CanFieldBot(racer)) continue;
			candidateCount++;
			if (racer.m_bSpawnUnavailable)
			{
				unavailableCount++;
				continue;
			}
			if (!racer.m_bHandedOver)
			{
				if (!racer.m_bWaitingForStartingSlot && !racer.m_sPadKey.IsEmpty() && m_Pads.IsPadRequestDeferred(racer.m_sPadKey))
				{
					racer.m_bWaitingForStartingSlot = true;
					PrintFormat("MS_RACE event=starting_slots_full playerId=%1 bot=%2 queued=1", racer.m_iPlayerId, racer.m_sBotKey, level: LogLevel.DEBUG);
				}
				if (!racer.m_bWaitingForStartingSlot) allSeated = false;
				continue;
			}
			if (!racer.m_Driver || !racer.m_Vehicle)
			{
				racer.m_bReady = false;
				continue;
			}
			// The pad seats the driver and starts the engine.
			if (!IsSeated(racer) || !ControlsDriver(racer) || !m_Pads.IsPadReady(racer.m_sPadKey))
			{
				racer.m_bReady = false;
				if (!racer.m_bWaitingForStartingSlot && !m_Pads.HasPadPreparationFailed(racer.m_sPadKey)) allSeated = false;
				continue;
			}
			readyCount++;
			if (!racer.m_bReady)
			{
				racer.m_bReady = true;
			}
		}
		if (allSeated && unavailableCount > 0 && unavailableCount == candidateCount)
		{
			failureReason = "race has no available starting drivers";
			return MS_EOperationStatus.FAILED;
		}
		if (readyCount == 0)
		{
			if (m_fCountdownEndsAt >= 0)
			{
				m_fCountdownEndsAt = -1;
				m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_STARTING, 0, m_Context.m_sArenaId, "");
			}
			return MS_EOperationStatus.PENDING;
		}
		if (m_fCountdownEndsAt < 0)
		{
			if (!allSeated) return MS_EOperationStatus.PENDING;
			BeginCountdown();
		}
		if (GetGame().GetWorld().GetWorldTime() < m_fCountdownEndsAt) return MS_EOperationStatus.PENDING;
		if (!PrepareGridRelease(failureReason)) return MS_EOperationStatus.FAILED;
		m_Pads.SetVehiclesHeld(false);
		m_fStartedAt = GetGame().GetWorld().GetWorldTime();
		foreach (MS_Racer ready : m_aRacers)
		{
			if (ready.m_iLinesCrossed >= m_Track.GetLineCount() - 1)
				ready.m_fLastCheckpointAt = m_fStartedAt;
			SampleSpawnPosition(ready);
			if (ready.m_Vehicle && ready.m_Group)
				StartBot(ready, ready.m_iRespawnCheckpoint);
		}
		int timeLimitSeconds = m_Race.ResolveRaceTimeLimitSeconds();
		m_fDeadline = m_fStartedAt + timeLimitSeconds * 1000;
		m_fPreviousPoll = m_fStartedAt;
		m_fNextStandingsAt = m_fStartedAt + STANDINGS_INTERVAL_MS;
		m_bStarted = true;
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		state.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_LIVE,
			state.GetSynchronizedTimeSeconds() + timeLimitSeconds, m_Context.m_sArenaId, "");
		PublishProgress();
		// Shared deployment now gives each player who joined after the warm-up a
		// team, and the race gives them a bot's driver.
		m_Spawn.ReleaseTransitionSpawnHold();
		foreach (int joined : players)
		{
			if (!IsRacing(joined))
				m_Spawn.RetryFailedVoroSpawn(joined, m_Context.m_iMatchSequence);
		}
		PrintFormat("MS_RACE event=started generation=%1 competitors=%2 humans=%3 bots=%4 timeoutSeconds=%5",
			m_Context.m_iGeneration, m_aRacers.Count(), players.Count(), m_aRacers.Count() - players.Count(), timeLimitSeconds);
		return MS_EOperationStatus.SUCCEEDED;
	}

	// The HUD draws the clock with the standings, so the held field is published now.
	protected void BeginCountdown()
	{
		int seconds = m_Race.m_iStartCountdownSeconds;
		m_fCountdownEndsAt = GetGame().GetWorld().GetWorldTime() + seconds * 1000;
		// The countdown sounds from the course where the race starts.
		int checkpoint = m_Race.GetStartCheckpoint();
		float startDistance = 0;
		if (checkpoint > 0) startDistance = m_Track.GetLineDistance(m_Track.GetCheckpointLine(checkpoint));
		vector startLine, direction;
		m_Track.SampleCourse(startDistance, startLine, direction);
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_STARTING,
			m_State.GetSynchronizedTimeSeconds() + seconds, m_Context.m_sArenaId, "",
			startCountdownSeconds: seconds, countdownAudioPosition: startLine);
		foreach (MS_Racer racer : m_aRacers)
			SampleSpawnPosition(racer);
		PublishProgress();
	}

	override MS_EOperationStatus PollMatch(out MS_MatchResult result, out string failureReason)
	{
		result = null;
		failureReason = "";
		bool finishAvailable = m_Track.RefreshFinish(m_Race);
		// Spectators' streaming follows a finish that moves.
		m_Camera.GetStreamingTarget();
		RespawnRacers();
		float now = GetGame().GetWorld().GetWorldTime();
		float firstCrossing = float.MAX;
		int firstFinisher = -1;
		bool finishChanged;
		int finishLine = m_Track.GetLineCount() - 1;
		MS_RaceFinishPointEntity finishPoint = m_Track.GetFinishPoint();
		MS_RaceDeckFinishEntity deckFinish = MS_RaceDeckFinishEntity.Cast(finishPoint);
		foreach (int index, MS_Racer racer : m_aRacers)
		{
			UpdateBotCombat(racer);
			if (racer.m_bRoutePending && IsSeated(racer)) StartBot(racer, racer.m_iRespawnCheckpoint);
			if (racer.m_fFinishedAt >= 0 || !IsAlive(racer.m_Driver)) continue;
			vector position = MP_VehicleCrew.GetCharacterPosition(racer.m_Driver);
			if (!ControlsDriver(racer))
			{
				racer.m_PreviousPosition = position;
				continue;
			}
			// Lines are crossed in order, and one move can cross several; the
			// finish counts after every checkpoint.
			float sampledAt = Math.Max(m_fPreviousPoll, racer.m_fHandoverAt);
			bool driving = IsSeated(racer);
			UpdateBotSequence(racer, now);
			if (racer.m_SpawnConnector && driving
				&& MS_RaceSpawnConnectorEntity.Reached(racer.m_vConnectionPoint, racer.m_PreviousPosition, position))
			{
				racer.m_SpawnConnector = null;
				if (MoveToTestStart(racer))
				{
					position = racer.m_PreviousPosition;
					sampledAt = now;
					racer.m_fHandoverAt = now;
					racer.m_fHandoverTrackDistance = racer.m_fTrackDistance;
					if (racer.m_Group) StartGroundNavigation(racer, racer.m_fTrackDistance);
				}
				else if (racer.m_Group) AdvanceNavigation(racer, racer.m_fConnectionDistance);
			}
			float fraction, previousFraction;
			int previousLines = racer.m_iLinesCrossed;
			int previousRecovery = racer.m_iRecoveryCheckpoint;
			int lastLine = finishLine;
			if (racer.m_bStandIn || m_Track.HasFinishPoint()) lastLine--;
			while (racer.m_iLinesCrossed <= lastLine
				&& m_Track.Reached(racer.m_iLinesCrossed, racer.m_PreviousPosition, position, fraction, previousFraction))
			{
				float crossedAt = sampledAt + (now - sampledAt) * fraction;
				if (crossedAt > m_fDeadline) break;
				previousFraction = fraction;
				int line = racer.m_iLinesCrossed;
				racer.m_iLinesCrossed++;
				if (line == finishLine - 1)
				{
					racer.m_fLastCheckpointAt = crossedAt;
					if (!finishAvailable) racer.m_fTrackDistance = m_Track.GetLineDistance(line);
				}
				if (line == finishLine)
				{
					racer.m_fFinishedAt = crossedAt;
					racer.m_FinishedParticipant = racer.m_Participant;
				}
			}
			// A respawn can put the racer behind an earned checkpoint.
			if (racer.m_iProgressLine == previousLines && now <= m_fDeadline)
				racer.m_iProgressLine = Math.Min(racer.m_iLinesCrossed, finishLine);
			else
				racer.m_iProgressLine = m_Track.AdvanceProgress(racer.m_iProgressLine, finishLine, racer.m_PreviousPosition, position);
			if (!m_Track.HasFinishPoint() || racer.m_iLinesCrossed != finishLine)
				racer.m_fTrackDistance = m_Track.Project(position, racer.m_iProgressLine, racer.m_fTrackDistance);
			else if (finishAvailable)
			{
				racer.m_fTrackDistance = m_Track.ProjectFinalLeg(position);
				if (now <= m_fDeadline)
					racer.m_iRecoveryCheckpoint = m_Track.AdvanceRecovery(racer.m_iRecoveryCheckpoint, racer.m_PreviousPosition, position);
			}
			if (driving) racer.UpdateNativeRetries();
			if (driving && racer.m_Ammo && (racer.m_iLinesCrossed > previousLines || racer.m_iRecoveryCheckpoint > previousRecovery))
				racer.m_Ammo.Rearm();
			if (!finishAvailable) racer.m_fDeckStoppedAt = -1;
			if (finishAvailable && finishPoint && racer.m_iLinesCrossed == finishLine && !racer.m_bStandIn)
			{
				bool finished;
				if (deckFinish)
				{
					if (!deckFinish.VehicleStopped(racer.m_Vehicle))
						racer.m_fDeckStoppedAt = -1;
					else if (driving && racer.m_fDeckStoppedAt < 0)
						racer.m_fDeckStoppedAt = now;
					finished = racer.m_fDeckStoppedAt >= 0
						&& now - racer.m_fDeckStoppedAt >= deckFinish.m_fSettleSeconds * 1000
						&& deckFinish.OnFootOnDeck(racer.m_Driver);
				}
				else finished = now <= m_fDeadline && finishPoint.HasFinished(racer.m_Driver);
				if (finished)
				{
					racer.m_fFinishedAt = now;
					racer.m_FinishedParticipant = racer.m_Participant;
					racer.m_iLinesCrossed++;
				}
			}
			if (racer.m_fFinishedAt >= 0) finishChanged = true;
			if (racer.m_fFinishedAt >= 0 && m_sWinner.IsEmpty()
				&& racer.m_fFinishedAt <= m_fDeadline && racer.m_fFinishedAt < firstCrossing)
			{
				firstCrossing = racer.m_fFinishedAt;
				firstFinisher = index;
			}
			if ((racer.m_iNavigationOrder >= 0 || !racer.m_FootWaypoints.IsEmpty()) && !racer.m_bRoutePending)
				AdvanceNavigation(racer, racer.m_fTrackDistance);
			racer.m_PreviousPosition = position;
		}
		if (firstFinisher >= 0)
			BeginFinishWait(firstFinisher, firstCrossing, now);
		foreach (MS_Racer finished : m_aRacers)
		{
			if (finished.m_fFinishedAt > m_fPreviousPoll && finished.m_fFinishedAt <= m_fDeadline)
				PrintFormat("MS_RACE event=finished competitor=%1 elapsedSeconds=%2",
					finished.m_FinishedParticipant.m_sId, (finished.m_fFinishedAt - m_fStartedAt) / 1000.0);
		}
		if (now < m_fDeadline)
		{
			TakeOverBots();
			if (m_sWinner.IsEmpty()) AddMissingBotRacers();
			foreach (MS_Racer sampled : m_aRacers)
			{
				sampled.m_fPreviousTrackDistance = sampled.m_fTrackDistance;
				sampled.m_fHandoverAt = -1;
			}
			m_fPreviousPoll = now;
			if (finishChanged || now >= m_fNextStandingsAt)
			{
				PublishProgress();
				m_fNextStandingsAt = now + STANDINGS_INTERVAL_MS;
			}
			return MS_EOperationStatus.PENDING;
		}
		bool timedOut = m_sWinner.IsEmpty();
		if (timedOut)
		{
			s_DecidedRace = this;
			m_sResultDetail = FormatRaceTime((m_fDeadline - m_fStartedAt) / 1000.0);
			// Resolve the standings at the limit, excluding movement after it.
			if (now > m_fDeadline && now > m_fPreviousPoll)
			{
				foreach (MS_Racer timedRacer : m_aRacers)
					timedRacer.m_fTrackDistance = TrackDistanceAt(timedRacer, m_fDeadline, now);
			}
			if (!m_Track.HasFinishPoint() || m_Track.UsesProximityStandings())
			{
				int leader = FindLeader();
				if (leader >= 0)
					m_sWinner = m_aRacers[leader].m_Participant.m_sId;
			}
		}
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		state.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE,
			state.GetSynchronizedTimeSeconds() + m_Context.m_iCompleteDurationMs / 1000.0, m_Context.m_sArenaId, "");
		PublishProgress(!m_sWinner.IsEmpty());
		result = new MS_MatchResult();
		result.m_iMatchSequence = m_Context.m_iMatchSequence;
		result.m_iGeneration = m_Context.m_iGeneration;
		result.m_sPlaylistEntryId = m_Context.m_sPlaylistEntryId;
		result.m_sWorldId = m_Context.m_sWorldId;
		result.m_sArenaId = m_Context.m_sArenaId;
		result.m_sModeId = m_Context.m_sModeId;
		result.m_sRulesetId = m_Context.m_sRulesetId;
		result.m_eCompletionReason = MS_EMatchCompletionReason.TIME_LIMIT;
		if (!timedOut)
			result.m_eCompletionReason = MS_EMatchCompletionReason.MODE_COMPLETED;
		if (!m_sWinner.IsEmpty())
			result.m_aWinnerIds.Insert(m_sWinner);
		PrintFormat("MS_RACE event=completed generation=%1 winner=%2 elapsedSeconds=%3", m_Context.m_iGeneration,
			m_sWinner, (now - m_fStartedAt) / 1000.0);
		return MS_EOperationStatus.SUCCEEDED;
	}

	// Bots keep driving the course; standings and finishes stay as completed.
	override void PollResults()
	{
		m_Camera.GetStreamingTarget();
		float now = GetGame().GetWorld().GetWorldTime();
		int finishLine = m_Track.GetLineCount() - 1;
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_iPlayerId > 0 && IsConnected(racer.m_iPlayerId, racer.m_PlayerController) && !IsAlive(racer.m_Driver))
				Spectate(racer);
			if (racer.m_fFinishedAt >= 0 || !IsAlive(racer.m_Driver) || !ControlsDriver(racer)) continue;
			UpdateBotCombat(racer);
			if (m_AircraftRoute && racer.m_bRoutePending && IsSeated(racer)) StartBot(racer, racer.m_iRespawnCheckpoint);
			vector position = MP_VehicleCrew.GetCharacterPosition(racer.m_Driver);
			if (racer.m_Sequence) racer.m_Sequence.Update((now - m_fPreviousPoll) / 1000.0);
			racer.m_iProgressLine = m_Track.AdvanceProgress(racer.m_iProgressLine, finishLine, racer.m_PreviousPosition, position);
			racer.m_fTrackDistance = m_Track.Project(position, racer.m_iProgressLine, racer.m_fTrackDistance);
			racer.UpdateNativeRetries();
			racer.m_PreviousPosition = position;
			if ((racer.m_iNavigationOrder >= 0 || !racer.m_FootWaypoints.IsEmpty()) && !racer.m_bRoutePending)
				AdvanceNavigation(racer, racer.m_fTrackDistance);
		}
		m_fPreviousPoll = now;
	}

	// A death or respawn resets progress at the handover time between polls.
	protected float TrackDistanceAt(MS_Racer racer, float at, float now)
	{
		float sampledAt = m_fPreviousPoll;
		float distance = racer.m_fPreviousTrackDistance;
		if (racer.m_fHandoverAt >= 0)
		{
			if (at < racer.m_fHandoverAt) return distance;
			sampledAt = racer.m_fHandoverAt;
			distance = racer.m_fHandoverTrackDistance;
		}
		float fraction = 1;
		if (now > sampledAt)
			fraction = Math.Clamp((at - sampledAt) / (now - sampledAt), 0, 1);
		return Math.Lerp(distance, racer.m_fTrackDistance, fraction);
	}

	protected void BeginFinishWait(int winner, float crossedAt, float now)
	{
		s_DecidedRace = this;
		m_sWinner = m_aRacers[winner].m_FinishedParticipant.m_sId;
		m_sResultDetail = FormatRaceTime((crossedAt - m_fCountdownEndsAt) / 1000.0);
		int seconds = m_Race.GetFinishWaitSeconds();
		int second = -1;
		float secondProgress = -1;
		foreach (int index, MS_Racer racer : m_aRacers)
		{
			if (index == winner || racer.m_bStandIn || racer.m_bSpawnUnavailable) continue;
			float distance = TrackDistanceAt(racer, crossedAt, now);
			if (second < 0 || distance > secondProgress)
			{
				second = index;
				secondProgress = distance;
			}
		}
		bool secondPastLastCheckpoint;
		if (second >= 0)
		{
			MS_Racer runnerUp = m_aRacers[second];
			secondPastLastCheckpoint = m_Track.GetLineCount() == 1
				|| (runnerUp.m_fLastCheckpointAt >= 0 && runnerUp.m_fLastCheckpointAt <= crossedAt);
		}
		if (m_Race.GetFinishWaitRule() == MS_ERaceFinishWait.SECOND_PLACE_LAST_CHECKPOINT
			&& !secondPastLastCheckpoint && seconds > 1)
			seconds = Math.Min(m_Race.GetShortFinishWaitSeconds(), seconds - 1);
		// The clock drops to the wait, or gains it when less is left.
		if (m_fDeadline - crossedAt < seconds * 1000) m_fDeadline += seconds * 1000;
		else m_fDeadline = crossedAt + seconds * 1000;
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_LIVE,
			m_State.GetSynchronizedTimeSeconds() + Math.Max(0, (m_fDeadline - now) / 1000.0), m_Context.m_sArenaId, "");
	}

	// Finish order is permanent; unfinished ties retain roster order.
	protected bool IsAhead(int index, int other, array<bool> living = null)
	{
		MS_Racer racer = m_aRacers[index];
		MS_Racer rival = m_aRacers[other];
		bool finished = racer.m_fFinishedAt >= 0 && racer.m_fFinishedAt <= m_fDeadline;
		bool rivalFinished = rival.m_fFinishedAt >= 0 && rival.m_fFinishedAt <= m_fDeadline;
		if (finished != rivalFinished) return finished;
		if (finished)
		{
			if (racer.m_fFinishedAt != rival.m_fFinishedAt)
				return racer.m_fFinishedAt < rival.m_fFinishedAt;
		}
		else
		{
			if (m_Track.UsesProximityStandings())
			{
				bool alive, rivalAlive;
				if (living)
				{
					alive = living[index];
					rivalAlive = living[other];
				}
				else
				{
					alive = IsAlive(racer.m_Driver);
					rivalAlive = IsAlive(rival.m_Driver);
				}
				int checkpoints = racer.m_iLinesCrossed;
				int rivalCheckpoints = rival.m_iLinesCrossed;
				if (!alive) checkpoints = Math.Min(checkpoints, racer.m_iRespawnCheckpoint);
				if (!rivalAlive) rivalCheckpoints = Math.Min(rivalCheckpoints, rival.m_iRespawnCheckpoint);
				if (checkpoints != rivalCheckpoints) return checkpoints > rivalCheckpoints;
				if (alive != rivalAlive) return alive;
			}
			if (racer.m_fTrackDistance != rival.m_fTrackDistance)
				return racer.m_fTrackDistance > rival.m_fTrackDistance;
		}
		return index < other;
	}

	protected int FindLeader()
	{
		int leader = -1;
		foreach (int index, MS_Racer racer : m_aRacers)
		{
			if (racer.m_bStandIn || !racer.m_Participant) continue;
			if (m_Track.UsesProximityStandings() && !IsAlive(racer.m_Driver)) continue;
			if (leader < 0 || IsAhead(index, leader))
				leader = index;
		}
		return leader;
	}

	// Each racer's share of the track and place in the race.
	protected void PublishProgress(bool results = false)
	{
		array<int> checkpointProgress = {};
		for (int checkpoint = 0; checkpoint < m_Track.GetLineCount() - 1; checkpoint++)
			checkpointProgress.Insert(ToProgress(m_Track.GetLineDistance(checkpoint)));
		array<MS_Participant> competitors = {};
		array<int> progress = {};
		array<int> places = {};
		array<int> crossed = {};
		array<int> ranked = {};
		array<int> competitorSlots = {};
		competitorSlots.Resize(m_aRacers.Count());
		array<bool> living = {};
		bool proximity = m_Track.UsesProximityStandings();
		if (proximity) living.Resize(m_aRacers.Count());
		foreach (int index, MS_Racer racer : m_aRacers)
		{
			// A competitor waiting for a starting slot joins the line with its vehicle.
			if (!racer.m_Participant) continue;
			crossed.Insert(racer.m_iLinesCrossed);
			MS_Participant participant = racer.m_Participant;
			float distance = racer.m_fTrackDistance;
			if (racer.m_FinishedParticipant)
			{
				participant = racer.m_FinishedParticipant;
				distance = m_Track.GetLength();
			}
			competitorSlots[index] = competitors.Insert(participant);
			bool winner = participant.m_sId == m_sWinner;
			int position = Math.Min(ToProgress(distance), MS_StandingsLineComponent.POSITION_SCALE - 1);
			if (winner) position = MS_StandingsLineComponent.POSITION_SCALE;
			progress.Insert(position);
			places.Insert(1);
			if (winner) continue;
			if (proximity) living[index] = IsAlive(racer.m_Driver);
			int low = 0;
			int high = ranked.Count();
			while (low < high)
			{
				int middle = (low + high) / 2;
				if (IsAhead(index, ranked[middle], living)) high = middle;
				else low = middle + 1;
			}
			if (low == ranked.Count()) ranked.Insert(index);
			else ranked.InsertAt(index, low);
		}
		int firstPlace = 1;
		if (!m_sWinner.IsEmpty()) firstPlace = 2;
		foreach (int rank, int rosterIndex : ranked)
			places[competitorSlots[rosterIndex]] = firstPlace + rank;
		string resultDetail;
		if (m_State.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE) resultDetail = m_sResultDetail;
		m_Progress.Publish(competitors, progress, places, crossed, checkpointProgress, false, results, resultDetail);
	}

	// A track distance as a share of the track out of the line's position scale.
	protected int ToProgress(float distance)
	{
		float share = Math.Clamp(distance / m_Track.GetLength(), 0, 1);
		int progress = Math.Round(share * MS_StandingsLineComponent.POSITION_SCALE);
		return progress;
	}

	protected void StopDrivers()
	{
		m_bStarted = false;
		foreach (MS_Racer racer : m_aRacers)
		{
			StopRoute(racer);
			if (m_Pads && racer.m_bAreaRequest && !racer.m_bHandedOver)
				m_Pads.ReleasePadSet(racer.m_sPadKey);
			if (racer.m_Group)
				MP_VehicleAI.ClearWaypoints(racer.m_Group);
			if (m_Teams && racer.m_Participant && !racer.m_Participant.m_sBotKey.IsEmpty())
				m_Teams.SetBotActorPresent(racer.m_Participant.m_sBotKey, false);
			CancelDriverPossession(racer);
		}
	}

	override void ForceTeardown()
	{
		if (s_DecidedRace == this) s_DecidedRace = null;
		if (m_Pads)
		{
			m_Pads.GetOnPadVehicleSpawned().Remove(OnPadVehicleSpawned);
			m_Pads.SetVehiclesHeld(false);
		}
		if (m_AircraftRoute)
			m_AircraftRoute.GetOnFailed().Remove(OnFlightFailed);
		if (m_Progress)
			m_Progress.Clear();
		m_FinishSmoke.Clear();
		StopDrivers();
		if (m_OverriddenPadRoot && m_Pads) m_Pads.RemovePadRoot(m_OverriddenPadRoot);
		m_OverriddenPadRoot = null;
		super.ForceTeardown();
	}

	override MS_ModeJoinInProgressState BuildJoinInProgressState()
	{
		if (!m_bStarted) return super.BuildJoinInProgressState();
		MS_ModeJoinInProgressState state = new MS_ModeJoinInProgressState();
		state.Set("winner", m_sWinner);
		state.Set("remainingSeconds", Math.Max(0, Math.Ceil((m_fDeadline - GetGame().GetWorld().GetWorldTime()) / 1000.0)).ToString());
		return state;
	}
}
