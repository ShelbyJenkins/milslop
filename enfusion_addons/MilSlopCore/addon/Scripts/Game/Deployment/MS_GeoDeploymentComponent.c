// Mil Slop stages every host-selected arena in a shared
// warm-up area (MS_WarmUpAreaDefEntity). The area polygon is published as a
// VoroDeploy teamless zone; VoroDeploy owns validation, admission, and
// physical placement, while the Core geo markers provide pure
// horizontal-distance signals to SaltLine. Which team stands at which marker
// is the playlist entry's decision, resolved per match and handed to this
// component as a teamKey -> geoId assignment map.
//
// The assignment set is whatever the entry declares. An empty set is a
// teamless setup: no geographic selector runs, and callers must check
// HasTeamSignals rather than configure SaltLine with no signals, because
// geographic configuration is fail-closed by contract.

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Resolves one safe warm-up spawn polygon and the SaltLine geographic team point signals it declares, if any.")]
class MS_GeoDeploymentComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_GeoDeploymentComponent : SCR_BaseGameModeComponent
{
	protected static const int MS_TEAM_MARKER_SMOKE_POLL_MS = 250;
	protected static const int MS_TEAM_MARKER_SMOKE_RETRY_MS = 1000;
	protected static const int MS_TEAM_MARKER_SMOKE_MAX_RETRY_MS = 10000;

	[Attribute("1", UIWidgets.CheckBox, "Show each team's selection smoke and matching mortar flare during PREPARING. Markerless warm-up areas get one white flare.", category: "Mil Slop Geo Deployment/Presentation")]
	protected bool m_bTeamMarkerSmokeEnabled;

	[Attribute("0 0.2 0", UIWidgets.Coords, "World-space offset from each exact selection point to its smoke emitter.", category: "Mil Slop Geo Deployment/Presentation")]
	protected vector m_vTeamMarkerSmokeOffset;

	// Which Core area this match stages in and how the entry's teams map onto
	// its geo markers. Both replicate: smoke is client-local presentation,
	// so clients must resolve the same selection the
	// authority chose. The map is not RplProp-able, so it rides as a compact
	// "key:id,key:id" string rebuilt on both ends.
	[RplProp(onRplName: "OnWarmupSelectionReplicated")]
	protected int m_iActiveWarmupAreaId;

	[RplProp(onRplName: "OnWarmupSelectionReplicated")]
	protected string m_sReplicatedTeamGeoAssignments;

	protected IEntity m_Owner;
	protected MS_WarmUpAreaDefEntity m_WarmupArea;
	protected int m_iResolvedWarmupAreaId;
	// The resolved compiled area, kept for geo-marker lookups.
	protected ref MS_CompiledWorldWarmupArea m_ResolvedArea;
	// This match's teamKey -> geo marker id assignments. Empty means this
	// setup is teamless and runs no geographic selector.
	protected ref map<string, int> m_mTeamGeoAssignments =
		new map<string, int>();
	protected MS_DeploymentStateComponent m_DeploymentState;
	protected SL_TeamSelectionComponent m_SaltLine;
	// Loaded smoke resources held only to keep them alive while their emitters
	// are playing. One per active team signal.
	protected ref array<ref Resource> m_aSmokeResources = {};
	protected ref array<ParticleEffectEntity> m_aTeamMarkerSmokeEffects = {};
	// Smoke is local to graphical peers; the authority owns the replicated
	// flares, including on a dedicated server with no local player controller.
	protected ref map<string, ref MS_TeamMarkerFlare> m_mTeamMarkerFlares =
		new map<string, ref MS_TeamMarkerFlare>();
	protected ref MS_TeamMarkerFlare m_AreaFlare = new MS_TeamMarkerFlare();
	protected bool m_bTeamMarkerSmokeActive;
	protected bool m_bTeamMarkerSmokeFailureLogged;
	protected int m_iTeamMarkerSmokeDisplayRevision = -1;
	protected bool m_bTeamMarkerSmokeStopped;
	protected int m_iTeamMarkerSmokeAttemptRevision = -1;
	protected int m_iTeamMarkerSmokeRetryDelayMs = MS_TEAM_MARKER_SMOKE_RETRY_MS;
	protected float m_fTeamMarkerSmokeRetryAtMs;
	protected string m_sLastValidationReason;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		ScheduleTeamMarkerSmokeUpdate(100);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		m_bTeamMarkerSmokeStopped = false;
		ResetTeamMarkerSmokeRetry();
		ScheduleTeamMarkerSmokeUpdate(100);
	}

	override void OnGameEnd()
	{
		StopTeamMarkerSmokePresentation();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		StopTeamMarkerSmokePresentation();
		m_WarmupArea = null;
		m_ResolvedArea = null;
		m_iResolvedWarmupAreaId = 0;
		m_mTeamGeoAssignments.Clear();
		m_DeploymentState = null;
		m_SaltLine = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	bool IsReadyForSaltLine(SL_TeamSelectionComponent saltLine)
	{
		if (!HasActiveWarmupSelection())
		{
			m_sLastValidationReason = "the host has not selected a warm-up area";
			return false;
		}
		array<ref SL_TeamPoint> points;
		if (!TryBuildGeographicSignals(points))
			return false;
		// The polygon still needs to resolve, but a markerless area has no
		// geographic configuration to validate against SaltLine.
		if (m_ResolvedArea.m_aGeoMarkers.IsEmpty())
			return true;

		string rejectionReason;
		if (!saltLine || !saltLine.ValidateGeographicSignals(points, rejectionReason))
		{
			m_sLastValidationReason = rejectionReason;
			if (m_sLastValidationReason.IsEmpty())
				m_sLastValidationReason = "SaltLine is unavailable";
			return false;
		}

		m_sLastValidationReason = "";
		return true;
	}

	bool TryBuildGeographicSignals(out array<ref SL_TeamPoint> points)
	{
		points = {};
		if (!ResolveAuthoringEntities())
			return false;

		array<vector> spawnFootprint;
		if (!m_WarmupArea.GetWorldFootprint(spawnFootprint))
		{
			m_sLastValidationReason =
				"typed neutral warm-up spawn area must be a closed polygon with at least three vertices";
			return false;
		}
		vector fallbackSample;
		if (!m_ResolvedArea.m_aGeoMarkers.IsEmpty() && !m_WarmupArea.GetFallbackSamplePosition(fallbackSample))
		{
			m_sLastValidationReason =
				"typed warm-up spawn area has a fallback sample outside its footprint";
			return false;
		}

		foreach (string teamKey, int geoId : m_mTeamGeoAssignments)
		{
			// Assignments for teams outside the active enabled roster are
			// legal: a roster team disabled for this match keeps its marker
			// inert instead of failing the signal build.
			if (!IsActiveSaltLineTeam(teamKey))
				continue;
			MS_WarmUpAreaTeamGeoMarkerEntity marker =
				m_ResolvedArea.FindGeoMarkerById(geoId);
			if (!marker || marker.IsDeleted())
			{
				m_sLastValidationReason = string.Format(
					"assigned geo marker %1 for team %2 is unavailable in warm-up area %3",
					geoId,
					teamKey,
					m_iResolvedWarmupAreaId
				);
				return false;
			}
			SL_TeamPoint point = new SL_TeamPoint();
			point.Set(teamKey, marker.GetSignalPosition());
			points.Insert(point);
		}

		m_sLastValidationReason = "";
		return true;
	}

	protected bool IsActiveSaltLineTeam(string teamKey)
	{
		SL_TeamSelectionComponent saltLine =
			SL_TeamSelectionComponent.GetInstance();
		if (!saltLine)
			return true;
		array<ref SL_TeamDefinition> teams = saltLine.GetActiveTeamConfig();
		if (!teams || teams.IsEmpty())
			return true;
		foreach (SL_TeamDefinition team : teams)
		{
			if (team && team.teamKey == teamKey)
				return team.enabled;
		}
		return false;
	}

	bool GetFallbackSamplePosition(out vector position)
	{
		if (!ResolveAuthoringEntities())
		{
			position = vector.Zero;
			return false;
		}

		if (!m_WarmupArea.GetFallbackSamplePosition(position))
		{
			position = vector.Zero;
			m_sLastValidationReason =
				"warm-up assignment position is outside the safe spawn polygon";
			return false;
		}

		m_sLastValidationReason = "";
		return true;
	}

	bool IsInsideWarmupArea(vector position)
	{
		return ResolveAuthoringEntities()
			&& m_WarmupArea.ContainsPosition(position);
	}

	string GetLastValidationReason()
	{
		return m_sLastValidationReason;
	}

	MS_WarmUpAreaDefEntity GetWarmupArea()
	{
		if (!ResolveAuthoringEntities())
			return null;
		return m_WarmupArea;
	}

	string GetWarmupAreaLabel()
	{
		if (!ResolveAuthoringEntities() || !m_WarmupArea)
			return "";
		return m_WarmupArea.GetName();
	}

	protected void ScheduleTeamMarkerSmokeUpdate(
		int delayMs = MS_TEAM_MARKER_SMOKE_POLL_MS)
	{
		if (m_bTeamMarkerSmokeStopped || !m_Owner || !GetGame())
			return;

		GetGame().GetCallqueue().Remove(UpdateTeamMarkerSmokePresentation);
		GetGame().GetCallqueue().CallLater(
			UpdateTeamMarkerSmokePresentation,
			Math.Max(delayMs, 1),
			false
		);
	}

	protected void UpdateTeamMarkerSmokePresentation()
	{
		if (m_bTeamMarkerSmokeStopped || !m_Owner || !GetGame()
			|| !GetGame().GetWorld())
		{
			ClearTeamMarkerSmoke();
			ClearTeamMarkerFlares();
			return;
		}

		bool presentationReady = m_bTeamMarkerSmokeEnabled
			&& ResolveTeamMarkerPresentationServices()
			&& m_DeploymentState.ShouldUseWarmupDeployment();
		if (!presentationReady)
		{
			ClearTeamMarkerSmoke();
			ClearTeamMarkerFlares();
			ResetTeamMarkerSmokeRetry();
			ScheduleTeamMarkerSmokeUpdate();
			return;
		}

		UpdateTeamMarkerFlares();
		if (System.IsConsoleApp() || !GetGame().GetPlayerController())
		{
			ClearTeamMarkerSmoke();
			ScheduleTeamMarkerSmokeUpdate();
			return;
		}

		int displayRevision = m_SaltLine.GetTeamDisplayRevision();
		if (!m_bTeamMarkerSmokeActive
			|| m_iTeamMarkerSmokeDisplayRevision != displayRevision)
		{
			if (m_iTeamMarkerSmokeAttemptRevision != displayRevision)
			{
				ResetTeamMarkerSmokeRetry();
				m_iTeamMarkerSmokeAttemptRevision = displayRevision;
			}
			float nowMs = GetGame().GetWorld().GetWorldTime();
			if (nowMs < m_fTeamMarkerSmokeRetryAtMs)
			{
				ScheduleTeamMarkerSmokeUpdate();
				return;
			}

			if (!RebuildTeamMarkerSmoke(displayRevision))
			{
				// Keep late authoring/metadata recoverable, but do not repeatedly
				// load resources and allocate partial emitter sets at the poll rate.
				m_fTeamMarkerSmokeRetryAtMs = nowMs + m_iTeamMarkerSmokeRetryDelayMs;
				m_iTeamMarkerSmokeRetryDelayMs = Math.Min(
					m_iTeamMarkerSmokeRetryDelayMs * 2,
					MS_TEAM_MARKER_SMOKE_MAX_RETRY_MS
				);
				if (!m_bTeamMarkerSmokeFailureLogged)
				{
					m_bTeamMarkerSmokeFailureLogged = true;
					PrintFormat(
						"MS_GEO event=team_marker_smoke_unavailable revision=%1 detail=%2",
						displayRevision,
						m_sLastValidationReason,
						level: LogLevel.WARNING
					);
				}
			}
		}

		ScheduleTeamMarkerSmokeUpdate();
	}

	// A transition clears the current effects without disabling the updater
	// needed when the next match enters warmup.
	void ClearWarmupPresentation()
	{
		ClearTeamMarkerSmoke();
		ClearTeamMarkerFlares();
		ResetTeamMarkerSmokeRetry();
	}

	protected void StopTeamMarkerSmokePresentation()
	{
		m_bTeamMarkerSmokeStopped = true;
		if (GetGame())
			GetGame().GetCallqueue().Remove(UpdateTeamMarkerSmokePresentation);
		ClearTeamMarkerSmoke();
		ClearTeamMarkerFlares();
		ResetTeamMarkerSmokeRetry();
	}

	protected void ResetTeamMarkerSmokeRetry()
	{
		m_iTeamMarkerSmokeAttemptRevision = -1;
		m_iTeamMarkerSmokeRetryDelayMs = MS_TEAM_MARKER_SMOKE_RETRY_MS;
		m_fTeamMarkerSmokeRetryAtMs = 0;
		m_bTeamMarkerSmokeFailureLogged = false;
	}

	protected bool ResolveTeamMarkerPresentationServices()
	{
		if (!m_Owner)
			return false;

		if (!m_DeploymentState)
		{
			m_DeploymentState = MS_DeploymentStateComponent.Cast(
				m_Owner.FindComponent(MS_DeploymentStateComponent)
			);
		}
		if (!m_SaltLine)
		{
			m_SaltLine = SL_TeamSelectionComponent.Cast(
				m_Owner.FindComponent(SL_TeamSelectionComponent)
			);
		}

		return m_DeploymentState != null && m_SaltLine != null;
	}

	protected bool IsTeamMarkerEnabled(string teamKey)
	{
		// Runtime team definitions are authority-owned. Presentation uses the
		// replicated display snapshot so a disabled team is inert on clients too.
		foreach (SL_TeamDisplayInfo team : m_SaltLine.GetTeamDisplayInfo())
		{
			if (team && team.teamKey == teamKey)
				return team.unavailableReason != SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_DISABLED;
		}
		return false;
	}

	protected bool RebuildTeamMarkerSmoke(int displayRevision)
	{
		ClearTeamMarkerSmoke();
		if (!ResolveAuthoringEntities() || !ResolveTeamMarkerPresentationServices())
			return false;

		// A teamless setup has nothing to mark. That is not a failure, and it
		// must not be reported as one.
		if (m_mTeamGeoAssignments.IsEmpty())
		{
			m_bTeamMarkerSmokeActive = true;
			m_bTeamMarkerSmokeFailureLogged = false;
			m_iTeamMarkerSmokeDisplayRevision = displayRevision;
			m_sLastValidationReason = "";
			return true;
		}

		foreach (string teamKey, int geoId : m_mTeamGeoAssignments)
		{
			if (!IsTeamMarkerEnabled(teamKey))
				continue;
			MS_WarmUpAreaTeamGeoMarkerEntity marker =
				m_ResolvedArea.FindGeoMarkerById(geoId);
			if (!marker || marker.IsDeleted())
			{
				m_sLastValidationReason = string.Format(
					"assigned geo marker %1 for team %2 is unavailable",
					geoId,
					teamKey
				);
				ClearTeamMarkerSmoke();
				return false;
			}
			ResourceName effect;
			if (!m_SaltLine.TryGetTeamSelectionSmokeEffect(teamKey, effect))
			{
				m_sLastValidationReason = string.Format(
					"SaltLine team %1 requires a selection smoke effect",
					teamKey
				);
				ClearTeamMarkerSmoke();
				return false;
			}

			Resource smokeResource = Resource.Load(effect);
			if (!smokeResource || !smokeResource.IsValid())
			{
				m_sLastValidationReason = string.Format(
					"SaltLine selection smoke resource for team %1 is invalid",
					teamKey
				);
				ClearTeamMarkerSmoke();
				return false;
			}

			m_aSmokeResources.Insert(smokeResource);
			if (!SpawnTeamMarkerSmoke(marker, effect))
			{
				m_sLastValidationReason = string.Format(
					"team %1 marker particle effect failed to spawn",
					teamKey
				);
				ClearTeamMarkerSmoke();
				return false;
			}
		}

		m_bTeamMarkerSmokeActive = true;
		m_bTeamMarkerSmokeFailureLogged = false;
		m_iTeamMarkerSmokeDisplayRevision = displayRevision;
		m_sLastValidationReason = "";
		return true;
	}

	protected bool SpawnTeamMarkerSmoke(
		MS_WarmUpAreaTeamGeoMarkerEntity marker,
		ResourceName smokeEffect)
	{
		if (!marker || smokeEffect.IsEmpty())
			return false;

		ParticleEffectEntitySpawnParams spawnParams =
			new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = marker.GetWorld();
		spawnParams.TransformMode = ETransformMode.WORLD;
		spawnParams.Transform[3] = marker.GetSignalPosition()
			+ m_vTeamMarkerSmokeOffset;
		spawnParams.Parent = marker;
		spawnParams.PivotID = -1;
		spawnParams.AutoTransform = true;
		spawnParams.PlayOnSpawn = true;
		spawnParams.PlayOnHeadlessClient = false;
		spawnParams.UseFrameEvent = false;
		spawnParams.DeleteWhenStopped = false;
		spawnParams.UseParentAsVelocitySource = false;

		ParticleEffectEntity effect = ParticleEffectEntity.SpawnParticleEffect(
			smokeEffect,
			spawnParams
		);
		if (!effect)
			return false;

		m_aTeamMarkerSmokeEffects.Insert(effect);
		return true;
	}

	protected void ClearTeamMarkerSmoke()
	{
		foreach (ParticleEffectEntity effect : m_aTeamMarkerSmokeEffects)
		{
			if (!effect || effect.IsDeleted())
				continue;

			effect.Stop();
			effect.Show(false);
			SCR_EntityHelper.DeleteEntityAndChildren(effect);
		}

		m_aTeamMarkerSmokeEffects.Clear();
		m_aSmokeResources.Clear();
		m_bTeamMarkerSmokeActive = false;
		m_iTeamMarkerSmokeDisplayRevision = -1;
	}

	protected void UpdateTeamMarkerFlares()
	{
		if (Replication.IsClient())
			return;
		if (!ResolveAuthoringEntities())
		{
			ClearTeamMarkerFlares();
			return;
		}

		array<string> activeTeams = {};
		float nowMs = GetGame().GetWorld().GetWorldTime();
		if (m_ResolvedArea.m_aGeoMarkers.IsEmpty())
			m_AreaFlare.Update(m_WarmupArea.GetOrigin() + m_vTeamMarkerSmokeOffset,
				0xFFFFFF, nowMs);
		else
			m_AreaFlare.Clear();
		foreach (string teamKey, int geoId : m_mTeamGeoAssignments)
		{
			if (!IsTeamMarkerEnabled(teamKey))
				continue;
			MS_WarmUpAreaTeamGeoMarkerEntity marker =
				m_ResolvedArea.FindGeoMarkerById(geoId);
			ResourceName smokeEffect;
			int color;
			if (!marker || marker.IsDeleted()
				|| !m_SaltLine.TryGetTeamSelectionSmokeEffect(teamKey, smokeEffect)
				|| !m_SaltLine.TryGetTeamDisplayColor(teamKey, color))
			{
				continue;
			}

			MS_TeamMarkerFlare flare = m_mTeamMarkerFlares.Get(teamKey);
			if (!flare)
			{
				flare = new MS_TeamMarkerFlare();
				m_mTeamMarkerFlares.Set(teamKey, flare);
			}
			flare.Update(marker.GetSignalPosition() + m_vTeamMarkerSmokeOffset,
				color, nowMs);
			activeTeams.Insert(teamKey);
		}

		// Roster/countdown revisions alone do not restart an in-flight flare.
		// Only a changed color/position, a retired team, or expiry replaces it.
		array<string> retiredTeams = {};
		foreach (string teamKey, MS_TeamMarkerFlare flare : m_mTeamMarkerFlares)
		{
			if (activeTeams.Contains(teamKey))
				continue;
			flare.Clear();
			retiredTeams.Insert(teamKey);
		}
		foreach (string teamKey : retiredTeams)
			m_mTeamMarkerFlares.Remove(teamKey);
	}

	protected void ClearTeamMarkerFlares()
	{
		m_AreaFlare.Clear();
		foreach (string teamKey, MS_TeamMarkerFlare flare : m_mTeamMarkerFlares)
			flare.Clear();
		m_mTeamMarkerFlares.Clear();
	}

	protected bool ResolveAuthoringEntities()
	{
		if (!GetGame())
		{
			m_sLastValidationReason = "game is unavailable";
			return false;
		}

		BaseWorld world = GetGame().GetWorld();
		if (!world)
		{
			m_sLastValidationReason = "world is unavailable";
			return false;
		}

		// A cached resolution is only reusable while it still names the area the
		// match asked for. Selecting a different area must re-resolve rather
		// than keep the previous generation's markers.
		if (m_iActiveWarmupAreaId <= 0)
		{
			m_sLastValidationReason = "no warm-up area selected";
			return false;
		}
		if (m_WarmupArea && !m_WarmupArea.IsDeleted() && m_ResolvedArea
			&& AreGeoMarkersLive()
			&& m_iActiveWarmupAreaId == m_iResolvedWarmupAreaId)
		{
			return true;
		}

		ref MS_CompiledWorldWarmupArea area;
		if (Replication.IsClient())
		{
			// The host validated the matchups. Clients only need the local warm-up entities.
			array<ref MS_CompiledWorldWarmupArea> areas = {};
			if (!MS_WarmUpAreaCompiler.CompileWorld(world, areas, m_sLastValidationReason))
				return false;
			foreach (MS_CompiledWorldWarmupArea candidate : areas)
			{
				if (candidate.m_iWarmupAreaId != m_iActiveWarmupAreaId)
					continue;
				area = candidate;
				break;
			}
		}
		else
		{
			MS_CompiledMatchupCatalog authoring;
			if (!MS_MatchupCompiler.CompileWorld(world, authoring, m_sLastValidationReason))
				return false;
			area = authoring.FindWarmupAreaById(m_iActiveWarmupAreaId);
		}
		if (!area)
		{
			m_sLastValidationReason = string.Format(
				"selected warm-up area %1 is not authored in this world",
				m_iActiveWarmupAreaId
			);
			return false;
		}

		m_WarmupArea = area.m_Area;
		m_ResolvedArea = area;
		m_iResolvedWarmupAreaId = area.m_iWarmupAreaId;

		if (!m_WarmupArea)
		{
			m_sLastValidationReason = "required warm-up authoring is missing";
			return false;
		}

		if (!AreGeoMarkersLive())
		{
			m_sLastValidationReason = string.Format(
				"compiled geo marker set contains an unavailable marker count=%1",
				m_ResolvedArea.m_aGeoMarkers.Count()
			);
			return false;
		}

		return true;
	}

	// A resolved marker set is live when every entry still exists. An empty set
	// is live: that is a teamless setup, not a broken one.
	protected bool AreGeoMarkersLive()
	{
		if (!m_ResolvedArea)
			return false;
		foreach (MS_WarmUpAreaTeamGeoMarkerEntity marker :
			m_ResolvedArea.m_aGeoMarkers)
		{
			if (!marker || marker.IsDeleted())
				return false;
		}

		return true;
	}

	bool HasActiveWarmupSelection()
	{
		return m_iActiveWarmupAreaId > 0;
	}

	// Authority selects the area this match stages in, and how the entry's
	// teams map onto its geo markers, before warm-up begins. Selecting a
	// different area or mapping invalidates the cached resolution, and the
	// choice replicates so clients present the same selection.
	void SetActiveWarmupArea(
		int warmupAreaId,
		notnull map<string, int> teamGeoAssignments)
	{
		string encoded = EncodeTeamGeoAssignments(teamGeoAssignments);
		if (m_iActiveWarmupAreaId == warmupAreaId
			&& m_sReplicatedTeamGeoAssignments == encoded)
		{
			return;
		}

		m_iActiveWarmupAreaId = warmupAreaId;
		m_sReplicatedTeamGeoAssignments = encoded;
		ApplyWarmupSelectionLocally();
		Replication.BumpMe();
	}

	// Runs on proxies when the authority's selection arrives.
	protected void OnWarmupSelectionReplicated()
	{
		ApplyWarmupSelectionLocally();
		ScheduleTeamMarkerSmokeUpdate(1);
	}

	protected void ApplyWarmupSelectionLocally()
	{
		DecodeTeamGeoAssignments(
			m_sReplicatedTeamGeoAssignments,
			m_mTeamGeoAssignments
		);
		m_WarmupArea = null;
		m_ResolvedArea = null;
		m_iResolvedWarmupAreaId = 0;
		ClearTeamMarkerSmoke();
		ClearTeamMarkerFlares();
		ResetTeamMarkerSmokeRetry();
	}

	protected static string EncodeTeamGeoAssignments(
		notnull map<string, int> assignments)
	{
		string encoded;
		foreach (string teamKey, int geoId : assignments)
		{
			if (!encoded.IsEmpty())
				encoded += ",";
			encoded += string.Format("%1:%2", teamKey, geoId);
		}
		return encoded;
	}

	protected static void DecodeTeamGeoAssignments(
		string encoded,
		notnull map<string, int> outAssignments)
	{
		outAssignments.Clear();
		if (encoded.IsEmpty())
			return;
		array<string> pairs = {};
		encoded.Split(",", pairs, true);
		foreach (string pair : pairs)
		{
			array<string> parts = {};
			pair.Split(":", parts, true);
			if (parts.Count() != 2)
				continue;
			outAssignments.Set(parts[0], parts[1].ToInt());
		}
	}

	// VoroDeploy arena key for the area this match stages in.
	string GetActiveWarmupArenaKey()
	{
		if (!ResolveAuthoringEntities())
			return "";
		return MS_MatchupCompiler.WARMUP_ARENA_KEY_PREFIX
			+ m_iResolvedWarmupAreaId.ToString();
	}

	// Whether this setup runs SaltLine's geographic selector at all. A teamless
	// setup has no assignments, and callers must skip geographic configuration
	// entirely rather than configure it with an empty signal set.
	bool HasTeamSignals()
	{
		return ResolveAuthoringEntities() && !m_mTeamGeoAssignments.IsEmpty();
	}
}
