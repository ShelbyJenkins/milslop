// Rules have an explicit startup seam so they can live on RV's local runtime
// entity without pretending it is a native game mode. RV_RuntimeComponent is
// the only thing that starts them: a rule placed directly on a game mode is
// never activated.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Base for an RV runtime rule")]
class RV_RuntimeRuleComponentClass : ScriptComponentClass
{
}

enum RV_ERuleMembershipLane
{
	LOCAL,
	SERVER_PLAYER,
	SERVER_VEHICLE
}

// The shared startup lifecycle: resolve the play zone, subscribe to its
// snapshots, configure, then start. A missing dependency retries with a
// bounded backoff, and every snapshot that is not motion restarts the rule.
// A rule opts in by overriding ShouldRunOnThisMachine.
class RV_RuntimeRuleComponent : ScriptComponent
{
	protected static const int RV_RULE_START_RETRY_MS = 250;
	protected static const int RV_RULE_START_RETRY_MAX_MS = 4000;

	protected IEntity m_Owner;
	protected RV_PlayZoneComponent m_PlayZone;
	protected RV_PlayZoneComponent m_SubscribedPlayZone;
	protected RV_ZoneMembershipComponent m_Membership;
	protected bool m_bRunning;
	protected bool m_bStartupPending;
	protected bool m_bMembershipRegistered;
	protected int m_iStartupAttempts;
	protected int m_iStartupRetryDelayMs = RV_RULE_START_RETRY_MS;
	protected string m_sStartupWaitReason;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
	}

	void OnGameModeStart()
	{
		if (!ShouldRunOnThisMachine() || m_bRunning || m_bStartupPending)
			return;

		m_bStartupPending = true;
		TryStartRule();
	}

	// Lifecycle hooks.
	protected bool ShouldRunOnThisMachine() { return false; }
	protected string GetRuleLogTag() { return "RV_RULE"; }
	// Reads the zone configuration. False stops startup without a retry.
	protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration) { return false; }
	// Starts the rule's work. On false, a non-empty retryReason retries and an
	// empty one stops startup.
	protected bool StartRule(out string retryReason) { return true; }
	// Undoes everything StartRule and the running rule built.
	protected void StopRule(string reason) {}
	protected bool ShouldRestartOnSnapshot(RV_PlayZoneComponent provider, RV_EPlayZoneStatus status)
	{
		return status != RV_EPlayZoneStatus.READY || !RV_VeilMotionComponent.IsMotionPublication(provider);
	}

	// Shared membership callbacks are intentionally empty. A rule opts into one
	// or more lanes by registering with RV_ZoneMembershipComponent and keeps all
	// effect-specific mapping, authority, and cleanup in its override.
	void OnLocalBoundaryObservation(RV_LocalBoundaryObservation observation)
	{
	}

	void OnServerPlayerBoundaryPass(RV_PlayerBoundaryPass pass)
	{
	}

	void OnServerVehicleBoundaryPass(RV_VehicleBoundaryPass pass)
	{
	}

	// Linear position of percentage across [start, end]; all three are first
	// clamped to [minimumPercentage, 100]. An empty window gives zero.
	static float ResolveStrength(float percentage, float startPercentage, float endPercentage, float minimumPercentage = 0)
	{
		float start = Math.Clamp(startPercentage, minimumPercentage, 100);
		float end = Math.Clamp(endPercentage, minimumPercentage, 100);
		if (end <= start)
			return 0;

		return Math.Clamp((Math.Clamp(percentage, minimumPercentage, 100) - start) / (end - start), 0, 1);
	}

	// For StartRule: false sets the retry reason.
	protected bool ResolveMembership(out string retryReason)
	{
		m_Membership = RV_ZoneMembershipComponent.Resolve(m_Owner);
		if (!m_Membership)
			retryReason = "membership_service_unavailable";
		return m_Membership != null;
	}

	// Membership dispatches a seed observation synchronously inside
	// registration, so the rule counts as running and registered for that call
	// and its handler applies the seed. A refusal rolls both back so startup can
	// retry. Call it as StartRule's last step that can fail.
	protected bool RegisterMembershipConsumer(RV_ERuleMembershipLane lane, int intervalMs)
	{
		m_bRunning = true;
		m_bMembershipRegistered = true;
		bool registered;
		if (lane == RV_ERuleMembershipLane.LOCAL)
			registered = m_Membership.RegisterLocalConsumer(this, intervalMs);
		else if (lane == RV_ERuleMembershipLane.SERVER_PLAYER)
			registered = m_Membership.RegisterServerPlayerConsumer(this, intervalMs);
		else
			registered = m_Membership.RegisterServerVehicleConsumer(this, intervalMs);

		if (!registered)
		{
			m_bRunning = false;
			m_bMembershipRegistered = false;
		}
		return registered;
	}

	protected void TryStartRule()
	{
		if (!m_bStartupPending || m_bRunning || !m_Owner || !GetGame())
			return;

		m_PlayZone = RV_BoundaryRuntime.ResolvePlayZone(m_Owner);
		if (!m_PlayZone)
		{
			ScheduleStartupRetry("missing_play_zone_provider");
			return;
		}
		SubscribeToPlayZone();

		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZone);
		if (!configuration)
		{
			ScheduleStartupRetry("missing_zone_configuration");
			return;
		}
		if (!ConfigureRule(configuration))
		{
			StopStartupRetry();
			return;
		}

		string retryReason;
		if (!StartRule(retryReason))
		{
			if (retryReason.IsEmpty())
				StopStartupRetry();
			else
				ScheduleStartupRetry(retryReason);
			return;
		}

		m_bRunning = true;
		StopStartupRetry();
	}

	protected void ScheduleStartupRetry(string reason)
	{
		if (!m_bStartupPending || m_bRunning || !m_Owner || !GetGame())
			return;

		m_iStartupAttempts++;
		if (reason != m_sStartupWaitReason)
		{
			m_sStartupWaitReason = reason;
			PrintFormat("%1 event=startup_deferred reason=%2", GetRuleLogTag(), reason, level: LogLevel.DEBUG);
		}

		GetGame().GetCallqueue().Remove(TryStartRule);
		GetGame().GetCallqueue().CallLater(TryStartRule, m_iStartupRetryDelayMs, false);
		m_iStartupRetryDelayMs = Math.Min(m_iStartupRetryDelayMs * 2, RV_RULE_START_RETRY_MAX_MS);
	}

	protected void StopStartupRetry()
	{
		m_bStartupPending = false;
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryStartRule);

		m_iStartupRetryDelayMs = RV_RULE_START_RETRY_MS;
		m_sStartupWaitReason = "";
	}

	protected void SubscribeToPlayZone()
	{
		if (m_SubscribedPlayZone == m_PlayZone)
			return;

		UnsubscribeFromPlayZone();
		m_PlayZone.GetOnSnapshotChanged().Insert(OnPlayZoneSnapshotChanged);
		m_SubscribedPlayZone = m_PlayZone;
	}

	protected void UnsubscribeFromPlayZone()
	{
		if (m_SubscribedPlayZone)
			m_SubscribedPlayZone.GetOnSnapshotChanged().Remove(OnPlayZoneSnapshotChanged);
		m_SubscribedPlayZone = null;
	}

	protected void OnPlayZoneSnapshotChanged(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int snapshotSerial, RV_EPlayZoneStatus status)
	{
		if (!m_Owner || provider != m_PlayZone || !ShouldRestartOnSnapshot(provider, status))
			return;

		PrintFormat("%1 event=zone_configuration_changed zoneId=%2 snapshot=%3 status=%4",
			GetRuleLogTag(), provider.GetActiveZoneId(), snapshotSerial, status, level: LogLevel.DEBUG);
		StopStartupRetry();
		StopRunning("zone_configuration_changed");
		m_bStartupPending = true;
		TryStartRule();
	}

	protected void StopRunning(string reason)
	{
		m_bRunning = false;
		if (m_bMembershipRegistered && m_Membership)
			m_Membership.UnregisterConsumer(this);
		m_bMembershipRegistered = false;
		StopRule(reason);
	}

	override void OnDelete(IEntity owner)
	{
		StopStartupRetry();
		StopRunning("component_deleted");
		UnsubscribeFromPlayZone();
		m_PlayZone = null;
		m_Membership = null;
		m_Owner = null;
		super.OnDelete(owner);
	}
}
