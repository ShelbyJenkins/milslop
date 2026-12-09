[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Low-gravity liftoff prism drawn with the Vector Tool (V). Blend extends outside the outline.")]
class LLG_LowGravityPolygonComponentClass : LLG_LowGravityZoneComponentClass {}

class LLG_LowGravityPolygonComponent : LLG_LowGravityZoneComponent
{
	[Attribute("30", UIWidgets.EditBox, "Liftoff region above the outline's highest point and below its lowest, metres. Blend Distance extends beyond its sides, top and bottom.", "1 1000 0.1", category: "Low Gravity")]
	protected float m_fHeight;

	protected ref RV_ZonePolygon m_Polygon;
	protected ref array<vector> m_aVertices;
	protected ref array<vector> m_aInward = {};
	protected float m_fWinding;
	protected bool m_bConvex;
	protected float m_fBlendReach;
	protected float m_fBottomY;
	protected float m_fTopY;

	override float Depth(vector position)
	{
		float horizontal = float.MAX;
		if (m_bConvex)
		{
			foreach (int index, vector inward : m_aInward)
				horizontal = Math.Min(horizontal, vector.Dot(position - m_aVertices[index], inward));
		}
		else
		{
			horizontal = m_Polygon.DistanceToEdge(position);
			if (horizontal < 0)
				horizontal = -OutsideDistance(position);
		}
		float vertical = Math.Min(m_fTopY - position[1], position[1] - m_fBottomY);
		return Math.Min(horizontal, vertical) + m_fBlendDistance;
	}

	// The outside blend follows straight offset edges with mitred corners.
	// Euclidean vertex distance would round those corners and change the field.
	protected float OutsideDistance(vector position)
	{
		float distance = float.MAX;
		int count = m_aVertices.Count();
		for (int index = 0; index < count; index++)
		{
			int previous = (index + count - 1) % count;
			vector relative = position - m_aVertices[index];
			vector outgoing = m_aVertices[(index + 1) % count] - m_aVertices[index];
			vector incoming = m_aVertices[index] - m_aVertices[previous];
			relative[1] = 0;
			outgoing[1] = 0;
			incoming[1] = 0;
			float along = vector.Dot(relative, outgoing) / outgoing.LengthSq();
			if (along >= 0 && along <= 1)
				distance = Math.Min(distance, (relative - outgoing * along).Length());
			if (RV_LoopSegmentMath.CrossXZ(incoming, outgoing) * m_fWinding > 0
				&& vector.Dot(relative, incoming) >= 0 && vector.Dot(relative, outgoing) <= 0)
			{
				float corner = Math.Max(-vector.Dot(relative, m_aInward[previous]), -vector.Dot(relative, m_aInward[index]));
				distance = Math.Min(distance, corner);
			}
		}
		return distance;
	}

	override protected void GetBounds(out vector minimum, out vector maximum, float padding = 0)
	{
		vector centre = m_Polygon.GetCentre();
		// Admission padding follows the same mitred corners as the blend.
		float blend = m_fBlendDistance + padding;
		float radius = m_Polygon.GetBoundingRadius() + blend * m_fBlendReach;
		minimum = Vector(centre[0] - radius, m_fBottomY - blend, centre[2] - radius);
		maximum = Vector(centre[0] + radius, m_fTopY + blend, centre[2] + radius);
	}

	override protected string BuildZone()
	{
		array<vector> outline;
		if (!RV_PolygonFootprint.GetWorldFootprint(PolylineShapeEntity.Cast(GetOwner()), outline) || !SetOutline(outline))
			return "outline_needs_three_points_closed_and_not_crossing";
		SetHeights(outline);
		return string.Empty;
	}

	protected bool SetOutline(notnull array<vector> outline)
	{
		RV_ZonePolygon polygon = new RV_ZonePolygon();
		polygon.Configure(outline);
		if (!polygon.IsValid())
			return false;
		m_Polygon = polygon;
		m_aVertices = polygon.GetVertices();
		m_aInward.Clear();
		m_fWinding = 0;
		int count = m_aVertices.Count();
		for (int corner = 0; corner < count; corner++)
			m_fWinding += RV_LoopSegmentMath.CrossXZ(m_aVertices[corner] - m_aVertices[0], m_aVertices[(corner + 1) % count] - m_aVertices[0]);
		for (int index = 0; index < count; index++)
		{
			vector edge = m_aVertices[(index + 1) % count] - m_aVertices[index];
			vector normal = Vector(-edge[2], 0, edge[0]).Normalized();
			if (m_fWinding < 0) normal = -normal;
			m_aInward.Insert(normal);
		}
		m_fBlendReach = 1;
		m_bConvex = true;
		for (int index = 0; index < count; index++)
		{
			if (RV_LoopSegmentMath.CrossXZ(m_aInward[(index + count - 1) % count], m_aInward[index]) * m_fWinding < 0)
			{
				m_bConvex = false;
				continue;
			}
			vector bisector = m_aInward[(index + count - 1) % count] + m_aInward[index];
			float length = bisector.Length();
			if (length == 0) return false;
			m_fBlendReach = Math.Max(m_fBlendReach, 2 / length);
		}
		return true;
	}

	protected void SetHeights(notnull array<vector> outline)
	{
		m_fBottomY = float.MAX;
		m_fTopY = -float.MAX;
		foreach (vector point : outline)
		{
			m_fBottomY = Math.Min(m_fBottomY, point[1]);
			m_fTopY = Math.Max(m_fTopY, point[1]);
		}
		m_fBottomY -= m_fHeight;
		m_fTopY += m_fHeight;
	}

#ifdef WORKBENCH
	protected static const float SAMPLE_SPACING = 1;
	protected ref array<vector> m_aPreviewOutline;
	protected float m_fPreviewBlend;
	protected bool m_bPreviewValid;
	protected ref array<ref array<vector>> m_aBlendRuns = {};

	override protected void DrawPreview(IEntity owner, int startColor, int liftoffColor)
	{
		array<vector> outline;
		if (!RV_PolygonFootprint.GetWorldFootprint(PolylineShapeEntity.Cast(owner), outline)) return;
		if (PreviewChanged(outline))
		{
			m_aPreviewOutline = outline;
			m_fPreviewBlend = m_fBlendDistance;
			m_aBlendRuns.Clear();
			m_bPreviewValid = SetOutline(outline);
			if (m_bPreviewValid && m_fBlendDistance > 0) BuildBlendRuns();
		}
		if (!m_bPreviewValid) return;
		SetHeights(outline);
		for (int index = 0; index < m_aVertices.Count(); index++)
		{
			array<vector> edge = {m_aVertices[index], m_aVertices[(index + 1) % m_aVertices.Count()]};
			DrawPrism(edge, liftoffColor, m_fBottomY, m_fTopY);
		}
		foreach (array<vector> run : m_aBlendRuns)
			DrawPrism(run, startColor, m_fBottomY - m_fBlendDistance, m_fTopY + m_fBlendDistance);
	}

	protected bool PreviewChanged(notnull array<vector> outline)
	{
		if (!m_aPreviewOutline || m_aPreviewOutline.Count() != outline.Count() || m_fPreviewBlend != m_fBlendDistance) return true;
		foreach (int index, vector point : outline)
			if (vector.DistanceSq(point, m_aPreviewOutline[index]) > 0) return true;
		return false;
	}

	protected void BuildBlendRuns()
	{
		array<vector> corners = {};
		int count = m_aVertices.Count();
		for (int index = 0; index < count; index++)
		{
			vector bisector = m_aInward[(index + count - 1) % count] + m_aInward[index];
			corners.Insert(m_aVertices[index] - bisector * (2 * m_fBlendDistance / bisector.LengthSq()));
		}
		for (int index = 0; index < count; index++)
		{
			vector start = corners[index];
			vector end = corners[(index + 1) % count];
			if (m_bConvex)
			{
				array<vector> edge = {start, end};
				m_aBlendRuns.Insert(edge);
				continue;
			}
			array<vector> path = {};
			int steps = Math.Clamp(Math.Ceil(vector.DistanceXZ(start, end) / SAMPLE_SPACING), 1, 1024);
			for (int step = 0; step <= steps; step++) path.Insert(vector.Lerp(start, end, step * 1.0 / steps));
			AppendRuns(path);
		}
	}

	protected void AppendRuns(notnull array<vector> path)
	{
		array<vector> run;
		for (int index = 0; index < path.Count(); index++)
		{
			vector point = path[index];
			if (OnBlendEdge(point))
			{
				if (!run)
				{
					run = {};
					if (index > 0) run.Insert(Boundary(point, path[index - 1]));
					m_aBlendRuns.Insert(run);
				}
				run.Insert(point);
			}
			else if (run)
			{
				run.Insert(Boundary(path[index - 1], point));
				run = null;
			}
		}
	}

	protected bool OnBlendEdge(vector point)
	{
		return !m_Polygon.Contains(point) && Math.AbsFloat(OutsideDistance(point) - m_fBlendDistance) <= 0.01;
	}

	protected vector Boundary(vector kept, vector dropped)
	{
		for (int iteration = 0; iteration < 12; iteration++)
		{
			vector middle = (kept + dropped) * 0.5;
			if (OnBlendEdge(middle)) kept = middle;
			else dropped = middle;
		}
		return kept;
	}

	// The path at both heights, its start joined.
	protected void DrawPrism(notnull array<vector> path, int color, float bottomY, float topY)
	{
		ShapeFlags flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		DrawStrip(path, bottomY, color, flags);
		DrawStrip(path, topY, color, flags);
		vector post[2];
		post[0] = path[0];
		post[0][1] = bottomY;
		post[1] = path[0];
		post[1][1] = topY;
		Shape.CreateLines(color, flags, post, 2);
	}

	// Native line strips take fixed arrays; batches share their endpoints.
	protected static void DrawStrip(notnull array<vector> path, float y, int color, ShapeFlags flags)
	{
		vector strip[256];
		for (int start = 0; start < path.Count() - 1; start += 255)
		{
			int count = Math.Min(256, path.Count() - start);
			for (int index = 0; index < count; index++)
			{
				vector point = path[start + index];
				point[1] = y;
				strip[index] = point;
			}
			Shape.CreateLines(color, flags, strip, count);
		}
	}
#endif
}
