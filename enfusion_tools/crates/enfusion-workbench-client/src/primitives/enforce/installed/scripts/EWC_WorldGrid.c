class EWC_GridIntersection : JsonApiStruct
{
	ref array<float> position, screen;

	void EWC_GridIntersection(vector point, vector projected)
	{
		position = {point[0], point[1], point[2]};
		screen = {projected[0], projected[1]};
		RegV("position");
		RegV("screen");
	}
}

class EWC_WorldGrid : JsonApiStruct
{
	int spacing_m;
	float height_agl_m;
	ref array<float> center;
	ref array<int> segments = {};
	ref array<ref EWC_GridIntersection> intersections = {};

	protected EWC_View m_View;
	protected WorldEditorAPI m_Api;
	protected ref TraceParam m_Ray = new TraceParam();
	protected int m_Width, m_Height;

	void EWC_WorldGrid(EWC_View view, WorldEditorAPI api, int width, int height)
	{
		m_View = view;
		if (!GetGame().InPlayMode())
			m_Api = api;
		m_Ray.Start = view.matrix[3];
		m_Width = width;
		m_Height = height;
		RegV("segments");
		RegV("intersections");

		float ground;
		if (Terrain(m_Ray.Start, ground))
		{
			height_agl_m = m_Ray.Start[1] - ground;
			RegV("height_agl_m");
		}
		vector hit;
		if (Trace(view.matrix[2], TraceFlags.WORLD | TraceFlags.OCEAN | TraceFlags.ENTS, hit))
		{
			center = {hit[0], hit[1], hit[2]};
			RegV("center");
		}

		// A center ray near the horizon can miss or reach the far side of the island.
		vector focus, lower, down;
		bool found = Trace(view.matrix[2], TraceFlags.WORLD | TraceFlags.OCEAN, focus);
		view.world.ProjectViewportToWorld(width * 0.5, height * 0.8, view.slot, width, height, down);
		if (Trace(down.Normalized(), TraceFlags.WORLD | TraceFlags.OCEAN, lower)
			&& (!found || vector.Distance(m_Ray.Start, focus) > 2 * vector.Distance(m_Ray.Start, lower)))
		{
			focus = lower;
			found = true;
		}
		if (!found)
			return;

		float span = 2 * Math.Tan(view.fov * Math.DEG2RAD * 0.5) * vector.Distance(m_Ray.Start, focus);
		float desired = span / 4.5;
		spacing_m = 1;
		int steps[5] = {5, 10, 25, 50, 100};
		foreach (int step : steps)
		{
			if (desired > (spacing_m + step) * 0.5)
				spacing_m = step;
		}
		if (spacing_m == 100)
			spacing_m = Math.Round(desired / 100) * 100;
		RegV("spacing_m");

		m_Ray.Flags = TraceFlags.WORLD | TraceFlags.ENTS | TraceFlags.ANY_CONTACT;
		float x = Math.Round(focus[0] / spacing_m) * spacing_m;
		float z = Math.Round(focus[2] / spacing_m) * spacing_m;
		for (int i = -10; i <= 10; i++)
		{
			Strip(Vector(x, 0, z + i * spacing_m), vector.Right);
			Strip(Vector(x + i * spacing_m, 0, z), vector.Forward);
		}
	}

	protected bool Trace(vector direction, TraceFlags flags, out vector hit)
	{
		m_Ray.Flags = flags;
		m_Ray.End = m_Ray.Start + direction * 50000;
		float fraction = m_View.world.TraceMove(m_Ray);
		hit = vector.Lerp(m_Ray.Start, m_Ray.End, fraction);
		return fraction < 1;
	}

	protected void Strip(vector origin, vector axis)
	{
		vector previous;
		bool connected;
		// At most 42 strips x 20 cells x 12 segments. Integer endpoints keep
		// even a fully visible grid below the Workbench JSON limit.
		int subdivisions = Math.Clamp(Math.Ceil(spacing_m / 2.0), 6, 12);
		for (int i = -10 * subdivisions; i <= 10 * subdivisions; i++)
		{
			vector point = origin + axis * (1.0 * spacing_m * i / subdivisions);
			vector screen;
			if (!Project(point, screen))
			{
				connected = false;
				continue;
			}
			if (connected)
			{
				segments.Insert(previous[0]);
				segments.Insert(previous[1]);
				segments.Insert(screen[0]);
				segments.Insert(screen[1]);
			}
			if (axis == vector.Right && i % subdivisions == 0)
				intersections.Insert(new EWC_GridIntersection(point, screen));
			previous = screen;
			connected = true;
		}
	}

	protected bool Terrain(vector point, out float y)
	{
		if (m_Api)
			return m_Api.TryGetTerrainSurfaceY(point[0], point[2], y);
		y = m_View.world.GetSurfaceY(point[0], point[2]);
		return true;
	}

	protected bool Project(inout vector point, out vector screen)
	{
		float y;
		if (Terrain(point, y))
		{
			point[1] = y;
			vector water, transform[4], bounds;
			EWaterSurfaceType type;
			if (ChimeraWorldUtils.TryGetWaterSurface(m_View.world, point, water, type, transform, bounds))
			{
				if (type == EWaterSurfaceType.WST_OCEAN)
					point[1] = m_View.world.GetOceanBaseHeight();
				else
					point[1] = water[1];
			}
		}
		else if (m_View.world.IsOcean())
			point[1] = m_View.world.GetOceanBaseHeight();
		else
			return false;
		if (vector.Dot(point - m_Ray.Start, m_View.matrix[2]) <= 0)
			return false;
		screen = m_View.world.ProjectWorldToViewport(point, m_View.slot, m_Width, m_Height);
		screen[0] = Math.Round(screen[0] * 10000 / m_Width);
		screen[1] = Math.Round(screen[1] * 10000 / m_Height);
		if (screen[0] < -1000 || screen[0] > 11000 || screen[1] < -1000 || screen[1] > 11000)
			return false;

		// Allow for the ground contact itself and small differences in terrain LOD.
		m_Ray.End = point + vector.Up * 0.15;
		return m_View.world.TraceMove(m_Ray) >= 1;
	}
}
