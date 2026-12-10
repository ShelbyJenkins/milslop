modded class NS_SeaStateComponent
{
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// A Mil Slop host or preview selects the first sea after reading the world settings.
		if (!Replication.IsClient() && owner.FindComponent(MS_ScenarioSeaComponent))
			ClearEventMask(owner, EntityEvent.FRAME);
	}

	bool MS_StartPrefabSea() { return SelectSeaState(m_iInitialCode, 0); }
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Scenario", description: "Applies the resolved Mil Slop sea policy through Nobody's Sea. Periods run only during the live match.")]
class MS_ScenarioSeaComponentClass : ScriptComponentClass
{
}

class MS_ScenarioSeaComponent : ScriptComponent
{
	protected static ref array<MS_ScenarioSeaComponent> s_Controllers = {};
	protected NS_SeaStateComponent m_Sea;
	protected ref MS_MatchSeaSpec m_Spec;
	protected bool m_bWorldSeaHeld;
	protected int m_iGeneration = -1;
	protected int m_iNextPeriod;
	protected float m_fStartedAt;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
		s_Controllers.Insert(this);
	}

	override void OnDelete(IEntity owner)
	{
		s_Controllers.RemoveItem(this);
		super.OnDelete(owner);
	}

	static MS_ScenarioSeaComponent Resolve(out string reason)
	{
		reason = "";
		MS_ScenarioSeaComponent selected;
		foreach (MS_ScenarioSeaComponent controller : s_Controllers)
		{
			if (!controller || controller.GetOwner().GetWorld() != GetGame().GetWorld())
				continue;
			if (selected)
			{
				reason = "expected one Mil Slop sea controller, found multiple";
				return null;
			}
			selected = controller;
		}
		if (!selected || !selected.m_Sea || !selected.GetOwner().FindComponent(RplComponent))
		{
			reason = "Mil Slop requires one replicated Nobody's Sea controller in MS_Runtime";
			return null;
		}
		return selected;
	}

	bool Initialize(MS_MatchSeaSpec worldSea, out string reason)
	{
		if (!NS_OceanRebuild.ValidateInputs(NS_OceanRebuild.GetWorldSettings(GetOwner().GetWorld()), reason))
			return false;
		for (int code = 0; code <= 8; code++)
		{
			if (!m_Sea.CanSetSeaState(code))
			{
				reason = "Nobody's Sea cannot apply sea state " + code.ToString() + "; check controller materials and limits";
				return false;
			}
		}
		m_bWorldSeaHeld = worldSea && worldSea.m_eBehavior == MS_EMatchSeaBehavior.SEA_STATES_OFF;
		if (m_bWorldSeaHeld)
		{
			if (m_Sea.SetWeatherDriven(false) && m_Sea.SetSeaState(worldSea.m_iInitialState, 0))
				return true;
		}
		else if (m_Sea.MS_StartPrefabSea())
			return true;
		reason = "Nobody's Sea rejected the initial sea state";
		return false;
	}

	static bool Configure(MS_ScenarioCompiledAuthoring compiled, out string reason)
	{
		MS_ScenarioSeaComponent controller = Resolve(reason);
		return controller && ValidateSchedules(compiled, reason) && controller.ValidateWeatherDriving(compiled, reason)
			&& controller.Initialize(compiled.m_Policy.m_DefaultEnvironment.m_Sea, reason);
	}

	// Nobody's Sea refuses to follow the weather unless its storm wind exceeds
	// its preset maximum, which would refuse every weather-driven match.
	bool ValidateWeatherDriving(MS_ScenarioCompiledAuthoring compiled, out string reason)
	{
		reason = "";
		if (!m_Sea || m_Sea.CanFollowWeather())
			return true;
		foreach (MS_ScenarioOrderedPlaylistEntry ordered : compiled.m_aOrderedEntries)
		{
			MS_MatchSeaSpec sea;
			string resolveReason;
			MS_MatchSeaSpec.Resolve(ordered.m_Entry.m_Environment.m_Sea, compiled.m_Policy.m_DefaultEnvironment.m_Sea, sea, resolveReason);
			if (!sea || sea.m_eBehavior == MS_EMatchSeaBehavior.WEATHER_DRIVEN)
			{
				reason = "invalid_match_sea:" + ordered.m_Entry.m_sEntryId
					+ ":weather-driven sea needs Nobody's Sea Storm Wind Speed above its Preset Maximum Wind Speed";
				return false;
			}
		}
		return true;
	}

	static bool ValidateSchedules(MS_ScenarioCompiledAuthoring compiled, out string reason)
	{
		reason = "";
		foreach (MS_ScenarioOrderedPlaylistEntry ordered : compiled.m_aOrderedEntries)
		{
			MS_MatchSeaSpec sea;
			if (!MS_MatchSeaSpec.Resolve(ordered.m_Entry.m_Environment.m_Sea, compiled.m_Policy.m_DefaultEnvironment.m_Sea, sea, reason)
				|| !sea.IsValid(reason, ordered.m_iTimeLimitSeconds))
			{
				reason = "invalid_match_sea:" + ordered.m_Entry.m_sEntryId + ":" + reason;
				return false;
			}
		}
		return true;
	}

	bool Apply(MS_MatchContext context, out string reason)
	{
		reason = "";
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		if (!context || !context.m_Environment || !m_Sea)
		{
			reason = "sea requires a resolved match environment and sea controller";
			return false;
		}
		m_Spec = context.m_Environment.GetSea();
		if (!m_Spec)
		{
			m_Spec = new MS_MatchSeaSpec();
			m_Spec.m_eBehavior = MS_EMatchSeaBehavior.WEATHER_DRIVEN;
		}
		m_iGeneration = context.m_iGeneration;
		m_iNextPeriod = 0;
		if (m_bWorldSeaHeld)
			return true;

		bool weatherDriven = m_Spec.m_eBehavior == MS_EMatchSeaBehavior.WEATHER_DRIVEN;
		if (!ConfigureWind(weatherDriven)
			|| (!weatherDriven && !m_Sea.SetSeaState(m_Spec.m_iInitialState, 0)))
		{
			reason = "Nobody's Sea rejected the match's initial condition";
			return false;
		}
		PrintFormat("MS_SEA event=applied generation=%1 behavior=%2 state=%3", m_iGeneration, m_Spec.m_eBehavior, m_Sea.GetTargetSeaState(), level: LogLevel.DEBUG);
		return true;
	}

	protected bool ConfigureWind(bool weatherDriven)
	{
		if (m_Spec.m_eBehavior == MS_EMatchSeaBehavior.SEA_STATES_OFF)
			return m_Sea.SetWeatherDriven(false);
		bool followWeather = weatherDriven || m_Spec.m_fOceanWindDirection == -1;
		float angle = -1;
		if (!followWeather) angle = m_Spec.m_fOceanWindDirection;
		return m_Sea.SetWeatherDriven(weatherDriven, followWeather, angle);
	}

	bool Start(MS_MatchContext context, out string reason)
	{
		reason = "";
		if (!context || m_iGeneration != context.m_iGeneration || !m_Spec || !m_Sea)
		{
			reason = "sea condition was not applied before match start";
			return false;
		}
		if (m_Spec.m_eBehavior != MS_EMatchSeaBehavior.TRANSITIONS)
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
		if (m_Sea && m_Spec && m_Spec.m_eBehavior == MS_EMatchSeaBehavior.TRANSITIONS)
			ConfigureWind(false);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (Replication.IsClient() || !m_Spec || !m_Spec.m_aPeriods)
			return;
		float elapsed = (owner.GetWorld().GetWorldTime() - m_fStartedAt) / 1000;
		while (m_iNextPeriod < m_Spec.m_aPeriods.Count())
		{
			MS_MatchSeaPeriod period = m_Spec.m_aPeriods[m_iNextPeriod];
			if (elapsed < period.m_iStartSeconds)
				return;
			float remaining = Math.Max(0, period.m_iTransitionSeconds - (elapsed - period.m_iStartSeconds));
			m_iNextPeriod++;
			if (!m_Sea || !m_Sea.SetSeaState(period.m_iSeaState, remaining))
			{
				PrintFormat("MS_SEA event=period_skipped generation=%1 period=%2 state=%3", m_iGeneration, m_iNextPeriod, period.m_iSeaState, level: LogLevel.WARNING);
				continue;
			}
			PrintFormat("MS_SEA event=period generation=%1 period=%2 elapsed=%3 state=%4 transition=%5",
				m_iGeneration, m_iNextPeriod, elapsed, period.m_iSeaState, remaining, level: LogLevel.DEBUG);
		}
		ClearEventMask(owner, EntityEvent.FRAME);
	}
}
