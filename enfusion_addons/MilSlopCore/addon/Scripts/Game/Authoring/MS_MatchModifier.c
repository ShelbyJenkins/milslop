// An optional feature of a match: a component on an entity placed beneath its
// matchup. Each mode defines the modifiers its matches understand.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Modifiers")]
class MS_MatchModifierComponentClass : ScriptComponentClass {}

class MS_MatchModifierComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Enable this modifier for the matchup it is beneath.", category: "Modifier")]
	protected bool m_bEnabled;
	bool IsEnabled() { return m_bEnabled; }

	// The enabled modifiers beneath a matchup. A nested matchup keeps its own.
	static void Collect(IEntity parent, notnull array<MS_MatchModifierComponent> modifiers)
	{
		for (IEntity child = parent.GetChildren(); child; child = child.GetSibling())
		{
			if (MS_MatchupEntity.Cast(child)) continue;
			MS_MatchModifierComponent modifier = MS_MatchModifierComponent.Cast(child.FindComponent(MS_MatchModifierComponent));
			if (modifier && modifier.IsEnabled()) modifiers.Insert(modifier);
			Collect(child, modifiers);
		}
	}
}
