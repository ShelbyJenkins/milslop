// Client-local curtain smoke. No smoke entity is replicated.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Builds regular smoke, RGB plasma and stationary spatial RGB smoke")]
class RV_CurtainSmokeComponentClass : RV_WallParticlePresentationComponentClass
{
}

class RV_RegularSmokeChild
{
	ParticleEffectEntity Entity;
	RV_CurtainSmokeRuntimeGroup Group;
	vector Position;
}

class RV_RegularSmokeOccurrence
{
	IEntity Root;
	ref RV_BoundarySmokeAnchor Anchor;
	ref array<ref RV_RegularSmokeChild> Children = {};
}

class RV_CurtainSmokeRuntimeGroup
{
	string Key;
	ref RV_CurtainSmokeGroupConfiguration Configuration;
	ResourceName ParticleEffect;
	ref Resource EffectResource;
	bool Valid;
	int SpawnedChildren;
	int Failures;
	string FailureReason;
}

class RV_CurtainSmokeLayoutBatch
{
	RV_ECurtainSmokeWallReference WallReference;
	float OccurrenceDistance;
	ref array<ref RV_CurtainSmokeRuntimeGroup> Groups = {};
	int Quota;
	ref array<ref RV_BoundarySmokeAnchor> Anchors = {};
}

class RV_CurtainRainbowOccurrence
{
	IEntity Entity;
	TW_ChromaticSmokeEmitterComponent Emitter;
	ref RV_BoundarySmokeAnchor Anchor;
	int Red;
	int Green;
	int Blue;
}

// One RGB effect's occurrences and build state. The plasma and the stationary
// RGB smoke each own one; m_bPlasma selects the plasma-only behaviour.
class RV_CurtainRGBChannel
{
	string m_sLogName;
	bool m_bPlasma;
	ref array<ref RV_CurtainRainbowOccurrence> m_aOccurrences = {};
	int m_iPendingSnapshotSerial = -1;
	bool m_bGeometryCheckScheduled;
	ResourceName m_rAppliedMaster;
	ResourceName m_rAppliedPalette;
	bool m_bMasterFailureLogged;
	ref TW_StaticSmokeHueRing m_Ring;
	int m_iRingPointCount = -1;
	float m_fRingSaturation = -1;
	float m_fRingValue = -1;

	void RV_CurtainRGBChannel(string logName, bool plasma)
	{
		m_sLogName = logName;
		m_bPlasma = plasma;
	}

	void AddAnchor(RV_BoundarySmokeAnchor anchor)
	{
		RV_CurtainRainbowOccurrence occurrence = new RV_CurtainRainbowOccurrence();
		occurrence.Anchor = anchor;
		m_aOccurrences.Insert(occurrence);
	}

	int CountActive()
	{
		int count;
		foreach (RV_CurtainRainbowOccurrence occurrence : m_aOccurrences)
		{
			if (occurrence.Entity)
				count++;
		}
		return count;
	}
}

class RV_CurtainRainbowOccurrenceDiagnostics
{
	protected IEntity m_Entity;
	protected TW_ChromaticSmokeEmitterComponent m_Emitter;
	protected vector m_vAnchorPosition;
	protected vector m_vPresentationPosition;
	protected bool m_bHasPresentationPosition;
	protected int m_iSequenceIndex;
	protected int m_iSnapshotSerial;
	protected float m_fDistance;
	protected float m_fCycleDistance;
	protected int m_iRed;
	protected int m_iGreen;
	protected int m_iBlue;

	void Configure(notnull RV_CurtainRainbowOccurrence occurrence)
	{
		m_Entity = occurrence.Entity;
		m_Emitter = occurrence.Emitter;
		m_iRed = occurrence.Red;
		m_iGreen = occurrence.Green;
		m_iBlue = occurrence.Blue;
		if (!occurrence.Anchor)
			return;

		m_vAnchorPosition = occurrence.Anchor.Position;
		m_vPresentationPosition = occurrence.Anchor.PresentationPosition;
		m_bHasPresentationPosition = occurrence.Anchor.HasPresentationPosition;
		m_iSequenceIndex = occurrence.Anchor.RainbowSequenceIndex;
		m_iSnapshotSerial = occurrence.Anchor.SnapshotSerial;
		m_fDistance = occurrence.Anchor.RainbowDistance;
		m_fCycleDistance = occurrence.Anchor.RainbowCycleDistance;
	}

	IEntity GetEntity() { return m_Entity; }
	TW_ChromaticSmokeEmitterComponent GetEmitter() { return m_Emitter; }
	vector GetAnchorPosition() { return m_vAnchorPosition; }
	vector GetPresentationPosition() { return m_vPresentationPosition; }
	bool HasPresentationPosition() { return m_bHasPresentationPosition; }
	int GetSequenceIndex() { return m_iSequenceIndex; }
	int GetSnapshotSerial() { return m_iSnapshotSerial; }
	float GetDistance() { return m_fDistance; }
	float GetCycleDistance() { return m_fCycleDistance; }
	int GetRed() { return m_iRed; }
	int GetGreen() { return m_iGreen; }
	int GetBlue() { return m_iBlue; }
}

class RV_CurtainSmokeRuntimeGroupDiagnostics
{
	protected string m_sKey;
	protected ResourceName m_rParticleEffect;
	protected bool m_bValid;
	protected int m_iSpawnedChildren;
	protected int m_iFailures;
	protected string m_sFailureReason;

	void Configure(notnull RV_CurtainSmokeRuntimeGroup group)
	{
		m_sKey = group.Key;
		m_rParticleEffect = group.ParticleEffect;
		m_bValid = group.Valid;
		m_iSpawnedChildren = group.SpawnedChildren;
		m_iFailures = group.Failures;
		m_sFailureReason = group.FailureReason;
	}

	string GetKey() { return m_sKey; }
	ResourceName GetParticleEffect() { return m_rParticleEffect; }
	bool IsValid() { return m_bValid; }
	int GetSpawnedChildren() { return m_iSpawnedChildren; }
	int GetFailures() { return m_iFailures; }
	string GetFailureReason() { return m_sFailureReason; }
}

class RV_CurtainSmokeComponent : RV_WallParticlePresentationComponent
{
	protected static const float RV_SMOKE_TILE_LENGTH = 3;
	protected static const float RV_MINIMUM_SMOKE_CIRCLE_RADIUS = 3;
	protected static const ResourceName RV_RUNTIME_EMITTER_PREFAB = "{C643000000000000}Prefabs/TW_ChromaticSmokeEmitter.et";

	protected RV_ZoneConfigurationComponent m_ZoneConfiguration;
	protected ref Resource m_RainbowEmitterResource;
	protected ref RV_CurtainSmokeConfiguration m_SmokeConfiguration;
	protected ref RV_ZoneShape m_InnerSmokeWallShape;
	protected ref RV_ZoneShape m_OuterSmokeWallShape;
	protected ref RV_ZoneStraightWall m_MovingSmokeWallShape;
	protected vector m_vMovingSmokeWallCentre;
	protected ref RV_CurtainRGBChannel m_Plasma = new RV_CurtainRGBChannel("rainbow", true);
	protected ref RV_CurtainRGBChannel m_RgbSmoke = new RV_CurtainRGBChannel("static_rgb", false);
	protected ref array<ref RV_RegularSmokeOccurrence> m_aRegularOccurrences = {};
	protected ref array<ref RV_CurtainSmokeRuntimeGroup> m_aRuntimeGroups = {};
	protected int m_iBuilds;
	protected int m_iRootSpawnFailures;
	protected bool m_bEnvironmentEnabled = true;
	protected string m_sLastProviderZoneId;
	protected int m_iPreparedWallLayoutSnapshotSerial = -1;
	protected int m_iRainbowGeometryChecks;
	protected int m_iRainbowReconciliations;
	protected int m_iLastReconciliationMoved;
	protected int m_iLastReconciliationRecolored;
	protected int m_iLastReconciliationAdded;
	protected int m_iLastReconciliationRemoved;
	protected bool m_bHasWallTop;
	protected float m_fWallTopY;

	override protected string GetPresentationLogTag() { return "RV_CURTAIN_SMOKE"; }
	override protected bool StartsOnReadyPublication() { return true; }
	override protected bool ShouldDeferMotionPresentation(RV_PlayZoneComponent provider)
	{
		return !RV_VeilMotionComponent.ShouldUpdateStraightWallEffects(provider);
	}

	override void RequestRebuild()
	{
		if (!m_bPresentationInitialized || !m_Owner || !GetGame())
			return;

		GetGame().GetCallqueue().Remove(RebuildSmoke);
		GetGame().GetCallqueue().CallLater(RebuildSmoke, 1, false);
	}

	int GetActiveOccurrenceCount()
	{
		return GetRegularOccurrenceRootCount() + GetRainbowOccurrenceCount() + GetStaticRainbowOccurrenceCount();
	}

	int GetActiveParticleChildCount()
	{
		return CountRegularChildren() + GetRainbowOccurrenceCount() + GetStaticRainbowOccurrenceCount();
	}

	protected int CountRegularChildren()
	{
		int count;
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
			count += group.SpawnedChildren;
		return count;
	}

	bool IsSmokeInitialized() { return m_bPresentationInitialized; }
	bool IsEnvironmentEnabled() { return m_bEnvironmentEnabled; }
	bool IsSmokeEnabled() { return m_SmokeConfiguration && m_SmokeConfiguration.GetEnabled(); }

	bool IsRainbowEnabled()
	{
		RV_CurtainRGBConfiguration plasma = GetChannelConfiguration(m_Plasma);
		return plasma && plasma.GetEnabled();
	}

	bool IsStaticRainbowEnabled()
	{
		RV_CurtainRGBConfiguration rgbSmoke = GetChannelConfiguration(m_RgbSmoke);
		return rgbSmoke && rgbSmoke.GetEnabled();
	}

	bool IsRainbowGeometryCheckScheduled() { return m_Plasma.m_bGeometryCheckScheduled; }
	int GetBuildCount() { return m_iBuilds; }
	int GetRegularOccurrenceRootCount()
	{
		int count;
		foreach (RV_RegularSmokeOccurrence occurrence : m_aRegularOccurrences)
		{
			if (occurrence.Root)
				count++;
		}
		return count;
	}
	int GetRainbowOccurrenceCount() { return m_Plasma.CountActive(); }
	int GetStaticRainbowOccurrenceCount() { return m_RgbSmoke.CountActive(); }
	int GetRootSpawnFailureCount() { return m_iRootSpawnFailures; }
	int GetConfiguredSpawnBatchSize() { return m_iSpawnBatchSize; }
	int GetCompletedSpawnBatchCount() { return m_iCompletedSpawnBatches; }
	int GetLargestSpawnBatchCount() { return m_iLargestSpawnBatch; }
	int GetLastProviderSnapshotSerial() { return m_iLastProviderSnapshotSerial; }
	string GetLastProviderZoneId() { return m_sLastProviderZoneId; }
	int GetRainbowGeometryCheckCount() { return m_iRainbowGeometryChecks; }
	int GetRainbowReconciliationCount() { return m_iRainbowReconciliations; }
	int GetLastReconciliationMovedCount() { return m_iLastReconciliationMoved; }
	int GetLastReconciliationRecoloredCount() { return m_iLastReconciliationRecolored; }
	int GetLastReconciliationAddedCount() { return m_iLastReconciliationAdded; }
	int GetLastReconciliationRemovedCount() { return m_iLastReconciliationRemoved; }
	RV_CurtainSmokeConfiguration GetResolvedSmokeConfiguration() { return m_SmokeConfiguration; }
	bool EnsureRainbowMasterReady() { return EnsureMasterReady(m_Plasma); }
	TW_SmokeProfileSnapshot GetRainbowMasterProfile() { return GetMasterProfile(m_Plasma); }

	int GetRegularOccurrenceRoots(notnull array<IEntity> roots)
	{
		int initialCount = roots.Count();
		foreach (RV_RegularSmokeOccurrence occurrence : m_aRegularOccurrences)
		{
			if (occurrence.Root)
				roots.Insert(occurrence.Root);
		}
		return roots.Count() - initialCount;
	}

	int GetRainbowOccurrenceDiagnostics(notnull array<ref RV_CurtainRainbowOccurrenceDiagnostics> diagnostics)
	{
		return CollectOccurrenceDiagnostics(m_Plasma, diagnostics);
	}

	int GetStaticRainbowOccurrenceDiagnostics(notnull array<ref RV_CurtainRainbowOccurrenceDiagnostics> diagnostics)
	{
		return CollectOccurrenceDiagnostics(m_RgbSmoke, diagnostics);
	}

	protected int CollectOccurrenceDiagnostics(RV_CurtainRGBChannel channel,
		notnull array<ref RV_CurtainRainbowOccurrenceDiagnostics> diagnostics)
	{
		int initialCount = diagnostics.Count();
		foreach (RV_CurtainRainbowOccurrence occurrence : channel.m_aOccurrences)
		{
			if (!occurrence.Entity)
				continue;
			RV_CurtainRainbowOccurrenceDiagnostics view = new RV_CurtainRainbowOccurrenceDiagnostics();
			view.Configure(occurrence);
			diagnostics.Insert(view);
		}
		return diagnostics.Count() - initialCount;
	}

	int GetRuntimeGroupDiagnostics(notnull array<ref RV_CurtainSmokeRuntimeGroupDiagnostics> diagnostics)
	{
		int initialCount = diagnostics.Count();
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
		{
			if (!group)
				continue;
			RV_CurtainSmokeRuntimeGroupDiagnostics view = new RV_CurtainSmokeRuntimeGroupDiagnostics();
			view.Configure(group);
			diagnostics.Insert(view);
		}
		return diagnostics.Count() - initialCount;
	}

	void RebuildSmoke()
	{
		if (!m_bPresentationInitialized)
			return;
		if (!GetGame() || !GetGame().GetPlayerController())
		{
			PausePresentationForMissingController();
			return;
		}

		m_iBuilds++;
		bool smokeEnabled = IsSmokeEnabled();
		bool plasmaEnabled = IsRainbowEnabled();
		if (!m_Owner || !m_bEnvironmentEnabled || (!smokeEnabled && !plasmaEnabled))
		{
			ClearPresentation();
			return;
		}

		RV_ZoneShape shape = AcquirePresentationShape();
		if (!shape || !shape.IsValid())
		{
			ClearPresentation();
			Print("RV_CURTAIN_SMOKE event=build_skipped reason=missing_or_invalid_shape", LogLevel.WARNING);
			return;
		}

		BaseWorld world = m_Owner.GetWorld();
		if (!world)
		{
			ClearPresentation();
			Print("RV_CURTAIN_SMOKE event=build_skipped reason=missing_world", LogLevel.ERROR);
			return;
		}

		int snapshotSerial = m_iLastProviderSnapshotSerial;
		ClearRegularSmoke();
		PrepareRegularGroups(shape, world, snapshotSerial);
		int validRegularGroupCount = CountValidRuntimeGroups();
		bool plasmaReady = PrepareRGB(m_Plasma, plasmaEnabled);
		bool rgbSmokeEnabled = smokeEnabled && IsStaticRainbowEnabled();
		bool rgbSmokeReady = PrepareRGB(m_RgbSmoke, rgbSmokeEnabled);
		if (plasmaReady && shape.HasOpenBoundary())
			ClearRGBIfCycleChanged(m_Plasma);
		if (rgbSmokeReady && shape.HasOpenBoundary())
			ClearRGBIfCycleChanged(m_RgbSmoke);

		if (validRegularGroupCount < 1 && !plasmaReady && !rgbSmokeReady)
		{
			CancelParticleBatches();
			// Everything switched off in authoring is a deliberate bare curtain, not an error.
			if (m_aRuntimeGroups.IsEmpty() && !plasmaEnabled && !rgbSmokeEnabled)
				return;
			PrintFormat("RV_CURTAIN_SMOKE event=build_complete occurrenceRoots=0 enabledRegularGroups=%1 validRegularGroups=0 rainbowEnabled=%2 rainbowReady=%3 staticRGBEnabled=%4 staticRGBReady=%5 particleChildren=0 nothingEnabled=%6 snapshot=%7",
				m_aRuntimeGroups.Count(), plasmaEnabled, plasmaReady, rgbSmokeEnabled, rgbSmokeReady, false, snapshotSerial,
				level: LogLevel.ERROR);
			PrintGroupDiagnostics();
			return;
		}

		int occurrenceLimit = Math.Max(m_SmokeConfiguration.GetMaximumOccurrences(), 1);
		if (plasmaReady)
			PrepareRGBLayout(m_Plasma, world, occurrenceLimit, snapshotSerial);

		int plasmaPoints = m_Plasma.m_aOccurrences.Count();
		int rgbSmokeLimit = GetStaticRGBLimit(occurrenceLimit);
		if (plasmaPoints > 0 && m_RgbSmoke.m_aOccurrences.Count() > rgbSmokeLimit)
			ClearRGB(m_RgbSmoke);
		if (rgbSmokeReady && rgbSmokeLimit > 0)
			PrepareRGBLayout(m_RgbSmoke, world, rgbSmokeLimit, snapshotSerial);

		int rgbSmokePoints = m_RgbSmoke.m_aOccurrences.Count();
		int regularLimit = occurrenceLimit - plasmaPoints - rgbSmokePoints;
		if (validRegularGroupCount > 0 && regularLimit > 0)
			BuildRegularOccurrences(world, regularLimit, snapshotSerial);
		else if (validRegularGroupCount > 0)
			PrintFormat("RV_CURTAIN_SMOKE event=regular_occurrences_skipped reason=rgb_reserved_root_limit limit=%1 plasmaRoots=%2 staticRGBRoots=%3 snapshot=%4",
				occurrenceLimit, plasmaPoints, rgbSmokePoints, snapshotSerial, level: LogLevel.WARNING);

		StartParticleLayout(m_SmokeConfiguration.GetOccurrenceSpawnBatchSize());
	}

	protected void PrepareRGBLayout(RV_CurtainRGBChannel channel, BaseWorld world, int limit, int snapshotSerial)
	{
		if (!channel.m_aOccurrences.IsEmpty())
			return;
		array<ref RV_BoundarySmokeAnchor> anchors = {};
		BuildRGBAnchors(channel, world, limit, snapshotSerial, anchors);
		foreach (RV_BoundarySmokeAnchor anchor : anchors)
			channel.AddAnchor(anchor);
	}

	protected int GetStaticRGBLimit(int maximum)
	{
		int remaining = maximum - m_Plasma.m_aOccurrences.Count();
		if (remaining == maximum || remaining >= 3)
			return remaining;
		if (remaining == 2 && m_InnerSmokeWallShape && m_InnerSmokeWallShape.HasOpenBoundary())
			return 2;
		return 0;
	}

	protected bool PrepareRGB(RV_CurtainRGBChannel channel, bool enabled)
	{
		ResourceName master = GetChannelMaster(channel);
		ResourceName palette = GetChannelPalette(channel);
		if (master != channel.m_rAppliedMaster || palette != channel.m_rAppliedPalette)
		{
			ClearRGB(channel);
			channel.m_rAppliedMaster = master;
			channel.m_rAppliedPalette = palette;
			channel.m_bMasterFailureLogged = false;
		}

		bool ready = enabled && EnsureMasterReady(channel);
		if (!ready)
			ClearRGB(channel);
		return ready;
	}

	protected void ClearRGBIfCycleChanged(RV_CurtainRGBChannel channel)
	{
		if (channel.m_aOccurrences.IsEmpty())
			return;

		bool reverseRGBDirection;
		if (channel.m_aOccurrences[0].Anchor.RainbowCycleDistance
			!= RV_CurtainSmokeAnchorLayout.GetStraightWallRGBCycleDistance(m_PlayZoneProvider, reverseRGBDirection))
			ClearRGB(channel);
	}

	protected void PrepareRegularGroups(RV_ZoneShape shape, BaseWorld world, int snapshotSerial)
	{
		array<ref RV_CurtainSmokeGroupConfiguration> regularSmokes = m_SmokeConfiguration.GetRegularSmokes();
		if (m_SmokeConfiguration.GetEnabled() && regularSmokes)
		{
			foreach (int index, RV_CurtainSmokeGroupConfiguration regularSmoke : regularSmokes)
				PrepareRuntimeGroup(string.Format("smoke_%1", index), regularSmoke);
		}
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
			LoadRuntimeGroupResource(group);

		string layoutFailureReason = ResolveSmokeWallLayout(shape, world, snapshotSerial);
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
		{
			if (!group.Valid)
				continue;

			RV_ECurtainSmokeWallReference wallReference = group.Configuration.GetWallReference();
			if (wallReference == RV_ECurtainSmokeWallReference.MOVING_WALL && !m_MovingSmokeWallShape)
				PrepareMovingSmokeWall();
			if (!GetSmokeWallShape(wallReference))
			{
				group.Valid = false;
				group.Failures++;
				string reason = layoutFailureReason;
				if (wallReference == RV_ECurtainSmokeWallReference.MOVING_WALL || reason.IsEmpty())
					reason = "unavailable";
				group.FailureReason = string.Format("%1_%2", GetWallReferenceKey(wallReference), reason);
				continue;
			}

			float wallTopY;
			if (group.Configuration.GetPlaceAtCurtainTop() && !TryGetSmokeWallTop(wallReference, wallTopY))
			{
				group.Valid = false;
				group.Failures++;
				group.FailureReason = string.Format("%1_top_unavailable", GetWallReferenceKey(wallReference));
			}
		}
	}

	protected void PrepareMovingSmokeWall()
	{
		if (!m_PlayZoneProvider || !m_PlayZoneProvider.GetOwner())
			return;
		RV_VeilMotionComponent motion = RV_VeilMotionComponent.Cast(
			m_PlayZoneProvider.GetOwner().FindComponent(RV_VeilMotionComponent));
		if (!motion)
			return;
		RV_ZoneStraightWall wall = motion.GetZoneMovingWall();
		if (!wall)
			return;
		m_MovingSmokeWallShape = RV_ZoneStraightWall.Cast(wall.CreateSnapshot());
		m_vMovingSmokeWallCentre = wall.GetCentre();
	}

	// RGB geometry checks resolve the layout alone: rebuilding the regular groups
	// would release the groups that live regular children still point at.
	protected string ResolveSmokeWallLayout(RV_ZoneShape shape, BaseWorld world, int snapshotSerial)
	{
		m_iPreparedWallLayoutSnapshotSerial = -1;
		m_InnerSmokeWallShape = null;
		m_OuterSmokeWallShape = null;
		m_bHasWallTop = false;
		m_fWallTopY = 0;
		string layoutFailureReason;
		if (m_ZoneConfiguration)
		{
			RV_CurtainLayoutResult curtainLayout;
			int layoutStartedAt = System.GetTickCount();
			if (RV_CurtainLayoutResolver.ResolveRevision(m_PlayZoneProvider, snapshotSerial, shape, world, m_ZoneConfiguration,
				curtainLayout, layoutFailureReason))
			{
				m_InnerSmokeWallShape = RV_CurtainSmokeAnchorLayout.CreateWallShape(curtainLayout.InnerLoop);
				m_OuterSmokeWallShape = RV_CurtainSmokeAnchorLayout.CreateWallShape(curtainLayout.OuterLoop);
				if (!m_InnerSmokeWallShape || !m_OuterSmokeWallShape)
					layoutFailureReason = "resolved_wall_path_invalid";
				m_bHasWallTop = true;
				m_fWallTopY = curtainLayout.WallTopY;
				PrintFormat("RV_CURTAIN_SMOKE event=wall_layout_resolved innerPoints=%1 outerPoints=%2 innerTop=%3 outerTop=%4 snapshot=%5 resolveMs=%6",
					curtainLayout.InnerLoop.Count(), curtainLayout.OuterLoop.Count(), m_fWallTopY, m_fWallTopY, snapshotSerial,
					System.GetTickCount() - layoutStartedAt, level: LogLevel.DEBUG);
			}
			else if (layoutFailureReason == "requires_closed_polygon_segments" && TryCreateCircularSmokeWallShapes(shape))
			{
				layoutFailureReason = "circular_wall_top_unavailable";
				PrintFormat("RV_CURTAIN_SMOKE event=circular_wall_layout_resolved innerRadius=%1 outerRadius=%2 snapshot=%3 action=bottom_references_available",
					m_InnerSmokeWallShape.GetConstantBoundaryRadius(), m_OuterSmokeWallShape.GetConstantBoundaryRadius(),
					snapshotSerial, level: LogLevel.WARNING);
			}
			else
			{
				if (layoutFailureReason == "")
					layoutFailureReason = "wall_layout_unavailable";
				PrintFormat("RV_CURTAIN_SMOKE event=wall_layout_unavailable reason=%1 snapshot=%2 action=wall_groups_skipped",
					layoutFailureReason, snapshotSerial, level: LogLevel.ERROR);
			}
		}
		else
		{
			layoutFailureReason = "missing_zone_configuration";
		}

		CheckRGBLayout(m_Plasma, layoutFailureReason, snapshotSerial);
		CheckRGBLayout(m_RgbSmoke, layoutFailureReason, snapshotSerial);
		m_iPreparedWallLayoutSnapshotSerial = snapshotSerial;
		return layoutFailureReason;
	}

	protected void CheckRGBLayout(RV_CurtainRGBChannel channel, string layoutFailureReason, int snapshotSerial)
	{
		if (!IsChannelEnabled(channel))
			return;

		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		RV_ECurtainSmokeWallReference wall = configuration.GetWallReference();
		float wallTopY;
		if (!GetSmokeWallShape(wall))
			PrintFormat("RV_CURTAIN_SMOKE event=%1_layout_unavailable wall=%2 reason=%3 snapshot=%4",
				channel.m_sLogName, GetWallReferenceKey(wall), layoutFailureReason, snapshotSerial, level: LogLevel.ERROR);
		else if (configuration.GetPlaceAtCurtainTop() && !TryGetSmokeWallTop(wall, wallTopY))
			PrintFormat("RV_CURTAIN_SMOKE event=%1_layout_unavailable wall=%2 reason=top_unavailable snapshot=%3",
				channel.m_sLogName, GetWallReferenceKey(wall), snapshotSerial, level: LogLevel.ERROR);
	}

	protected bool TryCreateCircularSmokeWallShapes(RV_ZoneShape shape)
	{
		if (!shape)
			return false;

		float sourceRadius = shape.GetConstantBoundaryRadius();
		if (sourceRadius <= 0)
			return false;

		float innerRadius = sourceRadius + m_ZoneConfiguration.GetInnerCurtainPositionOffset();
		float outerRadius = sourceRadius + m_ZoneConfiguration.GetOuterBounds();
		if (innerRadius <= 0 || outerRadius <= innerRadius)
			return false;

		RV_ZoneCircle innerWallShape = new RV_ZoneCircle();
		innerWallShape.Configure(shape.GetCentre(), innerRadius);
		RV_ZoneCircle outerWallShape = new RV_ZoneCircle();
		outerWallShape.Configure(shape.GetCentre(), outerRadius);
		if (!innerWallShape.IsValid() || !outerWallShape.IsValid())
			return false;

		m_InnerSmokeWallShape = innerWallShape;
		m_OuterSmokeWallShape = outerWallShape;
		return true;
	}

	protected RV_ZoneShape GetSmokeWallShape(RV_ECurtainSmokeWallReference wallReference)
	{
		if (wallReference == RV_ECurtainSmokeWallReference.MOVING_WALL)
			return m_MovingSmokeWallShape;
		if (wallReference == RV_ECurtainSmokeWallReference.OUTER_WALL)
			return m_OuterSmokeWallShape;

		return m_InnerSmokeWallShape;
	}

	// All wall paths share the zone's resolved top.
	protected bool TryGetSmokeWallTop(RV_ECurtainSmokeWallReference wallReference, out float wallTopY)
	{
		wallTopY = 0;
		if (!m_bHasWallTop || !GetSmokeWallShape(wallReference))
			return false;

		wallTopY = m_fWallTopY;
		return true;
	}

	protected string GetWallReferenceKey(RV_ECurtainSmokeWallReference wallReference)
	{
		if (wallReference == RV_ECurtainSmokeWallReference.MOVING_WALL)
			return "moving_wall";
		if (wallReference == RV_ECurtainSmokeWallReference.OUTER_WALL)
			return "outer_wall";

		return "inner_wall";
	}

	protected void PrepareRuntimeGroup(string key, RV_CurtainSmokeGroupConfiguration configuration)
	{
		if (!configuration || !configuration.GetEnabled())
			return;

		RV_CurtainSmokeRuntimeGroup group = new RV_CurtainSmokeRuntimeGroup();
		group.Key = key;
		group.Configuration = configuration;
		group.ParticleEffect = configuration.GetParticleEffect();
		m_aRuntimeGroups.Insert(group);
	}

	protected void LoadRuntimeGroupResource(RV_CurtainSmokeRuntimeGroup group)
	{
		ResourceName effectName = group.ParticleEffect;
		if (effectName == "")
		{
			group.Failures++;
			group.FailureReason = "missing_particle_effect";
			PrintFormat("RV_CURTAIN_SMOKE event=group_unavailable group=%1 reason=missing_particle_effect", group.Key, level: LogLevel.ERROR);
			return;
		}

		group.EffectResource = Resource.Load(effectName);
		if (!group.EffectResource || !group.EffectResource.IsValid())
		{
			group.EffectResource = null;
			group.Failures++;
			group.FailureReason = "resource_unavailable";
			PrintFormat("RV_CURTAIN_SMOKE event=group_unavailable group=%1 reason=resource_unavailable resource=%2",
				group.Key, effectName, level: LogLevel.ERROR);
			return;
		}

		group.Valid = true;
	}

	protected int CountValidRuntimeGroups()
	{
		int validCount;
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
		{
			if (group.Valid)
				validCount++;
		}

		return validCount;
	}

	protected RV_CurtainRGBConfiguration GetChannelConfiguration(RV_CurtainRGBChannel channel)
	{
		if (!m_SmokeConfiguration)
			return null;
		if (channel.m_bPlasma)
			return m_SmokeConfiguration.GetPlasma();

		return m_SmokeConfiguration.GetRainbowSmoke();
	}

	// RGB smoke also needs the regular smoke switch; the plasma does not.
	protected bool IsChannelEnabled(RV_CurtainRGBChannel channel)
	{
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		return configuration && configuration.GetEnabled() && (channel.m_bPlasma || m_SmokeConfiguration.GetEnabled());
	}

	protected ResourceName GetChannelMaster(RV_CurtainRGBChannel channel)
	{
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		if (!configuration)
			return "";

		return configuration.GetMasterParticleEffect();
	}

	protected ResourceName GetChannelPalette(RV_CurtainRGBChannel channel)
	{
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		if (!configuration)
			return TW_StaticSmokePalette.DEFINITION_RESOURCE;

		return configuration.GetPaletteDefinition();
	}

	protected bool BuildRGBAnchors(RV_CurtainRGBChannel channel, BaseWorld world, int configuredMaximum, int snapshotSerial,
		notnull array<ref RV_BoundarySmokeAnchor> outAnchors)
	{
		outAnchors.Clear();
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		if (!configuration)
			return false;

		float wallTopY;
		bool hasWallTop = TryGetSmokeWallTop(configuration.GetWallReference(), wallTopY);
		return RV_CurtainSmokeAnchorLayout.BuildRGBAnchors(configuration, GetSmokeWallShape(configuration.GetWallReference()),
			m_PlayZoneProvider, world, configuredMaximum, snapshotSerial, hasWallTop, wallTopY, outAnchors);
	}

	protected void BuildRegularOccurrences(BaseWorld world, int configuredMaximum, int snapshotSerial)
	{
		array<ref RV_CurtainSmokeLayoutBatch> batches = {};
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
		{
			if (!group.Valid || !group.Configuration)
				continue;
			RV_ECurtainSmokeWallReference wall = group.Configuration.GetWallReference();
			float distance = group.Configuration.GetOccurrenceDistance();
			RV_CurtainSmokeLayoutBatch matchingBatch = null;
			foreach (RV_CurtainSmokeLayoutBatch candidate : batches)
			{
				if (candidate.WallReference == wall && candidate.OccurrenceDistance == distance)
				{
					matchingBatch = candidate;
					break;
				}
			}
			if (!matchingBatch)
			{
				matchingBatch = new RV_CurtainSmokeLayoutBatch();
				matchingBatch.WallReference = wall;
				matchingBatch.OccurrenceDistance = distance;
				batches.Insert(matchingBatch);
			}
			matchingBatch.Groups.Insert(group);
			PrintFormat("RV_CURTAIN_SMOKE event=group_spacing group=%1 wall=%2 occurrenceDistance=%3 snapshot=%4",
				group.Key, GetWallReferenceKey(wall), distance, snapshotSerial, level: LogLevel.DEBUG);
		}

		int requestedCount;
		array<int> warnedWalls = {};
		foreach (RV_CurtainSmokeLayoutBatch batch : batches)
		{
			RV_ZoneShape wallShape = GetSmokeWallShape(batch.WallReference);
			if (!wallShape)
				continue;
			if (!warnedWalls.Contains(batch.WallReference))
			{
				warnedWalls.Insert(batch.WallReference);
				WarnForSmokeCoverageIssues(wallShape);
			}
			BuildRegularLayoutBatch(batch, world, configuredMaximum, snapshotSerial);
			requestedCount += batch.Anchors.Count();
		}

		if (requestedCount > configuredMaximum)
		{
			// Seed every nonempty layout with one root when the budget allows, then split the rest by demand.
			int nonemptyCount;
			foreach (RV_CurtainSmokeLayoutBatch counted : batches)
			{
				if (!counted.Anchors.IsEmpty())
					nonemptyCount++;
			}
			int remaining = configuredMaximum;
			if (remaining >= nonemptyCount)
			{
				foreach (RV_CurtainSmokeLayoutBatch seeded : batches)
				{
					if (seeded.Anchors.IsEmpty())
						continue;
					seeded.Quota = 1;
					remaining--;
				}
			}
			while (remaining > 0)
			{
				RV_CurtainSmokeLayoutBatch selected = null;
				float bestDemand = -1;
				foreach (RV_CurtainSmokeLayoutBatch pending : batches)
				{
					if (pending.Quota >= pending.Anchors.Count())
						continue;
					float demand = pending.Anchors.Count() / (pending.Quota + 1.0);
					if (demand > bestDemand)
					{
						selected = pending;
						bestDemand = demand;
					}
				}
				if (!selected)
					break;
				selected.Quota++;
				remaining--;
			}
			foreach (RV_CurtainSmokeLayoutBatch limited : batches)
			{
				if (limited.Quota == 0)
					limited.Anchors.Clear();
				else if (limited.Quota < limited.Anchors.Count())
					BuildRegularLayoutBatch(limited, world, limited.Quota, snapshotSerial);
			}
			PrintFormat("RV_CURTAIN_SMOKE event=shared_group_occurrence_limit requested=%1 limit=%2 layouts=%3 snapshot=%4",
				requestedCount, configuredMaximum, batches.Count(), snapshotSerial, level: LogLevel.WARNING);
		}

		foreach (RV_CurtainSmokeLayoutBatch fitted : batches)
		{
			foreach (RV_BoundarySmokeAnchor anchor : fitted.Anchors)
			{
				RV_RegularSmokeOccurrence occurrence = new RV_RegularSmokeOccurrence();
				occurrence.Anchor = anchor;
				foreach (RV_CurtainSmokeRuntimeGroup group : fitted.Groups)
				{
					RV_RegularSmokeChild child = new RV_RegularSmokeChild();
					child.Group = group;
					if (ResolveRegularPosition(anchor, group.Configuration, child.Position))
						occurrence.Children.Insert(child);
					else
					{
						group.Failures++;
						group.FailureReason = "position_unavailable";
					}
				}
				if (!occurrence.Children.IsEmpty())
					m_aRegularOccurrences.Insert(occurrence);
			}
		}
	}

	protected bool ResolveRegularPosition(RV_BoundarySmokeAnchor anchor, RV_CurtainSmokeGroupConfiguration group, out vector position)
	{
		if (!RV_CurtainSmokePlacement.ResolveGroupPosition(anchor, group.GetHorizontalOffset(), group.GetVerticalOffset(),
			group.GetPlaceAtCurtainTop(), m_bHasWallTop, m_fWallTopY, position))
			return false;
		if (anchor.WallReference == RV_ECurtainSmokeWallReference.MOVING_WALL && !group.GetPlaceAtCurtainTop())
			position[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(m_Owner.GetWorld(), position) + group.GetVerticalOffset();
		return true;
	}

	protected void BuildRegularLayoutBatch(RV_CurtainSmokeLayoutBatch batch, BaseWorld world, int maximum, int snapshotSerial)
	{
		RV_CurtainSmokeAnchorLayout.BuildAnchors(GetSmokeWallShape(batch.WallReference), world, batch.OccurrenceDistance,
			m_SmokeConfiguration.GetCornerMinimumTurnDegrees(), maximum, snapshotSerial, batch.Anchors, batch.WallReference);
	}

	override protected int GetParticleSiteCount()
	{
		return m_aRegularOccurrences.Count() + m_Plasma.m_aOccurrences.Count() + m_RgbSmoke.m_aOccurrences.Count();
	}

	override protected bool UpdateParticleSite(int index)
	{
		if (index < m_aRegularOccurrences.Count())
			return UpdateRegularOccurrence(m_aRegularOccurrences[index]);
		index -= m_aRegularOccurrences.Count();
		if (index < m_Plasma.m_aOccurrences.Count())
			return UpdateRGBEmitter(m_Plasma, m_Plasma.m_aOccurrences[index]);
		return UpdateRGBEmitter(m_RgbSmoke, m_RgbSmoke.m_aOccurrences[index - m_Plasma.m_aOccurrences.Count()]);
	}

	override protected void OnParticleLayoutReady()
	{
		if (m_iRootSpawnFailures > 0)
		{
			int regular = GetRegularOccurrenceRootCount();
			int plasma = GetRainbowOccurrenceCount();
			int rgb = GetStaticRainbowOccurrenceCount();
			PrintFormat("RV_CURTAIN_SMOKE event=build_complete occurrenceRoots=%1 regularRoots=%2 rainbowRoots=%3 staticRGBRoots=%4 enabledRegularGroups=%5 validRegularGroups=%6 particleChildren=%7 rootFailures=%8 snapshot=%9",
				regular + plasma + rgb, regular, plasma, rgb, m_aRuntimeGroups.Count(), CountValidRuntimeGroups(), CountRegularChildren() + plasma + rgb,
				m_iRootSpawnFailures, m_iLastProviderSnapshotSerial, level: LogLevel.WARNING);
		}
		PrintGroupDiagnostics();
	}

	protected bool UpdateRegularOccurrence(RV_RegularSmokeOccurrence occurrence)
	{
		bool changed;
		bool attemptedSpawn;
		bool active;
		foreach (RV_RegularSmokeChild child : occurrence.Children)
		{
			bool inRange = IsParticleInRange(child.Position, child.Entity);
			if (inRange && !child.Entity)
			{
				attemptedSpawn = true;
				changed = true;
				if (!occurrence.Root)
					occurrence.Root = SpawnRegularRoot(occurrence.Anchor);
				if (!occurrence.Root)
				{
					m_iRootSpawnFailures++;
					return true;
				}
				child.Entity = SpawnGroupChild(occurrence, child);
			}
			else if (!inRange && child.Entity)
			{
				SCR_EntityHelper.DeleteEntityAndChildren(child.Entity);
				child.Entity = null;
				child.Group.SpawnedChildren--;
				changed = true;
			}
			if (child.Entity)
				active = true;
		}
		if (!active && occurrence.Root)
		{
			if (attemptedSpawn)
				m_iRootSpawnFailures++;
			SCR_EntityHelper.DeleteEntityAndChildren(occurrence.Root);
			occurrence.Root = null;
		}
		return changed;
	}

	protected IEntity SpawnRegularRoot(RV_BoundarySmokeAnchor anchor)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		RV_CurtainSmokePlacement.BuildBoundaryAlignedTransform(anchor, anchor.Position, params.Transform);
		return GetGame().SpawnEntity(GenericEntity, m_Owner.GetWorld(), params);
	}

	protected bool UpdateRGBEmitter(RV_CurtainRGBChannel channel, RV_CurtainRainbowOccurrence occurrence)
	{
		if (IsParticleInRange(occurrence.Anchor.PresentationPosition, occurrence.Entity))
		{
			if (occurrence.Entity)
				return false;
			if (!SpawnRGBEmitter(channel, occurrence))
				m_iRootSpawnFailures++;
			return true;
		}
		if (!occurrence.Entity)
			return false;
		SCR_EntityHelper.DeleteEntityAndChildren(occurrence.Entity);
		occurrence.Entity = null;
		occurrence.Emitter = null;
		return true;
	}

	// TastyWax commits a whole ring to one palette tier so the curtain reads as one
	// gradient. Distance cycles select with a fixed 360 samples, independent of wall length.
	protected TW_StaticSmokeHueRing ResolveRing(RV_CurtainRGBChannel channel, int pointCount, bool distanceCycle)
	{
		if (distanceCycle)
			pointCount = 360;
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		if (!configuration || pointCount < 1)
			return null;

		float saturation = configuration.GetSaturation();
		float value = configuration.GetValue();
		if (channel.m_Ring && channel.m_Ring.IsValid()
			&& channel.m_Ring.GetCatalog().GetDefinitionResource() == configuration.GetPaletteDefinition()
			&& channel.m_iRingPointCount == pointCount && channel.m_fRingSaturation == saturation
			&& channel.m_fRingValue == value)
			return channel.m_Ring;

		channel.m_Ring = TW_StaticSmokePalette.SelectHueRing(saturation, value, pointCount, configuration.GetPaletteDefinition());
		channel.m_iRingPointCount = pointCount;
		channel.m_fRingSaturation = saturation;
		channel.m_fRingValue = value;
		if (!channel.m_Ring)
		{
			PrintFormat("RV_CURTAIN_SMOKE event=%1_ring_unavailable points=%2 saturation=%3 value=%4",
				channel.m_sLogName, pointCount, saturation, value, level: LogLevel.ERROR);
			return null;
		}

		// Saturation and value snap to an authored tier, whose hue count is how many distinct colors the curtain can show.
		if (channel.m_bPlasma)
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_ring_selected points=%1 saturation=%2 value=%3 tier=%4 hues=%5 neutral=%6",
				pointCount, saturation, value, channel.m_Ring.GetName(), channel.m_Ring.GetHueCount(),
				channel.m_Ring.IsNeutral(), level: LogLevel.DEBUG);
		return channel.m_Ring;
	}

	protected void GetRainbowRGB(TW_StaticSmokeHueRing ring, RV_BoundarySmokeAnchor anchor, out int red, out int green,
		out int blue)
	{
		if (anchor.RainbowCycleDistance > 0)
			ring.GetRGB255AtPhase(anchor.RainbowDistance / anchor.RainbowCycleDistance, red, green, blue);
		else
			ring.GetRGB255(anchor.RainbowSequenceIndex, red, green, blue);
	}

	protected bool SpawnRGBEmitter(RV_CurtainRGBChannel channel, RV_CurtainRainbowOccurrence occurrence)
	{
		RV_BoundarySmokeAnchor anchor = occurrence.Anchor;
		TW_StaticSmokeHueRing ring = ResolveRing(channel, channel.m_aOccurrences.Count(), anchor.RainbowCycleDistance > 0);
		if (!ring)
			return false;

		int red;
		int green;
		int blue;
		GetRainbowRGB(ring, anchor, red, green, blue);
		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.TransformMode = ETransformMode.WORLD;
		RV_CurtainSmokePlacement.BuildBoundaryAlignedTransform(anchor, anchor.PresentationPosition, spawnParams.Transform);
		IEntity entity = GetGame().SpawnEntityPrefab(m_RainbowEmitterResource, m_Owner.GetWorld(), spawnParams);
		if (!entity)
			return false;

		TW_ChromaticSmokeEmitterComponent emitter = TW_ChromaticSmokeEmitterComponent.Cast(
			entity.FindComponent(TW_ChromaticSmokeEmitterComponent));
		if (!StartRGBEmission(emitter, channel, red, green, blue))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
			return false;
		}

		occurrence.Entity = entity;
		occurrence.Emitter = emitter;
		occurrence.Red = red;
		occurrence.Green = green;
		occurrence.Blue = blue;
		return true;
	}

	protected bool StartRGBEmission(TW_ChromaticSmokeEmitterComponent emitter, RV_CurtainRGBChannel channel, int red, int green, int blue)
	{
		if (!emitter || !emitter.SetPhysicsPuffs(channel.m_bPlasma) || !emitter.SetUseFrameEvent(channel.m_bPlasma)
			|| !emitter.SetPaletteDefinition(GetChannelPalette(channel))
			|| !emitter.SetProfileSnapshot(GetMasterProfile(channel)) || !emitter.SetColorRGB(red, green, blue))
			return false;
		emitter.SetEnabled(true);
		if (channel.m_bPlasma)
		{
			RV_CurtainPlasmaConfiguration plasma = m_SmokeConfiguration.GetPlasma();
			emitter.ConfigurePhysicsPuffs(plasma.GetEmissionAngles(), plasma.GetPuffCollisionsEnabled(),
				plasma.GetPuffCollisionRadius(), plasma.GetPuffBounce(), plasma.GetMaxPhysicsPuffs());
			emitter.ConfigurePuffFlight(plasma.CreatePuffFlight());
			emitter.ConfigurePuffLight(plasma.GetPuffLightRadius(), plasma.GetPuffLightLV());
			array<string> disabledPuffEmitters = {};
			if (!plasma.GetGlowingTrailEnabled())
				disabledPuffEmitters.Insert(RV_CurtainPlasmaConfiguration.GLOWING_TRAIL_EMITTER);
			emitter.ConfigureDisabledPuffEmitters(disabledPuffEmitters);
		}
		return emitter.StartEmission();
	}

	protected bool EnsureMasterReady(RV_CurtainRGBChannel channel)
	{
		if (!m_Owner || !m_Owner.GetWorld())
			return false;
		if (!m_RainbowEmitterResource || !m_RainbowEmitterResource.IsValid())
			m_RainbowEmitterResource = Resource.Load(RV_RUNTIME_EMITTER_PREFAB);
		TW_SmokeProfileSnapshot profile = GetMasterProfile(channel);
		bool ready = m_RainbowEmitterResource && m_RainbowEmitterResource.IsValid() && profile && profile.IsValid()
			&& profile.GetEmitterCount() >= 1;
		if (!ready && !channel.m_bMasterFailureLogged)
		{
			PrintFormat("RV_CURTAIN_SMOKE event=%1_master_unavailable ptc=%2 prefab=%3",
				channel.m_sLogName, GetChannelMaster(channel), RV_RUNTIME_EMITTER_PREFAB, level: LogLevel.ERROR);
			channel.m_bMasterFailureLogged = true;
		}
		else if (ready)
		{
			channel.m_bMasterFailureLogged = false;
		}
		return ready;
	}

	protected TW_SmokeProfileSnapshot GetMasterProfile(RV_CurtainRGBChannel channel)
	{
		if (!m_Owner || !m_Owner.GetWorld())
			return null;

		return TW_SmokeProfileCache.GetOrCreate(GetChannelMaster(channel), m_Owner.GetWorld());
	}

	protected void ScheduleGeometryCheck(RV_CurtainRGBChannel channel, int snapshotSerial)
	{
		if (!m_bPresentationInitialized || !GetGame() || !IsChannelEnabled(channel))
			return;

		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		if (configuration.GetUpdateMode() != RV_ECurtainRainbowUpdateMode.LIVE_WHEN_GEOMETRY_CHANGES)
			return;

		channel.m_iPendingSnapshotSerial = snapshotSerial;
		if (channel.m_bGeometryCheckScheduled)
			return;

		int delayMs = Math.Max(Math.Round(configuration.GetUpdateIntervalSeconds() * 1000.0), 1);
		channel.m_bGeometryCheckScheduled = true;
		if (channel.m_bPlasma)
			GetGame().GetCallqueue().CallLater(CheckPlasmaGeometryChange, delayMs, false);
		else
			GetGame().GetCallqueue().CallLater(CheckRgbSmokeGeometryChange, delayMs, false);
	}

	// One call-queue target per channel, so each channel's pending check is removed on its own.
	protected void CheckPlasmaGeometryChange()
	{
		CheckGeometryChange(m_Plasma);
	}

	protected void CheckRgbSmokeGeometryChange()
	{
		CheckGeometryChange(m_RgbSmoke);
	}

	protected void CheckGeometryChange(RV_CurtainRGBChannel channel)
	{
		channel.m_bGeometryCheckScheduled = false;
		if (channel.m_bPlasma)
		{
			m_iRainbowGeometryChecks++;
			m_iLastReconciliationMoved = 0;
			m_iLastReconciliationRecolored = 0;
			m_iLastReconciliationAdded = 0;
			m_iLastReconciliationRemoved = 0;
		}
		if (!m_bPresentationInitialized || !m_Owner || !GetGame() || !GetGame().GetPlayerController() || !IsChannelEnabled(channel)
			|| GetChannelConfiguration(channel).GetUpdateMode() != RV_ECurtainRainbowUpdateMode.LIVE_WHEN_GEOMETRY_CHANGES)
			return;

		RV_ZoneShape shape = AcquirePresentationShape();
		BaseWorld world = m_Owner.GetWorld();
		if (!shape || !shape.IsValid() || !world)
			return;

		int snapshotSerial = m_iLastProviderSnapshotSerial;
		if (snapshotSerial < 0 || snapshotSerial < channel.m_iPendingSnapshotSerial)
			return;

		if (m_iPreparedWallLayoutSnapshotSerial != snapshotSerial)
			ResolveSmokeWallLayout(shape, world, snapshotSerial);
		int maximum = Math.Max(m_SmokeConfiguration.GetMaximumOccurrences(), 1);
		if (!channel.m_bPlasma)
			maximum = GetStaticRGBLimit(maximum);
		array<ref RV_BoundarySmokeAnchor> currentAnchors = {};
		BuildRGBAnchors(channel, world, maximum, snapshotSerial, currentAnchors);
		if (channel.m_bPlasma && currentAnchors.IsEmpty())
		{
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_geometry_unavailable snapshot=%1 action=cleared", snapshotSerial, level: LogLevel.ERROR);
			ClearRGB(channel);
			return;
		}

		array<ref RV_BoundarySmokeAnchor> appliedAnchors = {};
		foreach (RV_CurtainRainbowOccurrence occurrence : channel.m_aOccurrences)
			appliedAnchors.Insert(occurrence.Anchor);
		if (!RV_CurtainSmokeGeometryChangeDetector.HasChanged(appliedAnchors, currentAnchors))
			return;

		ReconcileRGB(channel, currentAnchors, snapshotSerial);
		if (channel.m_bPlasma && channel.m_iPendingSnapshotSerial > snapshotSerial)
			ScheduleGeometryCheck(channel, channel.m_iPendingSnapshotSerial);
	}

	protected void ReconcileRGB(RV_CurtainRGBChannel channel, notnull array<ref RV_BoundarySmokeAnchor> currentAnchors,
		int snapshotSerial)
	{
		int previousCount = channel.m_aOccurrences.Count();
		int currentCount = currentAnchors.Count();
		int sharedCount = Math.Min(previousCount, currentCount);
		TW_StaticSmokeHueRing ring;
		if (currentCount > 0)
			ring = ResolveRing(channel, currentCount, currentAnchors[0].RainbowCycleDistance > 0);
		int movedCount;
		int recoloredCount;
		bool recolorFailed;
		for (int index = 0; index < sharedCount; index++)
		{
			RV_CurtainRainbowOccurrence occurrence = channel.m_aOccurrences[index];
			RV_BoundarySmokeAnchor anchor = currentAnchors[index];
			occurrence.Anchor = anchor;
			if (!occurrence.Entity || !occurrence.Emitter)
				continue;

			vector transform[4];
			RV_CurtainSmokePlacement.BuildBoundaryAlignedTransform(anchor, anchor.PresentationPosition, transform);
			occurrence.Entity.SetWorldTransform(transform);
			movedCount++;
			int red;
			int green;
			int blue;
			if (ring)
				GetRainbowRGB(ring, anchor, red, green, blue);
			if (ring && (red != occurrence.Red || green != occurrence.Green || blue != occurrence.Blue))
			{
				if (!occurrence.Emitter.SetColorRGB(red, green, blue))
				{
					recolorFailed = true;
					break;
				}
				occurrence.Red = red;
				occurrence.Green = green;
				occurrence.Blue = blue;
				recoloredCount++;
			}
		}

		if (recolorFailed)
		{
			PrintFormat("RV_CURTAIN_SMOKE event=%1_recolor_failed snapshot=%2 action=rebuild", channel.m_sLogName, snapshotSerial, level: LogLevel.ERROR);
			ClearRGB(channel);
			RequestRebuild();
			return;
		}

		int removedCount;
		while (channel.m_aOccurrences.Count() > currentCount)
		{
			DeleteLastOccurrence(channel);
			removedCount++;
		}

		int addedCount;
		for (int newIndex = channel.m_aOccurrences.Count(); newIndex < currentCount; newIndex++)
		{
			channel.AddAnchor(currentAnchors[newIndex]);
			addedCount++;
		}

		if (channel.m_bPlasma)
		{
			m_iRainbowReconciliations++;
			m_iLastReconciliationMoved = movedCount;
			m_iLastReconciliationRecolored = recoloredCount;
			m_iLastReconciliationAdded = addedCount;
			m_iLastReconciliationRemoved = removedCount;
		}
		if (previousCount != channel.m_aOccurrences.Count())
			RequestRebuild();
		else if (m_fSpawnRangeSq > 0)
			RefreshParticleRange(true);
	}

	protected void DeleteLastOccurrence(RV_CurtainRGBChannel channel)
	{
		int lastIndex = channel.m_aOccurrences.Count() - 1;
		if (lastIndex < 0)
			return;

		RV_CurtainRainbowOccurrence occurrence = channel.m_aOccurrences[lastIndex];
		if (occurrence && occurrence.Entity && !occurrence.Entity.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(occurrence.Entity);
		channel.m_aOccurrences.Remove(lastIndex);
	}

	protected ParticleEffectEntity SpawnGroupChild(RV_RegularSmokeOccurrence occurrence, RV_RegularSmokeChild site)
	{
		RV_CurtainSmokeRuntimeGroup group = site.Group;
		ParticleEffectEntitySpawnParams spawnParams = new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = m_Owner.GetWorld();
		spawnParams.TransformMode = ETransformMode.WORLD;
		RV_CurtainSmokePlacement.BuildBoundaryAlignedTransform(occurrence.Anchor, site.Position, spawnParams.Transform);
		spawnParams.Parent = occurrence.Root;
		spawnParams.PivotID = -1;
		spawnParams.AutoTransform = true;
		spawnParams.PlayOnSpawn = true;
		spawnParams.PlayOnHeadlessClient = false;
		spawnParams.UseFrameEvent = false;
		spawnParams.DeleteWhenStopped = false;
		spawnParams.UseParentAsVelocitySource = false;

		ParticleEffectEntity child = ParticleEffectEntity.SpawnParticleEffect(group.ParticleEffect, spawnParams);
		if (!child)
		{
			group.Failures++;
			if (group.FailureReason == "")
				group.FailureReason = "spawn_failed";
			return null;
		}

		group.SpawnedChildren++;
		return child;
	}

	protected void PrintGroupDiagnostics()
	{
		foreach (RV_CurtainSmokeRuntimeGroup group : m_aRuntimeGroups)
		{
			if (group.Failures > 0)
				PrintFormat("RV_CURTAIN_SMOKE event=group_complete group=%1 valid=%2 particleChildren=%3 failures=%4 reason=%5",
					group.Key, group.Valid, group.SpawnedChildren, group.Failures, group.FailureReason, level: LogLevel.WARNING);
		}
	}

	protected void WarnForSmokeCoverageIssues(RV_ZoneShape shape)
	{
		float boundaryRadius = shape.GetConstantBoundaryRadius();
		if (boundaryRadius > 0 && boundaryRadius < RV_MINIMUM_SMOKE_CIRCLE_RADIUS)
		{
			PrintFormat("RV_CURTAIN_SMOKE event=small_circle radius=%1 minimumRadius=%2 smokeTileLength=%3 action=tiles_will_heavily_overlap",
				boundaryRadius, RV_MINIMUM_SMOKE_CIRCLE_RADIUS, RV_SMOKE_TILE_LENGTH, level: LogLevel.WARNING);
		}
	}

	override protected bool ApplyConfiguration(notnull RV_ZoneConfigurationComponent configuration)
	{
		super.ApplyConfiguration(configuration);
		m_ZoneConfiguration = configuration;
		m_bEnvironmentEnabled = configuration.GetEnvironmentEnabled();
		m_SmokeConfiguration = configuration.GetCurtainSmoke();
		return m_SmokeConfiguration != null;
	}

	// Selecting another arena by ID swaps the configuration host too; clear its assembly even in INITIAL_ONLY mode.
	override protected void OnConfigurationApplied(RV_PlayZoneComponent provider, RV_ZoneShape snapshot)
	{
		string currentZoneId = provider.GetActiveZoneId();
		if (!m_sLastProviderZoneId.IsEmpty() && currentZoneId != m_sLastProviderZoneId)
			CancelPresentation();
		m_sLastProviderZoneId = currentZoneId;
		// A straight wall that moved without a translation, such as a motion stop
		// restoring the authored veil, must not leave INITIAL_ONLY RGB effects behind.
		if (RV_StraightWallTranslation.HasMoved(m_RuntimeShape, snapshot))
		{
			ClearInitialOnlyRGB(m_Plasma);
			ClearInitialOnlyRGB(m_RgbSmoke);
		}
	}

	// Live mode reconciles a moved wall in place instead.
	protected void ClearInitialOnlyRGB(RV_CurtainRGBChannel channel)
	{
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		if (!configuration || configuration.GetUpdateMode() != RV_ECurtainRainbowUpdateMode.LIVE_WHEN_GEOMETRY_CHANGES)
			ClearRGB(channel);
	}

	override protected void OnSnapshotReady(int snapshotSerial)
	{
		ScheduleGeometryCheck(m_Plasma, snapshotSerial);
		ScheduleGeometryCheck(m_RgbSmoke, snapshotSerial);
	}

	override protected void BindPlayZoneProvider(RV_PlayZoneComponent provider)
	{
		if (provider != m_PlayZoneProvider)
		{
			m_ZoneConfiguration = null;
			m_SmokeConfiguration = null;
		}
		super.BindPlayZoneProvider(provider);
	}

	override protected void UnbindPlayZoneProvider()
	{
		super.UnbindPlayZoneProvider();
		m_sLastProviderZoneId = "";
	}

	protected void TranslateAnchor(RV_BoundarySmokeAnchor anchor, vector delta, int serial)
	{
		anchor.Position = anchor.Position + delta;
		anchor.Position[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(m_Owner.GetWorld(), anchor.Position);
		anchor.SnapshotSerial = serial;
	}

	void MoveZoneWall(notnull RV_ZoneStraightWall wall)
	{
		if (!m_MovingSmokeWallShape || wall.GetTravel() != m_MovingSmokeWallShape.GetTravel())
			return;
		vector centre = wall.GetCentre();
		vector delta = centre - m_vMovingSmokeWallCentre;
		if (delta == vector.Zero)
			return;
		foreach (RV_RegularSmokeOccurrence occurrence : m_aRegularOccurrences)
		{
			if (occurrence.Anchor.WallReference == RV_ECurtainSmokeWallReference.MOVING_WALL)
				TranslateRegularOccurrence(occurrence, delta, m_iLastProviderSnapshotSerial);
		}
		m_vMovingSmokeWallCentre = centre;
		m_iRangeSnapshotSerial = -1;
	}

	protected void TranslateRegularOccurrence(RV_RegularSmokeOccurrence occurrence, vector delta, int serial)
	{
		vector previous = occurrence.Anchor.Position;
		TranslateAnchor(occurrence.Anchor, delta, serial);
		vector rootDelta = occurrence.Anchor.Position - previous;
		RV_StraightWallTranslation.MoveEntity(occurrence.Root, rootDelta);
		bool movingWall = occurrence.Anchor.WallReference == RV_ECurtainSmokeWallReference.MOVING_WALL;
		foreach (RV_RegularSmokeChild child : occurrence.Children)
		{
			RV_CurtainSmokeGroupConfiguration group = child.Group.Configuration;
			ResolveRegularPosition(occurrence.Anchor, group, child.Position);
			if (child.Entity && (movingWall || (rootDelta[1] != 0 && group.GetPlaceAtCurtainTop())))
				RV_StraightWallTranslation.MoveEntity(child.Entity, child.Position - child.Entity.GetOrigin());
		}
	}

	override protected bool TryTranslatePresentation(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int serial)
	{
		bool smokeDisabled = m_bPresentationInitialized && m_SmokeConfiguration
			&& (!m_bEnvironmentEnabled || (!m_SmokeConfiguration.GetEnabled() && !IsRainbowEnabled()));
		if (smokeDisabled && RV_VeilMotionComponent.IsMotionPublication(provider))
			return true;
		if (!m_bPresentationInitialized || m_iPreparedWallLayoutSnapshotSerial != m_iLastProviderSnapshotSerial)
			return false;
		vector delta;
		if (!RV_StraightWallTranslation.Resolve(provider, m_RuntimeShape, snapshot, delta))
			return false;
		RV_CurtainLayoutResult layout;
		string failure;
		if (!RV_CurtainLayoutResolver.ResolveRevision(provider, serial, snapshot, m_Owner.GetWorld(), m_ZoneConfiguration,
			layout, failure) || Math.AbsFloat(layout.WallTopY - m_fWallTopY) > 0.001)
			return false;
		foreach (RV_RegularSmokeOccurrence occurrence : m_aRegularOccurrences)
			TranslateRegularOccurrence(occurrence, delta, serial);
		TranslateRGB(m_Plasma, delta, serial, layout.WallTopY);
		TranslateRGB(m_RgbSmoke, delta, serial, layout.WallTopY);
		m_InnerSmokeWallShape = RV_CurtainSmokeAnchorLayout.CreateWallShape(layout.InnerLoop);
		m_OuterSmokeWallShape = RV_CurtainSmokeAnchorLayout.CreateWallShape(layout.OuterLoop);
		m_iPreparedWallLayoutSnapshotSerial = serial;
		return true;
	}

	protected void TranslateRGB(RV_CurtainRGBChannel channel, vector delta, int serial, float wallTopY)
	{
		RV_CurtainRGBConfiguration configuration = GetChannelConfiguration(channel);
		foreach (RV_CurtainRainbowOccurrence occurrence : channel.m_aOccurrences)
		{
			TranslateAnchor(occurrence.Anchor, delta, serial);
			vector position;
			if (RV_CurtainSmokePlacement.ResolveLocalOffsetPosition(occurrence.Anchor, configuration.GetOffset(),
				configuration.GetPlaceAtCurtainTop(), true, wallTopY, position))
			{
				occurrence.Anchor.PresentationPosition = position;
				if (!occurrence.Entity || occurrence.Entity.IsDeleted())
					continue;
				vector transform[4];
				RV_CurtainSmokePlacement.BuildBoundaryAlignedTransform(occurrence.Anchor, position, transform);
				occurrence.Entity.SetWorldTransform(transform);
			}
		}
	}

	override protected void CancelPresentation()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RebuildSmoke);
		ClearPresentation();
	}

	override protected void ClearPresentation()
	{
		CancelParticleBatches();
		ClearRegularSmoke();
		ClearRGB(m_Plasma);
		ClearRGB(m_RgbSmoke);
	}

	protected void ClearRegularSmoke()
	{
		foreach (RV_RegularSmokeOccurrence occurrence : m_aRegularOccurrences)
		{
			if (occurrence.Root)
				SCR_EntityHelper.DeleteEntityAndChildren(occurrence.Root);
		}

		m_aRegularOccurrences.Clear();
		m_aRuntimeGroups.Clear();
		m_InnerSmokeWallShape = null;
		m_OuterSmokeWallShape = null;
		m_MovingSmokeWallShape = null;
		m_iPreparedWallLayoutSnapshotSerial = -1;
		m_iRootSpawnFailures = 0;
		m_iCompletedSpawnBatches = 0;
		m_iLargestSpawnBatch = 0;
		m_bHasWallTop = false;
		m_fWallTopY = 0;
	}

	protected void ClearRGB(RV_CurtainRGBChannel channel)
	{
		if (GetGame())
		{
			if (channel.m_bPlasma)
				GetGame().GetCallqueue().Remove(CheckPlasmaGeometryChange);
			else
				GetGame().GetCallqueue().Remove(CheckRgbSmokeGeometryChange);
		}
		channel.m_bGeometryCheckScheduled = false;
		foreach (RV_CurtainRainbowOccurrence occurrence : channel.m_aOccurrences)
		{
			if (occurrence && occurrence.Entity && !occurrence.Entity.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(occurrence.Entity);
		}
		channel.m_aOccurrences.Clear();
		channel.m_iPendingSnapshotSerial = -1;
	}
}
