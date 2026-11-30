// One movable combat objective belongs to a Mil Slop matchup: ownership is the
// nearest matchup above it, so each ruleset in an arena converges on its own
// point. Entity names are editor labels only.

[EntityEditorProps(category: "GameScripted/Mil Slop", description: "Movable per-matchup point used by a mode to place bot objectives.", color: "255 155 70 255", style: "box")]
class MS_BotConveneMarkerEntityClass : GenericEntityClass
{
}

class MS_BotConveneMarkerEntity : GenericEntity
{
	[Attribute("1", UIWidgets.CheckBox, "Use this marker for the enclosing matchup. Disabled starter markers are inert.", category: "Mil Slop Bot Convene Marker")]
	protected bool m_bAuthoringEnabled;

	void MS_BotConveneMarkerEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
	}

	void ~MS_BotConveneMarkerEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}

	bool IsAuthoringEnabled()
	{
		return m_bAuthoringEnabled;
	}

	vector GetConvenePosition()
	{
		return GetOrigin();
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		vector origin = GetOrigin();
		Shape markerArrow = Shape.CreateArrow(
			origin,
			origin + Vector(0, 12, 0),
			1,
			Color.ORANGE,
			ShapeFlags.ONCE | ShapeFlags.NOZBUFFER
		);
		super._WB_AfterWorldUpdate(timeSlice);
	}
#endif
}
