// Owns versioned, immutable play-zone snapshots for a game mode.
//
// Consumers must read the shape from here instead of authoring their own copy.
// A mutable source is compiled into a detached snapshot only when its identity
// or source serial changes. Consumers can acquire a query handle for a complete
// multi-read pass, and generic observers receive atomic revision changes.

enum RV_EPlayZoneStatus
{
	UNINITIALIZED,
	READY,
	MISCONFIGURED,
	CLEARED
}

void RV_PlayZoneChangedInvokerMethod(
	RV_PlayZoneComponent provider,
	RV_ZoneShape snapshot,
	int snapshotSerial,
	RV_EPlayZoneStatus status
);
typedef func RV_PlayZoneChangedInvokerMethod;
typedef ScriptInvokerBase<RV_PlayZoneChangedInvokerMethod> RV_PlayZoneChangedInvoker;

// A plain component: RV_RuntimeComponent also hosts an unreplicated one for
// the straight wall a path zone moves.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Publishes the active production-arena shape shared by RainbowVeil and other systems")]
class RV_PlayZoneComponentClass : ScriptComponentClass
{
}

class RV_PlayZoneComponent : ScriptComponent
{
	protected ref RV_ZoneShape m_ZoneShape;

	[Attribute("", UIWidgets.EditBox, "Optional manual startup canonical arena ID. Leave empty when RV_PlayZoneSelectionComponent receives selection from a host.", category: "RainbowVeil/Play Zone / Advanced")]
	protected string m_sAuthoredZoneId;

	// A host supplies its compiled arena owners. Null means standalone
	// selection by ID; an explicitly empty array means no authored zones.
	protected ref array<IEntity> m_aRequestedZoneOwners;

	// Consumers such as pre-match staging can temporarily withdraw the active
	// snapshot without discarding the selected production arena. Rules and
	// presentations already treat CLEARED as a reversible unavailable state.
	[RplProp(onRplName: "OnRuntimeAvailabilityReplicated")]
	protected bool m_bRuntimeAvailable = true;

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected bool m_bReplicated;
	protected ref RV_ZoneShape m_CurrentSnapshot;
	protected ref RV_ZoneShape m_LastObservedSource;
	protected int m_iLastSourceSnapshotSerial = -1;
	protected int m_iSnapshotSerial;
	// Local presentation rejection withdraws this revision even on a proxy.
	// Authority also closes the replicated runtime gate. A subsequent provider
	// revision permits rebuilding; the rejected revision never supplies queries.
	protected int m_iRejectedPresentationSerial = -1;
	protected int m_iRetainedQueryScopeDepth;
	protected RV_EPlayZoneStatus m_eStatus = RV_EPlayZoneStatus.UNINITIALIZED;
	protected ref RV_PlayZoneChangedInvoker m_OnChanged;
	protected IEntity m_AuthoredZoneEntity;
	protected ref RV_ZoneShape m_SnapshotRejectionSource;
	protected int m_iSnapshotRejectionSourceSerial = -1;
	protected ref array<string> m_aSnapshotRejectionReasons = {};
	protected ref map<string, IEntity> m_mZoneRegistry = new map<string, IEntity>();
	// Compiled veils keyed like the registry; selection builds the published
	// veil from the entry instead of from the bare polygon.
	protected ref map<string, ref RV_CompiledVeilDescriptor> m_mZoneVeils =
		new map<string, ref RV_CompiledVeilDescriptor>();
	// The authored closed polygon of the active zone, frozen. Modifiers never
	// change it: it is the bound every veil stays inside.
	protected ref RV_ZoneShape m_RulesBoundarySnapshot;
	protected ref RV_CompiledVeilDescriptor m_ActiveVeil;
	protected ref array<string> m_aDuplicateZoneIds = {};
	protected ref array<string> m_aLoggedDuplicateZoneIds = {};
	protected ref array<string> m_aLoggedRegistryRejections = {};
	protected string m_sActiveZoneId;
	protected string m_sLastZoneSelectionFailure;
	// Queries do not retry an Authored Zone ID that failed to select.
	protected string m_sFailedAuthoredZoneId;
	// The consumer's stable key for the selected override host, replicated by
	// the selection component so proxies resolve the same entity.
	protected string m_sActiveOverrideKey;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bIsProxy = replication && replication.IsProxy();
		m_bReplicated = replication != null;
	}

	override void OnDelete(IEntity owner)
	{
		if (m_OnChanged)
			m_OnChanged.Clear();
		if (GetGame())
			GetGame().GetCallqueue().Remove(RetryWorldAuthoredZone);
		super.OnDelete(owner);
	}

	bool AcquireQuery(out RV_ZoneQuery query)
	{
		query = null;
		if (!HasReadySnapshot() || !CanAcquireCurrentSnapshot())
			return false;

		query = new RV_ZoneQuery(m_CurrentSnapshot, m_iSnapshotSerial);
		return true;
	}

	RV_ZoneShape GetZoneShape()
	{
		RefreshSnapshot();
		RV_ZoneShape snapshot;
		GetPublishedState(snapshot);
		return snapshot;
	}

	// The authored closed polygon of the active zone, independent of any
	// line cut or motion. Inline and unmodified zones answer with the
	// published shape itself. Null while the runtime is unavailable.
	RV_ZoneShape GetRulesBoundaryShape()
	{
		RefreshSnapshot();
		if (!IsRuntimeAvailable())
			return null;
		if (m_RulesBoundarySnapshot && m_RulesBoundarySnapshot.IsValid())
			return m_RulesBoundarySnapshot;
		return m_CurrentSnapshot;
	}

	// Same gate as AcquireQuery, answered with the rules boundary. The serial
	// is the provider revision so callers can pair it with veil queries.
	bool AcquireRulesBoundaryQuery(out RV_ZoneQuery query)
	{
		query = null;
		RefreshSnapshot();
		if (!CanAcquireCurrentSnapshot()
			|| m_eStatus != RV_EPlayZoneStatus.READY)
		{
			return false;
		}
		RV_ZoneShape boundary = m_RulesBoundarySnapshot;
		if (!boundary || !boundary.IsValid())
			boundary = m_CurrentSnapshot;
		if (!boundary || !boundary.IsValid())
			return false;
		query = new RV_ZoneQuery(boundary, m_iSnapshotSerial);
		return true;
	}

	// The compiled veil of the active zone: what shape it starts as and how
	// it moves. RV_VeilMotionComponent reads this; consumers need not.
	RV_CompiledVeilDescriptor GetActiveVeilDescriptor()
	{
		return m_ActiveVeil;
	}

	RV_EPlayZoneStatus GetStatus()
	{
		RefreshSnapshot();
		RV_ZoneShape snapshot;
		return GetPublishedState(snapshot);
	}

	// Returns one coherent provider tuple after exactly one source refresh.
	// Event consumers use this to avoid combining fields from two revisions.
	void GetSnapshotState(out RV_ZoneShape snapshot, out int snapshotSerial, out RV_EPlayZoneStatus status)
	{
		RefreshSnapshot();
		snapshotSerial = m_iSnapshotSerial;
		status = GetPublishedState(snapshot);
	}

	bool IsReady()
	{
		return GetStatus() == RV_EPlayZoneStatus.READY;
	}

	bool IsRuntimeAvailable()
	{
		return m_bRuntimeAvailable
			&& m_iRejectedPresentationSerial != m_iSnapshotSerial;
	}

	// Withdraws only the failed revision; authority also closes the replicated gate.
	bool RejectPresentation(int expectedSnapshotSerial, string reason)
	{
		RefreshSnapshot();
		if (expectedSnapshotSerial != m_iSnapshotSerial
			|| !IsRuntimeAvailable() || m_eStatus != RV_EPlayZoneStatus.READY)
		{
			return false;
		}

		m_iRejectedPresentationSerial = m_iSnapshotSerial + 1;
		if (m_iRejectedPresentationSerial <= 0)
			m_iRejectedPresentationSerial = 1;
		if (!m_bIsProxy)
		{
			m_bRuntimeAvailable = false;
			BumpReplication();
		}
		PrintFormat(
			"RV_PLAY_ZONE event=presentation_rejected reason=%1 zoneId=%2 snapshot=%3 proxy=%4",
			reason, m_sActiveZoneId, expectedSnapshotSerial, m_bIsProxy, level: LogLevel.ERROR);
		NotifyRevision();
		return true;
	}

	// Lets server-owned placement query the retained snapshot while public state stays CLEARED.
	bool BeginRetainedQueryScope()
	{
		if (m_bIsProxy || m_bRuntimeAvailable || !HasReadySnapshot())
			return false;

		m_iRetainedQueryScopeDepth++;
		return true;
	}

	bool EndRetainedQueryScope()
	{
		if (m_bIsProxy || m_iRetainedQueryScopeDepth <= 0)
			return false;

		m_iRetainedQueryScopeDepth--;
		return true;
	}

	// Closes the last retained scope and republishes at once, leaving no queryless interval.
	bool RestoreRuntimeAvailabilityFromRetainedQueryScope()
	{
		if (m_bIsProxy || m_bRuntimeAvailable || m_iRetainedQueryScopeDepth != 1 || !HasReadySnapshot())
			return false;

		m_iRetainedQueryScopeDepth = 0;
		m_bRuntimeAvailable = true;
		BumpReplication();
		NotifyRevision();
		return true;
	}

	// Authority-only reversible gate; the selected zone is kept, so reactivation republishes it.
	bool SetRuntimeAvailable(bool available)
	{
		if (m_bIsProxy)
			return false;
		if (available && m_iRetainedQueryScopeDepth > 0)
			return false;
		if (available && !HasReadySnapshot())
			return false;
		if (m_bRuntimeAvailable == available)
			return true;

		m_bRuntimeAvailable = available;
		BumpReplication();
		NotifyRevision();
		return true;
	}

	RV_PlayZoneChangedInvoker GetOnSnapshotChanged()
	{
		if (!m_OnChanged)
			m_OnChanged = new RV_PlayZoneChangedInvoker();

		return m_OnChanged;
	}

	IEntity GetAuthoredZoneEntity()
	{
		if (m_AuthoredZoneEntity && m_AuthoredZoneEntity.IsDeleted())
			m_AuthoredZoneEntity = null;
		if (!m_AuthoredZoneEntity && IsWorldAuthored())
		{
			ResolveWorldAuthoredZone();
		}

		return m_AuthoredZoneEntity;
	}

	// Host of consumer configuration: the authored zone, or the game mode for inline zones.
	IEntity GetConfigurationHost()
	{
		IEntity authoredZone = GetAuthoredZoneEntity();
		if (authoredZone)
			return authoredZone;
		if (IsWorldAuthored())
			return null;
		return m_Owner;
	}

	string GetActiveOverrideKey()
	{
		return m_sActiveOverrideKey;
	}

	// An empty key and null host clear the override. RV only replicates the consumer's key.
	bool SelectOverride(string overrideKey, IEntity host)
	{
		bool clearing = overrideKey.IsEmpty();
		if (clearing != (host == null))
		{
			PrintFormat("RV_PLAY_ZONE event=override_select_failed reason=key_host_mismatch overrideKey=%1 zoneId=%2",
				overrideKey, m_sActiveZoneId, level: LogLevel.ERROR);
			return false;
		}
		IEntity configurationHost = GetConfigurationHost();
		RV_ZoneConfigurationComponent configuration;
		if (configurationHost)
			configuration = RV_ZoneConfigurationComponent.Cast(configurationHost.FindComponent(RV_ZoneConfigurationComponent));
		if (!configuration && host)
			return false;
		IEntity previousHost;
		float previousRoundness;
		if (configuration)
		{
			previousHost = configuration.GetSelectedOverrideHost();
			previousRoundness = configuration.GetCornerRoundness();
		}
		if (configuration && !configuration.SelectOverrideHost(host))
		{
			PrintFormat("RV_PLAY_ZONE event=override_select_failed reason=invalid_override_host overrideKey=%1 zoneId=%2",
				overrideKey, m_sActiveZoneId, level: LogLevel.ERROR);
			return false;
		}
		// Roundness reshapes the shared outline, so a rejected override restores the previous host.
		RV_ZoneShape shape;
		RV_ZoneShape snapshot;
		RV_ZoneShape boundary;
		RV_CompiledVeilDescriptor veil;
		int sourceSerial;
		RV_ZonePolylineEntity polygon = RV_ZonePolylineEntity.Cast(configurationHost);
		if (configuration && polygon && !polygon.IsStraightWall() && previousRoundness != configuration.GetCornerRoundness())
		{
			RV_ZoneShape authoredShape;
			bool valid = RV_ZoneAuthoringCompiler.TryBuildZoneShape(configurationHost, authoredShape);
			if (valid)
				valid = TryBuildVeilShape(m_sActiveZoneId, authoredShape, veil, shape, boundary);
			if (valid)
			{
				shape.BeginQuery();
				sourceSerial = shape.GetSnapshotSerial();
				valid = TryCompileReadySnapshot(shape, sourceSerial, snapshot);
			}
			if (!valid)
			{
				configuration.SelectOverrideHost(previousHost);
				PrintFormat("RV_PLAY_ZONE event=override_select_failed reason=invalid_rounded_shape overrideKey=%1 zoneId=%2",
					overrideKey, m_sActiveZoneId, level: LogLevel.ERROR);
				return false;
			}
		}
		if (m_sActiveOverrideKey == overrideKey && !shape)
			return true;
		m_sActiveOverrideKey = overrideKey;
		if (shape)
		{
			m_ZoneShape = shape;
			m_RulesBoundarySnapshot = boundary;
			m_ActiveVeil = veil;
			CommitSnapshot(shape, sourceSerial, snapshot, RV_EPlayZoneStatus.READY);
		}
		else
			NotifyRevision();
		return true;
	}

	string GetActiveZoneId()
	{
		return m_sActiveZoneId;
	}

	int GetRegisteredZoneIds(out notnull array<string> ids)
	{
		ids.Clear();
		array<IEntity> owners = {};
		CollectRequestedZoneOwners(owners);
		array<string> candidates = {};
		foreach (IEntity owner : owners)
		{
			string candidateId = RV_ZoneAuthoringCompiler.GetOwnerZoneId(owner);
			if (!candidateId.IsEmpty() && !candidates.Contains(candidateId))
				candidates.Insert(candidateId);
		}
		ClearZoneRegistry();
		foreach (string candidateId : candidates)
			BuildZoneRegistry(candidateId);
		foreach (string zoneId, IEntity entity : m_mZoneRegistry)
			ids.Insert(zoneId);
		ids.Sort();
		return ids.Count();
	}

	bool ConfigureAuthoredZones(notnull array<ref RV_CompiledZoneAuthoring> zones)
	{
		m_aRequestedZoneOwners = {};
		ClearZoneRegistry();
		foreach (RV_CompiledZoneAuthoring zone : zones)
		{
			if (!zone || !zone.m_ZoneEntity || zone.GetZoneId().IsEmpty())
				return false;
			IEntity owner = zone.m_ZoneEntity;
			if (!m_aRequestedZoneOwners.Contains(owner))
				m_aRequestedZoneOwners.Insert(owner);
			FindZoneRegistryCandidate(zone);
		}
		return m_aDuplicateZoneIds.IsEmpty() && m_mZoneRegistry.Count() == zones.Count();
	}

	// Startup dry run of SelectZoneById followed by SelectOverride: builds the
	// same shape, veil and snapshot for a registered zone with an optional
	// settings override host, without selecting or publishing anything. It also
	// checks the zone's own soft contact as a match would. readyShape is the
	// boundary the zone publishes when selected.
	bool ValidateZoneSelection(string zoneId, IEntity overrideHost, out RV_ZoneShape readyShape, out string failure)
	{
		failure = "";
		readyShape = null;
		IEntity authoredEntity;
		if (!TryFindRegisteredZone(zoneId, authoredEntity))
		{
			failure = "zone is not registered";
			return false;
		}
		RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(
			authoredEntity.FindComponent(RV_ZoneConfigurationComponent));
		IEntity previousHost;
		if (configuration)
		{
			previousHost = configuration.GetSelectedOverrideHost();
			if (!configuration.SelectOverrideHost(overrideHost))
			{
				failure = "invalid settings override host";
				return false;
			}
		}
		RV_ZoneShape authoredShape;
		RV_CompiledVeilDescriptor veil;
		RV_ZoneShape veilShape;
		RV_ZoneShape boundary;
		RV_ZoneShape snapshot;
		if (!RV_ZoneAuthoringCompiler.TryBuildZoneShape(authoredEntity, authoredShape))
			failure = "invalid zone shape";
		else if (!TryBuildVeilShape(zoneId, authoredShape, veil, veilShape, boundary))
			failure = "invalid veil";
		else
		{
			veilShape.BeginQuery();
			if (!TryCompileReadySnapshot(veilShape, veilShape.GetSnapshotSerial(), snapshot))
				failure = "snapshot rejected; see RV_PLAY_ZONE snapshot_rejected";
			else
				readyShape = snapshot;
		}
		// The curtain build stops on lift settings its width cannot hold,
		// leaving the wall without contact or collision.
		if (failure.IsEmpty() && configuration && readyShape && configuration.GetCurtainEnabled()
			&& configuration.GetOuterCurtainCollisionEnabled())
		{
			RV_OuterCurtainSettings outer = configuration.GetOuterCurtainSettings();
			if (outer.m_bSoftContactEnabled)
				outer.IsLiftValid(readyShape, configuration.GetOuterBounds() - configuration.GetInnerCurtainPositionOffset(), failure);
		}
		if (configuration)
			configuration.SelectOverrideHost(previousHost);
		if (!failure.IsEmpty())
			readyShape = null;
		return failure.IsEmpty();
	}

	// Transactional: a bad entry cannot publish a transient MISCONFIGURED revision.
	bool SelectZoneById(string zoneId)
	{
		if (zoneId.IsEmpty())
		{
			LogZoneSelectionFailure("empty_zone_id", zoneId);
			return false;
		}

		if (zoneId == m_sActiveZoneId && m_AuthoredZoneEntity
			&& !m_AuthoredZoneEntity.IsDeleted()
			&& m_eStatus == RV_EPlayZoneStatus.READY
			&& m_CurrentSnapshot && m_CurrentSnapshot.IsValid())
		{
			m_sLastZoneSelectionFailure = "";
			return true;
		}

		IEntity authoredEntity;
		if (!TryFindRegisteredZone(zoneId, authoredEntity))
		{
			// Before any zone registers: an init-order artifact, not a bad ID.
			if (m_mZoneRegistry.Count() == 0)
			{
				LogZoneSelectionFailure("registry_not_populated", zoneId, LogLevel.WARNING);
				return false;
			}

			LogZoneSelectionFailure("unknown_or_duplicate_zone_id", zoneId);
			return false;
		}

		RV_ZoneShape authoredShape;
		if (!RV_ZoneAuthoringCompiler.TryBuildZoneShape(authoredEntity, authoredShape))
		{
			BuildZoneRegistry(zoneId);
			if (!TryFindRegisteredZone(zoneId, authoredEntity)
				|| !RV_ZoneAuthoringCompiler.TryBuildZoneShape(authoredEntity, authoredShape))
			{
				LogZoneSelectionFailure("invalid_or_unavailable_shape", zoneId);
				return false;
			}
		}

		// The polygon is the rules boundary. The published veil is that
		// polygon cut by a compiled line modifier, or the polygon itself.
		RV_CompiledVeilDescriptor veil;
		RV_ZoneShape veilShape;
		RV_ZoneShape boundarySnapshot;
		if (!TryBuildVeilShape(zoneId, authoredShape, veil, veilShape, boundarySnapshot))
		{
			LogZoneSelectionFailure("invalid_veil", zoneId);
			return false;
		}

		veilShape.BeginQuery();
		int sourceSerial = veilShape.GetSnapshotSerial();
		RV_ZoneShape snapshot;
		if (!TryCompileReadySnapshot(veilShape, sourceSerial, snapshot))
		{
			LogZoneSelectionFailure("snapshot_rejected", zoneId);
			return false;
		}

		// Clear the previous zone's override before publishing the new zone.
		if (m_sActiveZoneId != zoneId)
			ResetSelectedOverride();
		m_AuthoredZoneEntity = authoredEntity;
		m_ZoneShape = veilShape;
		if (veil && veil.IsStraightWall())
			boundarySnapshot = null;
		m_RulesBoundarySnapshot = boundarySnapshot;
		m_ActiveVeil = veil;
		m_sActiveZoneId = zoneId;
		m_sLastZoneSelectionFailure = "";
		CommitSnapshot(veilShape, sourceSerial, snapshot, RV_EPlayZoneStatus.READY);
		return true;
	}

	// Freezes the polygon as the rules boundary and derives the veil the
	// zone starts with. Without a compiled descriptor, or without a line, the
	// veil is the polygon object itself.
	protected bool TryBuildVeilShape(
		string zoneId,
		notnull RV_ZoneShape boundary,
		out RV_CompiledVeilDescriptor veil,
		out RV_ZoneShape veilShape,
		out RV_ZoneShape boundarySnapshot)
	{
		veil = null;
		veilShape = boundary;
		boundary.BeginQuery();
		boundarySnapshot = boundary.CreateSnapshot();
		if (!boundarySnapshot || boundarySnapshot == boundary
			|| !boundarySnapshot.IsSnapshotReadOnly()
			|| !boundarySnapshot.IsValid())
		{
			return false;
		}
		if (!m_mZoneVeils.Find(zoneId, veil) || !veil)
			return true;
		IEntity owner;
		m_mZoneRegistry.Find(zoneId, owner);
		RV_ZonePolylineEntity polygon = RV_ZonePolylineEntity.Cast(owner);
		string failure;
		if (polygon && !veil.IsStraightWall() && polygon.GetCornerRoundness() != veil.m_fCornerRoundness)
		{
			// Keep the compiled arena descriptor immutable.
			RV_CompiledVeilDescriptor roundedVeil;
			if (!RV_ZoneAuthoringCompiler.BuildVeilDescriptor(owner,
				veil.m_LineEntity, veil.m_MotionEntity, roundedVeil, failure))
			{
				PrintFormat("RV_PLAY_ZONE event=veil_rejected zoneId=%1 reason=%2",
					zoneId, failure, level: LogLevel.ERROR);
				return false;
			}
			veil = roundedVeil;
		}
		if (!veil.HasLine())
			return true;

		RV_ZoneShape cut;
		if (!RV_VeilShapeEvaluator.BuildStaticVeil(veil, cut, failure))
		{
			PrintFormat(
				"RV_PLAY_ZONE event=veil_rejected zoneId=%1 reason=%2",
				zoneId,
				failure,
				level: LogLevel.ERROR
			);
			return false;
		}
		veilShape = cut;
		return true;
	}

	// Publishes the straight wall a path zone moves, at its authored start, with
	// the wall's own configuration. The path zone's motion moves it from here.
	bool SelectLinkedWall(notnull RV_CompiledVeilDescriptor wall, string zoneId)
	{
		RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(wall.m_MotionEntity);
		IEntity wallEntity;
		if (path)
			wallEntity = path.GetStraightWall();
		if (!wallEntity || !wallEntity.FindComponent(RV_ZoneConfigurationComponent))
		{
			LogZoneSelectionFailure("linked_wall_unavailable", zoneId);
			return false;
		}
		if (m_ActiveVeil == wall && m_sActiveZoneId == zoneId && m_AuthoredZoneEntity == wallEntity)
			return true;
		RV_ZoneStraightWall shape = new RV_ZoneStraightWall();
		wall.ConfigureStraightShape(shape);
		m_AuthoredZoneEntity = wallEntity;
		m_ActiveVeil = wall;
		m_RulesBoundarySnapshot = null;
		m_sActiveZoneId = zoneId;
		SetZoneShape(shape);
		return true;
	}

	protected void BumpReplication()
	{
		if (m_bReplicated)
			Replication.BumpMe();
	}

	protected bool IsWorldAuthored()
	{
		return !m_sAuthoredZoneId.IsEmpty();
	}

	int GetSnapshotSerial()
	{
		RefreshSnapshot();
		return m_iSnapshotSerial;
	}

	bool IsValid()
	{
		RefreshSnapshot();
		return IsRuntimeAvailable()
			&& m_eStatus == RV_EPlayZoneStatus.READY
			&& m_CurrentSnapshot
			&& m_CurrentSnapshot.IsValid();
	}

	// Readiness of the retained source is deliberately independent from the
	// runtime gate. Staging can therefore verify that the selected production
	// arena is still usable before publishing it again.
	protected bool HasReadySnapshot()
	{
		RefreshSnapshot();
		return m_eStatus == RV_EPlayZoneStatus.READY
			&& m_CurrentSnapshot
			&& m_CurrentSnapshot.IsValid();
	}

	protected bool CanAcquireCurrentSnapshot()
	{
		return IsRuntimeAvailable()
			|| (!m_bIsProxy && m_iRetainedQueryScopeDepth > 0);
	}

	protected void OnRuntimeAvailabilityReplicated()
	{
		if (!m_bIsProxy)
			return;

		NotifyRevision();
	}

	// Moves the serial before availability is read, so a revision withdrawn by
	// RejectPresentation publishes as CLEARED.
	protected void NotifyRevision()
	{
		m_iSnapshotSerial++;
		if (m_iSnapshotSerial <= 0)
			m_iSnapshotSerial = 1;

		RV_ZoneShape snapshot;
		RV_EPlayZoneStatus status = GetPublishedState(snapshot);
		if (m_OnChanged)
			m_OnChanged.Invoke(this, snapshot, m_iSnapshotSerial, status);
	}

	// What consumers see: an unavailable runtime reads as CLEARED with no shape.
	protected RV_EPlayZoneStatus GetPublishedState(out RV_ZoneShape snapshot)
	{
		snapshot = null;
		if (!IsRuntimeAvailable())
			return RV_EPlayZoneStatus.CLEARED;

		snapshot = m_CurrentSnapshot;
		return m_eStatus;
	}

	void SetZoneShape(RV_ZoneShape shape)
	{
		m_ZoneShape = shape;
		if (!shape)
		{
			CommitSnapshot(null, -1, null, RV_EPlayZoneStatus.CLEARED);
			return;
		}

		RefreshSnapshot();
	}

	// Polls the source once; a rejected non-null source is retried at the same serial.
	protected void RefreshSnapshot()
	{
		// The first query selects a manually authored zone. A zone still
		// loading then gets one retry on the next frame.
		if (IsWorldAuthored() && !m_ZoneShape
			&& (m_eStatus == RV_EPlayZoneStatus.UNINITIALIZED || m_eStatus == RV_EPlayZoneStatus.MISCONFIGURED))
		{
			ResolveWorldAuthoredZone();
			return;
		}

		RV_ZoneShape source = m_ZoneShape;
		int sourceSerial = -1;
		if (source)
		{
			source.BeginQuery();
			sourceSerial = source.GetSnapshotSerial();
		}

		if (m_LastObservedSource == source
			&& m_iLastSourceSnapshotSerial == sourceSerial
			&& m_eStatus != RV_EPlayZoneStatus.UNINITIALIZED
			&& (!source || m_eStatus != RV_EPlayZoneStatus.MISCONFIGURED))
		{
			return;
		}

		RV_ZoneShape snapshot;
		RV_EPlayZoneStatus status = RV_EPlayZoneStatus.CLEARED;
		if (source)
		{
			status = RV_EPlayZoneStatus.MISCONFIGURED;
			if (TryCompileReadySnapshot(source, sourceSerial, snapshot))
				status = RV_EPlayZoneStatus.READY;
		}
		if (status != RV_EPlayZoneStatus.READY)
			snapshot = null;

		CommitSnapshot(source, sourceSerial, snapshot, status);
	}

	protected bool TryCompileReadySnapshot(
		RV_ZoneShape source,
		int sourceSerial,
		out RV_ZoneShape snapshot)
	{
		snapshot = null;
		if (!source || !source.IsValid())
		{
			LogSnapshotRejection("source_invalid", source, sourceSerial);
			return false;
		}

		snapshot = source.CreateSnapshot();
		if (!snapshot)
		{
			LogSnapshotRejection("snapshot_unavailable", source, sourceSerial);
			return false;
		}
		if (snapshot == source)
		{
			LogSnapshotRejection("snapshot_not_detached", source, sourceSerial);
			snapshot = null;
			return false;
		}
		if (!snapshot.IsSnapshotReadOnly())
		{
			LogSnapshotRejection("snapshot_mutable", source, sourceSerial);
			snapshot = null;
			return false;
		}
		if (!snapshot.IsValid())
		{
			LogSnapshotRejection("snapshot_invalid", source, sourceSerial);
			snapshot = null;
			return false;
		}

		RV_EPlayableInteriorStatus interiorStatus =
			snapshot.GetPlayableInteriorStatus();
		if (interiorStatus == RV_EPlayableInteriorStatus.PRESENT)
			return true;

		if (interiorStatus == RV_EPlayableInteriorStatus.NONE)
		{
			LogSnapshotRejection("no_playable_interior", source, sourceSerial);
		}
		else
		{
			LogSnapshotRejection(
				"playable_interior_unverified",
				source,
				sourceSerial
			);
		}

		snapshot = null;
		return false;
	}

	protected void LogSnapshotRejection(
		string reason,
		RV_ZoneShape source,
		int sourceSerial)
	{
		if (m_SnapshotRejectionSource != source
			|| m_iSnapshotRejectionSourceSerial != sourceSerial)
		{
			m_SnapshotRejectionSource = source;
			m_iSnapshotRejectionSourceSerial = sourceSerial;
			m_aSnapshotRejectionReasons.Clear();
		}

		if (m_aSnapshotRejectionReasons.Find(reason) != -1)
			return;

		m_aSnapshotRejectionReasons.Insert(reason);

		string shapeName = "null";
		if (source)
			shapeName = source.GetDebugName();

		PrintFormat(
			"RV_PLAY_ZONE event=snapshot_rejected reason=%1 source=%2 sourceSerial=%3",
			reason,
			shapeName,
			sourceSerial,
			level: LogLevel.ERROR
		);
	}

	protected void ClearSnapshotRejectionDiagnostics()
	{
		m_SnapshotRejectionSource = null;
		m_iSnapshotRejectionSourceSerial = -1;
		m_aSnapshotRejectionReasons.Clear();
	}

	protected void ResetSelectedOverride()
	{
		// Read the retained entity directly: resolving a host can trigger zone
		// selection and would recurse while that selection is being committed.
		if (m_AuthoredZoneEntity && !m_AuthoredZoneEntity.IsDeleted())
		{
			RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(
				m_AuthoredZoneEntity.FindComponent(RV_ZoneConfigurationComponent));
			if (configuration)
				configuration.SelectOverrideHost(null);
		}
		m_sActiveOverrideKey = "";
	}

	protected void CommitUnavailable(RV_EPlayZoneStatus status)
	{
		ResetSelectedOverride();
		m_ZoneShape = null;
		m_RulesBoundarySnapshot = null;
		m_ActiveVeil = null;
		m_AuthoredZoneEntity = null;
		m_sActiveZoneId = "";
		CommitSnapshot(null, -1, null, status);
	}

	protected void CommitSnapshot(RV_ZoneShape source, int sourceSerial, RV_ZoneShape snapshot, RV_EPlayZoneStatus status)
	{
		if (!source || status != RV_EPlayZoneStatus.MISCONFIGURED)
			ClearSnapshotRejectionDiagnostics();

		if (m_LastObservedSource == source && m_iLastSourceSnapshotSerial == sourceSerial
			&& m_CurrentSnapshot == snapshot && m_eStatus == status)
		{
			return;
		}

		m_LastObservedSource = source;
		m_iLastSourceSnapshotSerial = sourceSerial;
		m_CurrentSnapshot = snapshot;
		m_eStatus = status;
		NotifyRevision();
	}

	protected bool ResolveWorldAuthoredZone()
	{
		if (!IsWorldAuthored())
			return true;
		if (m_sAuthoredZoneId == m_sFailedAuthoredZoneId)
			return false;
		IEntity authoredEntity;
		if (TryFindRegisteredZone(m_sAuthoredZoneId, authoredEntity) && SelectZoneById(m_sAuthoredZoneId))
			return true;
		m_sFailedAuthoredZoneId = m_sAuthoredZoneId;
		if (GetGame())
			GetGame().GetCallqueue().CallLater(RetryWorldAuthoredZone, 0, false);
		return false;
	}

	// A zone still missing after the world has loaded is not authored under this ID.
	protected void RetryWorldAuthoredZone()
	{
		if (m_ZoneShape || m_sFailedAuthoredZoneId != m_sAuthoredZoneId)
			return;
		IEntity authoredEntity;
		if (!TryFindRegisteredZone(m_sAuthoredZoneId, authoredEntity))
			LogZoneSelectionFailure("unknown_or_duplicate_zone_id", m_sAuthoredZoneId);
		else if (SelectZoneById(m_sAuthoredZoneId))
			m_sFailedAuthoredZoneId = "";
	}

	protected bool TryFindRegisteredZone(string zoneId, out IEntity entity)
	{
		entity = null;
		if (zoneId.IsEmpty() || m_aDuplicateZoneIds.Contains(zoneId))
			return false;

		if (m_mZoneRegistry.Find(zoneId, entity) && RV_ZoneAuthoringCompiler.GetOwnerZoneId(entity) == zoneId)
			return true;

		BuildZoneRegistry(zoneId);
		return !m_aDuplicateZoneIds.Contains(zoneId) && m_mZoneRegistry.Find(zoneId, entity)
			&& RV_ZoneAuthoringCompiler.GetOwnerZoneId(entity) == zoneId;
	}

	protected void CollectRequestedZoneOwners(notnull array<IEntity> owners)
	{
		owners.Clear();
		if (m_aRequestedZoneOwners)
		{
			foreach (IEntity owner : m_aRequestedZoneOwners)
			{
				if (owner && !owner.IsDeleted())
					owners.Insert(owner);
			}
			return;
		}
		if (GetGame())
			RV_ZoneAuthoringCompiler.CollectZoneOwners(GetGame().GetWorld(), owners);
	}

	protected void ClearZoneRegistry()
	{
		m_mZoneRegistry.Clear();
		m_mZoneVeils.Clear();
		m_aDuplicateZoneIds.Clear();
	}

	protected void BuildZoneRegistry(string zoneId)
	{
		m_mZoneRegistry.Remove(zoneId);
		m_mZoneVeils.Remove(zoneId);
		m_aDuplicateZoneIds.RemoveItem(zoneId);
		if (!GetGame() || !m_Owner)
			return;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return;

		array<IEntity> owners = {};
		CollectRequestedZoneOwners(owners);
		array<IEntity> requestedOwners = {};
		foreach (IEntity owner : owners)
		{
			if (RV_ZoneAuthoringCompiler.GetOwnerZoneId(owner) == zoneId)
				requestedOwners.Insert(owner);
		}
		if (requestedOwners.IsEmpty())
			return;
		array<ref RV_CompiledZoneAuthoring> compiledZones = {};
		string authoringFailure;
		if (!RV_ZoneAuthoringCompiler.CompileZones(world, requestedOwners, compiledZones, authoringFailure))
		{
			string rejection = string.Format("%1:%2", zoneId, authoringFailure);
			if (!m_aLoggedRegistryRejections.Contains(rejection))
			{
				m_aLoggedRegistryRejections.Insert(rejection);
				PrintFormat("RV_PLAY_ZONE event=zone_registry_rejected reason=authoring_compile detail=%1", authoringFailure,
					level: LogLevel.ERROR);
			}
			return;
		}
		foreach (RV_CompiledZoneAuthoring compiledZone : compiledZones)
		{
			if (compiledZone)
				FindZoneRegistryCandidate(compiledZone);
		}
	}

	protected void FindZoneRegistryCandidate(notnull RV_CompiledZoneAuthoring compiledZone)
	{
		IEntity entity = compiledZone.m_ZoneEntity;
		string zoneId = compiledZone.GetZoneId();
		if (zoneId.IsEmpty())
			return;

		RV_ZoneShape candidateShape;
		if (!RV_ZoneAuthoringCompiler.TryBuildZoneShape(entity, candidateShape))
			return;

		if (m_aDuplicateZoneIds.Contains(zoneId))
			return;

		IEntity existing;
		if (m_mZoneRegistry.Find(zoneId, existing))
		{
			// Query order is not a multiplayer identity contract. Reject the whole
			// duplicate ID instead of letting different peers keep different first
			// entities.
			m_mZoneRegistry.Remove(zoneId);
			m_mZoneVeils.Remove(zoneId);
			m_aDuplicateZoneIds.Insert(zoneId);
			if (!m_aLoggedDuplicateZoneIds.Contains(zoneId))
			{
				m_aLoggedDuplicateZoneIds.Insert(zoneId);
				PrintFormat("RV_PLAY_ZONE event=zone_registry_rejected reason=duplicate_zone_id zoneId=%1", zoneId,
					level: LogLevel.ERROR);
			}
			return;
		}

		m_mZoneRegistry.Set(zoneId, entity);
		if (compiledZone.m_Veil)
			m_mZoneVeils.Set(zoneId, compiledZone.m_Veil);
	}

	protected void LogZoneSelectionFailure(
		string reason,
		string zoneId,
		LogLevel level = LogLevel.ERROR)
	{
		string key = string.Format("%1:%2", reason, zoneId);
		if (key == m_sLastZoneSelectionFailure)
			return;

		m_sLastZoneSelectionFailure = key;
		PrintFormat(
			"RV_PLAY_ZONE event=zone_select_failed reason=%1 zoneId=%2 activeZoneId=%3 snapshot=%4",
			reason,
			zoneId,
			m_sActiveZoneId,
			m_iSnapshotSerial,
			level: level
		);
	}
}
