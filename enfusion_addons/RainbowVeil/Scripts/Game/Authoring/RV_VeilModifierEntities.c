// Drag-in veil modifiers. Each is a prefab dropped directly beneath a zone
// polygon; the nearest ancestor zone owns it.
// The zone polygon stays the rules boundary every veil sits inside. A line
// modifier cuts the veil that presentation and the veil rules see; a motion
// modifier moves it on a schedule. At most one shape modifier and one motion
// modifier compile per zone; disabled modifiers are parked and inert.

enum RV_ELineVeilInsideSide
{
	LEFT,
	RIGHT
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Associates one veil modifier with its nearest ancestor play zone.")]
class RV_VeilModifierLinkComponentClass : ScriptComponentClass
{
}

class RV_VeilModifierLinkComponent : ScriptComponent
{
	protected static ref array<RV_VeilModifierLinkComponent> s_aRuntimeLinks = {};

	[Attribute("1", UIWidgets.CheckBox, "Enable this veil modifier. A disabled modifier is parked and inert.", category: "RainbowVeil/Veil Modifier")]
	protected bool m_bEnabled;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (s_aRuntimeLinks.Find(this) == -1)
			s_aRuntimeLinks.Insert(this);
	}

	override void OnDelete(IEntity owner)
	{
		int index = s_aRuntimeLinks.Find(this);
		if (index != -1)
			s_aRuntimeLinks.Remove(index);
		super.OnDelete(owner);
	}

	bool IsEnabled()
	{
		return m_bEnabled;
	}

	IEntity GetModifierOwner()
	{
		IEntity owner = GetOwner();
		if (owner && owner.IsDeleted())
			return null;
		return owner;
	}

	static RV_LineVeilEntity FindActiveLine(notnull IEntity zone)
	{
		foreach (RV_VeilModifierLinkComponent link : s_aRuntimeLinks)
		{
			if (!link || !link.IsEnabled()) continue;
			RV_LineVeilEntity line = RV_LineVeilEntity.Cast(link.GetModifierOwner());
			if (line && RV_ZoneAuthoringCompiler.FindNearestZoneAncestor(line.GetParent()) == zone) return line;
		}
		return null;
	}

	static int CollectRegisteredLinks(BaseWorld world, notnull array<RV_VeilModifierLinkComponent> outLinks)
	{
		outLinks.Clear();
		for (int index = s_aRuntimeLinks.Count() - 1; index >= 0; index--)
		{
			RV_VeilModifierLinkComponent link = s_aRuntimeLinks[index];
			IEntity owner;
			if (link)
				owner = link.GetOwner();
			if (!owner || owner.IsDeleted())
			{
				s_aRuntimeLinks.Remove(index);
				continue;
			}
			if (world && owner.GetWorld() != world)
				continue;
			outLinks.Insert(link);
		}
		return outLinks.Count();
	}
}

[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Straight-line veil modifier: an open two-point polyline that cuts the zone polygon. Fit it with the Vector Tool; the side named Inside keeps the veil.", color: "255 120 200 255")]
class RV_LineVeilEntityClass : PolylineShapeEntityClass
{
}

class RV_LineVeilEntity : PolylineShapeEntity
{
	[Attribute("0", UIWidgets.ComboBox, "Which side of the line stays inside the veil, looking along the line from its first point to its second on the map.", "", ParamEnumArray.FromEnum(RV_ELineVeilInsideSide), category: "RainbowVeil/Line Veil")]
	protected RV_ELineVeilInsideSide m_eInsideSide;

	bool InsideIsLeft()
	{
		return m_eInsideSide == RV_ELineVeilInsideSide.LEFT;
	}

	bool BuildLine(out array<vector> points)
	{
		return RV_PolygonFootprint.GetOpenLine(this, points);
	}

	bool ApplyToDescriptor(notnull RV_CompiledVeilDescriptor descriptor)
	{
		if (!BuildLine(descriptor.m_aLinePoints)) return false;
		descriptor.m_eShapeKind = RV_EVeilShapeKind.LINE;
		descriptor.m_bLineInsideIsLeft = InsideIsLeft();
		descriptor.m_LineEntity = this;
		return true;
	}
}
