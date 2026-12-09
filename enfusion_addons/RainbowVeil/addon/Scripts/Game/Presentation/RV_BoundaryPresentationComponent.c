// Shared provider lifecycle of the curtain, its smoke and the markers: bind the
// active play-zone provider, follow its snapshots, apply the zone configuration
// and retry initialization with a bounded backoff. Call-queue and invoker
// targets live only here; subclasses override the hooks, never those targets.
class RV_BoundaryPresentationComponentClass : ScriptComponentClass
{
}

class RV_BoundaryPresentationComponent : ScriptComponent
{
	protected static const int RV_RETRY_MS = 500;
	protected static const int RV_RETRY_MAX_MS = 4000;
	protected static const int RV_CAPABILITY_CHECK_MS = 1000;

	// RV_BoundaryCurtainComponent is at Enforce's 256 KB class-variable cap and
	// inherited fields count: add no field here that the curtain lacks.
	protected IEntity m_Owner;
	protected RV_PlayZoneComponent m_PlayZoneProvider;
	protected ref RV_ZoneShape m_RuntimeShape;
	protected int m_iInitializeRetryDelayMs = RV_RETRY_MS;
	protected int m_iLastProviderSnapshotSerial = -1;
	protected bool m_bPresentationInitialized;
	protected bool m_bProviderConfigurationUnavailableLogged;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!CanRunPresentation(owner))
			return;

		m_Owner = owner;
		GetGame().GetCallqueue().CallLater(TryInitializePresentation, 100, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryInitializePresentation);
			GetGame().GetCallqueue().Remove(CheckPresentationCapability);
		}

		m_bPresentationInitialized = false;
		UnbindPlayZoneProvider();
		CancelPresentation();
		m_RuntimeShape = null;
		m_Owner = null;
		super.OnDelete(owner);
	}

	void RequestRebuild() {}

	// Lifecycle hooks.
	protected string GetPresentationLogTag() { return "RV_PRESENTATION"; }
	protected string GetMissingProviderReason() { return "missing_provider"; }
	protected string GetConfigurationUnavailableAction() { return "cleared_retrying"; }
	// A presentation that needs a local player never runs on a console app and
	// pauses while the player controller is missing.
	protected bool RequiresPlayerController() { return true; }
	// True starts initialization on a READY publication instead of at the next
	// retry, and backs off once per failed attempt.
	protected bool StartsOnReadyPublication() { return false; }
	protected bool IsPresentationStopped() { return false; }
	// Reads the resolved zone configuration; false treats it as unavailable.
	protected bool ApplyConfiguration(notnull RV_ZoneConfigurationComponent configuration) { return true; }
	// True when this READY snapshot needs no rebuild.
	protected bool TryTranslatePresentation(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int serial) { return false; }
	// A curtain also advances the gameplay contact plane on skipped visual frames.
	protected bool ShouldDeferMotionPresentation(RV_PlayZoneComponent provider)
	{
		return !RV_VeilMotionComponent.ShouldUpdateStraightWallVisuals(provider);
	}
	protected void ClearPresentation() {}
	// Drops pending rebuilds, then clears the built presentation.
	protected void CancelPresentation() {}
	// Runs before the full build path replaces m_RuntimeShape with this snapshot.
	protected void OnConfigurationApplied(RV_PlayZoneComponent provider, RV_ZoneShape snapshot) {}
	protected void OnSnapshotReady(int snapshotSerial) {}
	protected void OnPresentationCapabilityCheck() {}

	protected void OnPresentationInitialized()
	{
		SchedulePresentationCapabilityCheck();
		if (m_RuntimeShape && m_RuntimeShape.IsValid())
			RequestRebuild();
		else
			ClearPresentation();
	}

	protected void OnProviderCleared(int snapshotSerial)
	{
		CancelPresentation();
	}

	protected void OnConfigurationUnavailable(int snapshotSerial)
	{
		SuspendPresentation();
	}

	protected void OnProviderUnavailable(RV_EPlayZoneStatus status, int snapshotSerial)
	{
		SuspendPresentation();
	}

	protected bool CanRunPresentation(IEntity owner)
	{
		if (RequiresPlayerController() && System.IsConsoleApp())
			return false;

		return !RV_RuntimeComponent.IsManagedElsewhere(owner);
	}

	protected void TryInitializePresentation()
	{
		if (IsPresentationStopped() || !m_Owner || !GetGame() || !CanRunPresentation(m_Owner))
			return;

		RV_PlayZoneComponent provider = ResolvePlayZoneProvider();
		BindPlayZoneProvider(provider);
		if (!provider)
		{
			if (m_iInitializeRetryDelayMs == RV_RETRY_MS)
				PrintFormat("%1 event=initialization_deferred reason=%2", GetPresentationLogTag(), GetMissingProviderReason(),
					level: LogLevel.WARNING);
			SchedulePresentationInitializationRetry();
			return;
		}

		int previousSerial = m_iLastProviderSnapshotSerial;
		RV_ZoneShape snapshot;
		int snapshotSerial;
		RV_EPlayZoneStatus status;
		provider.GetSnapshotState(snapshot, snapshotSerial, status);
		OnPlayZoneSnapshotChanged(provider, snapshot, snapshotSerial, status);
		int handledSerial = snapshotSerial;
		provider.GetSnapshotState(snapshot, snapshotSerial, status);
		if (m_iLastProviderSnapshotSerial != snapshotSerial
			|| (status != RV_EPlayZoneStatus.READY && status != RV_EPlayZoneStatus.CLEARED))
		{
			m_bPresentationInitialized = false;
			// The handler's unavailable hooks already scheduled the retry for a serial it just handled.
			if (!StartsOnReadyPublication() || handledSerial == previousSerial || handledSerial != snapshotSerial)
				SchedulePresentationInitializationRetry();
			return;
		}

		if (RequiresPlayerController() && !GetGame().GetPlayerController())
		{
			PausePresentationForMissingController();
			return;
		}

		CancelPresentationInitializationRetry();
		m_bPresentationInitialized = true;
		OnPresentationInitialized();
	}

	protected void SchedulePresentationInitializationRetry()
	{
		if (IsPresentationStopped() || !m_Owner || !GetGame())
			return;

		GetGame().GetCallqueue().Remove(TryInitializePresentation);
		GetGame().GetCallqueue().CallLater(TryInitializePresentation, m_iInitializeRetryDelayMs, false);
		m_iInitializeRetryDelayMs = Math.Min(m_iInitializeRetryDelayMs * 2, RV_RETRY_MAX_MS);
	}

	protected void CancelPresentationInitializationRetry()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryInitializePresentation);

		m_iInitializeRetryDelayMs = RV_RETRY_MS;
	}

	protected void SchedulePresentationCapabilityCheck()
	{
		if (!m_bPresentationInitialized || !m_Owner || !GetGame())
			return;

		GetGame().GetCallqueue().Remove(CheckPresentationCapability);
		GetGame().GetCallqueue().CallLater(CheckPresentationCapability, RV_CAPABILITY_CHECK_MS, false);
	}

	protected void CheckPresentationCapability()
	{
		if (!m_bPresentationInitialized || !m_Owner || !GetGame())
			return;

		if (!GetGame().GetPlayerController())
		{
			PausePresentationForMissingController();
			return;
		}

		OnPresentationCapabilityCheck();
		SchedulePresentationCapabilityCheck();
	}

	protected void PausePresentationForMissingController()
	{
		bool wasInitialized = m_bPresentationInitialized;
		SuspendPresentation();
		if (wasInitialized)
			PrintFormat("%1 event=presentation_paused reason=missing_player_controller", GetPresentationLogTag(),
				level: LogLevel.WARNING);
	}

	protected void SuspendPresentation()
	{
		m_bPresentationInitialized = false;
		if (GetGame())
			GetGame().GetCallqueue().Remove(CheckPresentationCapability);
		CancelPresentation();
		SchedulePresentationInitializationRetry();
	}

	protected bool ApplyZoneConfiguration(RV_PlayZoneComponent provider)
	{
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, provider);
		if (!configuration)
		{
			if (!m_bProviderConfigurationUnavailableLogged)
			{
				PrintFormat("%1 event=configuration_unavailable action=%2", GetPresentationLogTag(),
					GetConfigurationUnavailableAction(), level: LogLevel.ERROR);
				m_bProviderConfigurationUnavailableLogged = true;
			}
			return false;
		}

		m_bProviderConfigurationUnavailableLogged = false;
		return ApplyConfiguration(configuration);
	}

	protected RV_PlayZoneComponent ResolvePlayZoneProvider()
	{
		if (m_PlayZoneProvider)
			return m_PlayZoneProvider;

		return RV_BoundaryRuntime.ResolvePlayZone(m_Owner);
	}

	protected void BindPlayZoneProvider(RV_PlayZoneComponent provider)
	{
		if (m_PlayZoneProvider == provider)
			return;

		UnbindPlayZoneProvider();
		// Provider serials are scoped to one provider instance. Never compare a
		// new provider's revision with presentation built by the prior authority.
		CancelPresentation();
		m_RuntimeShape = null;
		m_PlayZoneProvider = provider;
		if (m_PlayZoneProvider)
			m_PlayZoneProvider.GetOnSnapshotChanged().Insert(OnPlayZoneSnapshotChanged);
	}

	protected void UnbindPlayZoneProvider()
	{
		if (m_PlayZoneProvider)
			m_PlayZoneProvider.GetOnSnapshotChanged().Remove(OnPlayZoneSnapshotChanged);

		m_PlayZoneProvider = null;
		m_iLastProviderSnapshotSerial = -1;
		m_bProviderConfigurationUnavailableLogged = false;
	}

	protected void OnPlayZoneSnapshotChanged(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int snapshotSerial,
		RV_EPlayZoneStatus status)
	{
		if (provider != m_PlayZoneProvider || snapshotSerial == m_iLastProviderSnapshotSerial)
			return;

		RV_ZoneShape currentSnapshot;
		int currentSnapshotSerial;
		RV_EPlayZoneStatus currentStatus;
		provider.GetSnapshotState(currentSnapshot, currentSnapshotSerial, currentStatus);
		if (currentSnapshotSerial != snapshotSerial)
			return;
		snapshot = currentSnapshot;
		status = currentStatus;

		if (status == RV_EPlayZoneStatus.READY && m_bPresentationInitialized && ShouldDeferMotionPresentation(provider))
			return;

		if (status == RV_EPlayZoneStatus.READY && TryTranslatePresentation(provider, snapshot, snapshotSerial))
		{
			m_RuntimeShape = snapshot;
			m_iLastProviderSnapshotSerial = snapshotSerial;
			return;
		}

		if (status == RV_EPlayZoneStatus.CLEARED)
		{
			m_iLastProviderSnapshotSerial = snapshotSerial;
			m_RuntimeShape = null;
			OnProviderCleared(snapshotSerial);
			return;
		}

		bool hasConfiguration = ApplyZoneConfiguration(provider);
		provider.GetSnapshotState(currentSnapshot, currentSnapshotSerial, currentStatus);
		if (currentSnapshotSerial != snapshotSerial)
			return;
		snapshot = currentSnapshot;
		status = currentStatus;

		if (!hasConfiguration)
		{
			m_RuntimeShape = null;
			OnConfigurationUnavailable(snapshotSerial);
			return;
		}

		OnConfigurationApplied(provider, snapshot);
		m_iLastProviderSnapshotSerial = snapshotSerial;
		if (status != RV_EPlayZoneStatus.READY || !snapshot || !snapshot.IsValid())
		{
			m_RuntimeShape = null;
			OnProviderUnavailable(status, snapshotSerial);
			return;
		}

		m_RuntimeShape = snapshot;
		if (m_bPresentationInitialized)
		{
			CancelPresentationInitializationRetry();
			RequestRebuild();
			OnSnapshotReady(snapshotSerial);
		}
		else if (StartsOnReadyPublication() && GetGame())
		{
			// Queued rather than called: this handler also runs inside TryInitializePresentation.
			GetGame().GetCallqueue().Remove(TryInitializePresentation);
			GetGame().GetCallqueue().CallLater(TryInitializePresentation, 0, false);
		}
	}

	protected RV_ZoneShape AcquirePresentationShape()
	{
		if (m_RuntimeShape)
			m_RuntimeShape.BeginQuery();
		return m_RuntimeShape;
	}
}
