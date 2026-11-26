// Server-authoritative tornado population for one arena. The director owns how
// many TornadoAndEarthquake funnels exist and each one's variant, lifetime and
// speed; RV_TornadoContainment owns where they may go. The mod's own randomizer
// is unused because it roams the whole map or a circle around a controller,
// neither of which respects a veil. Funnels replicate, so this runs on the
// authority only, although its runtime host exists on every machine.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Spawns tornadoes outside the wall and controls whether they may roam into the play area")]
class RV_TornadoDirectorComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_TornadoDirectorComponent : RV_RuntimeRuleComponent
{
	protected static const int RV_TORNADO_TICK_MS = 1000;
	// Matches the stock component's own vertical offset, so the funnel is
	// already sitting where its first movement update would put it.
	protected static const float RV_TORNADO_GROUND_OFFSET = 0.25;
	protected static const int RV_TORNADO_PLACEMENT_RETRY_MS = 5000;

	protected ref RV_TornadoSettings m_Settings;
	protected float m_fInnerWallSignedDistance;
	// The per-match override host the settings were read under, or null.
	protected IEntity m_SettingsOverrideHost;
	protected string m_sActiveZoneId;

	protected ref RV_TornadoContainment m_Containment;
	protected int m_iContainmentSerial = -1;
	protected ref array<IEntity> m_aTornadoes = {};
	protected ref array<ref Resource> m_aVariantResources = {};
	protected int m_iAttempts;
	protected int m_iDeclinedAttempts;
	protected ref array<vector> m_aWitnesses = {};
	protected int m_iNextSpawnTick;
	protected int m_iSpawnedTotal;

	override protected bool ShouldRunOnThisMachine() { return Replication.IsServer(); }

	override protected string GetRuleLogTag() { return "RV_TORNADO"; }

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		m_sActiveZoneId = m_PlayZone.GetActiveZoneId();
		m_Settings = configuration.GetTornado();
		m_SettingsOverrideHost = configuration.GetSelectedOverrideHost();

		// The inner wall is the inner curtain reference path when one is built
		// and the authored boundary otherwise. Extra walls offset from that
		// same path, so a zone with extra walls pushed inward should carry the
		// difference in Wall Clearance.
		m_fInnerWallSignedDistance = 0;
		if (configuration.GetInnerCurtainEnabled())
			m_fInnerWallSignedDistance = configuration.GetInnerCurtainPositionOffset();

		return configuration.GetEnvironmentEnabled() && m_Settings != null && m_Settings.m_bTornadoesEnabled
			&& m_Settings.GetMaximumCount() > 0;
	}

	override protected bool StartRule(out string retryReason)
	{
		if (!LoadVariantResources())
		{
			Print("RV_TORNADO event=start_failed reason=no_valid_variant_prefab", LogLevel.ERROR);
			return false;
		}

		if (!m_PlayZone.IsReady())
		{
			retryReason = "play_zone_not_ready";
			return false;
		}

		if (!RefreshContainment())
		{
			retryReason = "containment_unavailable";
			return false;
		}

		ScheduleNextAttempt();
		GetGame().GetCallqueue().Remove(EvaluatePopulation);
		GetGame().GetCallqueue().CallLater(EvaluatePopulation, RV_TORNADO_TICK_MS, true);
		PrintFormat("RV_TORNADO event=ready variant=%1 allowIntoPlayArea=%2 spawnDistance=%3 chance=%4 maximum=%5 attemptSeconds=%6 playerRadius=%7",
			m_Settings.m_eTornadoVariant, m_Settings.m_bTornadoAllowWanderingIntoPlayArea,
			m_Containment.GetMinimumSignedDistance(), m_Settings.m_fTornadoSpawnChancePercent, m_Settings.GetMaximumCount(),
			m_Settings.m_fTornadoSpawnAttemptSeconds, m_Settings.GetPlayerProximityRadius(), level: LogLevel.DEBUG);
		return true;
	}

	// A different arena means different geometry, settings and variants, so the
	// population is retired rather than re-contained.
	override protected void StopRule(string reason)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(EvaluatePopulation);

		ClearTornadoes(reason);
		m_Containment = null;
		m_iContainmentSerial = -1;
	}

	// Geometry that merely moved keeps its population: a veil under scheduled
	// motion republishes every tick, so such a snapshot only rebuilds the band
	// for the funnels already flying. A different zone, a zone that stopped
	// being ready, or selecting or clearing a per-match override retires them.
	override protected bool ShouldRestartOnSnapshot(RV_PlayZoneComponent provider, RV_EPlayZoneStatus status)
	{
		if (status == RV_EPlayZoneStatus.READY && RV_VeilMotionComponent.IsMotionPublication(provider))
		{
			if (m_bRunning)
				RefreshContainment();
			return false;
		}

		string zoneId = provider.GetActiveZoneId();
		bool zoneChanged = zoneId != m_sActiveZoneId;
		m_sActiveZoneId = zoneId;
		if (zoneChanged || !m_bRunning || status != RV_EPlayZoneStatus.READY)
			return true;

		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZone);
		if (configuration && configuration.GetSelectedOverrideHost() != m_SettingsOverrideHost)
			return true;

		RefreshContainment();
		return false;
	}

	override void OnDelete(IEntity owner)
	{
		// The director reports its own deletion reason when it clears funnels.
		ClearTornadoes("director_deleted");
		super.OnDelete(owner);
	}

	// One attempt per interval, each an independent roll. Nothing is queued
	// when a roll fails and nothing is owed when a funnel expires, so the
	// arena goes genuinely quiet instead of converging on a headcount.
	protected void EvaluatePopulation()
	{
		if (!m_bRunning || !GetGame())
			return;

		PruneTornadoes();
		if (!RefreshContainment())
			return;

		int tick = System.GetTickCount();
		if (tick < m_iNextSpawnTick)
			return;

		// A match already at the cap skips this roll rather than deferring it.
		int active = m_aTornadoes.Count();
		if (active >= m_Settings.GetMaximumCount())
		{
			ScheduleNextAttempt();
			return;
		}

		// Ahead of the roll: an attempt that could not have spawned anything is
		// not an attempt the chance was spent on.
		if (!RefreshWitnesses())
		{
			ScheduleNextAttempt();
			return;
		}

		m_iAttempts++;
		if (!m_Settings.RollSpawnChance())
		{
			m_iDeclinedAttempts++;
			ScheduleNextAttempt();
			return;
		}

		if (!TrySpawnTornado())
		{
			// A full band, or every candidate too close to an existing funnel.
			// Retry sooner than a whole interval, but not every tick.
			m_iNextSpawnTick = tick + RV_TORNADO_PLACEMENT_RETRY_MS;
			return;
		}

		ScheduleNextAttempt();
	}

	protected void ScheduleNextAttempt()
	{
		if (!m_Settings)
			return;

		float intervalMs = Math.Max(1000, Math.Round(m_Settings.m_fTornadoSpawnAttemptSeconds * 1000));
		m_iNextSpawnTick = System.GetTickCount() + intervalMs;
	}

	protected void PruneTornadoes()
	{
		for (int index = m_aTornadoes.Count() - 1; index >= 0; index--)
		{
			IEntity tornado = m_aTornadoes[index];
			if (!tornado || tornado.IsDeleted())
				m_aTornadoes.Remove(index);
		}
	}

	// Live player positions for the proximity gate, refreshed per attempt.
	// Returns false only when the gate is on and nobody qualifies.
	protected bool RefreshWitnesses()
	{
		m_aWitnesses.Clear();
		if (!m_Settings.RequiresPlayerProximity())
			return true;

		RV_BoundaryRuntime.GetLivePlayerPositions(m_aWitnesses);
		return m_aWitnesses.Count() > 0;
	}

	protected bool TrySpawnTornado()
	{
		Resource resource = ResolveVariantResource();
		if (!resource || !resource.IsValid())
			return false;

		World world = GetGame().GetWorld();
		if (!world)
			return false;

		array<vector> occupied = {};
		foreach (IEntity existing : m_aTornadoes)
		{
			if (existing && !existing.IsDeleted())
				occupied.Insert(existing.GetOrigin());
		}

		vector spawnPosition;
		if (!m_Containment.TryFindPosition(world, RV_TORNADO_GROUND_OFFSET, m_Settings.m_fTornadoMinimumSeparation,
			occupied, m_aWitnesses, m_Settings.GetPlayerProximityRadius(), spawnPosition))
		{
			return false;
		}

		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(Vector(Math.RandomFloat(0, 360), 0, 0), spawnParams.Transform);
		spawnParams.Transform[3] = spawnPosition;

		IEntity tornado = GetGame().SpawnEntityPrefab(resource, world, spawnParams);
		if (!tornado)
		{
			Print("RV_TORNADO event=spawn_failed reason=spawn_entity_prefab_returned_null", LogLevel.ERROR);
			return false;
		}

		// Configured whether or not the stock EOnInit has run yet. The only value
		// both write is the home position, which a contained tornado never reads:
		// its destinations come from the band.
		C3Tornado_Component funnel = C3Tornado_Component.Cast(tornado.FindComponent(C3Tornado_Component));
		if (!funnel)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(tornado);
			Print("RV_TORNADO event=spawn_failed reason=prefab_has_no_tornado_component", LogLevel.ERROR);
			return false;
		}

		float lifetime = m_Settings.ResolveLifetimeSeconds();
		float speed = m_Settings.ResolveSpeed();
		funnel.RV_Configure(m_Containment, lifetime, speed);
		m_aTornadoes.Insert(tornado);
		m_iSpawnedTotal++;
		return true;
	}

	int GetActiveTornadoes(notnull array<IEntity> outTornadoes)
	{
		outTornadoes.Clear();
		foreach (IEntity tornado : m_aTornadoes)
		{
			if (tornado && !tornado.IsDeleted())
				outTornadoes.Insert(tornado);
		}

		return outTornadoes.Count();
	}

	bool IsRunning() { return m_bRunning; }
	int GetAttemptCount() { return m_iAttempts; }
	int GetDeclinedAttemptCount() { return m_iDeclinedAttempts; }
	int GetSpawnedTotal() { return m_iSpawnedTotal; }

	// Rebuilds the band whenever the provider publishes a new snapshot serial
	// and hands it to every live funnel. False when the zone cannot supply
	// usable geometry. Outer Bounds is read on each rebuild, so a per-match
	// override selected after startup applies.
	protected bool RefreshContainment()
	{
		if (!m_PlayZone || !m_Settings)
			return false;

		RV_ZoneQuery query;
		if (!m_PlayZone.AcquireQuery(query) || !query.IsValid())
			return false;

		int serial = query.GetSnapshotSerial();
		if (m_Containment && m_Containment.IsValid() && serial == m_iContainmentSerial)
			return true;

		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZone);
		if (!configuration)
			return false;

		RV_TornadoContainment containment = RV_TornadoContainment.Create(query.GetShape(),
			m_Settings.m_bTornadoAllowWanderingIntoPlayArea, m_fInnerWallSignedDistance, configuration.GetOuterBounds(),
			m_Settings.m_fTornadoWallClearance);
		if (!containment)
		{
			PrintFormat("RV_TORNADO event=containment_rejected reason=empty_band snapshot=%1 clearance=%2",
				serial, m_Settings.m_fTornadoWallClearance, level: LogLevel.WARNING);
			return false;
		}

		m_Containment = containment;
		m_iContainmentSerial = serial;
		PushContainment();
		return true;
	}

	protected void PushContainment()
	{
		foreach (IEntity tornado : m_aTornadoes)
		{
			if (!tornado || tornado.IsDeleted())
				continue;

			C3Tornado_Component funnel = C3Tornado_Component.Cast(tornado.FindComponent(C3Tornado_Component));
			if (funnel)
				funnel.RV_SetContainment(m_Containment);
		}
	}

	// Any value other than a fixed variant rolls among all three prefabs.
	protected bool IsRandomVariant()
	{
		RV_ETornadoVariant variant = m_Settings.m_eTornadoVariant;
		return variant != RV_ETornadoVariant.LIGHT && variant != RV_ETornadoVariant.MEDIUM
			&& variant != RV_ETornadoVariant.HEAVY;
	}

	protected bool LoadVariantResources()
	{
		m_aVariantResources.Clear();
		RV_ETornadoVariant variant = m_Settings.m_eTornadoVariant;
		bool anyVariant = IsRandomVariant();
		if (anyVariant || variant == RV_ETornadoVariant.LIGHT)
			LoadVariantResource(m_Settings.m_rTornadoLightPrefab, "light");
		if (anyVariant || variant == RV_ETornadoVariant.MEDIUM)
			LoadVariantResource(m_Settings.m_rTornadoMediumPrefab, "medium");
		if (anyVariant || variant == RV_ETornadoVariant.HEAVY)
			LoadVariantResource(m_Settings.m_rTornadoHeavyPrefab, "heavy");

		return !m_aVariantResources.IsEmpty();
	}

	protected void LoadVariantResource(ResourceName prefabName, string label)
	{
		if (prefabName.IsEmpty())
			return;

		Resource resource = Resource.Load(prefabName);
		if (!resource || !resource.IsValid())
		{
			PrintFormat("RV_TORNADO event=variant_unavailable variant=%1 prefab=%2",
				label, prefabName, level: LogLevel.ERROR);
			return;
		}

		m_aVariantResources.Insert(resource);
	}

	protected Resource ResolveVariantResource()
	{
		if (m_aVariantResources.IsEmpty())
			return null;
		if (!IsRandomVariant())
			return m_aVariantResources[0];

		return m_aVariantResources.GetRandomElement();
	}

	protected void ClearTornadoes(string reason)
	{
		int cleared;
		foreach (IEntity tornado : m_aTornadoes)
		{
			if (!tornado || tornado.IsDeleted())
				continue;

			SCR_EntityHelper.DeleteEntityAndChildren(tornado);
			cleared++;
		}

		m_aTornadoes.Clear();
		if (cleared > 0)
			PrintFormat("RV_TORNADO event=cleared count=%1 reason=%2", cleared, reason, level: LogLevel.DEBUG);
	}
}
