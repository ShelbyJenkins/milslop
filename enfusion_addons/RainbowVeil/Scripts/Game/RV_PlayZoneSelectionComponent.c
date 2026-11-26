// Synchronizes an externally selected authored zone. Playlist policy belongs
// to the caller; RainbowVeil owns only transactional activation and replica
// convergence for the requested stable ID.

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Applies and replicates externally selected authored play-zone IDs.")]
class RV_PlayZoneSelectionComponentClass : SCR_BaseGameModeComponentClass
{
}

class RV_PlayZoneSelectionComponent : SCR_BaseGameModeComponent
{
	protected static const int RV_SELECTION_APPLY_RETRY_MS = 250;
	protected static const int RV_SELECTION_APPLY_SLOW_RETRY_MS = 1000;
	protected static const int RV_SELECTION_FAST_RETRY_ATTEMPTS = 20;

	[RplProp(onRplName: "OnActiveZoneReplicated")]
	protected string m_sReplicatedActiveZoneId;

	[RplProp(onRplName: "OnActiveZoneReplicated")]
	protected string m_sReplicatedActiveOverrideKey;

	protected IEntity m_Owner;
	protected RV_PlayZoneComponent m_PlayZone;
	protected bool m_bIsProxy;
	protected bool m_bRunning;
	protected bool m_bProxyApplyScheduled;
	protected int m_iProxyApplyAttempts;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bIsProxy = replication && replication.IsProxy();
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		m_bRunning = true;
		ResolvePlayZone();
		if (m_bIsProxy)
			OnActiveZoneReplicated();
	}

	override void OnGameEnd()
	{
		m_bRunning = false;
		CancelProxyApply();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		m_bRunning = false;
		CancelProxyApply();
		m_PlayZone = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	bool SelectZoneById(string zoneId)
	{
		if (m_bIsProxy || zoneId.IsEmpty())
			return false;

		RV_PlayZoneComponent playZone = ResolvePlayZone();
		if (!playZone)
		{
			Print(
				"RV_PLAY_ZONE event=selection_failed reason=missing_provider",
				LogLevel.ERROR
			);
			return false;
		}

		if (!playZone.SelectZoneById(zoneId))
		{
			PrintFormat(
				"RV_PLAY_ZONE event=selection_failed reason=provider_rejected zoneId=%1 activeZoneId=%2 snapshot=%3",
				zoneId,
				playZone.GetActiveZoneId(),
				playZone.GetSnapshotSerial(),
				level: LogLevel.ERROR
			);
			return false;
		}

		bool replicatedIdentityChanged =
			m_sReplicatedActiveZoneId != zoneId;
		m_sReplicatedActiveZoneId = zoneId;
		if (replicatedIdentityChanged)
		{
			m_sReplicatedActiveOverrideKey = "";
			Replication.BumpMe();
		}

		PrintFormat(
			"RV_PLAY_ZONE event=selected zoneId=%1 snapshot=%2 replicated=%3",
			zoneId,
			playZone.GetSnapshotSerial(),
			replicatedIdentityChanged,
			level: LogLevel.DEBUG
		);
		return true;
	}

	// Applies one settings override host to the active zone for this match, or
	// clears it with an empty key and null host. Authority-only; the key is
	// replicated beside the zone selection and proxies resolve it through
	// RV_OverrideHostRegistry.
	bool SelectOverride(string overrideKey, IEntity host)
	{
		if (m_bIsProxy)
			return false;

		RV_PlayZoneComponent playZone = ResolvePlayZone();
		if (!playZone)
		{
			Print(
				"RV_PLAY_ZONE event=override_selection_failed reason=missing_provider",
				LogLevel.ERROR
			);
			return false;
		}
		if (!playZone.SelectOverride(overrideKey, host))
			return false;

		if (m_sReplicatedActiveOverrideKey != overrideKey)
		{
			m_sReplicatedActiveOverrideKey = overrideKey;
			Replication.BumpMe();
		}
		return true;
	}

	string GetActiveZoneId()
	{
		if (!m_sReplicatedActiveZoneId.IsEmpty())
			return m_sReplicatedActiveZoneId;

		RV_PlayZoneComponent playZone = ResolvePlayZone();
		if (playZone)
			return playZone.GetActiveZoneId();
		return "";
	}

	protected RV_PlayZoneComponent ResolvePlayZone()
	{
		if (m_PlayZone)
			return m_PlayZone;
		if (!m_Owner)
			return null;

		m_PlayZone = RV_PlayZoneComponent.Cast(
			m_Owner.FindComponent(RV_PlayZoneComponent)
		);
		return m_PlayZone;
	}

	protected void OnActiveZoneReplicated()
	{
		if (!m_bIsProxy || !m_bRunning
			|| m_sReplicatedActiveZoneId.IsEmpty())
		{
			return;
		}

		CancelProxyApply();
		TryApplyReplicatedZone();
	}

	protected void TryApplyReplicatedZone()
	{
		m_bProxyApplyScheduled = false;
		if (!m_bRunning || !m_bIsProxy || m_sReplicatedActiveZoneId.IsEmpty())
			return;

		RV_PlayZoneComponent playZone = ResolvePlayZone();
		if (playZone && playZone.SelectZoneById(m_sReplicatedActiveZoneId) && ApplyReplicatedOverride(playZone))
		{
			m_iProxyApplyAttempts = 0;
			PrintFormat("RV_PLAY_ZONE event=selection_replica_applied zoneId=%1 overrideKey=%2 snapshot=%3",
				m_sReplicatedActiveZoneId, m_sReplicatedActiveOverrideKey, playZone.GetSnapshotSerial(), level: LogLevel.DEBUG);
			return;
		}

		m_iProxyApplyAttempts++;
		if (m_iProxyApplyAttempts == 1 || m_iProxyApplyAttempts == RV_SELECTION_FAST_RETRY_ATTEMPTS)
		{
			PrintFormat("RV_PLAY_ZONE event=selection_replica_waiting zoneId=%1 attempts=%2 overrideKey=%3",
				m_sReplicatedActiveZoneId, m_iProxyApplyAttempts, m_sReplicatedActiveOverrideKey, level: LogLevel.WARNING);
		}
		ScheduleProxyApply();
	}

	// The override is subordinate to the zone, so it applies (or clears) only
	// after the zone converged. A key whose host the registered resolvers cannot
	// find yet keeps the retry loop alive.
	protected bool ApplyReplicatedOverride(notnull RV_PlayZoneComponent playZone)
	{
		if (playZone.GetActiveOverrideKey() == m_sReplicatedActiveOverrideKey)
			return true;

		IEntity host;
		if (!m_sReplicatedActiveOverrideKey.IsEmpty())
		{
			host = RV_OverrideHostRegistry.Resolve(m_Owner.GetWorld(), m_sReplicatedActiveZoneId, m_sReplicatedActiveOverrideKey);
			if (!host)
				return false;
		}
		return playZone.SelectOverride(m_sReplicatedActiveOverrideKey, host);
	}

	protected void ScheduleProxyApply()
	{
		if (m_bProxyApplyScheduled || !GetGame())
			return;

		int delay = RV_SELECTION_APPLY_RETRY_MS;
		if (m_iProxyApplyAttempts >= RV_SELECTION_FAST_RETRY_ATTEMPTS)
			delay = RV_SELECTION_APPLY_SLOW_RETRY_MS;
		m_bProxyApplyScheduled = true;
		GetGame().GetCallqueue().CallLater(
			TryApplyReplicatedZone,
			delay,
			false
		);
	}

	protected void CancelProxyApply()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryApplyReplicatedZone);
		m_bProxyApplyScheduled = false;
		m_iProxyApplyAttempts = 0;
	}
}
