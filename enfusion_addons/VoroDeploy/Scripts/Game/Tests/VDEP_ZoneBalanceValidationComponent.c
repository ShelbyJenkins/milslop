// Attended, loaded-world validation: one team's infantry spawn one at a time
// through the real queue into zones on every floor of two ruins and into an
// open yard. The bodies stay where they spawn, so each search finds the zones
// a little fuller.
class VDEP_ZoneBalanceValidationZone
{
	VDEP_TeamSpawnRegionEntity m_Entity;
	ref VDEP_PlayAreaPolylineEntity m_Outline;
	// Null for a zone on the terrain.
	ref VDEP_SpawnSurface m_Floor;
	vector m_vLabel;
	int m_iBodies;

	// Whether a body at this position stands in the zone, on its floor.
	bool Holds(vector position)
	{
		if (!m_Outline.Contains(position))
			return false;
		vector floor;
		if (!m_Floor)
			return true;
		return m_Floor.ProjectOntoPlane(position, floor)
			&& Math.AbsFloat(position[1] - floor[1]) <= m_Floor.m_fSearchHalfHeight + 0.3;
	}
}

class VDEP_ZoneBalanceValidationBody
{
	int m_iOrdinal;
	bool m_bTerminal;
	IEntity m_Body;
	vector m_vCreatedPosition;
	ref VDEP_SpawnResult m_Result;
}

class VDEP_ZoneBalanceValidationContext : VDEP_SpawnScenarioContext
{
	ref VDEP_ZoneBalanceValidationBody m_Body;
}

class VDEP_ZoneBalanceValidationMaterializer : VDEP_SpawnMaterializer
{
	ref Resource m_CharacterResource;

	override VDEP_ESpawnMaterializeOutcome Materialize(VDEP_SpawnRequest request,
		VDEP_SpawnResult result, out IEntity committedEntity)
	{
		committedEntity = null;
		VDEP_ZoneBalanceValidationContext context = VDEP_ZoneBalanceValidationContext.Cast(request.m_Context);
		if (!context || !m_CharacterResource)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(result.GetFacingYawPitchRoll(), params.Transform);
		params.Transform[3] = result.m_vPosition;
		IEntity body = GetGame().SpawnEntityPrefab(m_CharacterResource, GetGame().GetWorld(), params);
		if (!ChimeraCharacter.Cast(body))
		{
			if (body)
				SCR_EntityHelper.DeleteEntityAndChildren(body);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		// The bodies must stay in the zone they spawned in.
		AIControlComponent ai = AIControlComponent.Cast(body.FindComponent(AIControlComponent));
		if (ai)
			ai.DeactivateAI();
		context.m_Body.m_Body = body;
		context.m_Body.m_Result = result;
		context.m_Body.m_vCreatedPosition = body.GetOrigin();
		committedEntity = body;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}
}

class VDEP_ZoneBalanceValidationObserver : VDEP_SpawnRequestObserver
{
	VDEP_ZoneBalanceValidationComponent m_Runner;

	override void OnSpawnRequestStateChanged(int requestHandle, VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		VDEP_ZoneBalanceValidationContext context = VDEP_ZoneBalanceValidationContext.Cast(request.m_Context);
		if (context && m_Runner)
			m_Runner.Observe(context.m_Body, state, result);
	}
}

class VDEP_ZoneBalanceValidationParticipants : VDEP_SpawnParticipantProvider
{
	VDEP_ZoneBalanceValidationComponent m_Runner;

	override VDEP_ESpawnParticipantOutcome Collect(VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea, out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		if (!m_Runner)
			return VDEP_ESpawnParticipantOutcome.FATAL;
		m_Runner.CollectBodies(snapshot);
		return VDEP_ESpawnParticipantOutcome.READY;
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Validation", description: "Spawns real infantry one at a time into stacked and open zones, checks each stands on its own zone's floor and that the zones fill evenly, and retains the bodies for inspection.")]
class VDEP_ZoneBalanceValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class VDEP_ZoneBalanceValidationComponent : SCR_BaseGameModeComponent
{
	[Attribute("VDEP_ZoneBalanceArena", UIWidgets.EditBox, "Arena entity. Its one enabled named-team group holds the zones.", category: "VoroDeploy/Validation")]
	protected string m_sArenaEntityName;

	[Attribute("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", UIWidgets.ResourceNamePicker, "Real infantry prefab used for all test subjects.", "et", category: "VoroDeploy/Validation")]
	protected ResourceName m_rCharacterPrefab;

	[Attribute("3", UIWidgets.EditBox, "Infantry spawned for each zone. Every zone must end within one body of this count.", "1 8 1", category: "VoroDeploy/Validation")]
	protected int m_iBodiesPerZone;

	[Attribute("60", UIWidgets.EditBox, "Bounded wait for readiness, then for all spawn requests, in seconds.", "10 180 1", category: "VoroDeploy/Validation")]
	protected int m_iTimeoutSeconds;

	protected VDEP_SpawnServiceComponent m_Service;
	protected string m_sArenaKey;
	protected string m_sTeamKey;
	protected ref array<ref VDEP_ZoneBalanceValidationZone> m_aZones = {};
	protected ref array<ref VDEP_ZoneBalanceValidationBody> m_aBodies = {};
	protected ref VDEP_ZoneBalanceValidationMaterializer m_Materializer;
	protected ref VDEP_ZoneBalanceValidationParticipants m_Participants;
	protected ref VDEP_ZoneBalanceValidationObserver m_Observer;
	protected int m_iStartedAtTick;
	protected int m_iLastCommitTick;
	protected int m_iTerminalCount;
	protected int m_iFailures;
	protected bool m_bRunning;
	protected bool m_bSessionOpen;
	protected bool m_bCompleted;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!GetGame().InPlayMode() || !Replication.IsServer() || m_bRunning)
			return;
		m_bRunning = true;
		m_iStartedAtTick = System.GetTickCount();
		m_Service = VDEP_SpawnServiceComponent.Cast(GetOwner().FindComponent(VDEP_SpawnServiceComponent));
		GetGame().GetCallqueue().CallLater(WaitForReady, 500, false);
	}

	protected void WaitForReady()
	{
		if (!m_bRunning)
			return;
		PlayerController observer = GetGame().GetPlayerController();
		bool observerReady = System.IsConsoleApp() || (observer && observer.GetControlledEntity());
		if (!m_Service || !m_Service.IsReady() || !observerReady)
		{
			if (System.GetTickCount() - m_iStartedAtTick >= m_iTimeoutSeconds * 1000)
				Complete("service_or_observer_readiness_timeout");
			else
				GetGame().GetCallqueue().CallLater(WaitForReady, 250, false);
			return;
		}
		IEntity arena = GetGame().GetWorld().FindEntityByName(m_sArenaEntityName);
		VDEP_SpawnArenaConfigurationComponent configuration;
		if (arena)
			configuration = VDEP_SpawnArenaConfigurationComponent.Cast(arena.FindComponent(VDEP_SpawnArenaConfigurationComponent));
		if (!configuration || !BuildZones(arena))
		{
			Complete("invalid_test_arena");
			return;
		}
		m_sArenaKey = configuration.GetArenaKey();
		m_Materializer = new VDEP_ZoneBalanceValidationMaterializer();
		m_Materializer.m_CharacterResource = Resource.Load(m_rCharacterPrefab);
		if (!m_Materializer.m_CharacterResource || !m_Materializer.m_CharacterResource.IsValid())
		{
			Complete("character_resource_missing");
			return;
		}
		VDEP_ESpawnFailure failure;
		if (!m_Service.OpenSession(m_sArenaKey, 1, failure))
		{
			Complete("session_open_failed");
			return;
		}
		m_bSessionOpen = true;
		m_Participants = new VDEP_ZoneBalanceValidationParticipants();
		m_Participants.m_Runner = this;
		m_Observer = new VDEP_ZoneBalanceValidationObserver();
		m_Observer.m_Runner = this;
		if (!System.IsConsoleApp())
			SetEventMask(GetOwner(), EntityEvent.FRAME);
		PrintFormat("VDEP_ZONE_BALANCE_TEST event=started zones=%1 bodies=%2",
			m_aZones.Count(), m_aZones.Count() * m_iBodiesPerZone);
		m_iStartedAtTick = System.GetTickCount();
		// The queue places one body a frame, each seeing those before it.
		for (int ordinal = 0; ordinal < m_aZones.Count() * m_iBodiesPerZone; ordinal++)
		{
			if (!Submit(ordinal))
			{
				Complete("enqueue_failed");
				return;
			}
		}
		GetGame().GetCallqueue().CallLater(PollResults, 100, false);
	}

	protected bool BuildZones(IEntity arena)
	{
		IEntity child = arena.GetChildren();
		while (child)
		{
			VDEP_TeamSpawnGroupEntity group = VDEP_TeamSpawnGroupEntity.Cast(child);
			child = child.GetSibling();
			if (!group || !group.IsEnabled())
				continue;
			if (!m_aZones.IsEmpty() || group.GetAffiliation() != VDEP_ESpawnAffiliation.NAMED_TEAM)
				return false;
			m_sTeamKey = group.GetTeamKey();
			IEntity groupChild = group.GetChildren();
			while (groupChild)
			{
				VDEP_TeamSpawnRegionEntity entity = VDEP_TeamSpawnRegionEntity.Cast(groupChild);
				groupChild = groupChild.GetSibling();
				if (!entity)
					continue;
				VDEP_ZoneBalanceValidationZone zone = new VDEP_ZoneBalanceValidationZone();
				zone.m_Entity = entity;
				zone.m_Outline = new VDEP_PlayAreaPolylineEntity();
				zone.m_Outline.ConfigureForEntity(entity);
				zone.m_Outline.BeginQuery();
				zone.m_Floor = entity.CaptureSpawnSurface();
				zone.m_vLabel = zone.m_Outline.GetCentre() + Vector(0, 2.2, 0);
				m_aZones.Insert(zone);
			}
		}
		return m_aZones.Count() > 1;
	}

	protected bool Submit(int ordinal)
	{
		VDEP_ZoneBalanceValidationBody body = new VDEP_ZoneBalanceValidationBody();
		body.m_iOrdinal = ordinal;
		m_aBodies.Insert(body);
		VDEP_ZoneBalanceValidationContext context = new VDEP_ZoneBalanceValidationContext();
		context.m_Body = body;
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
			string.Format("zone-balance:%1", ordinal), m_sArenaKey, 1, m_sTeamKey,
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			m_Participants, m_Materializer, m_Observer);
		request.m_bPlayerSpawnRequest = true;
		request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		request.m_Context = context;
		int handle;
		VDEP_ESpawnFailure failure;
		return m_Service.Enqueue(request, handle, failure);
	}

	void Observe(VDEP_ZoneBalanceValidationBody body, VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		if (!m_bRunning || state == VDEP_ESpawnRequestState.QUEUED
			|| state == VDEP_ESpawnRequestState.DEFERRED || body.m_bTerminal)
			return;
		body.m_bTerminal = true;
		m_iTerminalCount++;
		m_iLastCommitTick = System.GetTickCount();
		Check(state == VDEP_ESpawnRequestState.COMMITTED, "request_committed", body.m_iOrdinal);
		VDEP_ZoneBalanceValidationZone zone = FindZone(body);
		if (zone)
			zone.m_iBodies++;
	}

	void CollectBodies(VDEP_SpawnParticipantSnapshot snapshot)
	{
		foreach (VDEP_ZoneBalanceValidationBody body : m_aBodies)
		{
			if (body.m_Body && !body.m_Body.IsDeleted())
				snapshot.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
					body.m_Body, body.m_Body.GetOrigin(), 0.5, 0.25, m_sTeamKey));
		}
		PlayerController observer = GetGame().GetPlayerController();
		if (observer && observer.GetControlledEntity())
		{
			IEntity observerBody = observer.GetControlledEntity();
			snapshot.m_aOccupants.Insert(new VDEP_SpawnParticipant(observerBody, observerBody.GetOrigin()));
		}
	}

	protected VDEP_ZoneBalanceValidationZone FindZone(VDEP_ZoneBalanceValidationBody body)
	{
		if (!body.m_Body || body.m_Body.IsDeleted())
			return null;
		foreach (VDEP_ZoneBalanceValidationZone zone : m_aZones)
		{
			if (zone.Holds(body.m_Body.GetOrigin()))
				return zone;
		}
		return null;
	}

	protected void Check(bool condition, string checkName, int body = -1, string zone = "")
	{
		if (condition)
			return;
		m_iFailures++;
		PrintFormat("VDEP_ZONE_BALANCE_TEST event=check result=fail check=%1 body=%2 zone=%3",
			checkName, body, zone, level: LogLevel.ERROR);
	}

	protected void PollResults()
	{
		if (!m_bRunning)
			return;
		int now = System.GetTickCount();
		// A second lets a body that spawned through a floor fall out of its zone.
		if (m_iTerminalCount == m_aBodies.Count() && now - m_iLastCommitTick >= 1000)
		{
			Verify();
			Complete("");
		}
		else if (now - m_iStartedAtTick >= m_iTimeoutSeconds * 1000)
			Complete("spawn_timeout");
		else
			GetGame().GetCallqueue().CallLater(PollResults, 100, false);
	}

	protected void Verify()
	{
		foreach (VDEP_ZoneBalanceValidationZone counted : m_aZones)
			counted.m_iBodies = 0;
		foreach (VDEP_ZoneBalanceValidationBody body : m_aBodies)
		{
			int ordinal = body.m_iOrdinal;
			SCR_CharacterControllerComponent controller = null;
			if (body.m_Body && !body.m_Body.IsDeleted())
				controller = SCR_CharacterControllerComponent.Cast(body.m_Body.FindComponent(SCR_CharacterControllerComponent));
			Check(controller && controller.GetLifeState() != ECharacterLifeState.DEAD, "live_infantry_body", ordinal);
			if (!controller || !body.m_Result)
				continue;
			VDEP_SpawnResult result = body.m_Result;
			Check(result.m_bTeamSpawnAreaApplied && !result.m_bOverallCapacityFallbackApplied
				&& result.m_ePositionSource == VDEP_ESpawnPositionSource.GENERATED, "authored_zone_route", ordinal);
			Check(vector.Distance(body.m_vCreatedPosition, result.m_vPosition) <= 0.05, "created_at_service_position", ordinal);
			Check(vector.Distance(body.m_Body.GetOrigin(), body.m_vCreatedPosition) <= 0.3, "position_retained_after_one_second", ordinal);
			VDEP_ZoneBalanceValidationZone zone = FindZone(body);
			Check(zone != null, "stands_on_a_zone_floor", ordinal);
			if (!zone)
				continue;
			zone.m_iBodies++;
			// The service must name the zone whose floor the body stands on.
			VDEP_TeamSpawnRegionEntity reported = null;
			if (result.m_Surface)
				reported = result.m_Surface.m_FrameEntity;
			if (zone.m_Floor)
				Check(reported == zone.m_Entity, "service_reports_the_floor_stood_on", ordinal, zone.m_Entity.GetName());
			else
				Check(!reported, "service_reports_the_floor_stood_on", ordinal, zone.m_Entity.GetName());
		}
		foreach (VDEP_ZoneBalanceValidationZone zone : m_aZones)
		{
			Check(Math.AbsInt(zone.m_iBodies - m_iBodiesPerZone) <= 1, "zone_holds_its_share", -1, zone.m_Entity.GetName());
			PrintFormat("VDEP_ZONE_BALANCE_TEST event=zone name=%1 bodies=%2 expected=%3",
				zone.m_Entity.GetName(), zone.m_iBodies, m_iBodiesPerZone);
		}
	}

	protected void Complete(string failureReason)
	{
		if (m_bCompleted)
			return;
		m_bCompleted = true;
		m_bRunning = false;
		if (!failureReason.IsEmpty())
			m_iFailures++;
		string verdict = "pass";
		LogLevel level = LogLevel.NORMAL;
		if (m_iFailures > 0)
		{
			verdict = "fail";
			level = LogLevel.ERROR;
		}
		CloseSession();
		PrintFormat("VDEP_ZONE_BALANCE_TEST event=complete result=%1 zones=%2 bodies=%3 failures=%4 reason=%5",
			verdict, m_aZones.Count(), m_iTerminalCount, m_iFailures, failureReason, level: level);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		foreach (VDEP_ZoneBalanceValidationZone zone : m_aZones)
		{
			int color = ARGB(255, 255, 210, 70);
			if (m_bCompleted && Math.AbsInt(zone.m_iBodies - m_iBodiesPerZone) <= 1)
				color = ARGB(255, 80, 230, 110);
			else if (m_bCompleted)
				color = ARGB(255, 255, 80, 80);
			string label = string.Format("%1\n%2 of %3 bodies", zone.m_Entity.GetName(), zone.m_iBodies, m_iBodiesPerZone);
			DebugTextWorldSpace.Create(GetGame().GetWorld(), label,
				DebugTextFlags.ONCE | DebugTextFlags.CENTER, zone.m_vLabel[0],
				zone.m_vLabel[1], zone.m_vLabel[2], 14, color, 0xB0000000);
		}
	}

	protected void CloseSession()
	{
		if (m_bSessionOpen && m_Service)
			m_Service.CloseSession(m_sArenaKey, 1);
		m_bSessionOpen = false;
	}

	protected void Cleanup()
	{
		m_bRunning = false;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(WaitForReady);
			GetGame().GetCallqueue().Remove(PollResults);
		}
		CloseSession();
		foreach (VDEP_ZoneBalanceValidationBody body : m_aBodies)
		{
			if (body.m_Body && !body.m_Body.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(body.m_Body);
		}
		m_aBodies.Clear();
		m_aZones.Clear();
		if (m_Participants)
			m_Participants.m_Runner = null;
		if (m_Observer)
			m_Observer.m_Runner = null;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void OnGameEnd()
	{
		Cleanup();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		Cleanup();
		super.OnDelete(owner);
	}
}
