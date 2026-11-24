//! Catalina Boat Mixer - Test Markers
//! ===========================
//!
//! Places on a boat that the movement check reads: where bots stand, the routes they walk, and the
//! seats they get in and out of. A boat's test layout prefab holds its markers, and the boat's
//! free-drive world places the layout as a child of the boat, so the markers ride with it and the
//! shipped boat prefab carries none. Outside a requested check a marker does nothing; in the World
//! Editor it draws where it stands.
[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "A place on a boat that the movement check reads.")]
class CBMC_TestMarkerComponentClass : ScriptComponentClass
{
}

//! What every test marker shares: the name its cases go by.
class CBMC_TestMarkerComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Name of this marker in the movement check's cases and log lines, and the name -Player takes. Empty names it by its kind and its place among the boat's markers of that kind.")]
	protected string m_sLabel;

	//------------------------------------------------------------------------------------------------
	string GetLabel()
	{
		return m_sLabel;
	}

	//------------------------------------------------------------------------------------------------
	//! The marker's place in the boat's model space.
	vector GetBoatPoint(IEntity boat)
	{
		vector transform[4];
		GetOwner().GetTransform(transform);
		return boat.CoordToLocal(transform[3]);
	}

	//------------------------------------------------------------------------------------------------
	protected int GetEditorColor()
	{
		return Color.WHITE;
	}

#ifdef WORKBENCH
	//------------------------------------------------------------------------------------------------
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	//------------------------------------------------------------------------------------------------
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		vector transform[4];
		owner.GetTransform(transform);
		int color = GetEditorColor();
		Shape.CreateSphere(color, ShapeFlags.ONCE | ShapeFlags.NOOUTLINE, transform[3], 0.15);
		Shape.CreateArrow(transform[3], transform[3] + transform[2] * 0.5, 0.1, color, ShapeFlags.ONCE);
	}
#endif
}

class CBMC_TestSpotComponentClass : CBMC_TestMarkerComponentClass
{
}

//! A place on the deck where a bot stands through the whole drive. It must stay within a metre
//! and a half of the spot, alive, conscious, upright and unhurt.
class CBMC_TestSpotComponent : CBMC_TestMarkerComponent
{
	//------------------------------------------------------------------------------------------------
	override protected int GetEditorColor()
	{
		return Color.GREEN;
	}
}

class CBMC_TestRouteComponentClass : CBMC_TestMarkerComponentClass
{
}

//! A route along the deck that a bot walks from end to end and back through the whole drive: the
//! points of the PolylineShapeEntity it sits on, in order. It may climb stairs and cross platforms;
//! the bot heads straight for each point in turn, as a player holding a key would.
class CBMC_TestRouteComponent : CBMC_TestMarkerComponent
{
	[Attribute("1", UIWidgets.Slider, "How fast the bot moves along the route: 1 walks, 2 jogs, 3 sprints.", params: "1 3 1")]
	protected float m_fMovementSpeed;

	//------------------------------------------------------------------------------------------------
	float GetMovementSpeed()
	{
		return m_fMovementSpeed;
	}

	//------------------------------------------------------------------------------------------------
	//! The route's points in the boat's model space, in order. The engine may repeat a closed
	//! shape's first point at its end; that repeat is dropped.
	//! \return false when the marker is not on a shape of at least two points
	bool GetBoatPoints(IEntity boat, notnull array<vector> points)
	{
		ShapeEntity shape = ShapeEntity.Cast(GetOwner());
		if (!shape)
			return false;

		array<vector> shapePoints = {};
		shape.GetPointsPositions(shapePoints);
		int count = shapePoints.Count();
		if (count > 2 && vector.Distance(shapePoints[0], shapePoints[count - 1]) <= 0.001)
			count--;

		vector transform[4];
		shape.GetTransform(transform);
		for (int index = 0; index < count; index++)
		{
			points.Insert(boat.CoordToLocal(shapePoints[index].Multiply4(transform)));
		}

		return points.Count() >= 2;
	}

	//------------------------------------------------------------------------------------------------
	override protected int GetEditorColor()
	{
		return Color.YELLOW;
	}
}

class CBMC_TestSeatComponentClass : CBMC_TestMarkerComponentClass
{
}

//! A seat a bot gets in and out of again and again through the drive. The seat is the boat's seat
//! whose door's entry point lies nearest the marker; the bot starts at that entry point. It gets in by the seat's get-in action and out by
//! its get-out and jump-out actions in turn, the actions a player's keys trigger, whenever the
//! action can be performed, and must stand at the door's exit point afterwards.
class CBMC_TestSeatComponent : CBMC_TestMarkerComponent
{
	//------------------------------------------------------------------------------------------------
	override protected int GetEditorColor()
	{
		return Color.BLUE;
	}
}
