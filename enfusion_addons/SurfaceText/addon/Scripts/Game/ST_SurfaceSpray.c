[BaseContainerProps()]
class ST_SurfaceSprayContour
{
	[Attribute()] ref array<vector> m_aPoints;
}

[BaseContainerProps()]
class ST_SurfaceSprayGlyph
{
	[Attribute()] int m_iCodepoint;
	[Attribute()] ref array<ref ST_SurfaceSprayContour> m_aContours;
}

[BaseContainerProps(configRoot: true)]
class ST_SurfaceSprayData
{
	[Attribute()] ref array<ref ST_SurfaceSprayGlyph> m_aGlyphs;
	protected static ref ST_SurfaceSprayData s_Data;

	static ST_SurfaceSprayData Get()
	{
		if (s_Data) return s_Data;
		Resource resource = Resource.Load("{93B0E99E45AA4F65}Assets/ST_SprayOutlines.conf");
		if (!resource || !resource.IsValid()) return null;
		s_Data = ST_SurfaceSprayData.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
		return s_Data;
	}
}

class ST_SurfaceSpray
{
	protected vector m_Transform[4];
	protected float m_Depth;
	protected float m_WorldScale;
	protected ref array<ref ST_SurfaceTextMeshBuffers> m_Batches = {};
	protected ref ST_SurfaceTextMeshBuffers m_Current;
	protected int m_Segments;

	array<ref ST_SurfaceTextMeshBuffers> Build(IEntity owner, ST_SurfaceFont font, array<vector> glyphs, array<int> lineWidths, float height, float scale, float depth)
	{
		ST_SurfaceSprayData data = ST_SurfaceSprayData.Get();
		if (!data || data.m_aGlyphs.Count() != font.m_aHighCodepoints.Count()) return null;
		owner.GetWorldTransform(m_Transform);
		m_WorldScale = m_Transform[0].Length();
		if (m_WorldScale <= 0) return null;
		m_Depth = depth;
		foreach (vector glyph : glyphs)
		{
			int codepoint = font.m_aCodepoints[(int)glyph[2]];
			int index = font.m_aHighCodepoints.Find(codepoint);
			if (index < 0) continue;
			if (data.m_aGlyphs[index].m_iCodepoint != codepoint) return null;
			vector origin = Vector((glyph[0] - lineWidths[(int)glyph[1]] * 0.5) * font.m_fAdvance, height * 0.5 - glyph[1] * font.m_fLineHeight - font.m_fAscent, 0) * scale;
			foreach (ST_SurfaceSprayContour contour : data.m_aGlyphs[index].m_aContours)
			{
				float distance;
				int count = contour.m_aPoints.Count();
				for (int i = 0; i < count; i++)
				{
					vector start = origin + contour.m_aPoints[i] * scale;
					vector end = origin + contour.m_aPoints[(i + 1) % count] * scale;
					float length = vector.Distance(start, end) * m_WorldScale;
					if (length < 0.00001) continue;
					vector left = Offset(contour.m_aPoints, i);
					vector right = Offset(contour.m_aPoints, (i + 1) % count);
					float traveled;
					while (traveled < length - 0.000001)
					{
						// Decal samplers clamp: split at each repeat instead of using UVs above one.
						float u0 = Math.Mod(distance + traveled, 0.12) / 0.12;
						if (u0 > 0.9999) u0 = 0;
						float step = Math.Min(length - traveled, (1 - u0) * 0.12);
						float t0 = traveled / length;
						float t1 = (traveled + step) / length;
						vector p0 = vector.Lerp(start, end, t0);
						vector p1 = vector.Lerp(start, end, t1);
						vector o0 = vector.Lerp(left, right, t0);
						vector o1 = vector.Lerp(left, right, t1);
						if (!Quad(p0 - o0, p0 + o0, p1 + o1, p1 - o1, u0, u0 + step / 0.12)) return null;
						traveled += step;
					}
					distance += length;
				}
			}
		}
		return m_Batches;
	}

	protected vector Offset(array<vector> points, int index)
	{
		int count = points.Count();
		vector before = (points[index] - points[(index + count - 1) % count]).Normalized();
		vector after = (points[(index + 1) % count] - points[index]).Normalized();
		vector normal = Vector(-after[1], after[0], 0);
		vector bisector = Vector(-before[1] - after[1], before[0] + after[0], 0).Normalized();
		return bisector * (0.01 / m_WorldScale / Math.Max(0.5, vector.Dot(bisector, normal)));
	}

	protected bool Quad(vector a, vector b, vector c, vector d, float u0, float u1)
	{
		if (++m_Segments > 8192) return false;
		if (m_Depth > 0 && m_Segments > 1024) return false;
		a[2] = -0.0003; b[2] = -0.0003; c[2] = -0.0003; d[2] = -0.0003;
		if (!m_Current || m_Current.m_Count == ST_SurfaceTextMeshBuffers.MAX_GLYPHS)
		{
			// Fall back to the baked mask for labels beyond the mesh budget.
			if (m_Batches.Count() == 4) return false;
			m_Current = new ST_SurfaceTextMeshBuffers();
			m_Current.m_SurfaceSpray = true;
			m_Current.m_Page = 8;
			m_Current.m_Columns = 1;
			m_Current.m_Materials = {"{D581E4D909A641BC}Materials/ST_SurfaceText_SprayEdge.emat"};
			m_Batches.Insert(m_Current);
		}
		int slot = m_Current.m_Count++;
		int v = slot * 4;
		m_Current.m_Vertices[v] = a;
		m_Current.m_Vertices[v + 1] = b;
		m_Current.m_Vertices[v + 2] = c;
		m_Current.m_Vertices[v + 3] = d;
		int t = slot * 8;
		m_Current.m_UV[t] = u0; m_Current.m_UV[t + 1] = 0;
		m_Current.m_UV[t + 2] = u0; m_Current.m_UV[t + 3] = 1;
		m_Current.m_UV[t + 4] = u1; m_Current.m_UV[t + 5] = 1;
		m_Current.m_UV[t + 6] = u1; m_Current.m_UV[t + 7] = 0;
		int j = slot * 6;
		m_Current.m_Indices[j] = v; m_Current.m_Indices[j + 1] = v + 1; m_Current.m_Indices[j + 2] = v + 2;
		m_Current.m_Indices[j + 3] = v; m_Current.m_Indices[j + 4] = v + 2; m_Current.m_Indices[j + 5] = v + 3;
		return true;
	}
}
