class MS_MatchupSettings
{
	bool m_bEnabled;
	int m_iMinimumPlayers;
	float m_fWeight;
	float m_iBotSharePercent;

	void MS_MatchupSettings(MS_MatchupEntity matchup, bool enabled)
	{
		m_bEnabled = enabled;
		m_iMinimumPlayers = matchup.GetMinimumPlayers();
		m_fWeight = matchup.GetWeight();
		m_iBotSharePercent = matchup.GetBotSharePercent();
	}
}

class MS_ScenarioSettings
{
	protected static const string PATH = "$profile:MilSlop.json";

	// Resolve activation before the authoring compiler discards disabled subtrees.
	static bool Apply(MS_ScenarioCompiledAuthoring scenario, array<ref MS_AuthoringContractNode> nodes, out string reason)
	{
		foreach (MS_AuthoringContractNode node : nodes)
		{
			if (node.m_eKind != MS_EAuthoringContractNodeKind.MATCHUP) continue;
			MS_MatchupEntity matchup = MS_MatchupEntity.Cast(node.m_Entity);
			string id = matchup.ResolveEffectiveMatchupId();
			if (scenario.m_mSettings.Contains(id))
			{
				reason = "duplicate matchup ID: " + id;
				return false;
			}
			scenario.m_mSettings.Set(id, new MS_MatchupSettings(matchup, node.m_bEnabled));
		}

#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		if (request && !request.IsPreview())
		{
			if (request.m_iMaximumPlayers > 0) scenario.m_iMaximumPlayers = request.m_iMaximumPlayers;
			if (!request.IncludesWarmup()) scenario.m_Policy.m_iWarmupSeconds = 0;
			else if (request.m_iWarmupSeconds >= 0) scenario.m_Policy.m_iWarmupSeconds = request.m_iWarmupSeconds;
			MS_MatchupEntity target = MS_MatchupEntity.Cast(request.GetTarget());
			if (request.m_iBotSharePercent >= 0)
				scenario.m_mSettings.Get(target.ResolveEffectiveMatchupId()).m_iBotSharePercent = request.m_iBotSharePercent;
		}
#else
		if (Replication.IsServer())
		{
			ServerConfig server = ServerLobbyApi.GetServerConfig();
			if (server) scenario.m_iMaximumPlayers = server.GetMaxPlayers();
			if (FileIO.FileExists(PATH) && !ReadProfile(scenario, reason)) return false;
			if (!ReadCLI(scenario, reason)) return false;
			if (server && server.GetMaxPlayers() != scenario.m_iMaximumPlayers)
			{
				reason = string.Format("game.maxPlayers admits %1 but Mil Slop seats %2. Set capacity before launch.", server.GetMaxPlayers(), scenario.m_iMaximumPlayers);
				return false;
			}
		}
#endif
		if (scenario.m_iMaximumPlayers < 1 || scenario.m_iMaximumPlayers > 128)
		{
			reason = "Maximum Players must be between 1 and 128";
			return false;
		}
		foreach (MS_AuthoringContractNode candidate : nodes)
		{
			if (candidate.m_eKind != MS_EAuthoringContractNodeKind.MATCHUP) continue;
			string key = MS_MatchupEntity.Cast(candidate.m_Entity).ResolveEffectiveMatchupId();
			candidate.m_bEnabled = scenario.m_mSettings.Get(key).m_bEnabled;
		}
		reason = "";
		return true;
	}

#ifndef WORKBENCH
	protected static bool OpenMap(JsonLoadContext json, string name, set<string> keys, out string reason)
	{
		int count;
		reason = PATH + ": expected an object for " + name;
		if (!json.StartMap(name, count)) return false;
		for (int i; i < count; i++)
		{
			string key;
			if (!json.ReadMapKey(i, key)) return false;
			if (keys.Contains(key))
			{
				reason = PATH + ": duplicate " + name + "." + key;
				return false;
			}
			keys.Insert(key);
		}
		return true;
	}

	protected static bool ReadProfile(MS_ScenarioCompiledAuthoring scenario, out string reason)
	{
		JsonLoadContext json = new JsonLoadContext();
		reason = "invalid " + PATH;
		// StartMap needs a named object. Reading keys on a scalar root crashes Enfusion.
		if (!json.LoadFromString("{\"profile\":" + SCR_FileIOHelper.GetFileStringContent(PATH) + "}")) return false;
		set<string> keys = new set<string>();
		if (!OpenMap(json, "profile", keys, reason)) return false;
		foreach (string key : keys)
		{
			reason = PATH + ": invalid " + key;
			switch (key)
			{
				case "maxPlayers":
					if (!json.ReadValue(key, scenario.m_iMaximumPlayers)) return false;
					break;
				case "warmupSeconds":
					if (!json.ReadValue(key, scenario.m_Policy.m_iWarmupSeconds)) return false;
					break;
				case "matchesBetweenReloads":
					if (!json.ReadValue(key, scenario.m_Policy.m_iMatchesBetweenReloads)) return false;
					break;
				case "seaStates":
					bool seaStates;
					if (!json.ReadValue(key, seaStates)
						|| !scenario.m_Root.CompileSea(seaStates, scenario.m_Policy.m_DefaultEnvironment.m_Sea, reason)) return false;
					break;
				case "matchups":
					if (!ReadMatchups(json, scenario, reason)) return false;
					break;
				default: return false;
			}
		}
		return json.EndMap();
	}

	protected static bool ReadMatchups(JsonLoadContext json, MS_ScenarioCompiledAuthoring scenario, out string reason)
	{
		set<string> ids = new set<string>();
		if (!OpenMap(json, "matchups", ids, reason)) return false;
		foreach (string id : ids)
		{
			reason = PATH + ": unknown matchup " + id;
			MS_MatchupSettings settings = scenario.m_mSettings.Get(id);
			set<string> fields = new set<string>();
			if (!settings || !OpenMap(json, id, fields, reason)) return false;
			foreach (string field : fields)
			{
				reason = PATH + ": invalid " + id + "." + field;
				switch (field)
				{
					case "enabled":
						if (!json.ReadValue(field, settings.m_bEnabled)) return false;
						break;
					case "minimumPlayers":
						if (!json.ReadValue(field, settings.m_iMinimumPlayers) || settings.m_iMinimumPlayers < 0 || settings.m_iMinimumPlayers > 128) return false;
						break;
					case "weight":
						if (!json.ReadValue(field, settings.m_fWeight) || !MS_PlaylistEntry.IsWeightValid(settings.m_fWeight)) return false;
						break;
					case "botShare":
						if (!json.ReadValue(field, settings.m_iBotSharePercent) || settings.m_iBotSharePercent < 0 || settings.m_iBotSharePercent > 100) return false;
						break;
					default: return false;
				}
			}
			if (!json.EndMap()) return false;
		}
		return json.EndMap();
	}

	protected static bool ReadCLI(MS_ScenarioCompiledAuthoring scenario, out string reason)
	{
		string value;
		if (System.GetCLIParam("msMatchupOverride", value))
		{
			reason = "unknown -msMatchupOverride: " + value;
			if (!scenario.m_mSettings.Contains(value)) return false;
			foreach (string id, MS_MatchupSettings entry : scenario.m_mSettings)
				entry.m_bEnabled = id == value;
		}
		if (System.GetCLIParam("msMaxPlayersOverride", value))
		{
			scenario.m_iMaximumPlayers = value.ToInt();
			reason = "invalid -msMaxPlayersOverride";
			if (scenario.m_iMaximumPlayers.ToString() != value) return false;
		}
		if (System.GetCLIParam("msWarmupSecondsOverride", value))
		{
			scenario.m_Policy.m_iWarmupSeconds = value.ToInt();
			reason = "invalid -msWarmupSecondsOverride";
			if (scenario.m_Policy.m_iWarmupSeconds.ToString() != value) return false;
		}
		if (!System.GetCLIParam("msBotShareOverride", value)) return true;
		array<string> overrides = {};
		value.Split(",", overrides, false);
		set<string> seen = new set<string>();
		reason = "-msBotShareOverride expects matchupId:percent";
		foreach (string item : overrides)
		{
			array<string> pair = {};
			item.Split(":", pair, false);
			reason = "invalid or duplicate -msBotShareOverride: " + item;
			if (pair.Count() != 2 || seen.Contains(pair[0]) || pair[1].ToInt().ToString() != pair[1]) return false;
			MS_MatchupSettings settings = scenario.m_mSettings.Get(pair[0]);
			if (!settings || !settings.m_bEnabled) return false;
			seen.Insert(pair[0]);
			settings.m_iBotSharePercent = pair[1].ToInt();
		}
		return !overrides.IsEmpty();
	}
#endif

	static void Log(MS_ScenarioCompiledAuthoring scenario)
	{
		MS_MatchSeaSpec sea = scenario.m_Policy.m_DefaultEnvironment.m_Sea;
		PrintFormat("MS_CONFIG maxPlayers=%1 warmupSeconds=%2 matchesBetweenReloads=%3 worldMaxPlayers=%4 seaStates=%5",
			scenario.m_iMaximumPlayers, scenario.m_Policy.m_iWarmupSeconds, scenario.m_Policy.m_iMatchesBetweenReloads, scenario.m_Root.GetMaximumPlayers(),
			sea && sea.m_eBehavior != MS_EMatchSeaBehavior.SEA_STATES_OFF);
		foreach (string id, MS_MatchupSettings settings : scenario.m_mSettings)
			PrintFormat("MS_CONFIG matchup=%1 enabled=%2 minimumPlayers=%3 weight=%4 botShare=%5",
				id, settings.m_bEnabled, settings.m_iMinimumPlayers, settings.m_fWeight, settings.m_iBotSharePercent);
	}
}
