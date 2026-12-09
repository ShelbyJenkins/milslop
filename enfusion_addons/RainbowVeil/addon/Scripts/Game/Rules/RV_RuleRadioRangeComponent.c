// Server-authoritative carried-radio range fade driven by the unified boundary
// percentage. Every transceiver's original range is snapshotted once and
// restored below the authored window, on re-entry, death, inventory removal,
// disconnect, or teardown.

class RV_RadioRangeState
{
	static const float RV_EXTERNAL_RANGE_EPSILON = 0.0001;

	IEntity RadioEntity;
	BaseRadioComponent Radio;
	ref array<float> OriginalRanges = {};
	ref array<float> LastAppliedRanges = {};
	ref array<bool> HasAppliedRanges = {};
	bool ObservedActive;

	void RV_RadioRangeState(IEntity radioEntity, BaseRadioComponent radio)
	{
		RadioEntity = radioEntity;
		Radio = radio;

		int count = radio.TransceiversCount();
		for (int index = 0; index < count; index++)
		{
			float range = 1;
			BaseTransceiver transceiver = radio.GetTransceiver(index);
			if (transceiver)
				range = transceiver.GetRange();
			OriginalRanges.Insert(range);
			LastAppliedRanges.Insert(range);
			HasAppliedRanges.Insert(false);
		}
	}

	static float ResolveObservedBaseline(float baselineRange, float currentRange, float lastAppliedRange,
		bool hasAppliedRange)
	{
		if (hasAppliedRange && Math.AbsFloat(currentRange - lastAppliedRange) > RV_EXTERNAL_RANGE_EPSILON)
			return currentRange;

		return baselineRange;
	}

	bool IsUsable()
	{
		return RadioEntity && !RadioEntity.IsDeleted() && Radio && !OriginalRanges.IsEmpty();
	}

	void Restore()
	{
		if (!IsUsable())
			return;

		int count = Math.Min(Radio.TransceiversCount(), OriginalRanges.Count());
		for (int index = 0; index < count; index++)
		{
			BaseTransceiver transceiver = Radio.GetTransceiver(index);
			if (!transceiver)
				continue;

			OriginalRanges[index] = ResolveObservedBaseline(OriginalRanges[index], transceiver.GetRange(),
				LastAppliedRanges[index], HasAppliedRanges[index]);
			RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
			transceiver.SetRange(OriginalRanges[index]);
		}
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Reduces carried-radio transmission range across an authored Outer Bounds percentage window")]
class RV_RuleRadioRangeComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_RuleRadioRangeComponent : RV_RuntimeRuleComponent
{
	protected static const int RV_RADIO_MIN_TICK_MS = 100;

	protected int m_iTickIntervalMs;
	protected float m_fStartPercentage;
	protected float m_fEndPercentage;
	protected float m_fMinimumRange;
	protected ref array<ref RV_RadioRangeState> m_aStates = {};
	// With a path zone's moving wall a player can be in two zones: the first
	// to reduce a radio keeps it until it restores it.
	protected static ref map<IEntity, RV_RuleRadioRangeComponent> s_mRadioOwners = new map<IEntity, RV_RuleRadioRangeComponent>();

	override protected bool ShouldRunOnThisMachine()
	{
		return Replication.IsServer();
	}

	override protected string GetRuleLogTag()
	{
		return "RV_RADIO_RANGE";
	}

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		RV_RadioRangeSettings radio = configuration.GetRadioRange();
		if (!radio || !configuration.GetRulesEnabled() || !radio.m_bRadioRangeEnabled)
			return false;

		m_iTickIntervalMs = Math.Max(configuration.GetServerPlayerTickIntervalMs(), RV_RADIO_MIN_TICK_MS);
		m_fStartPercentage = radio.m_fRadioRangeStartPercentage;
		m_fEndPercentage = radio.m_fRadioRangeEndPercentage;
		m_fMinimumRange = radio.m_fRadioMinimumRange;
		if (m_fStartPercentage < 0 || m_fStartPercentage > 100 || m_fEndPercentage < 0 || m_fEndPercentage > 100
			|| m_fEndPercentage <= m_fStartPercentage)
		{
			Print("RV_RADIO_RANGE event=misconfigured reason=invalid_percentage_window", LogLevel.ERROR);
			return false;
		}

		if (m_fMinimumRange < 1)
		{
			Print("RV_RADIO_RANGE event=misconfigured reason=minimum_range_below_engine_floor", LogLevel.ERROR);
			return false;
		}

		return true;
	}

	override protected bool StartRule(out string retryReason)
	{
		if (!ResolveMembership(retryReason))
			return false;

		if (!RegisterMembershipConsumer(RV_ERuleMembershipLane.SERVER_PLAYER, m_iTickIntervalMs))
		{
			retryReason = "membership_service_unavailable";
			return false;
		}

		return true;
	}

	override protected void StopRule(string reason)
	{
		RestoreAll();
	}

	override void OnServerPlayerBoundaryPass(RV_PlayerBoundaryPass pass)
	{
		if (!m_bMembershipRegistered || !m_bRunning)
			return;

		foreach (RV_RadioRangeState state : m_aStates)
		{
			if (state)
				state.ObservedActive = false;
		}

		if (!pass || !pass.IsAvailable())
		{
			RestoreAll();
			return;
		}

		for (int index = 0; index < pass.GetCount(); index++)
		{
			RV_PlayerBoundaryObservation observation = pass.Get(index);
			if (!observation || observation.GetStatus() != RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY)
				continue;

			ChimeraCharacter character = ChimeraCharacter.Cast(observation.GetCharacter());
			if (!character || character.IsDeleted()
				|| (observation.HasLifeState() && observation.GetLifeState() == ECharacterLifeState.DEAD)
				|| !observation.IsOutside())
				continue;

			float percentage = observation.GetOutsideProgress01() * 100;
			float strength = ResolveStrength(percentage, m_fStartPercentage, m_fEndPercentage);
			if (strength <= 0)
				continue;

			InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(
				character.FindComponent(InventoryStorageManagerComponent));
			if (!inventory)
				continue;

			array<IEntity> items = {};
			inventory.GetItems(items, EStoragePurpose.PURPOSE_ANY);
			foreach (IEntity item : items)
			{
				if (!item || item.IsDeleted())
					continue;

				BaseRadioComponent radio = BaseRadioComponent.Cast(item.FindComponent(BaseRadioComponent));
				if (!radio)
					continue;

				ApplyRadio(item, radio, strength);
			}
		}

		for (int stateIndex = m_aStates.Count() - 1; stateIndex >= 0; stateIndex--)
		{
			RV_RadioRangeState state = m_aStates[stateIndex];
			if (state && state.ObservedActive)
				continue;

			if (state)
				Release(state);
			m_aStates.Remove(stateIndex);
		}
	}

	static float ResolveRange(float originalRange, float minimumRange, float strength)
	{
		if (originalRange <= 0)
			return originalRange;

		float effectiveMinimum = Math.Min(Math.Max(minimumRange, 1), originalRange);
		return Math.Lerp(originalRange, effectiveMinimum, Math.Clamp(strength, 0, 1));
	}

	protected void ApplyRadio(IEntity radioEntity, BaseRadioComponent radio, float strength)
	{
		RV_RuleRadioRangeComponent owner = s_mRadioOwners.Get(radioEntity);
		if (owner && owner != this)
			return;
		RV_RadioRangeState state = FindState(radioEntity);
		if (!state)
		{
			state = new RV_RadioRangeState(radioEntity, radio);
			if (!state.IsUsable())
				return;

			m_aStates.Insert(state);
			s_mRadioOwners.Set(radioEntity, this);
		}

		state.ObservedActive = true;
		int count = Math.Min(radio.TransceiversCount(), state.OriginalRanges.Count());
		for (int index = 0; index < count; index++)
		{
			BaseTransceiver transceiver = radio.GetTransceiver(index);
			if (!transceiver)
				continue;

			state.OriginalRanges[index] = RV_RadioRangeState.ResolveObservedBaseline(state.OriginalRanges[index],
				transceiver.GetRange(), state.LastAppliedRanges[index], state.HasAppliedRanges[index]);
			RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
			transceiver.SetRange(ResolveRange(state.OriginalRanges[index], m_fMinimumRange, strength));
			state.LastAppliedRanges[index] = transceiver.GetRange();
			state.HasAppliedRanges[index] = true;
		}
	}

	protected RV_RadioRangeState FindState(IEntity radioEntity)
	{
		foreach (RV_RadioRangeState state : m_aStates)
		{
			if (state && state.RadioEntity == radioEntity)
				return state;
		}

		return null;
	}

	protected void RestoreAll()
	{
		foreach (RV_RadioRangeState state : m_aStates)
		{
			if (state)
				Release(state);
		}

		m_aStates.Clear();
	}

	protected void Release(notnull RV_RadioRangeState state)
	{
		state.Restore();
		if (s_mRadioOwners.Get(state.RadioEntity) == this)
			s_mRadioOwners.Remove(state.RadioEntity);
	}
}
