// Client-local progressive vision darkening driven by signed boundary
// percentage. The authored start and end percentages define a linear strength
// window independent of every other rule.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Darkens local vision across an authored signed percentage window")]
class RV_RuleVisionDarkeningComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_RuleVisionDarkeningComponent : RV_RuntimeRuleComponent
{
	protected static const int RV_VISION_MIN_TICK_MS = 16;
	protected static const float RV_VISION_EFFECT_EPSILON = 0.001;
	protected static const int RV_VISION_BLACKOUT_Z_ORDER = 1000;

	protected int m_iTickIntervalMs;
	protected float m_fStartPercentage;
	protected float m_fEndPercentage;
	protected float m_fEarlyOpacity;
	protected float m_fMidpointOpacity;
	protected float m_fMaximumOpacity;
	protected bool m_bExposureAdjustmentEnabled;
	protected float m_fMaximumDarknessEV;
	protected ResourceName m_rBlackoutLayout;

	protected bool m_bExposureAdjustmentApplied;
	protected Widget m_wBlackoutRoot;
	protected float m_fAppliedBlackoutOpacity;
	protected bool m_bBlackoutCreateFailureLogged;
	protected int m_iAppliedCameraId = -1;
	protected int m_iLastLoggedState = -1;

	override protected bool ShouldRunOnThisMachine()
	{
		return !System.IsConsoleApp();
	}

	override protected string GetRuleLogTag()
	{
		return "RV_VISION_DARKENING";
	}

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		RV_VisionDarkeningSettings vision = configuration.GetVisionDarkening();
		if (!vision || !configuration.GetRulesEnabled() || !vision.m_bVisionDarkeningEnabled)
			return false;

		m_rBlackoutLayout = vision.m_rVisionDarkeningBlackoutLayout;
		m_iTickIntervalMs = Math.Max(configuration.GetLocalTickIntervalMs(), RV_VISION_MIN_TICK_MS);
		m_fStartPercentage = vision.m_fVisionDarkeningStartPercentage;
		m_fEndPercentage = vision.m_fVisionDarkeningEndPercentage;
		m_fEarlyOpacity = vision.m_fVisionDarkeningEarlyOpacity;
		m_fMidpointOpacity = vision.m_fVisionDarkeningMidpointOpacity;
		m_fMaximumOpacity = vision.m_fVisionDarkeningMaximumOpacity;
		m_bExposureAdjustmentEnabled = vision.m_bVisionDarkeningExposureAdjustmentEnabled;
		m_fMaximumDarknessEV = vision.m_fVisionDarkeningMaximumEV;
		if (m_fStartPercentage < -100 || m_fStartPercentage > 100 || m_fEndPercentage < -100 || m_fEndPercentage > 100
			|| m_fEndPercentage <= m_fStartPercentage)
		{
			Print("RV_VISION_DARKENING event=misconfigured reason=invalid_percentage_window", LogLevel.ERROR);
			return false;
		}

		if (m_rBlackoutLayout == "")
		{
			Print("RV_VISION_DARKENING event=misconfigured reason=missing_blackout_layout", LogLevel.ERROR);
			return false;
		}

		if (m_fMaximumOpacity < 0.001 || m_fMaximumOpacity > 0.997)
		{
			Print("RV_VISION_DARKENING event=misconfigured reason=invalid_maximum_opacity", LogLevel.ERROR);
			return false;
		}

		if (m_fEarlyOpacity < 0 || m_fEarlyOpacity >= m_fMidpointOpacity)
		{
			Print("RV_VISION_DARKENING event=misconfigured reason=invalid_early_opacity", LogLevel.ERROR);
			return false;
		}

		if (m_fMidpointOpacity < 0.001 || m_fMidpointOpacity >= m_fMaximumOpacity)
		{
			Print("RV_VISION_DARKENING event=misconfigured reason=invalid_midpoint_opacity", LogLevel.ERROR);
			return false;
		}

		return true;
	}

	override protected bool StartRule(out string retryReason)
	{
		if (!ResolveMembership(retryReason))
			return false;

		if (!RegisterMembershipConsumer(RV_ERuleMembershipLane.LOCAL, m_iTickIntervalMs))
		{
			retryReason = "membership_service_unavailable";
			return false;
		}

		EnsureBlackoutWidget();
		PrintFormat("RV_VISION_DARKENING event=started tickMs=%1 startPercentage=%2 endPercentage=%3 earlyOpacity=%4 midpointOpacity=%5 maximumOpacity=%6 maxEV=%7 exclusiveEV=%8 attempts=%9",
			m_iTickIntervalMs, m_fStartPercentage, m_fEndPercentage, m_fEarlyOpacity, m_fMidpointOpacity, m_fMaximumOpacity,
			m_fMaximumDarknessEV, m_bExposureAdjustmentEnabled, m_iStartupAttempts, level: LogLevel.DEBUG);
		return true;
	}

	override protected void StopRule(string reason)
	{
		m_iLastLoggedState = -1;
		RestoreVision();
		RemoveBlackoutWidget();
		m_bBlackoutCreateFailureLogged = false;
	}

	override void OnLocalBoundaryObservation(RV_LocalBoundaryObservation observation)
	{
		if (!m_bMembershipRegistered || !m_bRunning)
			return;

		if (!observation || !observation.IsAvailable() || !observation.GetEffectiveEntity()
			|| (observation.HasLifeState() && observation.GetLifeState() == ECharacterLifeState.DEAD))
		{
			RestoreVision();
			return;
		}

		float percentage = observation.GetSignedPercentage();
		float strength = ResolveStrength(percentage, m_fStartPercentage, m_fEndPercentage, -100);
		ApplyVision(strength, percentage, observation.GetSignedDistance(), observation.GetSnapshotSerial());
	}

	static float ResolveExposureEV(float strength, float maximumDarknessEV)
	{
		return Math.Lerp(0, maximumDarknessEV, Math.Clamp(strength, 0, 1));
	}

	static float ResolveVisualStrength(float strength, float earlyOpacity, float midpointOpacity, float maximumOpacity)
	{
		float positionStrength = Math.Clamp(strength, 0, 1);
		if (positionStrength <= 0)
			return 0;

		float maximum = Math.Clamp(maximumOpacity, 0.001, 0.997);
		if (positionStrength >= 1)
			return maximum;

		float midpoint = Math.Clamp(midpointOpacity, 0.001, maximum);
		float early = Math.Clamp(earlyOpacity, 0, midpoint);
		if (positionStrength <= 0.25)
			return Math.Lerp(0, early, positionStrength * 4);
		if (positionStrength <= 0.5)
			return Math.Lerp(early, midpoint, (positionStrength - 0.25) * 4);
		return Math.Lerp(midpoint, maximum, (positionStrength - 0.5) * 2);
	}

	protected void ApplyVision(float strength, float percentage, float signedDistance, int snapshotSerial)
	{
		BaseWorld world = m_Owner.GetWorld();
		if (!world)
			return;

		int cameraId = world.GetCurrentCameraId();
		if (cameraId < 0)
		{
			RestoreVision();
			return;
		}

		if (m_iAppliedCameraId >= 0 && m_iAppliedCameraId != cameraId)
			RestoreVision();

		strength = Math.Clamp(strength, 0, 1);
		float visualStrength = ResolveVisualStrength(strength, m_fEarlyOpacity, m_fMidpointOpacity, m_fMaximumOpacity);
		bool active = false;
		if (visualStrength <= RV_VISION_EFFECT_EPSILON)
		{
			RestoreVision();
		}
		else
		{
			active = true;
			m_iAppliedCameraId = cameraId;
			if (m_bExposureAdjustmentEnabled)
			{
				float ev = ResolveExposureEV(visualStrength / m_fMaximumOpacity, m_fMaximumDarknessEV);
				RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
				world.AdjustCameraEV(cameraId, ev);
				m_bExposureAdjustmentApplied = true;
			}
			EnsureBlackoutWidget();
			ApplyBlackout(visualStrength);
		}

		int state = 0;
		if (active)
			state = 1;
		if (state == m_iLastLoggedState)
			return;

		m_iLastLoggedState = state;
		PrintFormat("RV_VISION_DARKENING event=state_changed active=%1 signedPercentage=%2 strength=%3 startPercentage=%4 endPercentage=%5 signedDistance=%6 cameraId=%7 snapshot=%8",
			active, percentage, strength, m_fStartPercentage, m_fEndPercentage, signedDistance, cameraId, snapshotSerial, level: LogLevel.DEBUG);
	}

	protected void RestoreVision()
	{
		if (m_Owner && m_iAppliedCameraId >= 0 && m_bExposureAdjustmentApplied)
		{
			BaseWorld world = m_Owner.GetWorld();
			if (world)
			{
				RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
				world.AdjustCameraEV(m_iAppliedCameraId, 0);
			}
		}

		ApplyBlackout(0);
		m_bExposureAdjustmentApplied = false;
		m_iAppliedCameraId = -1;
	}

	protected void EnsureBlackoutWidget()
	{
		if (m_wBlackoutRoot || !GetGame())
			return;

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return;

		m_wBlackoutRoot = workspace.CreateWidgets(m_rBlackoutLayout);
		if (!m_wBlackoutRoot)
		{
			if (!m_bBlackoutCreateFailureLogged)
			{
				PrintFormat("RV_VISION_DARKENING event=blackout_widget_failed layout=%1", m_rBlackoutLayout, level: LogLevel.ERROR);
				m_bBlackoutCreateFailureLogged = true;
			}
			return;
		}

		m_wBlackoutRoot.SetOpacity(0);
		m_fAppliedBlackoutOpacity = 0;
		m_wBlackoutRoot.SetZOrder(RV_VISION_BLACKOUT_Z_ORDER);
		Print("RV_VISION_DARKENING event=blackout_widget_ready", LogLevel.DEBUG);
	}

	protected void ApplyBlackout(float opacity)
	{
		float clamped = Math.Clamp(opacity, 0, 1);
		if (!m_wBlackoutRoot || clamped == m_fAppliedBlackoutOpacity)
			return;

		RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
		m_wBlackoutRoot.SetOpacity(clamped);
		m_fAppliedBlackoutOpacity = clamped;
	}

	protected void RemoveBlackoutWidget()
	{
		if (!m_wBlackoutRoot)
			return;

		m_wBlackoutRoot.RemoveFromHierarchy();
		m_wBlackoutRoot = null;
	}
}
