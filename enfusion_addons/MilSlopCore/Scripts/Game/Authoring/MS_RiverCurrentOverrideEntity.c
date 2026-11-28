enum MS_ERiverCurrentOverride
{
	USE_DEFAULT = 0,
	ENABLED = 1,
	DISABLED = 2
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Place directly beneath an arena or matchup to override one river's current while it plays. Matchup settings take precedence over arena settings.")]
class MS_RiverCurrentOverrideEntityClass : GenericEntityClass {}

class MS_RiverCurrentOverrideEntity : GenericEntity
{
	[Attribute("", UIWidgets.EditBox, "River ID: the exact unique River Entity Name on its Nobody's Sea current controller.", category: "Mil Slop/River current")]
	protected string m_sRiverEntityName;

	[Attribute("0", UIWidgets.ComboBox, "On a matchup, Use default inherits its arena's setting; otherwise it uses the river controller's authored settings. Enabled uses this speed and direction; Disabled stops current for this river.", "", ParamEnumArray.FromEnum(MS_ERiverCurrentOverride), category: "Mil Slop/River current")]
	protected MS_ERiverCurrentOverride m_eCurrent;

	[Attribute("0.6", UIWidgets.EditBox, "Target speed in metres per second when Enabled. The river controller's elevation scaling still applies.", category: "Mil Slop/River current")]
	protected float m_fRiverSpeed;

	[Attribute("0", UIWidgets.CheckBox, "When Enabled, flow against the river spline's point order.", category: "Mil Slop/River current")]
	protected bool m_bReverseFlow;

	bool UsesDefault() { return m_eCurrent == MS_ERiverCurrentOverride.USE_DEFAULT; }

	bool Resolve(out NS_RiverCurrentComponent controller, out string reason)
	{
		controller = NS_RiverCurrentComponent.FindByRiverName(GetWorld(), m_sRiverEntityName, reason);
		if (!controller)
			return false;
		if (m_eCurrent < MS_ERiverCurrentOverride.USE_DEFAULT || m_eCurrent > MS_ERiverCurrentOverride.DISABLED
			|| (m_eCurrent == MS_ERiverCurrentOverride.ENABLED && !(m_fRiverSpeed >= 0)))
		{
			reason = "invalid river current mode or negative speed: " + m_sRiverEntityName;
			return false;
		}
		return true;
	}

	void Apply(NS_RiverCurrentComponent controller)
	{
		controller.RestoreRiverCurrent();
		if (m_eCurrent == MS_ERiverCurrentOverride.ENABLED)
			controller.SetRiverCurrent(true, m_fRiverSpeed, m_bReverseFlow);
		else if (m_eCurrent == MS_ERiverCurrentOverride.DISABLED)
			controller.SetRiverCurrent(false, controller.GetRiverSpeed(), controller.IsFlowReversed());
	}
}

class MS_RiverCurrentOverrides
{
	protected ref array<NS_RiverCurrentComponent> m_Controllers = {};

	static bool Resolve(MS_MatchupEntity matchup, notnull array<MS_RiverCurrentOverrideEntity> rules,
		notnull array<NS_RiverCurrentComponent> controllers, out string reason, MS_ArenaEntity arena = null)
	{
		reason = "";
		rules.Clear();
		controllers.Clear();
		if (!arena)
			arena = MS_ArenaEntity.FindOwningArena(matchup);
		return Append(arena, rules, controllers, reason) && Append(matchup, rules, controllers, reason);
	}

	protected static bool Append(IEntity owner, notnull array<MS_RiverCurrentOverrideEntity> rules,
		notnull array<NS_RiverCurrentComponent> controllers, out string reason)
	{
		reason = "";
		if (!owner)
			return true;
		array<NS_RiverCurrentComponent> seen = {};
		IEntity child = owner.GetChildren();
		while (child)
		{
			MS_RiverCurrentOverrideEntity rule = MS_RiverCurrentOverrideEntity.Cast(child);
			if (rule)
			{
				NS_RiverCurrentComponent controller;
				if (!rule.Resolve(controller, reason))
					return false;
				if (seen.Contains(controller))
				{
					reason = "duplicate river current override under " + owner.GetName();
					return false;
				}
				seen.Insert(controller);
				int inheritedIndex = controllers.Find(controller);
				if (inheritedIndex < 0)
				{
					rules.Insert(rule);
					controllers.Insert(controller);
				}
				else if (!rule.UsesDefault())
					rules[inheritedIndex] = rule;
			}
			child = child.GetSibling();
		}
		return true;
	}

	bool Apply(MS_MatchupEntity matchup, out string reason, MS_ArenaEntity arena = null)
	{
		Reset();
		array<MS_RiverCurrentOverrideEntity> rules = {};
		if (!Resolve(matchup, rules, m_Controllers, reason, arena))
		{
			m_Controllers.Clear();
			return false;
		}
		foreach (int index, MS_RiverCurrentOverrideEntity rule : rules)
			rule.Apply(m_Controllers[index]);
		return true;
	}

	void Reset()
	{
		foreach (NS_RiverCurrentComponent controller : m_Controllers)
		{
			if (controller)
				controller.RestoreRiverCurrent();
		}
		m_Controllers.Clear();
	}
}
