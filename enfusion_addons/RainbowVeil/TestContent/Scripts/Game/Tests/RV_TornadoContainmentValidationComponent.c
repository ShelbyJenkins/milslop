// Unattended containment check for the arena tornado director.
//
// The director supplies the roster of tornadoes it owns. This fixture builds
// its OWN band from the authored zone configuration and judges every sampled
// position against that, so the component under test never also reports the
// verdict. It runs on the authority and needs no players, no camera and no
// rendering, which makes it a dedicated-server check.

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Samples every live tornado against an independently built containment band and prints a verdict")]
class RV_TornadoContainmentValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class RV_TornadoContainmentValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int BEGIN_DELAY_MS = 1000;
	protected static const int START_RETRY_MS = 1000;
	protected static const int MAX_START_RETRIES = 90;
	protected static const int SAMPLE_INTERVAL_MS = 250;

	[Attribute("200", UIWidgets.EditBox, "Seconds to observe before printing the verdict. Must exceed the longest authored tornado lifetime so at least one expiry and replacement is covered.", "10 3600 1", category: "Validation")]
	protected float m_fObserveSeconds;

	[Attribute("1.0", UIWidgets.EditBox, "Metres a tornado centre may sit outside the band before the sample counts as a violation. Absorbs the sub-metre bulge between the eight samples taken along a curved roam leg.", "0 50 0.1", category: "Validation")]
	protected float m_fToleranceMetres;

	[Attribute("2", UIWidgets.EditBox, "Seconds between track records. Each emits one line per live tornado so a reviewer can plot the actual paths against the walls instead of trusting the pass alone. Zero disables it.", "0 60 0.5", category: "Validation")]
	protected float m_fTrackIntervalSeconds;

	protected IEntity m_Owner;
	protected RV_TornadoDirectorComponent m_Director;
	protected ref RV_TornadoContainment m_ExpectedBand;
	protected int m_iStartRetries;
	protected bool m_bRunning;
	protected bool m_bFinished;

	protected int m_iAuthoredMaximumCount;
	protected float m_fAuthoredMaximumLifetime;

	protected int m_iSamplePasses;
	protected int m_iPositionSamples;
	protected int m_iViolations;
	protected int m_iMaxActive;
	protected float m_fWorstExcess;
	protected float m_fMinObservedSignedDistance = float.MAX;
	protected float m_fMaxObservedSignedDistance = -float.MAX;
	protected int m_iRecoveries;
	protected ref array<IEntity> m_aScratch = {};
	// Stable per-funnel ids for the track log. The director's roster index
	// shifts as funnels expire, which would splice two paths into one.
	protected ref array<IEntity> m_aTrackedEntities = {};
	protected ref array<int> m_aTrackedIds = {};
	protected int m_iNextTrackId;
	protected float m_fElapsedSeconds;
	protected float m_fNextTrackSeconds;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		if (GetGame())
			GetGame().GetCallqueue().CallLater(TryBegin, BEGIN_DELAY_MS, false);
	}

	protected void TryBegin()
	{
		if (m_bRunning || m_bFinished || !m_Owner || !GetGame())
			return;

		if (!Replication.IsServer())
		{
			Print("RV_TORNADO_TEST event=skipped reason=not_authority", LogLevel.NORMAL);
			m_bFinished = true;
			return;
		}

		string waitReason;
		if (!Prepare(waitReason))
		{
			m_iStartRetries++;
			if (m_iStartRetries > MAX_START_RETRIES)
			{
				Finish("ERROR", "setup_timeout:" + waitReason);
				return;
			}

			GetGame().GetCallqueue().CallLater(TryBegin, START_RETRY_MS, false);
			return;
		}

		m_bRunning = true;
		GetGame().GetCallqueue().CallLater(Sample, SAMPLE_INTERVAL_MS, true);
		GetGame().GetCallqueue().CallLater(
			Complete,
			Math.Max(1, Math.Round(m_fObserveSeconds * 1000)),
			false
		);
		// The interior regions have no lower bound, so printing their stored
		// minimum as one would misreport what is being enforced.
		string lowerBound = "open";
		if (m_ExpectedBand.HasMinimum())
			lowerBound = string.Format("%1", m_ExpectedBand.GetMinimumSignedDistance());

		PrintFormat(
			"RV_TORNADO_TEST event=started observeSeconds=%1 band=[%2, %3] tolerance=%4",
			m_fObserveSeconds,
			lowerBound,
			m_ExpectedBand.GetMaximumSignedDistance(),
			m_fToleranceMetres
		);
		LogBoundary();
	}

	// The authored boundary at signed distance zero, dumped once so a plotted
	// path can be drawn against the real outline rather than a circle guessed
	// from the arena radius.
	protected void LogBoundary()
	{
		if (m_fTrackIntervalSeconds <= 0)
			return;

		RV_ZoneShape shape = m_ExpectedBand.GetShape();
		if (!shape)
			return;

		array<vector> boundary = {};
		shape.GetBoundarySamples(64, boundary);
		for (int index = 0; index < boundary.Count(); index++)
		{
			PrintFormat(
				"RV_TORNADO_TEST event=boundary i=%1 x=%2 z=%3",
				index,
				boundary[index][0],
				boundary[index][2]
			);
		}
	}

	// Resolves the director and rebuilds the band from the authored settings
	// rather than borrowing the director's own instance.
	protected bool Prepare(out string waitReason)
	{
		waitReason = "";
		RV_PlayZoneComponent playZone = RV_BoundaryRuntime.ResolvePlayZone(m_Owner);
		if (!playZone)
		{
			waitReason = "missing_play_zone";
			return false;
		}

		if (!playZone.IsReady())
		{
			waitReason = "play_zone_not_ready";
			return false;
		}

		RV_ZoneConfigurationComponent configuration =
			RV_BoundaryRuntime.ResolveConfiguration(m_Owner, playZone);
		if (!configuration)
		{
			waitReason = "missing_configuration";
			return false;
		}

		RV_TornadoSettings settings = configuration.GetTornado();
		if (!settings || !settings.m_bTornadoesEnabled)
		{
			waitReason = "tornadoes_disabled";
			return false;
		}

		m_Director = ResolveDirector();
		if (!m_Director)
		{
			waitReason = "missing_director";
			return false;
		}

		if (!m_Director.IsRunning())
		{
			waitReason = "director_not_running";
			return false;
		}

		RV_ZoneQuery query;
		if (!playZone.AcquireQuery(query) || !query.IsValid())
		{
			waitReason = "no_zone_query";
			return false;
		}

		float innerWall;
		if (configuration.GetInnerCurtainEnabled())
			innerWall = configuration.GetInnerCurtainPositionOffset();

		m_ExpectedBand = RV_TornadoContainment.Create(
			query.GetShape(),
			settings.m_bTornadoAllowWanderingIntoPlayArea,
			innerWall,
			configuration.GetOuterBounds(),
			settings.m_fTornadoWallClearance
		);
		if (!m_ExpectedBand)
		{
			waitReason = "empty_band";
			return false;
		}

		m_iAuthoredMaximumCount = settings.GetMaximumCount();
		m_fAuthoredMaximumLifetime = Math.Max(
			settings.m_fTornadoMinimumLifetimeSeconds,
			settings.m_fTornadoMaximumLifetimeSeconds
		);
		return true;
	}

	protected RV_TornadoDirectorComponent ResolveDirector()
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return null;

		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(
			GetGame().GetGameMode().FindComponent(RV_RuntimeComponent)
		);
		if (!runtime)
			return null;

		IEntity runtimeEntity = runtime.GetRuntimeEntity();
		if (!runtimeEntity)
			return null;

		return RV_TornadoDirectorComponent.Cast(
			runtimeEntity.FindComponent(RV_TornadoDirectorComponent)
		);
	}

	protected void Sample()
	{
		if (!m_bRunning || m_bFinished || !m_Director || !m_ExpectedBand)
			return;

		m_iSamplePasses++;
		m_fElapsedSeconds += SAMPLE_INTERVAL_MS / 1000.0;
		bool trackThisPass = m_fTrackIntervalSeconds > 0
			&& m_fElapsedSeconds >= m_fNextTrackSeconds;
		if (trackThisPass)
			m_fNextTrackSeconds = m_fElapsedSeconds + m_fTrackIntervalSeconds;

		int active = m_Director.GetActiveTornadoes(m_aScratch);
		m_iMaxActive = Math.Max(m_iMaxActive, active);

		foreach (IEntity tornado : m_aScratch)
		{
			vector position = tornado.GetOrigin();
			float signedDistance;
			if (!m_ExpectedBand.TrySignedDistance(position, signedDistance))
				continue;

			m_iPositionSamples++;
			m_fMinObservedSignedDistance = Math.Min(m_fMinObservedSignedDistance, signedDistance);
			m_fMaxObservedSignedDistance = Math.Max(m_fMaxObservedSignedDistance, signedDistance);
			if (trackThisPass)
			{
				PrintFormat(
					"RV_TORNADO_TEST event=track t=%1 id=%2 x=%3 z=%4 signed=%5",
					m_fElapsedSeconds,
					ResolveTrackId(tornado),
					position[0],
					position[2],
					signedDistance
				);
			}

			// Ask the band how far outside this is rather than recomputing it
			// here. An earlier copy of the arithmetic applied the stored
			// minimum unconditionally and scored every legal play-area
			// position in an interior region as an escape.
			float excess = m_ExpectedBand.MeasureExcess(position);
			if (excess <= m_fToleranceMetres)
				continue;

			m_iViolations++;
			if (excess > m_fWorstExcess)
			{
				m_fWorstExcess = excess;
				PrintFormat(
					"RV_TORNADO_TEST event=violation signed=%1 excess=%2 position=%3 pass=%4",
					signedDistance,
					excess,
					position,
					m_iSamplePasses,
					level: LogLevel.ERROR
				);
			}

			C3Tornado_Component funnel = C3Tornado_Component.Cast(
				tornado.FindComponent(C3Tornado_Component)
			);
			if (funnel && !funnel.RV_IsContained())
			{
				Print(
					"RV_TORNADO_TEST event=uncontained_funnel reason=director_spawned_tornado_has_no_band",
					LogLevel.ERROR
				);
			}
		}

		CollectRecoveries();
	}

	// One id per funnel for the whole of its life, so a plotted path belongs to
	// exactly one tornado. Dead entries are dropped so the arrays stay short.
	protected int ResolveTrackId(IEntity tornado)
	{
		for (int index = m_aTrackedEntities.Count() - 1; index >= 0; index--)
		{
			IEntity tracked = m_aTrackedEntities[index];
			if (!tracked || tracked.IsDeleted())
			{
				m_aTrackedEntities.Remove(index);
				m_aTrackedIds.Remove(index);
				continue;
			}

			if (tracked == tornado)
				return m_aTrackedIds[index];
		}

		m_iNextTrackId++;
		m_aTrackedEntities.Insert(tornado);
		m_aTrackedIds.Insert(m_iNextTrackId);
		return m_iNextTrackId;
	}

	// A static test world never moves its geometry, so any push-back recovery
	// means a destination or a leg was accepted that should not have been.
	protected void CollectRecoveries()
	{
		int recoveries;
		foreach (IEntity tornado : m_aScratch)
		{
			C3Tornado_Component funnel = C3Tornado_Component.Cast(
				tornado.FindComponent(C3Tornado_Component)
			);
			if (funnel)
				recoveries += funnel.RV_GetRecoveryCount();
		}

		m_iRecoveries = Math.Max(m_iRecoveries, recoveries);
	}

	protected void Complete()
	{
		if (m_bFinished)
			return;

		int spawned;
		int active;
		if (m_Director)
		{
			spawned = m_Director.GetSpawnedTotal();
			active = m_Director.GetActiveTornadoes(m_aScratch);
		}

		int expired = Math.Max(spawned - active, 0);
		bool expiryExpected = spawned > 0
			&& m_fObserveSeconds >= m_fAuthoredMaximumLifetime + 30;

		PrintFormat(
			"RV_TORNADO_TEST event=summary passes=%1 samples=%2 spawned=%3 expired=%4 maxActive=%5 declined=%6",
			m_iSamplePasses,
			m_iPositionSamples,
			spawned,
			expired,
			m_iMaxActive,
			m_Director.GetDeclinedAttemptCount()
		);
		string bandMinimum = "open";
		if (m_ExpectedBand.HasMinimum())
			bandMinimum = string.Format("%1", m_ExpectedBand.GetMinimumSignedDistance());

		PrintFormat(
			"RV_TORNADO_TEST event=range signedMin=%1 signedMax=%2 bandMin=%3 bandMax=%4 worstExcess=%5 recoveries=%6",
			m_fMinObservedSignedDistance,
			m_fMaxObservedSignedDistance,
			bandMinimum,
			m_ExpectedBand.GetMaximumSignedDistance(),
			m_fWorstExcess,
			m_iRecoveries
		);

		// Spawning is a per-attempt roll now, so a window with no tornado in
		// it is a legitimate outcome and not a failure. What must always hold
		// is that attempts happened, the cap was respected, and whatever did
		// spawn stayed in the band.
		string failure = "";
		if (m_Director && m_Director.GetAttemptCount() <= 0)
			failure = "no_spawn_attempt_made";
		else if (m_iViolations > 0)
			failure = "band_violations";
		else if (m_iRecoveries > 0)
			failure = "unexpected_recovery_in_static_world";
		else if (spawned > 0 && m_iPositionSamples <= 0)
			failure = "spawned_but_no_positions_sampled";
		else if (m_iMaxActive > m_iAuthoredMaximumCount)
			failure = "exceeded_authored_maximum";
		else if (expiryExpected && expired <= 0)
			failure = "no_lifetime_expiry_observed";

		if (failure.IsEmpty())
			Finish("PASS", "");
		else
			Finish("FAIL", failure);
	}

	protected void Finish(string status, string reason)
	{
		m_bRunning = false;
		m_bFinished = true;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Sample);
			GetGame().GetCallqueue().Remove(Complete);
			GetGame().GetCallqueue().Remove(TryBegin);
		}

		PrintFormat(
			"RV_TORNADO_TEST event=complete status=%1 violations=%2 reason=%3",
			status,
			m_iViolations,
			reason
		);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryBegin);
			GetGame().GetCallqueue().Remove(Sample);
			GetGame().GetCallqueue().Remove(Complete);
		}

		m_Director = null;
		m_ExpectedBand = null;
		m_Owner = null;
		super.OnDelete(owner);
	}
}
