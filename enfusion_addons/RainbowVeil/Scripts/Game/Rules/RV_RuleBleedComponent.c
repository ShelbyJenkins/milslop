// Server-authoritative native bleeding driven by continuous boundary progress.
//
// RainbowVeil uses one central torso hit zone. The zone contribution is added
// to an existing combat bleed on that hit zone and removed on re-entry.

class RV_RuleBleedPlayerState
{
	IEntity Character;
	ref SCR_BleedingDamageEffect Effect;
	float BaselineDPS;
	float LastAppliedDPS = -1;
	bool Logged;
	bool CreatedByRule;

	void RV_RuleBleedPlayerState(IEntity character)
	{
		Character = character;
	}

	void Reset()
	{
		Effect = null;
		BaselineDPS = 0;
		LastAppliedDPS = -1;
		Logged = false;
		CreatedByRule = false;
	}

	// A combat wound changed the native effect while RainbowVeil was active.
	// Preserve its new rate as the non-zone baseline.
	void AdoptExternalDps(float epsilon)
	{
		if (Effect && LastAppliedDPS >= 0 && Math.AbsFloat(Effect.GetDPS() - LastAppliedDPS) > epsilon)
			BaselineDPS = Effect.GetDPS();
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Applies one native torso bleed scaled by continuous progress toward Outer Bounds")]
class RV_RuleBleedComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_RuleBleedComponent : RV_RuntimeRuleComponent
{
	protected static const float RV_BLEED_DPS_EPSILON = 0.0001;
	protected static const int RV_BLEED_MIN_TICK_MS = 100;

	protected int m_iTickIntervalMs;
	protected string m_sTorsoHitZone;
	protected ref map<int, ref RV_RuleBleedPlayerState> m_mPlayerStates = new map<int, ref RV_RuleBleedPlayerState>();

	override protected bool ShouldRunOnThisMachine()
	{
		return Replication.IsServer();
	}

	override protected string GetRuleLogTag()
	{
		return "RV_BLEED";
	}

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		RV_BleedSettings bleed = configuration.GetBleed();
		if (!bleed || !configuration.GetRulesEnabled() || !bleed.m_bBleedEnabled)
			return false;

		m_iTickIntervalMs = Math.Max(configuration.GetServerPlayerTickIntervalMs(), RV_BLEED_MIN_TICK_MS);
		m_sTorsoHitZone = bleed.m_sBleedTorsoHitZone;
		if (m_sTorsoHitZone.IsEmpty())
		{
			Print("RV_BLEED event=misconfigured reason=empty_torso_hit_zone", LogLevel.ERROR);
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

		PrintFormat("RV_BLEED event=ready torso=%1 tickMs=%2", m_sTorsoHitZone, m_iTickIntervalMs, level: LogLevel.DEBUG);
		return true;
	}

	override protected void StopRule(string reason)
	{
		ClearAllPlayerStates(reason);
	}

	override void OnServerPlayerBoundaryPass(RV_PlayerBoundaryPass pass)
	{
		if (!m_bMembershipRegistered || !m_bRunning)
			return;

		if (!pass || !pass.IsAvailable())
		{
			ClearAllPlayerStates("boundary_unavailable");
			return;
		}

		map<int, bool> observedPlayers = new map<int, bool>();
		for (int index = 0; index < pass.GetCount(); index++)
		{
			RV_PlayerBoundaryObservation observation = pass.Get(index);
			if (!observation)
				continue;

			int playerId = observation.GetPlayerId();
			observedPlayers.Set(playerId, true);
			if (observation.GetStatus() != RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY)
			{
				ClearPlayerState(playerId, "subject_unavailable");
				continue;
			}

			ChimeraCharacter character = ChimeraCharacter.Cast(observation.GetCharacter());
			if (!character || character.IsDeleted()
				|| (observation.HasLifeState() && observation.GetLifeState() == ECharacterLifeState.DEAD))
			{
				ClearPlayerState(playerId, "character_unavailable");
				continue;
			}

			if (!observation.IsOutside())
			{
				ClearPlayerState(playerId, "zone_reentered");
				continue;
			}

			float bleedRateFraction = Math.Clamp(observation.GetOutsideProgress01(), 0, 1);
			if (bleedRateFraction <= 0)
			{
				ClearPlayerState(playerId, "zero_boundary_progress");
				continue;
			}

			RV_RuleBleedPlayerState state;
			if (m_mPlayerStates.Contains(playerId))
			{
				state = m_mPlayerStates.Get(playerId);
				if (state && state.Character != character)
				{
					ClearPlayerState(playerId, "controlled_character_changed");
					state = null;
				}
			}
			if (!state)
			{
				state = new RV_RuleBleedPlayerState(character);
				m_mPlayerStates.Set(playerId, state);
			}

			ApplyBleed(playerId, character, state, observation, bleedRateFraction);
		}

		// A complete pass is also the cleanup backstop for any missing subject,
		// so a lost disconnect notification still releases the player's state.
		array<int> stalePlayerIds = {};
		foreach (int trackedPlayerId, RV_RuleBleedPlayerState trackedState : m_mPlayerStates)
		{
			if (!observedPlayers.Contains(trackedPlayerId))
				stalePlayerIds.Insert(trackedPlayerId);
		}
		foreach (int stalePlayerId : stalePlayerIds)
			ClearPlayerState(stalePlayerId, "player_not_in_membership_batch");
	}

	protected void ApplyBleed(int playerId, ChimeraCharacter character, RV_RuleBleedPlayerState state,
		RV_PlayerBoundaryObservation observation, float bleedRateFraction)
	{
		SCR_CharacterDamageManagerComponent damageManager;
		SCR_CharacterHitZone torso = ResolveTorso(character, damageManager);
		if (!damageManager)
		{
			ClearPlayerState(playerId, "missing_damage_manager");
			return;
		}

		if (!torso || torso.IsProxy())
		{
			ClearPlayerState(playerId, "missing_authority_torso_hit_zone");
			return;
		}

		SCR_BleedingDamageEffect currentEffect = FindBleedEffect(damageManager, torso);
		if (state.Effect && currentEffect != state.Effect)
			state.Reset();

		if (!state.Effect && currentEffect)
		{
			state.Effect = currentEffect;
			state.BaselineDPS = currentEffect.GetDPS();
			state.LastAppliedDPS = currentEffect.GetDPS();
			state.CreatedByRule = false;
		}
		else
		{
			state.AdoptExternalDps(RV_BLEED_DPS_EPSILON);
		}

		float zoneRate = torso.GetMaxBleedingRate() * bleedRateFraction;
		float appliedDPS = Math.Max(state.BaselineDPS, 0) + zoneRate;
		if (!state.Effect)
		{
			state.Effect = CreateBleedEffect(damageManager, torso, character, appliedDPS);
			state.CreatedByRule = state.Effect != null;
			state.BaselineDPS = 0;
		}

		if (!state.Effect)
		{
			ClearPlayerState(playerId, "native_effect_creation_failed");
			return;
		}

		RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
		state.Effect.SetDPS(appliedDPS);
		state.LastAppliedDPS = appliedDPS;
		if (state.Logged)
			return;

		state.Logged = true;
		PrintFormat("RV_BLEED event=applied player=%1 outsideDistance=%2 percentage=%3 zoneDps=%4 baselineDps=%5 appliedDps=%6 snapshot=%7",
			playerId, observation.GetOutsideDistance(), observation.GetOutsideProgress01() * 100, zoneRate,
			state.BaselineDPS, appliedDPS, observation.GetSnapshotSerial(), level: LogLevel.DEBUG);
	}

	protected SCR_CharacterHitZone ResolveTorso(IEntity character,
		out SCR_CharacterDamageManagerComponent damageManager)
	{
		damageManager = SCR_CharacterDamageManagerComponent.Cast(
			character.FindComponent(SCR_CharacterDamageManagerComponent));
		if (!damageManager)
			return null;

		return SCR_CharacterHitZone.Cast(damageManager.GetHitZoneByName(m_sTorsoHitZone));
	}

	protected SCR_BleedingDamageEffect CreateBleedEffect(SCR_CharacterDamageManagerComponent damageManager,
		SCR_CharacterHitZone torso, IEntity character, float dps)
	{
		SCR_BleedingDamageEffect requestedEffect = new SCR_BleedingDamageEffect();
		if (torso.GetNumColliderDescriptors() > 0)
			requestedEffect.m_iColliderDescriptorIndex = 0;

		requestedEffect.SetDPS(dps);
		requestedEffect.SetMaxDuration(0);
		requestedEffect.SetDamageType(EDamageType.BLEEDING);
		requestedEffect.SetAffectedHitZone(torso);
		requestedEffect.SetInstigator(Instigator.CreateInstigator(character));
		RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
		damageManager.AddDamageEffect(requestedEffect);

		// AddDamageEffect stores a clone, not requestedEffect itself.
		return FindBleedEffect(damageManager, torso);
	}

	protected SCR_BleedingDamageEffect FindBleedEffect(SCR_CharacterDamageManagerComponent damageManager,
		SCR_CharacterHitZone torso)
	{
		array<ref SCR_PersistentDamageEffect> effects = {};
		damageManager.FindAllDamageEffectsOfTypeOnHitZone(SCR_BleedingDamageEffect, torso, effects);
		if (effects.IsEmpty())
			return null;

		return SCR_BleedingDamageEffect.Cast(effects[0]);
	}

	protected void ClearPlayerState(int playerId, string reason)
	{
		if (!m_mPlayerStates.Contains(playerId))
			return;

		RV_RuleBleedPlayerState state = m_mPlayerStates.Get(playerId);
		m_mPlayerStates.Remove(playerId);
		if (!state)
			return;

		RestoreBaseline(state);
		PrintFormat("RV_BLEED event=cleared player=%1 reason=%2 baselineDps=%3", playerId, reason, state.BaselineDPS, level: LogLevel.DEBUG);
	}

	protected void ClearAllPlayerStates(string reason)
	{
		array<int> playerIds = {};
		foreach (int playerId, RV_RuleBleedPlayerState state : m_mPlayerStates)
			playerIds.Insert(playerId);

		foreach (int playerId : playerIds)
			ClearPlayerState(playerId, reason);
	}

	protected void RestoreBaseline(RV_RuleBleedPlayerState state)
	{
		if (!state || !state.Character || state.Character.IsDeleted())
			return;

		SCR_CharacterDamageManagerComponent damageManager;
		SCR_CharacterHitZone torso = ResolveTorso(state.Character, damageManager);
		if (!torso)
			return;

		SCR_BleedingDamageEffect currentEffect = FindBleedEffect(damageManager, torso);
		if (!currentEffect || currentEffect != state.Effect)
			return;

		state.AdoptExternalDps(RV_BLEED_DPS_EPSILON);
		if (state.CreatedByRule && state.BaselineDPS <= RV_BLEED_DPS_EPSILON)
		{
			RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
			damageManager.TerminateDamageEffect(currentEffect);
			return;
		}

		RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
		currentEffect.SetDPS(state.BaselineDPS);
	}
}
