// Client-local chromatic aberration driven by signed boundary percentage.
// It reuses the native morphine shader pipeline.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Scales local chromatic aberration across an authored signed percentage window")]
class RV_RuleChromaticAberrationComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_RuleChromaticAberrationComponent : RV_RuntimeRuleComponent
{
	protected static const int RV_CHROMATIC_ABERRATION_MIN_TICK_MS = 16;
	protected static const float RV_CHROMATIC_ABERRATION_POWER_EPSILON = 0.00001;

	protected int m_iTickIntervalMs;
	protected float m_fStartPercentage;
	protected float m_fEndPercentage;
	protected float m_fMaximumChromAberPower;

	protected bool m_bChromaticAberrationApplied;
	protected int m_iLastLoggedState = -1;

	override protected bool ShouldRunOnThisMachine()
	{
		return !System.IsConsoleApp();
	}

	override protected string GetRuleLogTag()
	{
		return "RV_CHROMATIC_ABERRATION";
	}

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		RV_ChromaticAberrationSettings effects = configuration.GetChromaticAberration();
		if (!effects || !configuration.GetRulesEnabled() || !effects.m_bChromaticAberrationEnabled)
			return false;

		m_iTickIntervalMs = Math.Max(configuration.GetLocalTickIntervalMs(), RV_CHROMATIC_ABERRATION_MIN_TICK_MS);
		m_fStartPercentage = effects.m_fChromaticAberrationStartPercentage;
		m_fEndPercentage = effects.m_fChromaticAberrationEndPercentage;
		m_fMaximumChromAberPower = effects.m_fChromaticAberrationMaximumPower;
		if (m_fStartPercentage < -100 || m_fStartPercentage > 100 || m_fEndPercentage < -100 || m_fEndPercentage > 100
			|| m_fEndPercentage <= m_fStartPercentage)
		{
			Print("RV_CHROMATIC_ABERRATION event=misconfigured reason=invalid_percentage_window", LogLevel.ERROR);
			return false;
		}

		float nativeMaximum = SCR_RegenerationScreenEffect.RV_GetMaximumChromAberPower();
		if (m_fMaximumChromAberPower <= 0 || m_fMaximumChromAberPower > nativeMaximum)
		{
			PrintFormat("RV_CHROMATIC_ABERRATION event=misconfigured reason=invalid_chrom_aber_power maximum=%1", nativeMaximum,
				level: LogLevel.ERROR);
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

		PrintFormat("RV_CHROMATIC_ABERRATION event=started tickMs=%1 startPercentage=%2 endPercentage=%3 maximumChromAberPower=%4 attempts=%5",
			m_iTickIntervalMs, m_fStartPercentage, m_fEndPercentage, m_fMaximumChromAberPower, m_iStartupAttempts, level: LogLevel.DEBUG);
		return true;
	}

	override protected void StopRule(string reason)
	{
		m_iLastLoggedState = -1;
		RestoreEffects();
	}

	override void OnLocalBoundaryObservation(RV_LocalBoundaryObservation observation)
	{
		if (!m_bMembershipRegistered || !m_bRunning)
			return;

		if (!observation || !observation.IsAvailable() || !observation.GetEffectiveEntity()
			|| (observation.HasLifeState() && observation.GetLifeState() == ECharacterLifeState.DEAD))
		{
			RestoreEffects();
			return;
		}

		float percentage = observation.GetSignedPercentage();
		float strength = ResolveStrength(percentage, m_fStartPercentage, m_fEndPercentage, -100);
		float power = ResolveChromAberPower(strength, m_fMaximumChromAberPower);
		ApplyEffects(power, strength, percentage, observation.GetSignedDistance(), observation.GetSnapshotSerial());
	}

	static float ResolveChromAberPower(float strength, float maximumPower)
	{
		float maximum = Math.Clamp(maximumPower, 0, SCR_RegenerationScreenEffect.RV_GetMaximumChromAberPower());
		return Math.Clamp(strength, 0, 1) * maximum;
	}

	protected void ApplyEffects(float power, float strength, float percentage, float signedDistance, int snapshotSerial)
	{
		BaseWorld world = m_Owner.GetWorld();
		if (!world)
			return;

		int cameraId = world.GetCurrentCameraId();
		if (cameraId < 0)
		{
			RestoreEffects();
			return;
		}

		bool active = power > RV_CHROMATIC_ABERRATION_POWER_EPSILON;
		if (active)
		{
			RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
			SCR_RegenerationScreenEffect.RV_SetZoneChromAberPower(power);
			m_bChromaticAberrationApplied = true;
		}
		else
		{
			RestoreEffects();
			power = 0;
		}

		int state = 0;
		if (active)
			state = 1;
		if (state == m_iLastLoggedState)
			return;

		m_iLastLoggedState = state;
		PrintFormat("RV_CHROMATIC_ABERRATION event=state_changed active=%1 signedPercentage=%2 strength=%3 chromAberPower=%4 startPercentage=%5 endPercentage=%6 signedDistance=%7 cameraId=%8 snapshot=%9",
			active, percentage, strength, power, m_fStartPercentage, m_fEndPercentage, signedDistance, cameraId,
			snapshotSerial, level: LogLevel.DEBUG);
	}

	protected void RestoreEffects()
	{
		if (m_bChromaticAberrationApplied)
		{
			RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
			SCR_RegenerationScreenEffect.RV_SetZoneChromAberPower(0);
		}

		m_bChromaticAberrationApplied = false;
	}
}
