// Whole-document startup configuration. It deliberately has no partial merge
// behavior: a valid document replaces the active authored team config.

class SL_RuntimeConfig : JsonApiStruct
{
	static const string SCHEMA_VERSION = "2";

	string version;
	ref array<ref SL_TeamDefinitionJson> teams = {};

	void SL_RuntimeConfig()
	{
		RegV("version");
		RegV("teams");
	}

	void Set(array<ref SL_TeamDefinition> configuredTeams)
	{
		version = SCHEMA_VERSION;
		teams.Clear();
		if (!configuredTeams)
			return;

		foreach (SL_TeamDefinition team : configuredTeams)
		{
			if (team)
				teams.Insert(SL_TeamDefinitionJson.FromDefinition(team));
		}
	}

	// Converts the JSON documents into the runtime team definitions every
	// consumer works with. The JSON structs never leave this config class.
	array<ref SL_TeamDefinition> GetTeamDefinitions()
	{
		array<ref SL_TeamDefinition> definitions = {};
		foreach (SL_TeamDefinitionJson team : teams)
		{
			if (team)
				definitions.Insert(team.ToDefinition());
		}
		return definitions;
	}

	SL_RuntimeConfig CreateRuntimeCopy()
	{
		SL_RuntimeConfig copy = new SL_RuntimeConfig();
		copy.version = version;
		foreach (SL_TeamDefinitionJson team : teams)
		{
			if (team)
				copy.teams.Insert(SL_TeamDefinitionJson.FromDefinition(team.ToDefinition()));
		}
		return copy;
	}
}
