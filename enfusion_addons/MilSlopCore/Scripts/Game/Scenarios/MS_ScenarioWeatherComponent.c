[ComponentEditorProps(category: "GameScripted/Mil Slop/Scenario", description: "Runs native weather preset transitions in real live-match seconds, excluding warm-up.")]
class MS_ScenarioWeatherComponentClass : ScriptComponentClass
{
}

class MS_ScenarioWeatherComponent : ScriptComponent
{
	static const ResourceName SNOW_MATERIAL = "{4152AB276C814420}Materials/Weather/MS_Snow.emat";
	static const ResourceName SNOW_PREFAB = "{DCAF4AB457BB4D6A}Prefabs/Weather/MS_Snow.et";
	[RplProp()]
	protected vector m_vSnow;
	protected vector m_vSnowFrom, m_vSnowTarget;
	protected float m_fSnowStart, m_fSnowSeconds;
	protected bool m_bSnowTransition, m_bSnowRendererFailed;
	protected ref Material m_SnowMaterial;
	protected IEntity m_SnowEffect;
	protected static ref array<MS_ScenarioWeatherComponent> s_Controllers = {};
	protected TimeAndWeatherManagerEntity m_Manager;
	protected ref MS_ResolvedMatchWeather m_Weather;
	protected int m_iGeneration = -1;
	protected int m_iNextPeriod;
	protected float m_fStartedAt;
	protected bool m_bOwnsWindDirection;

	// Stored on the world controller so all arena bindings share one paused cycle.
	protected string m_sAutomaticState;
	protected string m_sAutomaticSnowState;
	protected float m_fAutomaticHoldHours;

	void SaveAutomaticWeather(TimeAndWeatherManagerEntity manager)
	{
		if (!m_sAutomaticState.IsEmpty() || !manager) return;
		BaseWeatherStateTransitionManager transitions = manager.GetTransitionManager();
		if (!transitions) return;
		WeatherStateTransitionNode node = transitions.GetCurrentStateTransitionNode();
		if (!node || node.IsLooping()) return;
		WeatherState state = transitions.GetCurrentState();
		float holdHours = transitions.GetTimeLeftUntilNextState() - node.GetTransitionDurationHours();
		if (node.IsTransitioning())
		{
			// Skip the interrupted blend and resume at its destination's chosen hold.
			state = transitions.GetNextState();
			holdHours = node.GetStateDurationHours();
		}
		if (!state) return;
		m_sAutomaticState = state.GetStateName();
		m_fAutomaticHoldHours = Math.Max(0.001, holdHours);
		PrintFormat("MS_WEATHER_AUTO event=paused state=%1 holdHours=%2", m_sAutomaticState, m_fAutomaticHoldHours, level: LogLevel.DEBUG);
	}

	bool ValidateAutomaticCatalog(TimeAndWeatherManagerEntity manager, out array<string> allowed, out string reason)
	{
		array<ResourceName> presets = {MS_MatchWeatherPresets.CLEAR, MS_MatchWeatherPresets.CLOUDY, MS_MatchWeatherPresets.OVERCAST, MS_MatchWeatherPresets.RAIN};
		reason = "";
		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(GetOwner().GetWorld(), roots);
		foreach (MS_WorldRootEntity root : roots)
		{
			MS_ScenarioWorldRootEntity scenario = MS_ScenarioWorldRootEntity.Cast(root);
			if (scenario) presets = scenario.GetAllowedAutomaticPresets();
		}
		if (!MS_MatchWeatherPresets.ValidateRotation(presets, reason)) return false;
		allowed = {};
		array<ResourceName> unique = {};
		foreach (ResourceName preset : presets)
		{
			if (unique.Contains(preset)) continue;
			unique.Insert(preset);
			allowed.Insert(MS_MatchWeatherPresets.StateId(preset));
		}
		array<ref WeatherState> states = {};
		manager.GetWeatherStatesList(states);
		int found;
		foreach (WeatherState state : states)
		{
			if (!allowed.Contains(state.GetStateName())) continue;
			found++;
			array<ResourceName> targets = MS_MatchWeatherPresets.AllowedTargets(unique[allowed.Find(state.GetStateName())], unique);
			array<string> expected = {};
			foreach (ResourceName targetConfig : targets) expected.Insert(MS_MatchWeatherPresets.StateId(targetConfig));
			array<ref WeatherTransition> exits = {};
			state.GetTransitionsList(exits);
			array<string> reachable = {};
			foreach (WeatherTransition exit : exits)
			{
				if (exit.GetProbability() <= 0) continue;
				string destination = exit.GetDestinationName();
				if (!expected.Contains(destination)) { reason = "Automatic catalog differs from Allowed Automatic Presets; refresh Weather Catalog and save"; return false; }
				if (!reachable.Contains(destination)) reachable.Insert(destination);
			}
			foreach (string target : expected)
				if (!reachable.Contains(target))
				{ reason = "Automatic catalog is missing allowed routes; refresh Weather Catalog and save"; return false; }
		}
		if (found != allowed.Count()) { reason = "Allowed Automatic Presets are missing from the catalog; refresh Weather Catalog and save"; return false; }
		return true;
	}

	bool HasSavedAutomaticWeather()
	{
		return !m_sAutomaticState.IsEmpty();
	}

	bool ResumeAutomaticWeather(TimeAndWeatherManagerEntity manager, array<string> allowed, out string reason)
	{
		reason = "";
		if (!allowed.Contains(m_sAutomaticState))
		{
			m_sAutomaticState = allowed[0];
			array<ref WeatherState> states = {};
			manager.GetWeatherStatesList(states);
			foreach (WeatherState candidate : states)
				if (candidate.GetStateName() == m_sAutomaticState)
					m_fAutomaticHoldHours = Math.RandomFloat(candidate.GetDurationMin(), candidate.GetDurationMax());
		}
		manager.ForceWeatherTo(false, m_sAutomaticState, 0, m_fAutomaticHoldHours);
		WeatherState state = manager.GetCurrentWeatherState();
		if (!state || state.GetStateName() != m_sAutomaticState)
		{
			reason = "could not restore automatic weather " + m_sAutomaticState;
			return false;
		}
		PrintFormat("MS_WEATHER_AUTO event=resumed state=%1 holdHours=%2", m_sAutomaticState, m_fAutomaticHoldHours, level: LogLevel.DEBUG);
		m_sAutomaticState = "";
		return true;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		s_Controllers.Insert(this);
		GetGame().GetCallqueue().CallLater(UpdateSnow, 100, true);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdateSnow);
		if (GetGame()) GetGame().GetCallqueue().Remove(HoldNativeWindDirection);
		if (m_SnowMaterial) m_SnowMaterial.SetParam("Visibility", 0.0);
		if (m_SnowEffect) SCR_EntityHelper.DeleteEntityAndChildren(m_SnowEffect);
		m_SnowMaterial = null;
		s_Controllers.RemoveItem(this);
		super.OnDelete(owner);
	}

	static MS_ScenarioWeatherComponent Resolve(out string reason)
	{
		reason = "";
		MS_ScenarioWeatherComponent selected;
		foreach (MS_ScenarioWeatherComponent controller : s_Controllers)
		{
			if (!controller || controller.GetOwner().GetWorld() != GetGame().GetWorld())
				continue;
			if (selected)
			{
				reason = "expected one Mil Slop weather controller, found multiple";
				return null;
			}
			selected = controller;
		}
		if (!selected)
		{
			reason = "Mil Slop requires one weather controller in MS_Runtime";
			return null;
		}
		if (!selected.GetOwner().FindComponent(RplComponent))
		{
			reason = "Mil Slop weather controller requires an RplComponent on its owner";
			return null;
		}
		return selected;
	}

	static bool ValidateConfiguration(MS_ScenarioCompiledAuthoring compiled, out string reason,
		MS_ScenarioWeatherComponent controller = null)
	{
		// Every match applies its weather through the controller, whatever the
		// world default.
		if (!controller) controller = Resolve(reason);
		if (!controller) return false;
		ChimeraWorld world = ChimeraWorld.CastFrom(controller.GetOwner().GetWorld());
		TimeAndWeatherManagerEntity manager;
		if (world) manager = world.GetTimeAndWeatherManager();
		if (!manager) { reason = "world has no weather manager"; return false; }
		MS_MatchEnvironmentSpec defaults = compiled.m_Policy.m_DefaultEnvironment;
		if (defaults && defaults.m_Weather && defaults.m_Weather.m_eBehavior == MS_EMatchWeatherBehavior.AUTOMATIC_WEATHER)
		{
			array<string> allowed;
			if (!controller.ValidateAutomaticCatalog(manager, allowed, reason)) return false;
		}

		// A frozen/unchanged clock retains the previous match's day duration.
		// Check its schedule against every duration the rotation can leave behind,
		// including the authored duration used before the first match.
		float retainedDayDuration = manager.GetDayDuration();
		foreach (MS_ScenarioOrderedPlaylistEntry candidate : compiled.m_aOrderedEntries)
		{
			float candidateScale = EffectiveTimeScale(candidate.m_Entry.m_Environment, defaults);
			if (candidateScale > 0)
				retainedDayDuration = Math.Max(retainedDayDuration, 86400.0 / candidateScale);
		}
		foreach (MS_ScenarioOrderedPlaylistEntry ordered : compiled.m_aOrderedEntries)
		{
			MS_MatchWeatherSpec spec = ordered.m_Entry.m_Environment.m_Weather;
			if (!spec || spec.IsInherit())
			{
				if (defaults) spec = defaults.m_Weather;
			}
			float scale = EffectiveTimeScale(ordered.m_Entry.m_Environment, defaults);
			float dayDuration = retainedDayDuration;
			if (scale > 0) dayDuration = 86400.0 / scale;
			if (!ValidateSpec(spec, ordered.m_iTimeLimitSeconds, reason, manager, dayDuration))
			{
				reason = "invalid_match_weather:" + ordered.m_Entry.m_sEntryId + ":" + reason;
				return false;
			}
		}
		return true;
	}

	protected static float EffectiveTimeScale(MS_MatchEnvironmentSpec entry, MS_MatchEnvironmentSpec defaults)
	{
		if (entry && entry.m_Time && entry.m_Time.m_bOverrideTimeScale)
			return entry.m_Time.m_fTimeScale;
		if (defaults && defaults.m_Time && defaults.m_Time.m_bOverrideTimeScale)
			return defaults.m_Time.m_fTimeScale;
		return -1;
	}

	static bool ValidateTransitionDurations(array<ref MS_MatchWeatherPeriod> periods, float dayDuration, out string reason)
	{
		reason = "";
		if (dayDuration <= 0) { reason = "weather manager has an invalid day duration"; return false; }
		int minimum = Math.Ceil(0.167 * dayDuration / 24.0);
		foreach (int index, MS_MatchWeatherPeriod period : periods)
		{
			if (period.m_iTransitionSeconds > 0 && period.m_iTransitionSeconds < minimum)
			{
				reason = string.Format("weather period %1: transition of %2 seconds is too short; requires at least %3 real seconds for the effective clock/day duration (including retained durations for frozen clocks), or zero for an immediate change", index + 1, period.m_iTransitionSeconds, minimum);
				return false;
			}
		}
		return true;
	}

	static bool ValidateSpec(MS_MatchWeatherSpec spec, int matchSeconds, out string reason, TimeAndWeatherManagerEntity manager = null, float dayDuration = -1)
	{
		reason = "";
		if (!spec) return true;
		if (!spec.IsValid(reason, matchSeconds)) return false;
		if (spec.m_eBehavior == MS_EMatchWeatherBehavior.FIXED_STATE)
			return ValidateConfig(spec.m_rFixedWeatherConfig, reason, manager);
		if (spec.m_eBehavior == MS_EMatchWeatherBehavior.RANDOM_STATE)
		{
			foreach (MS_MatchWeatherCandidate candidate : spec.m_aCandidates)
				if (!ValidateConfig(candidate.m_rConfig, reason, manager)) return false;
		}
		if (!spec.UsesTransitions()) return true;
		foreach (int index, MS_MatchWeatherTransition transition : spec.m_aWeatherTransitions)
		{
			if (!ValidateConfig(transition.m_rStartingWeatherConfig, reason, manager))
			{
				reason = string.Format("weather schedule %1 starting config: %2", index + 1, reason);
				return false;
			}
			foreach (int periodIndex, MS_MatchWeatherPeriod period : transition.m_aPeriods)
			{
				if (!ValidateConfig(period.m_rConfig, reason, manager))
				{
					reason = string.Format("weather schedule %1 period %2: %3", index + 1, periodIndex + 1, reason);
					return false;
				}
			}
			if (dayDuration != -1 && !ValidateTransitionDurations(transition.m_aPeriods, dayDuration, reason))
			{
				reason = string.Format("weather schedule %1: %2", index + 1, reason);
				return false;
			}
		}
		return true;
	}

	static bool ValidateConfig(ResourceName config, out string reason, TimeAndWeatherManagerEntity manager = null)
	{
		if (!MS_MatchWeatherPresets.Validate(config, reason)) return false;
		if (!manager)
		{
			ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
			if (world) manager = world.GetTimeAndWeatherManager();
		}
		array<ref WeatherState> states = {};
		if (manager) manager.GetWeatherStatesList(states);
		string stateId = MS_MatchWeatherPresets.StateId(config);
		foreach (WeatherState state : states)
			if (state && state.GetStateName() == stateId) return true;
		reason = "weather config is not in the loaded catalog: " + config + "; use Plugins > Mil Slop Weather > Refresh Weather Catalog, wait for completion and save the world";
		return false;
	}

	bool Apply(MS_MatchContext context, out string reason)
	{
		reason = "";
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		m_iGeneration = -1;
		m_Weather = null;
		m_Manager = null;
		m_bSnowTransition = false;
		if (!context || !context.m_Environment)
		{
			reason = "weather requires a resolved match environment";
			return false;
		}
		ChimeraWorld world = ChimeraWorld.CastFrom(GetOwner().GetWorld());
		if (world) m_Manager = world.GetTimeAndWeatherManager();
		if (!m_Manager || !m_Manager.GetTransitionManager())
		{
			reason = "world has no weather transition manager";
			return false;
		}
		m_Weather = context.m_Environment.GetWeather();
		if (!m_Weather)
		{
			reason = "weather policy is unavailable";
			return false;
		}
		if (m_Weather.PinsState() || m_Weather.ReleasesToAutomatic())
		{
			m_Manager.SetRainIntensityOverride(false);
			m_Manager.SetFogAmountOverride(false);
			m_Manager.SetFogHeightDensityOverride(false);
			m_Manager.SetWindSpeedOverride(false);
		}
		if (m_Weather.PinsState()) BeginSnow(m_Weather.GetStateId(), 0);
		else if (m_Weather.ReleasesToAutomatic())
		{
			WeatherState current = m_Manager.GetCurrentWeatherState();
			if (!current)
			{
				reason = "world has no current weather state";
				return false;
			}
			m_sAutomaticSnowState = current.GetStateName();
			BeginSnow(m_sAutomaticSnowState, 0);
		}
		HoldWindDirection(m_Weather.GetWindDirection());
		m_iGeneration = context.m_iGeneration;
		m_iNextPeriod = 0;
		// Initial weather is applied by the arena's environment adapter before
		// this controller is armed. No period may run during warm-up.
		return true;
	}

	bool Start(MS_MatchContext context, out string reason)
	{
		reason = "";
		if (!context || m_iGeneration != context.m_iGeneration || !m_Weather)
		{
			reason = "weather condition was not applied before match start";
			return false;
		}
		if (!m_Weather.RunsTransitions())
			return true;
		m_fStartedAt = GetOwner().GetWorld().GetWorldTime();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		GetOwner().SetFlags(EntityFlags.ACTIVE);
		EOnFrame(GetOwner(), 0);
		return true;
	}

	void Stop(MS_MatchContext context)
	{
		if (!context || m_iGeneration != context.m_iGeneration)
			return;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		// Cancel future periods. A native transition already in progress may finish.
		m_bSnowTransition = false;
		// The wind direction stays held until the next round's Apply, so a sea that follows it does not turn, and
		// flash, between rounds.
		m_Weather = null;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (Replication.IsClient() || !m_Weather)
			return;
		array<ref MS_MatchWeatherPeriod> periods = m_Weather.GetPeriods();
		if (!periods)
			return;
		float elapsed = (owner.GetWorld().GetWorldTime() - m_fStartedAt) / 1000;
		while (m_iNextPeriod < periods.Count())
		{
			MS_MatchWeatherPeriod period = periods[m_iNextPeriod];
			if (elapsed < period.m_iStartSeconds)
				return;
			m_iNextPeriod++;
			// Catch up to the active period without replaying expired blends.
			if (m_iNextPeriod < periods.Count() && elapsed >= periods[m_iNextPeriod].m_iStartSeconds)
				continue;
			if (!m_Manager || !m_Manager.GetTransitionManager())
			{
				PrintFormat("MS_WEATHER event=period_skipped generation=%1 period=%2 reason=weather_manager_unavailable", m_iGeneration, m_iNextPeriod, level: LogLevel.WARNING);
				continue;
			}
			float remaining = Math.Max(0, period.m_iTransitionSeconds - (elapsed - period.m_iStartSeconds));
			// A late frame must not turn a valid schedule into an undersized blend.
			if (remaining < 0.167 * m_Manager.GetDayDuration() / 24.0)
				remaining = 0;
			WeatherStateTransitionNode current = m_Manager.GetTransitionManager().GetCurrentStateTransitionNode();
			if (current && current.IsTransitioning())
			{
				// Validation keeps authored blends inside their periods, so this is the pinned starting state
				// blending into itself as it loops. Settle it so the period blends from it as authored.
				WeatherState settled = m_Manager.GetTransitionManager().GetNextState();
				if (settled) m_Manager.ForceWeatherTo(true, settled.GetStateName(), 0, 24);
			}
			string reason;
			if (!Transition(period.m_rConfig, remaining, reason))
			{
				PrintFormat("MS_WEATHER event=period_skipped generation=%1 period=%2 config=%3 reason=%4", m_iGeneration, m_iNextPeriod, period.m_rConfig, reason, level: LogLevel.WARNING);
				continue;
			}
			BeginSnow(MS_MatchWeatherPresets.StateId(period.m_rConfig), remaining);
			PrintFormat("MS_WEATHER event=period generation=%1 period=%2 elapsed=%3 config=%4 transition=%5",
				m_iGeneration, m_iNextPeriod, elapsed, period.m_rConfig, remaining, level: LogLevel.DEBUG);
		}
		ClearEventMask(owner, EntityEvent.FRAME);
	}

	protected void BeginSnow(string stateId, float seconds)
	{
		vector target = Vector(0, 1, 0);
		array<ref WeatherState> states = {};
		m_Manager.GetWeatherStatesList(states);
		foreach (WeatherState state : states)
		{
			if (state.GetStateName() != stateId) continue;
			array<ref WeatherVariant> variants = {};
			state.GetVariantsList(variants);
			if (variants.IsEmpty()) break;
			MS_SnowWeatherVariant snow = MS_SnowWeatherVariant.Cast(variants[0]);
			if (snow) target = Vector(snow.m_fSnowDensity, snow.m_fSnowSpeed, 0);
			break;
		}
		m_vSnowFrom = m_vSnow;
		m_vSnowTarget = target;
		m_fSnowStart = GetOwner().GetWorld().GetWorldTime();
		m_fSnowSeconds = seconds;
		m_bSnowTransition = seconds > 0 && m_vSnowFrom != m_vSnowTarget;
		if (!m_bSnowTransition)
		{
			m_vSnow = target;
			Replication.BumpMe();
		}
		UpdateSnow();
	}

	protected void UpdateSnow()
	{
		if (Replication.IsServer() && m_Manager && m_Weather && m_Weather.ReleasesToAutomatic())
		{
			BaseWeatherStateTransitionManager transitions = m_Manager.GetTransitionManager();
			WeatherState state = m_Manager.GetCurrentWeatherState();
			float seconds;
			if (transitions && transitions.GetCurrentStateTransitionNode() && transitions.GetCurrentStateTransitionNode().IsTransitioning())
			{
				state = transitions.GetNextState();
				seconds = transitions.GetTimeLeftUntilNextState() * m_Manager.GetDayDuration() / 24;
			}
			if (state && state.GetStateName() != m_sAutomaticSnowState)
			{
				m_sAutomaticSnowState = state.GetStateName();
				BeginSnow(m_sAutomaticSnowState, seconds);
			}
		}
		if (Replication.IsServer() && m_bSnowTransition)
		{
			float fraction = Math.Clamp((GetOwner().GetWorld().GetWorldTime() - m_fSnowStart) / (1000 * m_fSnowSeconds), 0, 1);
			m_vSnow = m_vSnowFrom + (m_vSnowTarget - m_vSnowFrom) * fraction;
			Replication.BumpMe();
			if (fraction >= 1) m_bSnowTransition = false;
		}
		if (System.IsConsoleApp() || m_bSnowRendererFailed) return;
		if (m_vSnow[0] <= 0 && !m_SnowEffect) return;
		if (!m_SnowEffect)
		{
			m_SnowMaterial = Material.GetOrLoadMaterial(SNOW_MATERIAL, 0);
			m_SnowEffect = GetGame().SpawnEntityPrefab(Resource.Load(SNOW_PREFAB), GetOwner().GetWorld());
			if (!m_SnowMaterial || !m_SnowEffect)
			{
				m_bSnowRendererFailed = true;
				Print("MS_WEATHER event=snow_renderer_failed", LogLevel.ERROR);
				return;
			}
		}
		m_SnowMaterial.SetParam("Density", m_vSnow[0]);
		m_SnowMaterial.SetParam("Visibility", Math.Clamp(m_vSnow[0] / 0.05, 0, 1));
		m_SnowMaterial.SetParam("Speed", Math.Max(0.1, m_vSnow[1]));
	}

	// A round holds one wind direction: the authored bearing, or with -1 the
	// weather's own direction at round start. A released override reads 0 for
	// the rest of its frame, so the weather's own direction is held shortly after.
	protected void HoldWindDirection(int direction)
	{
		GetGame().GetCallqueue().Remove(HoldNativeWindDirection);
		// Native angles describe travel direction; authoring uses compass FROM.
		if (direction >= 0)
			m_Manager.SetWindDirectionOverride(true, Math.Mod(direction + 180, 360));
		else if (!m_bOwnsWindDirection)
			HoldNativeWindDirection();
		else
		{
			m_Manager.SetWindDirectionOverride(false);
			GetGame().GetCallqueue().CallLater(HoldNativeWindDirection, 100, false);
		}
		m_bOwnsWindDirection = true;
	}

	protected void HoldNativeWindDirection()
	{
		if (m_Manager) m_Manager.SetWindDirectionOverride(true, m_Manager.GetWindDirection());
	}

	protected bool Transition(ResourceName config, float seconds, out string reason)
	{
		reason = "";
		if (!ValidateConfig(config, reason)) return false;
		float daySeconds = m_Manager.GetDayDuration();
		if (daySeconds <= 0)
		{
			reason = "weather manager has an invalid day duration";
			return false;
		}
		// Native duration is in simulated hours; day duration remains meaningful
		// when only the day/night clock is frozen.
		float hours = seconds * 24.0 / daySeconds;
		string stateId = MS_MatchWeatherPresets.StateId(config);
		return TransitionNative(m_Manager, stateId, hours, reason);
	}

	// ForceWeatherTo sets the state immediately. Visible blends must use the
	// native queue request; initial conditions and zero-duration periods cut.
	static bool TransitionNative(TimeAndWeatherManagerEntity manager, string stateId, float hours, out string reason)
	{
		reason = "";
		BaseWeatherStateTransitionManager transitions = manager.GetTransitionManager();
		if (!transitions) { reason = "world has no weather transition manager"; return false; }
		WeatherStateTransitionNode node = transitions.CreateStateTransition(stateId, hours, 24);
		if (!node || !node.IsValid())
		{
			reason = "engine rejected weather state " + stateId;
			return false;
		}
		if (hours <= 0)
		{
			if (GetGame().InPlayMode())
			{
				manager.ForceWeatherTo(true, stateId, 0, 24);
				WeatherState current = manager.GetCurrentWeatherState();
				if (current && current.GetStateName() == stateId) return true;
				reason = "native immediate weather state was not applied: " + stateId;
				return false;
			}
			node.SetLooping(true);
			if (!transitions.EnqueueStateTransition(node, false))
			{ reason = "could not queue immediate weather state " + stateId; return false; }
			WeatherTransitionRequestResponse immediate = transitions.RequestStateTransitionImmediately(node);
			if (immediate != WeatherTransitionRequestResponse.SUCCESS)
			{
				for (int immediateIndex = 0; immediateIndex < transitions.GetStateTransitionsCount(); immediateIndex++)
				{
					if (transitions.GetStateTransitionNode(immediateIndex) != node) continue;
					int immediateRemoved;
					transitions.RemoveStateTransition(immediateIndex, false, immediateRemoved);
					break;
				}
				reason = "native immediate weather request rejected: " + stateId;
				return false;
			}
			manager.UpdateWeather(0, false);
			return true;
		}
		node.SetLooping(true);
		// Mil Slop's authored timeline selects the target independently of the
		// catalog's automatic-weather connections.
		if (!transitions.InsertStateTransition(0, node, false))
		{
			reason = "could not queue weather transition to " + stateId + "; a native transition may already be running";
			return false;
		}
		WeatherTransitionRequestResponse response = transitions.RequestStateTransition();
		if (response != WeatherTransitionRequestResponse.SUCCESS)
		{
			// Do not leave a rejected request queued to run after this failure.
			for (int index = 0; index < transitions.GetStateTransitionsCount(); index++)
			{
				if (transitions.GetStateTransitionNode(index) != node) continue;
				int removed;
				transitions.RemoveStateTransition(index, false, removed);
				break;
			}
			reason = string.Format("native weather transition to %1 was rejected (response %2)", stateId, response);
			return false;
		}
		return true;
	}

}
